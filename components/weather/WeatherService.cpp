// ============================================================================
// WeatherService.cpp — Position par l'adresse IP, puis météo par Open-Meteo
// ============================================================================
#include "WeatherService.h"

#include <algorithm>     // std::min
#include <cmath>         // std::lround
#include <cstdio>        // snprintf
#include <cstdlib>       // strtod
#include <string_view>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#include "HttpClient.h"

namespace rond::weather {

    namespace {

        const char* TAG = "meteo";

        constexpr int64_t kSecond = 1000000;               // l'horloge de la puce compte en microsecondes
        constexpr int64_t kRefresh = 15 * 60 * kSecond;    // une météo reçue est redemandée au bout de ce délai
        constexpr int64_t kRetry = 30 * kSecond;           // après un échec, nouvel essai au bout de celui-ci
        constexpr int kTaskStack = 10240;                  // la pile de la tâche, en octets : HTTPS en demande beaucoup

        // En dessous de cette probabilité de précipitations (en %), un jour n'est pas
        // annoncé comme pluvieux ou neigeux.
        constexpr int kLikelyRainPercent = 30;

        // Mémoire permanente : la dernière position obtenue, en centièmes de degré.
        constexpr const char* kNamespace = "rond";
        constexpr const char* kLatitudeKey = "loc_lat";
        constexpr const char* kLongitudeKey = "loc_lon";
        constexpr const char* kCityKey = "loc_city";

        // --- Petites fonctions de lecture de JSON -----------------------------------
        // ESP-IDF 6 ne fournit plus de lecteur JSON d'office, et nous n'avons besoin
        // que de retrouver la valeur qui suit « "clé": » (≈ JsonDocument.RootElement
        // .GetProperty(key), en beaucoup plus naïf).

        // Position du premier caractère de la valeur qui suit « "key": », ou npos.
        size_t FindValue(std::string_view json, std::string_view key)
        {
            const std::string pattern = "\"" + std::string(key) + "\":";
            size_t position = json.find(pattern);
            if (position == std::string_view::npos)
            {
                return position;
            }

            position += pattern.size();
            while (position < json.size() && json[position] == ' ')
            {
                position++;
            }

            return position;
        }

        bool JsonNumber(std::string_view json, std::string_view key, double& value)
        {
            const size_t position = FindValue(json, key);
            if (position == std::string_view::npos || position >= json.size())
            {
                return false;
            }

            // Certains services écrivent les nombres entre guillemets ("48.85") : on saute le guillemet.
            const size_t start = json[position] == '"' ? position + 1 : position;

            // strtod veut une chaîne terminée par un zéro : on recopie les caractères du nombre.
            std::string digits;
            for (size_t i = start; i < json.size() && digits.size() < 24; i++)
            {
                const char c = json[i];
                if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E')
                {
                    digits += c;
                }
                else
                {
                    break;
                }
            }

            if (digits.empty())
            {
                return false;   // la valeur n'est pas un nombre (texte entre guillemets, null…)
            }

            char* end = nullptr;
            value = std::strtod(digits.c_str(), &end);
            return end != digits.c_str();
        }

        bool JsonBool(std::string_view json, std::string_view key, bool& value)
        {
            const size_t position = FindValue(json, key);
            if (position == std::string_view::npos)
            {
                return false;
            }

            if (json.substr(position, 4) == "true")
            {
                value = true;
                return true;
            }

            if (json.substr(position, 5) == "false")
            {
                value = false;
                return true;
            }

            return false;
        }

        bool JsonString(std::string_view json, std::string_view key, std::string& value)
        {
            size_t position = FindValue(json, key);
            if (position == std::string_view::npos || position >= json.size() || json[position] != '"')
            {
                return false;   // absente, ou pas un texte (null, nombre…)
            }

            value.clear();
            for (position++; position < json.size() && value.size() < 64; position++)
            {
                const char c = json[position];
                if (c == '"')
                {
                    return true;   // guillemet fermant : le texte est complet
                }

                if (c != '\\' || position + 1 >= json.size())
                {
                    value += c;    // caractère ordinaire (les accents en UTF-8 passent tels quels)
                    continue;
                }

                // Séquence d'échappement. « \uXXXX » donne un caractère par son numéro
                // (un « é » peut être écrit é) : on le réécrit en UTF-8. Les autres
                // rendent le caractère suivant.
                const char next = json[++position];
                if (next != 'u' || position + 4 >= json.size())
                {
                    value += next;
                    continue;
                }

                const unsigned code = static_cast<unsigned>(std::strtoul(std::string(json.substr(position + 1, 4)).c_str(), nullptr, 16));
                position += 4;
                if (code < 0x80)
                {
                    value += static_cast<char>(code);
                }
                else if (code < 0x800)
                {
                    value += static_cast<char>(0xC0 | (code >> 6));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                }
                else
                {
                    value += static_cast<char>(0xE0 | (code >> 12));
                    value += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                }
            }

            return false;   // texte jamais fermé
        }

        // Lit le tableau de nombres qui suit « "clé":[ » (par exemple
        // "temperature_2m_max":[1.2,1.6]). Écrit au plus "capacity" nombres dans
        // "values" et renvoie combien ont été lus. Une case « null » arrête la lecture.
        int JsonNumberArray(std::string_view json, std::string_view key, double* values, int capacity)
        {
            size_t position = FindValue(json, key);
            if (position == std::string_view::npos || position >= json.size() || json[position] != '[')
            {
                return 0;   // la clé est absente, ou sa valeur n'est pas un tableau
            }

            position++;   // on entre dans le tableau, juste après le crochet
            int count = 0;
            while (count < capacity && position < json.size() && json[position] != ']')
            {
                char digits[25];
                size_t length = 0;
                while (position < json.size() && length < sizeof(digits) - 1 && json[position] != ',' && json[position] != ']')
                {
                    digits[length++] = json[position++];
                }

                digits[length] = 0;
                char* end = nullptr;
                const double value = std::strtod(digits, &end);
                if (end == digits)
                {
                    break;   // pas un nombre (« null ») : on s'arrête là
                }

                values[count++] = value;
                if (position < json.size() && json[position] == ',')
                {
                    position++;   // on passe la virgule
                }
            }

            return count;
        }

        // Traduit un code météo international (« code WMO »), tel qu'Open-Meteo le
        // rend, en l'une de nos six familles.
        Sky SkyFromWmoCode(int code)
        {
            if (code <= 1)
            {
                return Sky::Clear;    // 0 ciel dégagé, 1 peu nuageux
            }

            if (code <= 3)
            {
                return Sky::Clouds;   // 2 partiellement nuageux, 3 couvert
            }

            if (code == 45 || code == 48)
            {
                return Sky::Fog;
            }

            if ((code >= 71 && code <= 77) || code == 85 || code == 86)
            {
                return Sky::Snow;     // chutes et averses de neige
            }

            if (code >= 95)
            {
                return Sky::Storm;    // 95 orage, 96 et 99 orage avec grêle
            }

            if (code >= 51 && code <= 82)
            {
                return Sky::Rain;     // bruine, pluie, pluie verglaçante, averses
            }

            return Sky::Clouds;       // code inattendu : le plus neutre
        }
    }

    // -------------------------------------------------------------------------
    // La tâche
    // -------------------------------------------------------------------------
    void WeatherService::Start()
    {
        // xTaskCreate ≈ new Thread(...).Start(). La fonction d'une tâche reçoit un
        // seul pointeur : on lui passe "this" pour retrouver l'objet. Priorité 3 :
        // au-dessus de la tâche de fond, sans gêner l'écran.
        xTaskCreate([](void* self) { static_cast<WeatherService*>(self)->Run(); }, "meteo", kTaskStack, this, 3, nullptr);
    }

    void WeatherService::Run()
    {
        int64_t nextTry = 0;
        while (true)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));   // un coup d'œil par seconde, le reste du temps la tâche dort

            if (forget_.exchange(false))
            {
                hasLocation_ = false;
                city_.clear();
                nextTry = 0;
            }

            const int64_t now = esp_timer_get_time();
            if (!online_.load() || now < nextTry)
            {
                continue;
            }

            const bool ok = (hasLocation_ || Locate()) && Fetch();
            nextTry = esp_timer_get_time() + (ok ? kRefresh : kRetry);
        }
    }

    bool WeatherService::Get(Weather& weather)
    {
        std::lock_guard<std::mutex> guard(lock_);
        if (!hasWeather_)
        {
            return false;
        }

        weather = weather_;
        return true;
    }

    void WeatherService::ForgetLocation()
    {
        {
            std::lock_guard<std::mutex> guard(lock_);
            hasWeather_ = false;
        }

        forget_.store(true);   // la tâche oubliera la position à son prochain passage
        version_++;
    }

    // -------------------------------------------------------------------------
    // « Où suis-je ? » — trois sources, de la meilleure à la moins bonne :
    //   1. ipwho.is ;
    //   2. geojs.io, un second service du même genre, si le premier est muet ;
    //   3. la dernière position obtenue, gardée en mémoire permanente.
    // Si les trois échouent, il n'y a pas de météo : mieux vaut le dire que
    // d'annoncer le temps d'un lieu choisi au hasard.
    // -------------------------------------------------------------------------
    bool WeatherService::Locate()
    {
        // Les deux services, et pour le premier le champ « success » qu'il faut vérifier.
        struct Source
        {
            const char* name;
            const char* url;
            bool hasSuccessField;
        };
        static const Source kSources[] = {
            {"ipwho.is", "https://ipwho.is/", true},
            {"geojs.io", "https://get.geojs.io/v1/ip/geo.json", false},
        };

        for (const Source& source : kSources)
        {
            std::string body;
            // Sans adresse dans l'URL, le service répond pour l'adresse de celui qui appelle.
            if (!HttpGet(source.url, body))
            {
                continue;   // service muet : au suivant
            }

            bool success = true;
            double latitude = 0;
            double longitude = 0;
            const bool readable = (!source.hasSuccessField || (JsonBool(body, "success", success) && success)) &&
                                  JsonNumber(body, "latitude", latitude) && JsonNumber(body, "longitude", longitude);
            // Une position (0 ; 0) est en plein océan : c'est la réponse d'un service qui ne sait pas.
            const bool plausible = latitude >= -90 && latitude <= 90 && longitude >= -180 && longitude <= 180 &&
                                   !(latitude == 0 && longitude == 0);
            if (!readable || !plausible)
            {
                ESP_LOGW(TAG, "Reponse de %s inutilisable", source.name);
                continue;
            }

            latitude_ = latitude;
            longitude_ = longitude;
            // Le nom du lieu : les deux services l'appellent « city ». S'il manque, on fera sans.
            if (!JsonString(body, "city", city_))
            {
                city_.clear();
            }

            hasLocation_ = true;
            SaveLocation();
            // La position elle-même n'est pas écrite dans les logs.
            ESP_LOGI(TAG, "Position obtenue par %s", source.name);
            return true;
        }

        if (LoadLocation())
        {
            hasLocation_ = true;
            ESP_LOGW(TAG, "Services de localisation muets : derniere position connue reprise");
            return true;
        }

        ESP_LOGW(TAG, "Position inconnue");
        return false;
    }

    void WeatherService::SaveLocation() const
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            return;
        }

        // La NVS ne garde pas de nombres à virgule : on enregistre des centièmes de degré.
        nvs_set_i32(handle, kLatitudeKey, static_cast<int32_t>(std::lround(latitude_ * 100)));
        nvs_set_i32(handle, kLongitudeKey, static_cast<int32_t>(std::lround(longitude_ * 100)));
        nvs_set_str(handle, kCityKey, city_.c_str());
        nvs_commit(handle);
        nvs_close(handle);
    }

    bool WeatherService::LoadLocation()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return false;
        }

        int32_t latitude = 0;
        int32_t longitude = 0;
        const bool ok = nvs_get_i32(handle, kLatitudeKey, &latitude) == ESP_OK &&
                        nvs_get_i32(handle, kLongitudeKey, &longitude) == ESP_OK;
        char city[65] = {};
        size_t citySize = sizeof(city);
        const bool hasCity = nvs_get_str(handle, kCityKey, city, &citySize) == ESP_OK;
        nvs_close(handle);
        if (ok)
        {
            latitude_ = latitude / 100.0;
            longitude_ = longitude / 100.0;
            city_ = hasCity ? city : "";
        }

        return ok;
    }

    // -------------------------------------------------------------------------
    // « Quel temps fait-il ? » — une seule requête pour le temps du moment et les
    // trois jours qui viennent.
    // -------------------------------------------------------------------------
    bool WeatherService::Fetch()
    {
        // Deux décimales suffisent (un kilomètre environ).
        //   current : le temps du moment ; « is_day » vaut 1 s'il fait jour.
        //   daily + forecast_days=3 : aujourd'hui, demain, après-demain.
        //   timezone=auto : les jours sont découpés à l'heure du lieu.
        char url[320];
        snprintf(url, sizeof(url),
                 "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
                 "&current=temperature_2m,weather_code,is_day"
                 "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
                 "&forecast_days=3&timezone=auto",
                 latitude_, longitude_);

        std::string body;
        if (!HttpGet(url, body))
        {
            return false;
        }

        // Chaque partie existe en double dans la réponse : « current_units » (les
        // unités, du texte) puis « current » (les valeurs) ; de même pour « daily ».
        // On ne lit que ce qui suit « "current":{ » et « "daily":{ ».
        const size_t currentAt = body.find("\"current\":{");
        const size_t dailyAt = body.find("\"daily\":{");
        if (currentAt == std::string::npos || dailyAt == std::string::npos)
        {
            ESP_LOGW(TAG, "Reponse meteo inutilisable");
            return false;
        }

        const std::string_view current = std::string_view(body).substr(currentAt, dailyAt > currentAt ? dailyAt - currentAt : std::string::npos);
        const std::string_view daily = std::string_view(body).substr(dailyAt);

        double temperature = 0;
        double code = 0;
        if (!JsonNumber(current, "temperature_2m", temperature) || !JsonNumber(current, "weather_code", code))
        {
            ESP_LOGW(TAG, "Reponse meteo incomplete");
            return false;
        }

        Weather weather;
        weather.sky = SkyFromWmoCode(static_cast<int>(code));
        weather.temperature = static_cast<int>(std::lround(temperature));
        weather.city = city_;

        // Jour ou nuit. Si le service ne le dit pas, on garde « jour ».
        double day = 1;
        JsonNumber(current, "is_day", day);
        weather.isDay = day != 0;

        // Jour par jour : quatre tableaux de même longueur.
        double codes[Weather::kDays];
        double highs[Weather::kDays];
        double lows[Weather::kDays];
        double rains[Weather::kDays];
        int days = JsonNumberArray(daily, "weather_code", codes, Weather::kDays);
        days = std::min(days, JsonNumberArray(daily, "temperature_2m_max", highs, Weather::kDays));
        days = std::min(days, JsonNumberArray(daily, "temperature_2m_min", lows, Weather::kDays));
        days = std::min(days, JsonNumberArray(daily, "precipitation_probability_max", rains, Weather::kDays));
        weather.dayCount = days;
        for (int i = 0; i < days; i++)
        {
            Day& target = weather.days[i];
            target.sky = SkyFromWmoCode(static_cast<int>(codes[i]));
            target.high = static_cast<int>(std::lround(highs[i]));
            target.low = static_cast<int>(std::lround(lows[i]));
            target.rainPercent = static_cast<int>(std::lround(rains[i]));

            // Le service rend parfois deux informations qui se contredisent pour le
            // même jour : un code « pluie » (ou « neige ») avec une probabilité de
            // précipitations presque nulle. Sous le seuil, on retient un ciel couvert.
            if ((target.sky == Sky::Rain || target.sky == Sky::Snow) && target.rainPercent < kLikelyRainPercent)
            {
                target.sky = Sky::Clouds;
            }
        }

        {
            std::lock_guard<std::mutex> guard(lock_);
            weather_ = weather;
            hasWeather_ = true;
        }

        version_++;
        ESP_LOGI(TAG, "Meteo obtenue : %d degres (code %d), %d jour(s) de previsions", weather.temperature,
                 static_cast<int>(code), days);
        return true;
    }

} // namespace rond::weather

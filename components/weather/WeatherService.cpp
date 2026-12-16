// ============================================================================
// WeatherService.cpp — Position par l'adresse IP, puis météo par Open-Meteo
// ============================================================================
#include "WeatherService.h"

#include <cmath>         // std::lround
#include <cstdio>        // snprintf

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#include "ForecastParser.h"   // lire les réponses des services
#include "HttpClient.h"

namespace rond::weather {

    namespace {

        const char* TAG = "meteo";

        constexpr int64_t kSecond = 1000000;               // l'horloge de la puce compte en microsecondes
        constexpr int64_t kRefresh = 15 * 60 * kSecond;    // une météo reçue est redemandée au bout de ce délai
        constexpr int64_t kRetry = 30 * kSecond;           // après un échec, nouvel essai au bout de celui-ci
        constexpr int kTaskStack = 10240;                  // la pile de la tâche, en octets : HTTPS en demande beaucoup

        // Mémoire permanente : la dernière position obtenue, en centièmes de degré.
        constexpr const char* kNamespace = "rond";
        constexpr const char* kLatitudeKey = "loc_lat";
        constexpr const char* kLongitudeKey = "loc_lon";
        constexpr const char* kCityKey = "loc_city";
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

            Location location;
            if (!ParseLocation(body, source.hasSuccessField, location))
            {
                ESP_LOGW(TAG, "Reponse de %s inutilisable", source.name);
                continue;
            }

            latitude_ = location.latitude;
            longitude_ = location.longitude;
            city_ = location.city;   // vide si le service ne le connaît pas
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

        Weather weather;
        if (!ParseForecast(body, weather))
        {
            ESP_LOGW(TAG, "Reponse meteo inutilisable");
            return false;
        }

        weather.city = city_;

        {
            std::lock_guard<std::mutex> guard(lock_);
            weather_ = weather;
            hasWeather_ = true;
        }

        version_++;
        ESP_LOGI(TAG, "Meteo obtenue : %d degres, %d jour(s) de previsions", weather.temperature, weather.dayCount);
        return true;
    }

} // namespace rond::weather

// ============================================================================
// ForecastParser.cpp — Lire les réponses des services (voir ForecastParser.h)
// ============================================================================
#include "ForecastParser.h"

#include <algorithm>     // std::min
#include <cmath>         // std::lround
#include <cstdlib>       // strtod

namespace rond::weather {

    namespace {

        // En dessous de cette probabilité de précipitations (en %), un jour n'est pas
        // annoncé comme pluvieux ou neigeux.
        constexpr int kLikelyRainPercent = 30;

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

    bool ParseLocation(std::string_view body, bool hasSuccessField, Location& location)
    {
        bool success = true;
        double latitude = 0;
        double longitude = 0;
        const bool readable = (!hasSuccessField || (JsonBool(body, "success", success) && success)) &&
                              JsonNumber(body, "latitude", latitude) && JsonNumber(body, "longitude", longitude);
        // Une position (0 ; 0) est en plein océan : c'est la réponse d'un service qui ne sait pas.
        const bool plausible = latitude >= -90 && latitude <= 90 && longitude >= -180 && longitude <= 180 &&
                               !(latitude == 0 && longitude == 0);
        if (!readable || !plausible)
        {
            return false;
        }

        location.latitude = latitude;
        location.longitude = longitude;
        // Le nom du lieu : les deux services l'appellent « city ». S'il manque, on fera sans.
        if (!JsonString(body, "city", location.city))
        {
            location.city.clear();
        }

        return true;
    }

    bool ParseForecast(std::string_view body, Weather& weather)
    {
        // Chaque partie existe en double dans la réponse : « current_units » (les
        // unités, du texte) puis « current » (les valeurs) ; de même pour « daily ».
        // On ne lit que ce qui suit « "current":{ » et « "daily":{ ».
        const size_t currentAt = body.find("\"current\":{");
        const size_t dailyAt = body.find("\"daily\":{");
        if (currentAt == std::string_view::npos || dailyAt == std::string_view::npos)
        {
            return false;
        }

        const std::string_view current = body.substr(currentAt, dailyAt > currentAt ? dailyAt - currentAt : std::string_view::npos);
        const std::string_view daily = body.substr(dailyAt);

        double temperature = 0;
        double code = 0;
        if (!JsonNumber(current, "temperature_2m", temperature) || !JsonNumber(current, "weather_code", code))
        {
            return false;
        }

        weather = {};
        weather.sky = SkyFromWmoCode(static_cast<int>(code));
        weather.temperature = static_cast<int>(std::lround(temperature));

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

        return true;
    }

} // namespace rond::weather

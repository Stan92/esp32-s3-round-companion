// ============================================================================
// StationList.cpp — Les stations de radio retenues par la carte (voir StationList.h)
// ============================================================================
#include "StationList.h"

#include "esp_log.h"
#include "nvs.h"

namespace rond::audio {

    namespace {

        const char* TAG = "stations";

        constexpr const char* kNamespace = "rond";       // le même « tiroir » NVS que le reste du programme
        constexpr const char* kStationsKey = "stations";

        // Les stations d'origine. Adresses essayées le 15/12/2026 ; elles peuvent
        // changer un jour : la page web de la carte permet de les remplacer.
        std::vector<Station> Defaults()
        {
            return {
                {"France Inter", "https://icecast.radiofrance.fr/franceinter-midfi.mp3"},
                {"France Info", "https://icecast.radiofrance.fr/franceinfo-midfi.mp3"},
                {"FIP", "https://icecast.radiofrance.fr/fip-midfi.mp3"},
                {"RTL2", "http://icecast.rtl2.fr/rtl2-1-44-128"},
                {"Skyrock", "http://icecast.skyrock.net/s/natio_mp3_128k"},
            };
        }

        // Une station est-elle acceptable ? Un nom, une adresse web, des tailles raisonnables.
        bool IsValid(const Station& station)
        {
            const bool web = station.url.rfind("http://", 0) == 0 || station.url.rfind("https://", 0) == 0;
            return web && !station.name.empty() && station.name.size() <= kMaxStationName &&
                   station.url.size() <= kMaxStationUrl;
        }

        // La liste est enregistrée comme un texte : une station par ligne, le nom
        // et l'adresse séparés par une tabulation.
        std::string ToText(const std::vector<Station>& stations)
        {
            std::string text;
            for (const Station& station : stations)
            {
                text += station.name + '\t' + station.url + '\n';
            }

            return text;
        }

        std::vector<Station> FromText(const std::string& text)
        {
            std::vector<Station> stations;
            size_t start = 0;
            while (start < text.size() && stations.size() < kMaxStations)
            {
                size_t end = text.find('\n', start);
                if (end == std::string::npos)
                {
                    end = text.size();
                }

                const std::string line = text.substr(start, end - start);
                const size_t tab = line.find('\t');
                if (tab != std::string::npos)
                {
                    Station station{line.substr(0, tab), line.substr(tab + 1)};
                    if (IsValid(station))
                    {
                        stations.push_back(station);
                    }
                }

                start = end + 1;
            }

            return stations;
        }
    }

    void StationList::Load()
    {
        std::vector<Station> stations;

        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) == ESP_OK)
        {
            // Premier appel : demander la taille. Second : lire.
            size_t size = 0;
            if (nvs_get_str(handle, kStationsKey, nullptr, &size) == ESP_OK && size > 1)
            {
                std::string text(size, '\0');
                if (nvs_get_str(handle, kStationsKey, text.data(), &size) == ESP_OK)
                {
                    text.resize(size - 1);   // retirer le zéro final
                    stations = FromText(text);
                }
            }

            nvs_close(handle);
        }

        const bool saved = !stations.empty();
        if (!saved)
        {
            stations = Defaults();
        }

        ESP_LOGI(TAG, "%d station(s)%s", static_cast<int>(stations.size()), saved ? "" : " d'origine");

        std::lock_guard<std::mutex> lock(mutex_);
        stations_ = stations;
        version_.fetch_add(1);
    }

    std::vector<Station> StationList::Get()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return stations_;
    }

    size_t StationList::Set(const std::vector<Station>& stations)
    {
        // Ne garder que les entrées correctes, dans la limite du nombre permis.
        std::vector<Station> kept;
        for (const Station& station : stations)
        {
            if (IsValid(station) && kept.size() < kMaxStations)
            {
                kept.push_back(station);
            }
        }

        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) == ESP_OK)
        {
            if (kept.empty())
            {
                nvs_erase_key(handle, kStationsKey);   // retour aux stations d'origine
            }
            else
            {
                nvs_set_str(handle, kStationsKey, ToText(kept).c_str());
            }

            nvs_commit(handle);
            nvs_close(handle);
        }

        if (kept.empty())
        {
            kept = Defaults();
        }

        ESP_LOGI(TAG, "Liste enregistree : %d station(s)", static_cast<int>(kept.size()));

        std::lock_guard<std::mutex> lock(mutex_);
        stations_ = kept;
        version_.fetch_add(1);
        return stations_.size();
    }

} // namespace rond::audio

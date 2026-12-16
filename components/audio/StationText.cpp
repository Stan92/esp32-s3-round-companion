// ============================================================================
// StationText.cpp — Les stations en texte (voir StationText.h)
// ============================================================================
#include "StationText.h"

namespace rond::audio {

    bool IsValid(const Station& station)
    {
        const bool web = station.url.rfind("http://", 0) == 0 || station.url.rfind("https://", 0) == 0;
        return web && !station.name.empty() && station.name.size() <= kMaxStationName &&
               station.url.size() <= kMaxStationUrl;
    }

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

} // namespace rond::audio

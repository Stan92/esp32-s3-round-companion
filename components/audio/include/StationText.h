// ============================================================================
// StationText.h — Une station de radio, et sa forme enregistrée
// ============================================================================
// Quelles stations sont acceptables, et comment leur liste devient un texte.
// Rien ici ne touche à la carte : ces fonctions s'essaient sur PC
// (host_test/StationTextTest.cpp).
// ============================================================================
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace rond::audio {

    struct Station
    {
        std::string name;   // « France Inter »
        std::string url;    // l'adresse du flux, en http:// ou https://
    };

    inline constexpr size_t kMaxStations = 12;      // au-delà, on se perd sur un petit écran
    inline constexpr size_t kMaxStationName = 40;   // en octets
    inline constexpr size_t kMaxStationUrl = 240;

    // Une station est-elle acceptable ? Un nom, une adresse web, des tailles raisonnables.
    bool IsValid(const Station& station);

    // La liste est enregistrée comme un texte : une station par ligne, le nom et
    // l'adresse séparés par une tabulation. FromText écarte les lignes incorrectes et
    // s'arrête à kMaxStations.
    std::string ToText(const std::vector<Station>& stations);
    std::vector<Station> FromText(const std::string& text);

} // namespace rond::audio

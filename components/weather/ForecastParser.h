// ============================================================================
// ForecastParser.h — Lire les réponses des services de météo et de position
// ============================================================================
// Les services répondent en JSON, du texte : on en tire les valeurs utiles. Rien
// ici ne touche au réseau ni à la carte : ces fonctions s'essaient sur PC, avec
// des réponses abîmées ou incomplètes (host_test/ForecastParserTest.cpp).
// ============================================================================
#pragma once

#include <string>
#include <string_view>

#include "Weather.h"

namespace rond::weather {

    struct Location
    {
        double latitude = 0;
        double longitude = 0;
        std::string city;   // vide si le service ne le donne pas
    };

    // Lit la réponse d'un service de localisation. hasSuccessField : ce service a un
    // champ « success », qui doit valoir true. false : réponse inutilisable.
    bool ParseLocation(std::string_view body, bool hasSuccessField, Location& location);

    // Lit la réponse d'Open-Meteo : le temps du moment et les jours qui viennent.
    // Le nom de la ville n'y est pas. false : réponse inutilisable.
    bool ParseForecast(std::string_view body, Weather& weather);

} // namespace rond::weather

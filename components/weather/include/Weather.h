// ============================================================================
// Weather.h — Le temps qu'il fait, et les jours qui viennent
// ============================================================================
// Ce que le service météo rend au reste du programme.
// ============================================================================
#pragma once

#include <string>

namespace rond::weather {

    // Le temps qu'il fait, en six familles.
    enum class Sky
    {
        Clear,    // ciel dégagé ou peu nuageux
        Clouds,
        Fog,
        Rain,
        Snow,
        Storm,
    };

    // Une journée de prévision.
    struct Day
    {
        Sky sky = Sky::Clouds;
        int low = 0;           // température minimale, degrés Celsius
        int high = 0;          // température maximale
        int rainPercent = 0;   // probabilité de pluie la plus forte de la journée, de 0 à 100
    };

    struct Weather
    {
        static constexpr int kDays = 3;

        Sky sky = Sky::Clouds;   // maintenant
        int temperature = 0;     // degrés Celsius, arrondis à l'entier
        bool isDay = true;       // fait-il jour à cet endroit ?
        int dayCount = 0;        // nombre de jours remplis (3 en temps normal)
        Day days[kDays];         // days[0] = aujourd'hui
        std::string city;        // le nom du lieu, vide s'il est inconnu
    };

} // namespace rond::weather

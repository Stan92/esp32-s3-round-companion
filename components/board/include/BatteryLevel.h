// ============================================================================
// BatteryLevel.h — De la tension de la batterie à un pourcentage
// ============================================================================
// Une batterie lithium (LiPo) vaut environ 4,20 V pleine et 3,30 V vide. Entre les
// deux, la tension ne baisse pas régulièrement : elle chute vite au début, reste
// longtemps vers 3,7 à 3,9 V, puis s'effondre à la fin. On suit donc une table
// (tension → pourcentage), et l'on trace une droite entre deux lignes voisines.
//
// Les valeurs sont celles couramment données pour une LiPo au repos : c'est une
// estimation, pas une mesure de la charge. Quand la carte travaille (écran, Wi-Fi),
// la tension baisse un peu ; quand la batterie charge, elle monte.
//
// Rien ici ne touche à la carte : la fonction s'essaie sur PC
// (host_test/BatteryLevelTest.cpp).
//
// Comparaison C# : une classe statique avec une méthode pure.
// ============================================================================
#pragma once

#include <cstddef>

namespace rond::board {

    // Le pourcentage (0 à 100) qui correspond à une tension, en millivolts.
    // "constexpr" : le calcul peut même se faire à la compilation (≈ const en C#).
    constexpr int BatteryPercent(int millivolts)
    {
        // Une ligne de la table : une tension et le pourcentage qui lui correspond.
        struct Point
        {
            int millivolts;
            int percent;
        };

        // De la plus haute tension à la plus basse.
        constexpr Point kTable[] = {
            {4200, 100}, {4150, 95}, {4110, 90}, {4080, 85}, {4020, 80}, {3980, 75}, {3950, 70},
            {3910, 65},  {3870, 60}, {3850, 55}, {3840, 50}, {3820, 45}, {3800, 40}, {3790, 35},
            {3770, 30},  {3750, 25}, {3730, 20}, {3710, 15}, {3690, 10}, {3610, 5},  {3300, 0},
        };
        constexpr std::size_t kCount = sizeof(kTable) / sizeof(kTable[0]);

        if (millivolts >= kTable[0].millivolts)
        {
            return 100;
        }

        if (millivolts <= kTable[kCount - 1].millivolts)
        {
            return 0;
        }

        // On cherche les deux lignes qui encadrent la tension, puis on trace la droite
        // entre elles (interpolation linéaire), en arrondissant au plus proche.
        for (std::size_t i = 1; i < kCount; ++i)
        {
            const Point high = kTable[i - 1];
            const Point low = kTable[i];
            if (millivolts >= low.millivolts)
            {
                const int span = high.millivolts - low.millivolts;
                const int gained = (millivolts - low.millivolts) * (high.percent - low.percent);
                return low.percent + (gained + span / 2) / span;
            }
        }

        return 0;   // jamais atteint : la tension est forcément dans la table
    }

} // namespace rond::board

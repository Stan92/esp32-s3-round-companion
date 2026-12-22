// ============================================================================
// BatteryLevelTest.cpp — Essai du pourcentage de la batterie sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "BatteryLevel.h"
#include "Check.h"

using rond::board::BatteryPercent;
using rond::test::Check;

int main()
{
    // Les bouts de la table, et au-delà.
    Check(BatteryPercent(4200) == 100, "4,20 V : pleine");
    Check(BatteryPercent(4350) == 100, "au-dessus de 4,20 V (en charge) : 100");
    Check(BatteryPercent(3300) == 0, "3,30 V : vide");
    Check(BatteryPercent(2500) == 0, "sous 3,30 V : 0");
    Check(BatteryPercent(0) == 0, "aucune tension : 0");

    // Une ligne de la table donne exactement son pourcentage.
    Check(BatteryPercent(3840) == 50, "3,84 V : 50");
    Check(BatteryPercent(4020) == 80, "4,02 V : 80");
    Check(BatteryPercent(3610) == 5, "3,61 V : 5");

    // Entre deux lignes : la droite qui les relie.
    Check(BatteryPercent(3455) == 3, "entre 3,30 et 3,61 V : 2,5 arrondi a 3");
    Check(BatteryPercent(4175) == 98, "entre 4,15 et 4,20 V : 97,5 arrondi a 98");

    // Plus de tension, jamais moins de pourcentage.
    bool rising = true;
    for (int mv = 3000; mv < 4400; ++mv)
    {
        rising = rising && BatteryPercent(mv + 1) >= BatteryPercent(mv);
    }

    Check(rising, "le pourcentage ne baisse jamais quand la tension monte");

    // Le calcul peut se faire à la compilation (constexpr).
    static_assert(BatteryPercent(4200) == 100);

    return rond::test::Finish("BatteryLevel");
}

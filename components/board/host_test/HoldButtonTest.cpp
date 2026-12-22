// ============================================================================
// HoldButtonTest.cpp — Essai de l'appui long sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "Check.h"
#include "HoldButton.h"

using rond::board::HoldButton;
using rond::test::Check;

// Fait passer le temps de "from" à "to", par pas de 100 ms comme la boucle de la
// carte, et compte les appuis longs reconnus.
static int Run(HoldButton& button, bool pressed, int64_t from, int64_t to)
{
    int count = 0;
    for (int64_t now = from; now < to; now += 100)
    {
        count += button.Update(pressed, now) ? 1 : 0;
    }

    return count;
}

int main()
{
    // Le bouton tenu pour allumer la carte, même longtemps, ne l'éteint pas.
    {
        HoldButton button(2000);
        Check(Run(button, true, 0, 10000) == 0, "appui du demarrage : ignore");
        Check(Run(button, false, 10000, 10500) == 0, "relache : rien");
        Check(Run(button, true, 10500, 12500) == 0, "appui suivant : rien avant deux secondes");
        Check(button.Update(true, 12500), "appui suivant : reconnu a deux secondes");
        Check(Run(button, true, 12600, 30000) == 0, "appui qui dure : un seul effet");
    }

    // Des appuis courts ne s'additionnent pas.
    {
        HoldButton button(2000);
        int count = Run(button, false, 0, 100);
        for (int64_t start = 100; start < 10000; start += 2000)
        {
            count += Run(button, true, start, start + 1900);
            count += Run(button, false, start + 1900, start + 2000);
        }

        Check(count == 0, "appuis courts repetes : rien");
    }

    // Après un appui long, il faut relâcher avant d'en faire un autre.
    {
        HoldButton button(2000);
        button.Update(false, 0);
        Check(Run(button, true, 100, 5000) == 1, "premier appui long");
        button.Update(false, 5000);
        Check(Run(button, true, 5100, 9000) == 1, "second appui long");
    }

    // L'instant zéro est un instant comme un autre.
    {
        HoldButton button(2000);
        button.Update(false, -100);
        Check(Run(button, true, 0, 2000) == 0 && button.Update(true, 2000), "appui commence a l'instant zero");
    }

    return rond::test::Finish("HoldButton");
}

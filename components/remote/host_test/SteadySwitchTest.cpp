// ============================================================================
// SteadySwitchTest.cpp — Essais de SteadySwitch.h, sur PC (voir host_test/run.sh)
// ============================================================================
#include "Check.h"
#include "SteadySwitch.h"

using rond::remote::SteadySwitch;
using rond::test::Check;

int main()
{
    SteadySwitch plugged(3000);
    Check(!plugged.Value(), "au depart : non");
    Check(!plugged.Update(false, 0), "rien ne change");

    // Un sursaut trop court ne compte pas, et le compte repart de zéro ensuite.
    Check(!plugged.Update(true, 1000), "sursaut : debut");
    Check(!plugged.Update(true, 3900), "sursaut : pas assez long");
    Check(!plugged.Update(false, 3950), "sursaut : fini");
    Check(!plugged.Update(true, 4000), "le compte repart de zero");
    Check(!plugged.Update(true, 6999), "une milliseconde trop tot");
    Check(!plugged.Value(), "toujours non");

    // La valeur a tenu : le changement est annoncé une seule fois.
    Check(plugged.Update(true, 7000), "la valeur a tenu : change");
    Check(plugged.Value(), "maintenant oui");
    Check(!plugged.Update(true, 7100), "annonce une seule fois");
    Check(!plugged.Update(true, 60000), "et plus jamais ensuite");

    // Et de même dans l'autre sens.
    Check(!plugged.Update(false, 61000), "retour : debut");
    Check(plugged.Value(), "retour : encore oui");
    Check(plugged.Update(false, 64000), "retour : change");
    Check(!plugged.Value(), "de nouveau non");

    return rond::test::Finish("SteadySwitch");
}

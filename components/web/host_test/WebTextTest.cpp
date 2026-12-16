// ============================================================================
// WebTextTest.cpp — Essai des textes échangés avec les pages web, sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "Check.h"
#include "WebText.h"

using namespace rond::web;
using rond::test::Check;

int main()
{
    // Écrire du JSON. R"( … )" : un texte brut (≈ """ … """ en C#).
    Check(JsonText("") == R"("")", "texte vide : deux guillemets");
    Check(JsonText("Café") == R"("Café")", "accents inchanges");
    Check(JsonText(R"(a"b\c)") == R"("a\"b\\c")", "guillemet et barre inverse proteges");
    Check(JsonText("a\nb") == R"("a b")", "retour a la ligne : une espace");

    // Lire un formulaire.
    Check(DecodeForm("") == "", "valeur vide");
    Check(DecodeForm("un+deux") == "un deux", "+ vaut une espace");
    Check(DecodeForm("1%2B1") == "1+1", "%2B vaut un +");
    Check(DecodeForm("Caf%C3%A9") == "Café" && DecodeForm("Caf%c3%a9") == "Café", "accent, en majuscules ou en minuscules");
    Check(DecodeForm("100%") == "100%", "% final : garde");
    Check(DecodeForm("%4") == "%4" && DecodeForm("%zz") == "%zz", "% mal suivi : garde");
    Check(DecodeForm("%2541") == "%41", "decode une seule fois");

    // Le nom de la carte.
    Check(IsValidBoardName("rond-12ab") && IsValidBoardName("a"), "noms corrects");
    Check(!IsValidBoardName(""), "nom vide : refuse");
    Check(!IsValidBoardName("-rond") && !IsValidBoardName("rond-"), "tiret au bord : refuse");
    Check(!IsValidBoardName("Rond") && !IsValidBoardName("été") && !IsValidBoardName("mon rond") && !IsValidBoardName("a.b"),
          "majuscule, accent, espace, point : refuses");
    Check(IsValidBoardName(std::string(24, 'a')) && !IsValidBoardName(std::string(25, 'a')), "24 caracteres au plus");

    return rond::test::Finish("WebText");
}

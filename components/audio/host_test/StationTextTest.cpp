// ============================================================================
// StationTextTest.cpp — Essai de la liste des stations sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "Check.h"
#include "StationText.h"

using namespace rond::audio;
using rond::test::Check;

static const std::string kUrl = "http://exemple.fr/radio.mp3";

static void TestIsValid()
{
    Check(IsValid({"Radio", kUrl}), "adresse http : acceptee");
    Check(IsValid({"Radio", "https://exemple.fr/r"}), "adresse https : acceptee");
    Check(!IsValid({"", kUrl}), "sans nom : refusee");
    Check(!IsValid({"Radio", ""}), "sans adresse : refusee");
    Check(!IsValid({"Radio", "ftp://exemple.fr"}), "autre protocole : refusee");
    Check(!IsValid({"Radio", "voir http://exemple.fr"}), "http ailleurs qu'au debut : refusee");

    // Les limites, à un octet près.
    Check(IsValid({std::string(kMaxStationName, 'a'), kUrl}), "nom de la taille maximale : accepte");
    Check(!IsValid({std::string(kMaxStationName + 1, 'a'), kUrl}), "un octet de trop dans le nom : refuse");
    Check(IsValid({"R", "http://" + std::string(kMaxStationUrl - 7, 'a')}), "adresse maximale : acceptee");
    Check(!IsValid({"R", "http://" + std::string(kMaxStationUrl - 6, 'a')}), "un octet de trop dans l'adresse : refusee");
}

static void TestText()
{
    const std::vector<Station> stations = {{"Été FM", kUrl}, {"Deux mots", "https://exemple.fr/2"}};
    const std::vector<Station> read = FromText(ToText(stations));
    Check(read.size() == 2, "aller-retour : deux stations");
    Check(read.size() == 2 && read[0].name == "Été FM" && read[0].url == kUrl && read[1].name == "Deux mots",
          "aller-retour : memes noms, meme ordre");

    Check(FromText("").empty(), "texte vide : aucune station");
    Check(FromText("\n\n").empty(), "lignes vides : aucune station");
    Check(FromText("sans tabulation\n").empty(), "ligne sans tabulation : ecartee");
    Check(FromText("Radio\t" + kUrl).size() == 1, "derniere ligne sans retour : lue");

    const std::vector<Station> mixed = FromText("Mauvaise\tftp://x\nBonne\t" + kUrl + "\n");
    Check(mixed.size() == 1 && mixed[0].name == "Bonne", "une ligne incorrecte n'emporte pas les suivantes");

    std::string many;
    for (size_t i = 0; i < kMaxStations + 5; i++)
    {
        many += "Radio " + std::to_string(i) + "\t" + kUrl + "\n";
    }

    const std::vector<Station> limited = FromText(many);
    Check(limited.size() == kMaxStations && limited.back().name == "Radio 11", "liste trop longue : les douze premieres");
}

int main()
{
    TestIsValid();
    TestText();
    return rond::test::Finish("StationText");
}

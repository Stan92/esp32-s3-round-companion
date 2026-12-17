// ============================================================================
// RemoteTextTest.cpp — Les valeurs échangées avec Kiwibi
// ============================================================================
#include "Check.h"
#include "RemoteText.h"

using namespace rond::remote;
using rond::test::Check;

int main()
{
    int hour = -1;
    int minute = -1;
    Check(ReadTime("07:30", hour, minute) && hour == 7 && minute == 30, "07:30 est lu");
    Check(ReadTime("23:59", hour, minute) && hour == 23 && minute == 59, "23:59 est lu");
    for (const char* wrong : {"", "24:00", "12:60", "midi", "7", "07:30x", "-1:10"})
    {
        hour = 5;
        Check(!ReadTime(wrong, hour, minute) && hour == 5, "une heure incorrecte est refusee, sans rien changer");
    }
    Check(WriteTime(7, 5) == "07:05", "l'heure est ecrite sur deux chiffres");

    Check(ReadDays("135") == 0b0010101, "lundi, mercredi, vendredi");
    Check(ReadDays("") == 0, "aucun jour");
    Check(ReadDays("089") == 0, "les chiffres qui ne sont pas des jours sont ignores");
    for (int days = 0; days < 128; days++)
    {
        Check(ReadDays(WriteDays(days)) == days, "les jours ecrits puis relus sont les memes");
    }

    int value = 0;
    Check(ReadNumber("40", 0, 100, value) && value == 40, "un nombre");
    Check(!ReadNumber("101", 0, 100, value) && !ReadNumber("-1", 0, 100, value), "hors limites");
    Check(!ReadNumber("", 0, 100, value) && !ReadNumber("4a", 0, 100, value) && value == 40, "pas un nombre");

    static constexpr const char* words[] = {"ring", "neon"};
    Check(IndexOf(words, "neon") == 1 && IndexOf(words, "autre") == -1, "le rang d'un mot");

    Check(SameName("FIP", "fip") && SameName("France Inter", "france inter"), "majuscules confondues");
    Check(!SameName("FIP", "FIP Rock") && !SameName("", "FIP"), "deux noms differents");

    return rond::test::Finish("RemoteText");
}

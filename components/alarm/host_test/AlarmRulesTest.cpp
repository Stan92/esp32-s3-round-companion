// ============================================================================
// AlarmRulesTest.cpp — Essai des règles des réveils sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include "AlarmRules.h"
#include "Check.h"

using namespace rond::alarm;
using rond::test::Check;

// Fabrique un instant. weekday compte comme std::tm : 0 = dimanche, 1 = lundi…
static std::tm At(int weekday, int hour, int minute)
{
    std::tm now = {};
    now.tm_wday = weekday;
    now.tm_hour = hour;
    now.tm_min = minute;
    return now;
}

static void TestRingsAt()
{
    const Alarm week = {true, 7, 30, kWeekdays, Sound::Radio};
    Check(RingsAt(week, At(1, 7, 30)), "semaine : sonne le lundi a l'heure dite");
    Check(RingsAt(week, At(5, 7, 30)), "semaine : sonne le vendredi");
    Check(!RingsAt(week, At(6, 7, 30)), "semaine : se tait le samedi");
    Check(!RingsAt(week, At(0, 7, 30)), "semaine : se tait le dimanche");
    Check(!RingsAt(week, At(1, 7, 29)), "se tait une minute avant");
    Check(!RingsAt(week, At(1, 7, 31)), "se tait une minute apres");
    Check(!RingsAt(week, At(1, 19, 30)), "7 h 30 n'est pas 19 h 30");

    Alarm off = week;
    off.enabled = false;
    Check(!RingsAt(off, At(1, 7, 30)), "coupe : se tait");

    const Alarm weekend = {true, 0, 0, kWeekend, Sound::Melody};
    Check(RingsAt(weekend, At(6, 0, 0)) && RingsAt(weekend, At(0, 0, 0)), "week-end : samedi et dimanche, a minuit");
    Check(!RingsAt(weekend, At(1, 0, 0)), "week-end : se tait le lundi");

    // Chaque jour seul : le décalage entre le masque (lundi = 0) et std::tm
    // (dimanche = 0) est l'endroit où l'on se trompe le plus facilement.
    for (int bit = 0; bit < 7; bit++)
    {
        const Alarm single = {true, 8, 0, static_cast<uint8_t>(1 << bit), Sound::Radio};
        int count = 0;
        for (int weekday = 0; weekday < 7; weekday++)
        {
            count += RingsAt(single, At(weekday, 8, 0)) ? 1 : 0;
        }

        Check(count == 1 && RingsAt(single, At((bit + 1) % 7, 8, 0)), "un seul jour choisi : lui, et lui seul");
    }

    for (int weekday = 0; weekday < 7; weekday++)
    {
        const Alarm once = {true, 6, 5, kOnce, Sound::Radio};
        Check(RingsAt(once, At(weekday, 6, 5)), "une fois : sonne quel que soit le jour");
    }
}

static void TestDays()
{
    Check(DaysText(kOnce) == "Une fois", "texte : une fois");
    Check(DaysText(kWeekdays) == "Lun – ven", "texte : semaine");
    Check(DaysText(kWeekend) == "Sam, dim", "texte : week-end");
    Check(DaysText(kEveryDay) == "Tous les jours", "texte : tous les jours");
    Check(DaysText(0x15) == "Lu Me Ve", "texte : choix libre");
    Check(DaysText(0x80 | kWeekend) == "Sam, dim", "texte : le huitieme bit est ignore");

    // Les quatre formules tournent en rond.
    uint8_t days = kWeekdays;
    days = NextDaysPreset(days);
    Check(days == kEveryDay, "apres la semaine : tous les jours");
    days = NextDaysPreset(days);
    Check(days == kWeekend, "apres tous les jours : le week-end");
    days = NextDaysPreset(days);
    Check(days == kOnce, "apres le week-end : une fois");
    Check(NextDaysPreset(days) == kWeekdays, "apres une fois : la semaine");
    Check(NextDaysPreset(0x15) == kWeekdays, "apres un choix libre : la semaine");
}

static void TestStorage()
{
    const Alarm saved[kAlarmCount] = {
        {true, 23, 59, kEveryDay, Sound::Melody},
        {false, 0, 0, kOnce, Sound::Radio},
        {true, 6, 45, 0x15, Sound::Radio},
    };
    uint8_t blob[kBlobSize] = {};
    Pack(saved, blob);

    Alarm loaded[kAlarmCount];
    Check(Unpack(blob, sizeof(blob), loaded), "relecture acceptee");
    for (int i = 0; i < kAlarmCount; i++)
    {
        Check(loaded[i].enabled == saved[i].enabled && loaded[i].hour == saved[i].hour &&
                  loaded[i].minute == saved[i].minute && loaded[i].days == saved[i].days &&
                  loaded[i].sound == saved[i].sound,
              "reveil relu identique");
    }

    // Un bloc qui n'est pas le nôtre : refusé, sans toucher aux réveils.
    Alarm kept[kAlarmCount];
    kept[0].hour = 11;
    Check(!Unpack(blob, sizeof(blob) - 1, kept) && kept[0].hour == 11, "bloc trop court : refuse");
    blob[0] = 99;
    Check(!Unpack(blob, sizeof(blob), kept) && kept[0].hour == 11, "autre format : refuse");
    blob[0] = 1;

    // Des octets abîmés : ramenés dans les limites.
    blob[2] = 99;     // heure
    blob[3] = 60;     // minute
    blob[4] = 0xFF;   // jours
    blob[5] = 42;     // sonnerie
    Check(Unpack(blob, sizeof(blob), loaded), "octets abimes : bloc lu quand meme");
    Check(loaded[0].hour == 7 && loaded[0].minute == 0, "heure impossible : 7 h 00");
    Check(loaded[0].days == kEveryDay, "huitieme jour retire");
    Check(loaded[0].sound == Sound::Melody, "sonnerie inconnue : melodie");
}

int main()
{
    TestRingsAt();
    TestDays();
    TestStorage();
    return rond::test::Finish("AlarmRules");
}

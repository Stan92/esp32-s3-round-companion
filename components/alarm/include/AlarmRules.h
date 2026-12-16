// ============================================================================
// AlarmRules.h — Les règles des réveils
// ============================================================================
// Quand un réveil sonne, comment ses jours se lisent, comment il se range en
// mémoire. Rien ici ne touche à la carte : ces fonctions s'essaient sur PC
// (host_test/AlarmRulesTest.cpp). L'enregistrement est dans Alarm.h.
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>

namespace rond::alarm {

    inline constexpr int kAlarmCount = 3;

    // Les jours sont un masque de bits : bit 0 = lundi, bit 1 = mardi… bit 6 =
    // dimanche (≈ un enum [Flags] en C#). Zéro : le réveil ne sonne qu'une fois.
    inline constexpr uint8_t kOnce = 0x00;
    inline constexpr uint8_t kWeekdays = 0x1F;   // du lundi au vendredi
    inline constexpr uint8_t kWeekend = 0x60;    // samedi et dimanche
    inline constexpr uint8_t kEveryDay = 0x7F;

    // Ce qu'on entend quand le réveil sonne.
    enum class Sound : uint8_t
    {
        Radio,    // la dernière station écoutée
        Melody,   // le début du Clair de lune de Claude Debussy
    };

    struct Alarm
    {
        bool enabled = false;
        uint8_t hour = 7;      // 0 à 23
        uint8_t minute = 0;    // 0 à 59
        uint8_t days = kWeekdays;
        Sound sound = Sound::Radio;
    };

    // Ce qui est écrit en mémoire permanente : un octet de version, puis cinq octets
    // par réveil. La version permet de reconnaître un ancien format.
    inline constexpr size_t kBytesPerAlarm = 5;
    inline constexpr size_t kBlobSize = 1 + kAlarmCount * kBytesPerAlarm;

    // Remet un réveil dans ses limites (une valeur abîmée ne doit pas faire sonner à 99 h).
    void Fix(Alarm& alarm);

    // Range les réveils dans un bloc d'octets, et les relit (≈ sérialiser, désérialiser).
    // Unpack rend false, sans toucher aux réveils, si le bloc n'a pas le bon format.
    void Pack(const Alarm (&alarms)[kAlarmCount], uint8_t (&blob)[kBlobSize]);
    bool Unpack(const uint8_t* blob, size_t size, Alarm (&alarms)[kAlarmCount]);

    // Ce réveil doit-il sonner à cette minute ? (heure, minute et jour de la semaine)
    bool RingsAt(const Alarm& alarm, const std::tm& now);

    // Les jours en clair : « Lun – ven », « Tous les jours », « Lu Me Ve »…
    std::string DaysText(uint8_t days);

    // Le choix de jours qui suit, parmi les quatre formules proposées sur la carte.
    uint8_t NextDaysPreset(uint8_t days);

} // namespace rond::alarm

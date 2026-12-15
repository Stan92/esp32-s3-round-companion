// ============================================================================
// Alarm.h — Les réveils
// ============================================================================
// Trois réveils, chacun avec son heure, ses jours et son genre de sonnerie. Ils
// sont gardés en mémoire permanente (NVS) : on les retrouve après une coupure.
//
// Ce composant ne fait que RETENIR les réveils et dire si l'un d'eux doit sonner
// à un instant donné. C'est le programme principal qui fait sonner.
//
// Comparaison C# : une petite classe de données (Alarm) et un dépôt
// (AlarmList) qui les charge et les enregistre.
// ============================================================================
#pragma once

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

    class AlarmList
    {
    public:
        // Relit les réveils enregistrés. À appeler une fois, après nvs_flash_init().
        void Load();

        // Le réveil numéro index (0 à kAlarmCount - 1).
        const Alarm& Get(int index) const { return alarms_[index]; }

        // Remplace un réveil et enregistre le tout. Les valeurs hors limites sont corrigées.
        void Set(int index, Alarm alarm);

    private:
        void Save() const;

        Alarm alarms_[kAlarmCount];
    };

    // Ce réveil doit-il sonner à cette minute ? (heure, minute et jour de la semaine)
    bool RingsAt(const Alarm& alarm, const std::tm& now);

    // Les jours en clair : « Lun – ven », « Tous les jours », « Lu Me Ve »…
    std::string DaysText(uint8_t days);

    // Le choix de jours qui suit, parmi les quatre formules proposées sur la carte.
    uint8_t NextDaysPreset(uint8_t days);

} // namespace rond::alarm

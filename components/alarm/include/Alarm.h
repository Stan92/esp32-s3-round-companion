// ============================================================================
// Alarm.h — Les réveils
// ============================================================================
// Trois réveils, chacun avec son heure, ses jours et son genre de sonnerie. Ils
// sont gardés en mémoire permanente (NVS) : on les retrouve après une coupure.
//
// Ce composant ne fait que RETENIR les réveils et dire (AlarmRules.h) si l'un d'eux
// doit sonner à un instant donné. C'est le programme principal qui fait sonner.
//
// Comparaison C# : une petite classe de données (Alarm) et un dépôt
// (AlarmList) qui les charge et les enregistre.
// ============================================================================
#pragma once

#include "AlarmRules.h"   // ce qu'est un réveil, et quand il sonne

namespace rond::alarm {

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

} // namespace rond::alarm

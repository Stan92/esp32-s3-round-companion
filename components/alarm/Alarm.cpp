// ============================================================================
// Alarm.cpp — Les réveils (voir Alarm.h)
// ============================================================================
#include "Alarm.h"

#include "esp_log.h"
#include "nvs.h"

namespace rond::alarm {

    namespace {

        const char* TAG = "reveil";

        constexpr const char* kNamespace = "rond";
        constexpr const char* kKey = "alarms";

        // Ce qui est écrit en mémoire permanente : un octet de version, puis cinq
        // octets par réveil. La version permet de reconnaître un ancien format.
        constexpr uint8_t kFormat = 1;
        constexpr size_t kBytesPerAlarm = 5;
        constexpr size_t kBlobSize = 1 + kAlarmCount * kBytesPerAlarm;

        // Remet un réveil dans ses limites (une valeur abîmée ne doit pas faire sonner à 99 h).
        void Fix(Alarm& alarm)
        {
            if (alarm.hour > 23)
            {
                alarm.hour = 7;
            }

            if (alarm.minute > 59)
            {
                alarm.minute = 0;
            }

            alarm.days &= kEveryDay;
            if (alarm.sound != Sound::Radio && alarm.sound != Sound::Melody)
            {
                alarm.sound = Sound::Melody;
            }
        }
    }

    void AlarmList::Load()
    {
        // Les réveils d'origine, tous coupés : un pour la semaine, un pour le
        // week-end, un pour une fois.
        alarms_[0] = {false, 7, 0, kWeekdays, Sound::Radio};
        alarms_[1] = {false, 9, 30, kWeekend, Sound::Melody};
        alarms_[2] = {false, 7, 0, kOnce, Sound::Radio};

        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return;
        }

        // Un « blob » : un bloc d'octets rangé sous un nom (≈ byte[] en C#).
        uint8_t blob[kBlobSize] = {};
        size_t size = sizeof(blob);
        if (nvs_get_blob(handle, kKey, blob, &size) == ESP_OK && size == kBlobSize && blob[0] == kFormat)
        {
            for (int i = 0; i < kAlarmCount; i++)
            {
                const uint8_t* bytes = blob + 1 + i * kBytesPerAlarm;
                alarms_[i] = {bytes[0] != 0, bytes[1], bytes[2], bytes[3], static_cast<Sound>(bytes[4])};
                Fix(alarms_[i]);
            }
        }

        nvs_close(handle);

        int enabled = 0;
        for (const Alarm& alarm : alarms_)
        {
            enabled += alarm.enabled ? 1 : 0;
        }

        ESP_LOGI(TAG, "%d reveil(s) actif(s)", enabled);
    }

    void AlarmList::Set(int index, Alarm alarm)
    {
        if (index < 0 || index >= kAlarmCount)
        {
            return;
        }

        Fix(alarm);
        alarms_[index] = alarm;
        Save();
    }

    void AlarmList::Save() const
    {
        uint8_t blob[kBlobSize] = {kFormat};
        for (int i = 0; i < kAlarmCount; i++)
        {
            uint8_t* bytes = blob + 1 + i * kBytesPerAlarm;
            bytes[0] = alarms_[i].enabled ? 1 : 0;
            bytes[1] = alarms_[i].hour;
            bytes[2] = alarms_[i].minute;
            bytes[3] = alarms_[i].days;
            bytes[4] = static_cast<uint8_t>(alarms_[i].sound);
        }

        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            ESP_LOGW(TAG, "Reveils non enregistres");
            return;
        }

        nvs_set_blob(handle, kKey, blob, sizeof(blob));
        nvs_commit(handle);
        nvs_close(handle);
    }

    bool RingsAt(const Alarm& alarm, const std::tm& now)
    {
        if (!alarm.enabled || alarm.hour != now.tm_hour || alarm.minute != now.tm_min)
        {
            return false;
        }

        if (alarm.days == kOnce)
        {
            return true;
        }

        // tm_wday compte à partir du dimanche (0) ; notre masque à partir du lundi.
        const int day = (now.tm_wday + 6) % 7;
        return (alarm.days & (1 << day)) != 0;
    }

    std::string DaysText(uint8_t days)
    {
        switch (days & kEveryDay)
        {
            case kOnce:     return "Une fois";
            case kWeekdays: return "Lun – ven";
            case kWeekend:  return "Sam, dim";
            case kEveryDay: return "Tous les jours";
            default: break;
        }

        // Un choix libre (fait depuis l'application web) : les jours en abrégé.
        static const char* const kShort[7] = {"Lu", "Ma", "Me", "Je", "Ve", "Sa", "Di"};
        std::string text;
        for (int day = 0; day < 7; day++)
        {
            if ((days & (1 << day)) != 0)
            {
                text += text.empty() ? "" : " ";
                text += kShort[day];
            }
        }

        return text;
    }

    uint8_t NextDaysPreset(uint8_t days)
    {
        switch (days & kEveryDay)
        {
            case kWeekdays: return kEveryDay;
            case kEveryDay: return kWeekend;
            case kWeekend:  return kOnce;
            default:        return kWeekdays;   // « une fois », ou un choix libre
        }
    }

} // namespace rond::alarm

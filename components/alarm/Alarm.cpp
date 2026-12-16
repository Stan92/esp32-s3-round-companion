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
        if (nvs_get_blob(handle, kKey, blob, &size) == ESP_OK)
        {
            Unpack(blob, size, alarms_);   // un bloc d'un autre format est ignoré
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
        uint8_t blob[kBlobSize] = {};
        Pack(alarms_, blob);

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

} // namespace rond::alarm

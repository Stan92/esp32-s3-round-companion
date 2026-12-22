// ============================================================================
// Battery.cpp — La tension de la batterie (voir Battery.h)
// ============================================================================
#include "Battery.h"

#include "Board.h"

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

namespace rond::board {

    namespace {

        const char* TAG = "batterie";

        // Le pont de résistances divise la tension par trois.
        constexpr int kDivider = 3;

        // Correction donnée par le fabricant dans son exemple (la mesure lue est
        // divisée par 0,9945). On la garde : c'est le seul étalonnage connu de la carte.
        constexpr double kCorrection = 0.9945;

        // Nombre de mesures dont on fait la moyenne : une mesure seule tremble un peu.
        constexpr int kSamples = 16;

        // ATTEN_DB_12 : l'ADC accepte alors jusqu'à 3,1 V environ sur la broche ; la
        // batterie pleine y donne 4,2 / 3 = 1,4 V.
        constexpr adc_atten_t kAttenuation = ADC_ATTEN_DB_12;
    }

    bool Battery::Init()
    {
        // Quel ADC et quel canal pour GPIO8 ? ESP-IDF le sait (ADC1, canal 7 sur l'ESP32-S3).
        adc_unit_t unitId;
        adc_channel_t channel;
        if (adc_oneshot_io_to_channel(kBatteryVoltage, &unitId, &channel) != ESP_OK)
        {
            ESP_LOGE(TAG, "GPIO%d n'est pas reliee a l'ADC", kBatteryVoltage);
            return false;
        }

        // L'ADC, en mode « une mesure à la demande » (oneshot).
        adc_oneshot_unit_init_cfg_t unitConfig = {};
        unitConfig.unit_id = unitId;
        adc_oneshot_unit_handle_t unit = nullptr;
        if (adc_oneshot_new_unit(&unitConfig, &unit) != ESP_OK)
        {
            ESP_LOGE(TAG, "ADC indisponible");
            return false;
        }

        adc_oneshot_chan_cfg_t channelConfig = {};
        channelConfig.atten = kAttenuation;
        channelConfig.bitwidth = ADC_BITWIDTH_DEFAULT;
        if (adc_oneshot_config_channel(unit, channel, &channelConfig) != ESP_OK)
        {
            adc_oneshot_del_unit(unit);
            ESP_LOGE(TAG, "Canal de l'ADC impossible a regler");
            return false;
        }

        // La calibration : du nombre lu aux millivolts. Sur l'ESP32-S3, la méthode
        // s'appelle « curve fitting » (une courbe ajustée en usine pour chaque puce).
        adc_cali_curve_fitting_config_t calibrationConfig = {};
        calibrationConfig.unit_id = unitId;
        calibrationConfig.chan = channel;
        calibrationConfig.atten = kAttenuation;
        calibrationConfig.bitwidth = ADC_BITWIDTH_DEFAULT;
        adc_cali_handle_t calibration = nullptr;
        if (adc_cali_create_scheme_curve_fitting(&calibrationConfig, &calibration) != ESP_OK)
        {
            adc_oneshot_del_unit(unit);
            ESP_LOGE(TAG, "Calibration de l'ADC absente");
            return false;
        }

        unit_ = unit;
        calibration_ = calibration;
        channel_ = channel;
        ESP_LOGI(TAG, "Tension de la batterie : %d mV", Millivolts());
        return true;
    }

    int Battery::Millivolts()
    {
        if (unit_ == nullptr)
        {
            return 0;
        }

        // static_cast : on retrouve le vrai type des poignées gardées en void*.
        auto unit = static_cast<adc_oneshot_unit_handle_t>(unit_);
        auto calibration = static_cast<adc_cali_handle_t>(calibration_);

        int total = 0;
        int count = 0;
        for (int i = 0; i < kSamples; ++i)
        {
            int raw = 0;
            int millivolts = 0;
            if (adc_oneshot_read(unit, static_cast<adc_channel_t>(channel_), &raw) == ESP_OK &&
                adc_cali_raw_to_voltage(calibration, raw, &millivolts) == ESP_OK)
            {
                total += millivolts;
                ++count;
            }
        }

        if (count == 0)
        {
            return 0;
        }

        // Moyenne des mesures sur la broche, fois trois, avec la correction du fabricant.
        return static_cast<int>(static_cast<double>(total) / count * kDivider / kCorrection + 0.5);
    }

} // namespace rond::board

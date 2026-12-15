// ============================================================================
// Speaker.cpp — Le haut-parleur de la carte (voir Speaker.h)
// ============================================================================
#include "Speaker.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Board.h"
#include "driver/i2s_std.h"   // la liaison I2S « standard » d'ESP-IDF
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

namespace rond::audio {

    namespace {

        const char* TAG = "son";

        constexpr int kDefaultSampleRate = 44100;   // celui de la plupart des radios
        constexpr int kWriteTimeoutMs = 1000;       // attente maximale d'un envoi

        // Les réglages de l'horloge pour un nombre d'échantillons par seconde donné.
        // La puce PCM5101 fabrique elle-même son horloge principale à partir de
        // l'horloge des bits : pas de fil « MCLK » sur cette carte.
        i2s_std_clk_config_t ClockConfig(int sampleRate)
        {
            i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(static_cast<uint32_t>(sampleRate));
            return clock;
        }
    }

    bool Speaker::Start()
    {
        if (channel_ != nullptr)
        {
            return true;
        }

        // 1. Un « canal » d'émission. La carte est le maître : c'est elle qui fournit les horloges.
        i2s_chan_config_t channelConfig = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        // Si on n'a plus rien à envoyer, émettre du silence (sinon le dernier
        // morceau de son serait répété en boucle).
        channelConfig.auto_clear = true;
        // La réserve du pilote : 8 blocs de 480 paires, soit moins d'un dixième de seconde.
        channelConfig.dma_desc_num = 8;
        channelConfig.dma_frame_num = 480;

        i2s_chan_handle_t channel = nullptr;
        esp_err_t error = i2s_new_channel(&channelConfig, &channel, nullptr);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Liaison I2S impossible : %s", esp_err_to_name(error));
            return false;
        }

        // 2. Le format : 16 bits, stéréo, norme « Philips » (celle qu'attend le PCM5101).
        i2s_std_config_t config = {};
        config.clk_cfg = ClockConfig(kDefaultSampleRate);
        config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
        config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        config.gpio_cfg.bclk = static_cast<gpio_num_t>(board::kSpeakerBitClock);
        config.gpio_cfg.ws = static_cast<gpio_num_t>(board::kSpeakerWordSelect);
        config.gpio_cfg.dout = static_cast<gpio_num_t>(board::kSpeakerData);
        config.gpio_cfg.din = I2S_GPIO_UNUSED;

        error = i2s_channel_init_std_mode(channel, &config);
        if (error == ESP_OK)
        {
            error = i2s_channel_enable(channel);
        }

        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Reglage de la liaison I2S impossible : %s", esp_err_to_name(error));
            i2s_del_channel(channel);
            return false;
        }

        channel_ = channel;
        sampleRate_ = kDefaultSampleRate;
        ESP_LOGI(TAG, "Haut-parleur pret (%d echantillons par seconde)", sampleRate_);
        return true;
    }

    bool Speaker::SetSampleRate(int sampleRate)
    {
        if (channel_ == nullptr || sampleRate <= 0)
        {
            return false;
        }

        if (sampleRate == sampleRate_)
        {
            return true;
        }

        // L'horloge ne se change que liaison arrêtée.
        auto channel = static_cast<i2s_chan_handle_t>(channel_);
        i2s_std_clk_config_t clock = ClockConfig(sampleRate);
        i2s_channel_disable(channel);
        const esp_err_t error = i2s_channel_reconfig_std_clock(channel, &clock);
        i2s_channel_enable(channel);

        if (error != ESP_OK)
        {
            ESP_LOGW(TAG, "Cadence %d refusee : %s", sampleRate, esp_err_to_name(error));
            return false;
        }

        sampleRate_ = sampleRate;
        ESP_LOGI(TAG, "Cadence : %d echantillons par seconde", sampleRate_);
        return true;
    }

    void Speaker::SetVolume(int percent)
    {
        volume_.store(std::clamp(percent, 0, 100));
    }

    void Speaker::Write(int16_t* samples, size_t frames)
    {
        if (channel_ == nullptr || frames == 0)
        {
            return;
        }

        // Le volume. L'oreille ne perçoit pas la force du son de façon linéaire :
        // avec un simple « × 50 % », le curseur semblerait ne rien faire en haut
        // et tout faire en bas. On élève donc au carré : 50 % donne × 0,25.
        // Le calcul se fait en entiers (plus rapide) : gain sur 32 768.
        const int volume = volume_.load();
        const int32_t gain = volume * volume * 32768 / 10000;

        const size_t count = frames * 2;   // gauche + droite
        int peak = 0;                      // le plus grand échantillon du bloc
        for (size_t index = 0; index < count; index++)
        {
            const int32_t scaled = (static_cast<int32_t>(samples[index]) * gain) >> 15;
            samples[index] = static_cast<int16_t>(scaled);
            peak = std::max(peak, std::abs(static_cast<int>(scaled)));
        }

        // La force du son, pour l'écran. Elle est ramenée au volume choisi : les
        // barres dansent autant à volume faible qu'à volume fort.
        const int reference = std::max(1, static_cast<int>(gain));
        level_.store(std::min(100, peak * 100 / reference));

        size_t written = 0;
        i2s_channel_write(static_cast<i2s_chan_handle_t>(channel_), samples, count * sizeof(int16_t), &written,
                          pdMS_TO_TICKS(kWriteTimeoutMs));
    }

    void Speaker::Beep(int frequency, int durationMs)
    {
        if (channel_ == nullptr || frequency <= 0 || durationMs <= 0)
        {
            return;
        }

        // Une note pure est une sinusoïde. On la fabrique par blocs de 256 paires.
        constexpr size_t kBlock = 256;
        constexpr float kTwoPi = 6.2831853f;
        constexpr float kAmplitude = 20000.0f;   // sur 32 767 : fort, sans saturer
        int16_t block[kBlock * 2];

        const size_t total = static_cast<size_t>(sampleRate_) * durationMs / 1000;
        const size_t fade = std::min<size_t>(total / 2, sampleRate_ / 100);   // 10 ms de fondu
        const float step = kTwoPi * frequency / sampleRate_;                  // avance de l'angle par échantillon

        for (size_t done = 0; done < total;)
        {
            const size_t frames = std::min(kBlock, total - done);
            for (size_t index = 0; index < frames; index++)
            {
                const size_t position = done + index;
                // Fondu au début et à la fin : une note coupée net fait « clac ».
                float envelope = 1.0f;
                if (fade > 0 && position < fade)
                {
                    envelope = static_cast<float>(position) / fade;
                }
                else if (fade > 0 && total - position < fade)
                {
                    envelope = static_cast<float>(total - position) / fade;
                }

                const auto value = static_cast<int16_t>(std::sin(step * position) * kAmplitude * envelope);
                block[index * 2] = value;       // gauche
                block[index * 2 + 1] = value;   // droite
            }

            Write(block, frames);
            done += frames;
        }
    }

} // namespace rond::audio

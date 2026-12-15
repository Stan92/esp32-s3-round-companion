// ============================================================================
// RadioPlayer.cpp — Écouter une radio d'Internet (voir RadioPlayer.h)
// ============================================================================
#include "RadioPlayer.h"

#include <cstring>
#include <strings.h>   // strncasecmp : comparer sans tenir compte des majuscules
#include <vector>

#include "esp_audio_dec_default.h"          // les décodeurs (MP3, AAC...)
#include "esp_audio_simple_dec.h"           // le « décodeur simple » : on lui donne les octets comme ils viennent
#include "esp_audio_simple_dec_default.h"
#include "esp_crt_bundle.h"                 // les certificats des autorités reconnues (HTTPS)
#include "esp_heap_caps.h"                  // réserver de la mémoire dans la PSRAM
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

namespace rond::audio {

    namespace {

        const char* TAG = "radio";

        // Les formats que l'on sait lire (valeurs de sessionCodec_).
        constexpr int kCodecNone = 0;
        constexpr int kCodecMp3 = 1;
        constexpr int kCodecAac = 2;

        // La réserve entre les deux tâches. À 128 000 bits par seconde (le débit
        // courant), une seconde de radio pèse 16 000 octets : 96 Ko = 6 secondes.
        constexpr size_t kBufferBytes = 96 * 1024;
        // On ne commence à jouer qu'avec une seconde et demie d'avance...
        constexpr size_t kPrebufferBytes = 24 * 1024;
        // ...ou après ce délai, pour les radios à petit débit qui remplissent lentement.
        constexpr int64_t kPrebufferMaxMs = 2500;

        constexpr size_t kNetworkChunk = 2048;   // taille d'une lecture sur le réseau
        constexpr size_t kDecodeChunk = 1024;    // taille d'une bouchée donnée au décodeur
        constexpr int kMaxRedirects = 5;         // « la radio a déménagé » : on suit, mais pas sans fin
        constexpr int kRetryMs = 3000;           // attente avant un nouvel essai après un échec
        constexpr int kMaxReadTimeouts = 3;      // lectures vides de suite avant de se reconnecter

        int64_t NowMs()
        {
            return esp_timer_get_time() / 1000;
        }

        // Ce que le serveur annonce comme type de contenu (« audio/mpeg »...).
        struct StreamHeaders
        {
            char contentType[48];
        };

        // Appelée par le client HTTP à chaque ligne d'en-tête de la réponse.
        esp_err_t OnHttpEvent(esp_http_client_event_t* event)
        {
            if (event->event_id == HTTP_EVENT_ON_HEADER && event->user_data != nullptr &&
                strcasecmp(event->header_key, "Content-Type") == 0)
            {
                auto* headers = static_cast<StreamHeaders*>(event->user_data);
                strlcpy(headers->contentType, event->header_value, sizeof(headers->contentType));
            }

            return ESP_OK;
        }

        // Le format du flux, d'après le type de contenu annoncé.
        int CodecFromContentType(const char* contentType)
        {
            if (strncasecmp(contentType, "audio/mpeg", 10) == 0 || strncasecmp(contentType, "audio/mp3", 9) == 0)
            {
                return kCodecMp3;
            }

            if (strncasecmp(contentType, "audio/aac", 9) == 0 || strncasecmp(contentType, "audio/x-aac", 11) == 0)
            {
                return kCodecAac;   // couvre aussi « audio/aacp » (AAC+)
            }

            return kCodecNone;
        }
    }

    // -------------------------------------------------------------------------
    // Les méthodes publiques : elles ne font que noter la demande
    // -------------------------------------------------------------------------
    bool RadioPlayer::Start(Speaker& speaker)
    {
        if (buffer_ != nullptr)
        {
            return true;
        }

        speaker_ = &speaker;

        // La réserve vit dans la PSRAM (les 8 Mo de mémoire lente de la carte) :
        // la mémoire rapide est précieuse, on la garde pour le reste.
        // "static" : la structure de contrôle doit vivre aussi longtemps que le programme.
        static StaticStreamBuffer_t control;
        auto* storage = static_cast<uint8_t*>(
            heap_caps_malloc_prefer(kBufferBytes + 1, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT));
        if (storage == nullptr)
        {
            ESP_LOGE(TAG, "Pas assez de memoire pour la reserve");
            return false;
        }

        buffer_ = xStreamBufferCreateStatic(kBufferBytes + 1, 1, storage, &control);

        // Les décodeurs s'inscrivent une fois pour toutes.
        esp_audio_dec_register_default();
        esp_audio_simple_dec_register_default();

        // Le décodage passe avant l'affichage (priorité 5 contre 4) : un écran qui
        // saccade un instant gêne moins qu'un son qui craque.
        // xTaskCreate ≈ new Thread(...).Start() ; le nombre est la taille de la pile, en octets.
        xTaskCreatePinnedToCore(DecodeEntry, "radio_son", 12288, this, 5, nullptr, 1);
        xTaskCreate(ReceiveEntry, "radio_net", 8192, this, 4, nullptr);
        return true;
    }

    void RadioPlayer::Play(const std::string& url)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);   // ≈ lock (mutex_) { ... }
            url_ = url;
        }

        state_.store(url.empty() ? RadioState::Stopped : RadioState::Connecting);
        request_.fetch_add(1);   // ≈ Interlocked.Increment : la tâche de réception le verra
    }

    void RadioPlayer::Stop()
    {
        Play("");
    }

    // -------------------------------------------------------------------------
    // La tâche de réception : Internet --> réserve
    // -------------------------------------------------------------------------
    void RadioPlayer::ReceiveEntry(void* self)
    {
        static_cast<RadioPlayer*>(self)->ReceiveLoop();
    }

    void RadioPlayer::ReceiveLoop()
    {
        int idleRequest = 0;   // la dernière demande d'arrêt déjà traitée

        for (;;)
        {
            const int request = request_.load();
            std::string url;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                url = url_;
            }

            if (url.empty())
            {
                if (request != idleRequest)
                {
                    // Arrêt demandé : faire taire la tâche de décodage.
                    sessionCodec_.store(kCodecNone);
                    WaitDecoder(session_.fetch_add(1) + 1);
                    if (request_.load() == request)
                    {
                        state_.store(RadioState::Stopped);
                    }

                    idleRequest = request;
                }

                vTaskDelay(pdMS_TO_TICKS(50));
                continue;
            }

            ReceiveOnce(url, request);

            // Revenu : soit la demande a changé (on repart tout de suite), soit la
            // radio a lâché (on patiente un peu avant de réessayer).
            for (int waited = 0; waited < kRetryMs && request_.load() == request; waited += 50)
            {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
        }
    }

    bool RadioPlayer::WaitDecoder(int session)
    {
        // La tâche de décodage regarde session_ plusieurs fois par seconde.
        for (int waited = 0; waited < 3000; waited += 10)
        {
            if (decoderSession_.load() == session)
            {
                return true;
            }

            vTaskDelay(pdMS_TO_TICKS(10));
        }

        ESP_LOGW(TAG, "La tache de decodage ne repond pas");
        return false;
    }

    void RadioPlayer::ReceiveOnce(const std::string& url, int request)
    {
        state_.store(RadioState::Connecting);

        // Couper tout de suite la radio précédente : on n'attend pas la nouvelle pour cela.
        sessionCodec_.store(kCodecNone);
        WaitDecoder(session_.fetch_add(1) + 1);

        StreamHeaders headers = {};
        esp_http_client_config_t config = {};
        config.url = url.c_str();
        config.timeout_ms = 5000;
        config.buffer_size = kNetworkChunk;
        config.buffer_size_tx = 1024;
        config.user_agent = "rond/1.0";
        config.keep_alive_enable = true;
        config.event_handler = OnHttpEvent;
        config.user_data = &headers;
        config.crt_bundle_attach = esp_crt_bundle_attach;   // pour les adresses en https://

        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (client == nullptr)
        {
            state_.store(RadioState::Error);
            return;
        }

        // 1. Se connecter, en suivant les redirections (« 302 : allez voir ailleurs »).
        bool connected = false;
        for (int hop = 0; hop <= kMaxRedirects && request_.load() == request; hop++)
        {
            headers.contentType[0] = '\0';
            if (esp_http_client_open(client, 0) != ESP_OK)
            {
                break;
            }

            esp_http_client_fetch_headers(client);
            const int status = esp_http_client_get_status_code(client);
            if (status == 200)
            {
                connected = true;
                break;
            }

            if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308)
            {
                ESP_LOGW(TAG, "La radio repond : statut HTTP %d", status);
                break;
            }

            // Le client a retenu l'en-tête « Location » : il vise maintenant la nouvelle adresse.
            esp_http_client_set_redirection(client);
            esp_http_client_close(client);
        }

        const int codec = connected ? CodecFromContentType(headers.contentType) : kCodecNone;
        if (connected && codec == kCodecNone)
        {
            ESP_LOGW(TAG, "Format non pris en charge : %s", headers.contentType);
        }

        if (codec == kCodecNone)
        {
            esp_http_client_cleanup(client);   // ferme la connexion et libère le client
            if (request_.load() == request)
            {
                state_.store(RadioState::Error);
            }

            return;
        }

        ESP_LOGI(TAG, "Connecte (%s)", headers.contentType);

        // 2. Annoncer le format à la tâche de décodage, et attendre qu'elle soit prête.
        sessionCodec_.store(codec);
        WaitDecoder(session_.fetch_add(1) + 1);

        // 3. Recopier le flux dans la réserve, jusqu'à nouvel ordre.
        // std::vector<uint8_t> ≈ byte[] : sur le tas, libéré tout seul en sortant.
        std::vector<uint8_t> chunk(kNetworkChunk);
        auto buffer = static_cast<StreamBufferHandle_t>(buffer_);
        int timeouts = 0;
        bool failed = false;

        while (request_.load() == request && !failed)
        {
            const int count = esp_http_client_read(client, reinterpret_cast<char*>(chunk.data()), chunk.size());
            if (count > 0)
            {
                timeouts = 0;
                // Si la réserve est pleine, l'envoi attend : le serveur ralentit de lui-même.
                size_t sent = 0;
                while (sent < static_cast<size_t>(count) && request_.load() == request)
                {
                    sent += xStreamBufferSend(buffer, chunk.data() + sent, count - sent, pdMS_TO_TICKS(100));
                }
            }
            else if (count == -ESP_ERR_HTTP_EAGAIN)
            {
                failed = ++timeouts >= kMaxReadTimeouts;   // rien reçu pendant 5 secondes, plusieurs fois
            }
            else
            {
                failed = true;   // connexion fermée ou erreur
            }
        }

        esp_http_client_cleanup(client);

        if (failed && request_.load() == request)
        {
            ESP_LOGW(TAG, "Flux interrompu, nouvel essai dans %d s", kRetryMs / 1000);
            state_.store(RadioState::Error);
        }
    }

    // -------------------------------------------------------------------------
    // La tâche de décodage : réserve --> décodeur --> haut-parleur
    // -------------------------------------------------------------------------
    void RadioPlayer::DecodeEntry(void* self)
    {
        static_cast<RadioPlayer*>(self)->DecodeLoop();
    }

    void RadioPlayer::DecodeLoop()
    {
        auto buffer = static_cast<StreamBufferHandle_t>(buffer_);
        esp_audio_simple_dec_handle_t decoder = nullptr;

        std::vector<uint8_t> input(kDecodeChunk);   // le son compressé, bouchée par bouchée
        // Le son décodé. On n'en remplit que la moitié : l'autre sert à dédoubler
        // un son mono en stéréo (le haut-parleur attend toujours gauche + droite).
        std::vector<uint8_t> pcm(2 * 8192);

        int session = 0;            // l'écoute que cette tâche traite
        int codec = kCodecNone;
        bool primed = false;        // la réserve a assez d'avance : on joue
        int64_t waitingSince = 0;   // début de l'attente de la réserve
        bool formatKnown = false;   // la cadence du flux a été réglée sur le haut-parleur
        int channels = 2;
        int errors = 0;             // erreurs de décodage de cette écoute

        for (;;)
        {
            // --- Une nouvelle écoute (ou un arrêt) est annoncée ? -----------------
            const int current = session_.load();
            if (current != session)
            {
                if (decoder != nullptr)
                {
                    esp_audio_simple_dec_close(decoder);
                    decoder = nullptr;
                }

                // Jeter ce qui reste de la radio précédente.
                while (xStreamBufferReceive(buffer, input.data(), input.size(), 0) > 0)
                {
                }

                session = current;
                codec = sessionCodec_.load();
                primed = false;
                formatKnown = false;
                errors = 0;
                waitingSince = NowMs();

                if (codec != kCodecNone)
                {
                    esp_audio_simple_dec_cfg_t config = {};
                    esp_aac_dec_cfg_t aac = {};
                    aac.aac_plus_enable = true;   // AAC+ : la variante des radios à petit débit
                    config.dec_type = codec == kCodecMp3 ? ESP_AUDIO_SIMPLE_DEC_TYPE_MP3 : ESP_AUDIO_SIMPLE_DEC_TYPE_AAC;
                    if (codec == kCodecAac)
                    {
                        config.dec_cfg = &aac;
                        config.cfg_size = sizeof(aac);
                    }

                    const esp_audio_err_t error = esp_audio_simple_dec_open(&config, &decoder);
                    if (error != ESP_AUDIO_ERR_OK)
                    {
                        ESP_LOGE(TAG, "Decodeur indisponible (erreur %d)", static_cast<int>(error));
                        decoder = nullptr;
                        codec = kCodecNone;
                        state_.store(RadioState::Error);
                    }
                }

                decoderSession_.store(session);   // « je suis prêt » : la réception peut envoyer
                continue;
            }

            if (codec == kCodecNone)
            {
                vTaskDelay(pdMS_TO_TICKS(20));   // rien à jouer
                continue;
            }

            // --- Attendre que la réserve ait de l'avance --------------------------
            if (!primed)
            {
                const size_t available = xStreamBufferBytesAvailable(buffer);
                const bool lateButSomething = available > 0 && NowMs() - waitingSince >= kPrebufferMaxMs;
                if (available < kPrebufferBytes && !lateButSomething)
                {
                    if (session_.load() == session && state_.load() != RadioState::Error)
                    {
                        state_.store(RadioState::Buffering);
                    }

                    vTaskDelay(pdMS_TO_TICKS(20));
                    continue;
                }

                primed = true;
                if (session_.load() == session)
                {
                    state_.store(RadioState::Playing);
                }
            }

            // --- Prendre une bouchée de son compressé -----------------------------
            const size_t count = xStreamBufferReceive(buffer, input.data(), input.size(), pdMS_TO_TICKS(200));
            if (count == 0)
            {
                // La réserve est vide : le réseau ne suit plus. On refait de l'avance.
                primed = false;
                waitingSince = NowMs();
                continue;
            }

            // --- La décoder ---------------------------------------------------------
            // Le décodeur ne consomme pas forcément tout d'un coup : on lui représente
            // le reste jusqu'à épuisement. (Une trame MP3 fait environ 400 octets et
            // donne 1 152 paires d'échantillons.)
            esp_audio_simple_dec_raw_t raw = {};
            raw.buffer = input.data();
            raw.len = count;

            while (raw.len > 0 && session_.load() == session)
            {
                esp_audio_simple_dec_out_t out = {};
                out.buffer = pcm.data();
                out.len = pcm.size() / 2;

                const esp_audio_err_t error = esp_audio_simple_dec_process(decoder, &raw, &out);
                if (error == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH)
                {
                    pcm.resize(2 * out.needed_size);   // le décodeur veut plus de place : on agrandit
                    continue;
                }

                if (error != ESP_AUDIO_ERR_OK)
                {
                    // Un morceau abîmé : on le saute, le décodeur se recale sur la suite.
                    if (++errors <= 5)
                    {
                        ESP_LOGW(TAG, "Erreur de decodage %d", static_cast<int>(error));
                    }

                    break;
                }

                if (out.decoded_size > 0)
                {
                    if (!formatKnown)
                    {
                        // Premier son décodé : on connaît enfin la cadence du flux.
                        esp_audio_simple_dec_info_t info = {};
                        if (esp_audio_simple_dec_get_info(decoder, &info) == ESP_AUDIO_ERR_OK)
                        {
                            ESP_LOGI(TAG, "Flux : %d Hz, %d canal(aux), %d bits", static_cast<int>(info.sample_rate),
                                     static_cast<int>(info.channel), static_cast<int>(info.bits_per_sample));
                            channels = info.channel == 1 ? 1 : 2;
                            speaker_->SetSampleRate(static_cast<int>(info.sample_rate));
                            formatKnown = true;
                        }
                    }

                    auto* samples = reinterpret_cast<int16_t*>(pcm.data());
                    size_t frames = out.decoded_size / (sizeof(int16_t) * channels);
                    if (channels == 1)
                    {
                        // Mono : recopier chaque échantillon à gauche et à droite. On part
                        // de la fin pour ne pas écraser ce qu'il reste à lire.
                        for (size_t index = frames; index-- > 0;)
                        {
                            samples[index * 2] = samples[index];
                            samples[index * 2 + 1] = samples[index];
                        }
                    }

                    speaker_->Write(samples, frames);
                }
                else if (raw.consumed == 0)
                {
                    break;   // ni son ni progression : ne pas tourner en rond
                }

                raw.buffer += raw.consumed;
                raw.len -= raw.consumed;
            }
        }
    }

} // namespace rond::audio

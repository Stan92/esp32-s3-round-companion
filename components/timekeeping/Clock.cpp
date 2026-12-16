// ============================================================================
// Clock.cpp — L'heure de la carte : puce d'horloge PCF85063 et Internet (SNTP)
// ============================================================================
// La puce d'horloge range l'heure dans sept « registres » (des cases d'un octet)
// qui se suivent, à partir du numéro 4 :
//     4 secondes, 5 minutes, 6 heures, 7 jour du mois, 8 jour de la semaine,
//     9 mois, 10 année (deux chiffres).
// Chaque valeur est en « BCD » : le chiffre des dizaines dans la moitié gauche
// de l'octet, celui des unités dans la moitié droite. 59 s'écrit donc 0x59.
// Le bit de gauche du registre des secondes est un témoin : à 1, la puce a
// perdu son alimentation à un moment, et son heure ne vaut rien.
// ============================================================================
#include "Clock.h"

#include <atomic>
#include <cstdlib>

#include "Board.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_sntp.h"   // la demande d'heure à Internet
#include <sys/time.h>   // settimeofday : met la puce principale à l'heure

namespace rond::timekeeping {

    namespace {
        const char* TAG = "heure";

        constexpr uint8_t kSecondsRegister = 0x04;
        constexpr uint8_t kStoppedFlag = 0x80;   // le témoin « j'ai perdu l'alimentation »

        // Le fuseau de la France, écrit à la manière POSIX : heure d'hiver CET
        // (UTC+1), heure d'été CEST, du dernier dimanche de mars (M3.5.0) au
        // dernier dimanche d'octobre (M10.5.0), bascule à 3 h.
        constexpr const char* kTimeZone = "CET-1CEST,M3.5.0,M10.5.0/3";

        // Avant cette date (1er janvier 2025, en secondes depuis 1970), une heure
        // est forcément fausse : la carte ne la connaît pas encore.
        constexpr std::time_t kOldestValid = 1735689600;

        // Levé par la tâche du réseau quand Internet a donné l'heure, baissé par la
        // tâche principale. "atomic" : lisible et modifiable sans verrou par deux
        // tâches (≈ Interlocked en C#).
        std::atomic<bool> synced{false};

        // Appelée par la tâche du réseau : elle ne fait que lever le drapeau.
        void OnSynced(struct timeval*)
        {
            synced.store(true);
        }

        // Conversions entre un nombre ordinaire et sa forme BCD.
        int FromBcd(uint8_t value) { return (value >> 4) * 10 + (value & 0x0F); }
        uint8_t ToBcd(int value) { return static_cast<uint8_t>(((value / 10) << 4) | (value % 10)); }
    }

    bool Clock::Init()
    {
        // 1. Le bus I2C est déjà ouvert (par l'extension de broches) : on le retrouve
        //    par son numéro, et on y déclare la puce d'horloge.
        i2c_master_bus_handle_t bus = nullptr;
        esp_err_t error = i2c_master_get_bus_handle(I2C_NUM_0, &bus);
        if (error == ESP_OK)
        {
            i2c_device_config_t config = {};
            config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
            config.device_address = board::kRtcAddress;
            config.scl_speed_hz = 400000;

            i2c_master_dev_handle_t device = nullptr;
            error = i2c_master_bus_add_device(bus, &config, &device);
            device_ = device;
        }
        if (error != ESP_OK)
        {
            ESP_LOGW(TAG, "Puce d'horloge inaccessible : %s", esp_err_to_name(error));
        }

        // 2. L'heure de la puce, s'il y en a une. Elle est en temps universel : on la
        //    lit AVANT de régler le fuseau, pour que la conversion ne la décale pas.
        std::time_t utc = 0;
        const bool known = device_ != nullptr && ReadChip(utc);

        // 3. Le fuseau horaire : à partir d'ici, localtime_r rend l'heure française.
        setenv("TZ", kTimeZone, 1);
        tzset();

        if (known)
        {
            const timeval now = {utc, 0};
            settimeofday(&now, nullptr);

            const std::tm local = Now();
            ESP_LOGI(TAG, "Heure de la puce d'horloge : %02d/%02d/%04d %02d:%02d:%02d", local.tm_mday, local.tm_mon + 1,
                     local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec);
        }
        else if (device_ != nullptr)
        {
            ESP_LOGI(TAG, "La puce d'horloge n'a pas d'heure valable : j'attends Internet");
        }

        return device_ != nullptr;
    }

    void Clock::StartSync()
    {
        if (esp_sntp_enabled())
        {
            return;   // déjà demandé
        }

        // « Poll » : la carte interroge le serveur, puis recommence toutes les heures.
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");   // un groupe public de serveurs d'heure
        sntp_set_time_sync_notification_cb(OnSynced);
        esp_sntp_init();
    }

    void Clock::Poll()
    {
        // exchange : lit le drapeau et le baisse, en une seule opération indivisible.
        if (!synced.exchange(false))
        {
            return;
        }

        const std::time_t utc = std::time(nullptr);
        const std::tm local = Now();
        const bool saved = device_ != nullptr && WriteChip(utc);
        ESP_LOGI(TAG, "Heure d'Internet : %02d/%02d/%04d %02d:%02d:%02d (%s)", local.tm_mday, local.tm_mon + 1,
                 local.tm_year + 1900, local.tm_hour, local.tm_min, local.tm_sec,
                 saved ? "recopiee dans la puce d'horloge" : "puce d'horloge non mise a jour");
    }

    bool Clock::Set(std::time_t utc)
    {
        // La puce d'horloge ne retient que deux chiffres pour l'année : 2099 au plus.
        constexpr std::time_t kNewestValid = 4070908800;   // 1er janvier 2099
        if (utc < kOldestValid || utc > kNewestValid)
        {
            return false;
        }

        const timeval now = {utc, 0};
        settimeofday(&now, nullptr);
        const bool saved = device_ != nullptr && WriteChip(utc);
        ESP_LOGI(TAG, "Heure donnee par le telephone (%s)", saved ? "recopiee dans la puce d'horloge" : "puce d'horloge non mise a jour");
        return true;
    }

    bool Clock::HasTime() const
    {
        return std::time(nullptr) >= kOldestValid;
    }

    std::tm Clock::Now()
    {
        const std::time_t utc = std::time(nullptr);
        std::tm local = {};
        localtime_r(&utc, &local);   // applique le fuseau et l'heure d'été
        return local;
    }

    bool Clock::ReadChip(std::time_t& utc)
    {
        // « Écris le numéro du premier registre, puis lis sept octets » : la puce
        // passe d'elle-même d'un registre au suivant.
        uint8_t data[7] = {};
        const esp_err_t error = i2c_master_transmit_receive(static_cast<i2c_master_dev_handle_t>(device_),
                                                            &kSecondsRegister, 1, data, sizeof(data), 100);
        if (error != ESP_OK)
        {
            ESP_LOGW(TAG, "Lecture de la puce d'horloge : %s", esp_err_to_name(error));
            return false;
        }

        if ((data[0] & kStoppedFlag) != 0)
        {
            return false;   // la puce a perdu son alimentation : heure sans valeur
        }

        // "& 0x7F" et consorts : on ne garde que les bits utiles de chaque registre.
        std::tm fields = {};
        fields.tm_sec = FromBcd(data[0] & 0x7F);
        fields.tm_min = FromBcd(data[1] & 0x7F);
        fields.tm_hour = FromBcd(data[2] & 0x3F);
        fields.tm_mday = FromBcd(data[3] & 0x3F);
        fields.tm_mon = FromBcd(data[5] & 0x1F) - 1;   // tm compte les mois à partir de 0
        fields.tm_year = FromBcd(data[6]) + 100;       // tm compte les années à partir de 1900

        // mktime convertit ces champs en secondes depuis 1970, selon le fuseau en
        // vigueur. Il n'est pas encore réglé (voir Init) : c'est donc de l'UTC.
        utc = mktime(&fields);
        return utc >= kOldestValid;
    }

    bool Clock::WriteChip(std::time_t utc)
    {
        std::tm fields = {};
        gmtime_r(&utc, &fields);   // découpe en champs, sans fuseau : de l'UTC

        // Le numéro du premier registre, puis les sept valeurs. Écrire les secondes
        // sans le témoin (bit de gauche à 0) le remet à zéro : l'heure est valable.
        const uint8_t message[8] = {
            kSecondsRegister,
            ToBcd(fields.tm_sec),
            ToBcd(fields.tm_min),
            ToBcd(fields.tm_hour),
            ToBcd(fields.tm_mday),
            static_cast<uint8_t>(fields.tm_wday),
            ToBcd(fields.tm_mon + 1),
            ToBcd(fields.tm_year % 100),
        };
        const esp_err_t error =
            i2c_master_transmit(static_cast<i2c_master_dev_handle_t>(device_), message, sizeof(message), 100);
        if (error != ESP_OK)
        {
            ESP_LOGW(TAG, "Ecriture de la puce d'horloge : %s", esp_err_to_name(error));
            return false;
        }

        return true;
    }

} // namespace rond::timekeeping

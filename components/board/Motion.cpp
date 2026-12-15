// ============================================================================
// Motion.cpp — Le capteur de mouvement QMI8658 (voir Motion.h)
// ============================================================================
#include "Motion.h"

#include "Board.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>   // pour parcourir une liste écrite entre accolades : for (x : {a, b})

#include "driver/i2c_master.h"
#include "esp_log.h"

namespace rond::board {

    namespace {

        const char* TAG = "mouvement";

        // --- Les registres de la puce (des cases numérotées qu'on lit ou écrit) -----
        constexpr uint8_t kWhoAmI = 0x00;        // l'identité de la puce : toujours 0x05
        constexpr uint8_t kControl1 = 0x02;      // réglages de la liaison
        constexpr uint8_t kControl2 = 0x03;      // l'accéléromètre : étendue et cadence
        constexpr uint8_t kControl7 = 0x08;      // ce qui est allumé
        constexpr uint8_t kAccelData = 0x35;     // six octets : x, y, z, deux octets chacun

        constexpr uint8_t kIdentity = 0x05;
        constexpr uint8_t kAutoIncrement = 0x40; // lire plusieurs registres d'affilée
        constexpr uint8_t kRange2g125Hz = 0x06;  // de -2 g à +2 g, environ 110 mesures par seconde
        constexpr uint8_t kOscillatorOff = 0x01; // dans kControl1 : à 0, l'horloge interne de la puce tourne

        // Dans kControl7 : accéléromètre (bit 0), gyroscope (bit 1), horloge rapide
        // (bit 6). C'est le réglage de l'exemple du fabricant de la carte ; avec
        // l'accéléromètre seul, la puce ne rendait que la valeur maximale.
        constexpr uint8_t kSensorsOn = 0x43;

        // Sur l'étendue ±2 g, la puce compte 16 384 par g.
        constexpr float kCountsPerG = 16384.0f;

        // Écrit une valeur dans un registre.
        esp_err_t Write(i2c_master_dev_handle_t device, uint8_t reg, uint8_t value)
        {
            const uint8_t message[2] = {reg, value};
            return i2c_master_transmit(device, message, sizeof(message), 100);
        }
    }

    bool Motion::Init()
    {
        // Le bus I2C est déjà ouvert (par l'extension de broches) : on le retrouve
        // par son numéro.
        i2c_master_bus_handle_t bus = nullptr;
        if (i2c_master_get_bus_handle(I2C_NUM_0, &bus) != ESP_OK)
        {
            ESP_LOGW(TAG, "Bus I2C introuvable");
            return false;
        }

        // La puce répond à l'une de deux adresses, selon le câblage d'une de ses
        // broches : on essaie les deux.
        for (const int address : {kMotionAddress, kMotionAddressAlt})
        {
            if (i2c_master_probe(bus, address, 100) != ESP_OK)
            {
                continue;
            }

            i2c_device_config_t config = {};
            config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
            config.device_address = address;
            config.scl_speed_hz = 400000;

            i2c_master_dev_handle_t device = nullptr;
            if (i2c_master_bus_add_device(bus, &config, &device) != ESP_OK)
            {
                continue;
            }

            // Est-ce bien elle ?
            uint8_t identity = 0;
            if (i2c_master_transmit_receive(device, &kWhoAmI, 1, &identity, 1, 100) != ESP_OK || identity != kIdentity)
            {
                i2c_master_bus_rm_device(device);
                continue;
            }

            // Réglages, dans l'ordre de l'exemple du fabricant. Le premier registre
            // est relu puis réécrit avec deux bits changés : ses autres bits gardent
            // la valeur d'usine (≈ flags = (flags & ~A) | B en C#).
            uint8_t control1 = 0;
            if (i2c_master_transmit_receive(device, &kControl1, 1, &control1, 1, 100) != ESP_OK ||
                Write(device, kControl1, static_cast<uint8_t>((control1 & ~kOscillatorOff) | kAutoIncrement)) != ESP_OK ||
                Write(device, kControl7, kSensorsOn) != ESP_OK || Write(device, kControl2, kRange2g125Hz) != ESP_OK)
            {
                i2c_master_bus_rm_device(device);
                continue;
            }

            device_ = device;
            ESP_LOGI(TAG, "Capteur de mouvement pret (adresse 0x%02x)", address);
            return true;
        }

        ESP_LOGW(TAG, "Capteur de mouvement absent");
        return false;
    }

    bool Motion::Read(float& x, float& y, float& z)
    {
        if (device_ == nullptr)
        {
            return false;
        }

        // Six octets : chaque axe est un entier signé de 16 bits, octet faible d'abord.
        uint8_t data[6] = {};
        if (i2c_master_transmit_receive(static_cast<i2c_master_dev_handle_t>(device_), &kAccelData, 1, data, sizeof(data), 50) !=
            ESP_OK)
        {
            return false;
        }

        const auto axis = [&](int index) {
            const auto raw = static_cast<int16_t>(data[index * 2] | (data[index * 2 + 1] << 8));
            return raw / kCountsPerG;
        };
        x = axis(0);
        y = axis(1);
        z = axis(2);
        return true;
    }

    bool Motion::Moved()
    {
        constexpr int kWarmUp = 10;          // les premières mesures après l'allumage sont fausses
        constexpr float kThreshold = 0.06f;  // écart, en g, à partir duquel la carte bouge (posée, radio en marche : 0,004 au plus)
        constexpr float kFollow = 0.1f;      // la position de repos fait un dixième du chemin à chaque mesure

        float x = 0;
        float y = 0;
        float z = 0;
        if (!Read(x, y, z))
        {
            return false;
        }

        if (samples_ < kWarmUp)
        {
            samples_++;
            restX_ = x;
            restY_ = y;
            restZ_ = z;
            return false;
        }

        // La distance entre la mesure et la position de repos.
        const float dx = x - restX_;
        const float dy = y - restY_;
        const float dz = z - restZ_;
        const float gap = std::sqrt(dx * dx + dy * dy + dz * dz);
        restX_ += dx * kFollow;
        restY_ += dy * kFollow;
        restZ_ += dz * kFollow;

        // Deux mesures de suite : un simple choc sur la table ne dure pas si longtemps.
        moving_ = gap > kThreshold ? moving_ + 1 : 0;
        return moving_ >= 2;
    }

} // namespace rond::board

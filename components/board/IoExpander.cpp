// ============================================================================
// IoExpander.cpp — L'extension de broches de la carte (puce TCA9554)
// ============================================================================
#include "IoExpander.h"

#include "Board.h"

#include "driver/i2c_master.h"   // le pilote I2C d'ESP-IDF, côté « maître » (celui qui commande)
#include "esp_log.h"

namespace rond::board {

    namespace {
        const char* TAG = "exio";

        constexpr uint8_t kOutputRegister = 0x01;
        constexpr uint8_t kDirectionRegister = 0x03;

        // Sens des broches : bit à 0 = sortie. Seules EXIO1, 2 et 3 (les trois bits
        // de droite) sont des sorties ; les autres restent des entrées, sans effet
        // sur ce qui leur est relié.
        constexpr uint8_t kDirections = 0b11111000;
    }

    bool IoExpander::Init()
    {
        // 1. Le bus : deux broches, et les résistances internes qui tiennent les
        //    fils au niveau haut quand personne ne parle.
        //    "= {}" met tous les champs de la structure à zéro (≈ new() en C#).
        i2c_master_bus_config_t busConfig = {};
        busConfig.i2c_port = I2C_NUM_0;
        busConfig.sda_io_num = static_cast<gpio_num_t>(kI2cData);
        busConfig.scl_io_num = static_cast<gpio_num_t>(kI2cClock);
        busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
        busConfig.glitch_ignore_cnt = 7;                   // filtre les parasites très brefs
        busConfig.flags.enable_internal_pullup = true;

        i2c_master_bus_handle_t bus = nullptr;
        esp_err_t error = i2c_new_master_bus(&busConfig, &bus);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Bus I2C : %s", esp_err_to_name(error));
            return false;
        }

        // 2. La puce sur ce bus : son adresse et la vitesse à laquelle on lui parle.
        i2c_device_config_t deviceConfig = {};
        deviceConfig.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        deviceConfig.device_address = kExpanderAddress;
        deviceConfig.scl_speed_hz = 400000;

        i2c_master_dev_handle_t device = nullptr;
        error = i2c_master_bus_add_device(bus, &deviceConfig, &device);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Puce d'extension : %s", esp_err_to_name(error));
            return false;
        }

        device_ = device;

        // 3. D'abord les niveaux (tout en haut), ensuite le sens : ainsi une broche
        //    ne passe jamais par le niveau bas au moment où elle devient une sortie.
        return Write(kOutputRegister, outputs_) && Write(kDirectionRegister, kDirections);
    }

    bool IoExpander::Set(int pin, bool high)
    {
        if (device_ == nullptr || pin < 1 || pin > 8)
        {
            return false;
        }

        // On change un seul bit de notre copie, puis on réécrit le registre entier.
        // "1 << n" = un octet dont seul le bit n est à 1 ; "~" inverse tous les bits.
        const uint8_t mask = static_cast<uint8_t>(1 << (pin - 1));
        outputs_ = high ? (outputs_ | mask) : (outputs_ & static_cast<uint8_t>(~mask));
        return Write(kOutputRegister, outputs_);
    }

    bool IoExpander::Write(uint8_t reg, uint8_t value)
    {
        const uint8_t message[2] = {reg, value};
        const esp_err_t error = i2c_master_transmit(static_cast<i2c_master_dev_handle_t>(device_), message,
                                                    sizeof(message), 100 /* ms d'attente au plus */);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Ecriture du registre %d : %s", reg, esp_err_to_name(error));
            return false;
        }

        return true;
    }

} // namespace rond::board

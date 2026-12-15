// ============================================================================
// Touch.cpp — La dalle tactile de la carte (puce CST816)
// ============================================================================
#include "Touch.h"

#include "Board.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rond::board {

    namespace {
        const char* TAG = "tactile";

        constexpr uint8_t kDataRegister = 0x02;        // nombre de doigts, puis x et y
        constexpr uint8_t kIdRegister = 0xA7;          // l'identité de la puce
        constexpr uint8_t kAutoSleepRegister = 0xFE;   // 1 = ne jamais s'endormir

        constexpr int kTimeoutMs = 20;

        // Lit "length" octets à partir du registre "reg" : on envoie le numéro du
        // registre, puis on lit la réponse, dans un même échange.
        bool ReadRegisters(void* device, uint8_t reg, uint8_t* data, size_t length)
        {
            return i2c_master_transmit_receive(static_cast<i2c_master_dev_handle_t>(device), &reg, 1, data, length,
                                               kTimeoutMs) == ESP_OK;
        }
    }

    bool Touch::Init(IoExpander& expander)
    {
        if (device_ != nullptr)
        {
            return true;
        }

        // 1. Remise à zéro de la puce : broche basse un court instant, puis haute,
        //    puis on lui laisse le temps de redémarrer.
        expander.Set(kExioTouchReset, false);
        vTaskDelay(pdMS_TO_TICKS(10));
        expander.Set(kExioTouchReset, true);
        vTaskDelay(pdMS_TO_TICKS(50));

        // 2. Son bus I2C : le second contrôleur de la puce principale (le premier
        //    sert au bus principal, celui de l'extension de broches).
        i2c_master_bus_config_t busConfig = {};
        busConfig.i2c_port = I2C_NUM_1;
        busConfig.sda_io_num = static_cast<gpio_num_t>(kTouchData);
        busConfig.scl_io_num = static_cast<gpio_num_t>(kTouchClock);
        busConfig.clk_source = I2C_CLK_SRC_DEFAULT;
        busConfig.glitch_ignore_cnt = 7;
        busConfig.flags.enable_internal_pullup = true;

        i2c_master_bus_handle_t bus = nullptr;
        esp_err_t error = i2c_new_master_bus(&busConfig, &bus);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Bus du tactile : %s", esp_err_to_name(error));
            return false;
        }

        i2c_device_config_t deviceConfig = {};
        deviceConfig.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        deviceConfig.device_address = kTouchAddress;
        deviceConfig.scl_speed_hz = 400000;

        i2c_master_dev_handle_t device = nullptr;
        error = i2c_master_bus_add_device(bus, &deviceConfig, &device);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Puce du tactile : %s", esp_err_to_name(error));
            return false;
        }

        // 3. « Qui es-tu ? » : sert seulement à vérifier qu'elle répond.
        uint8_t id = 0;
        if (!ReadRegisters(device, kIdRegister, &id, 1))
        {
            ESP_LOGE(TAG, "La puce du tactile ne repond pas");
            return false;
        }

        // 4. D'origine, la puce s'endort quand on ne la touche pas, et ne répond
        //    alors plus aux lectures. On lui demande de rester éveillée : on peut
        //    ainsi l'interroger à tout moment.
        const uint8_t stayAwake[2] = {kAutoSleepRegister, 0x01};
        i2c_master_transmit(device, stayAwake, sizeof(stayAwake), kTimeoutMs);

        device_ = device;
        ESP_LOGI(TAG, "Tactile pret (identite de la puce : 0x%02x)", id);
        return true;
    }

    bool Touch::Read(int& x, int& y)
    {
        if (device_ == nullptr)
        {
            return false;
        }

        // Cinq octets : nombre de doigts, x (poids fort, poids faible), y (idem).
        uint8_t data[5] = {};
        if (!ReadRegisters(device_, kDataRegister, data, sizeof(data)) || data[0] == 0)
        {
            return false;
        }

        // x et y tiennent sur 12 bits : les 4 bits de droite du premier octet,
        // suivis des 8 bits du second. "& 0x0F" garde ces 4 bits (les autres
        // portent une autre information), "<< 8" les décale de 8 rangs à gauche.
        x = ((data[1] & 0x0F) << 8) | data[2];
        y = ((data[3] & 0x0F) << 8) | data[4];
        return true;
    }

} // namespace rond::board

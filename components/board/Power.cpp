// ============================================================================
// Power.cpp — L'alimentation sur batterie (voir Power.h)
// ============================================================================
#include "Power.h"

#include "Board.h"

#include "driver/gpio.h"
#include "esp_log.h"

namespace rond::board {

    namespace {

        const char* TAG = "batterie";

        constexpr gpio_num_t kHoldPin = static_cast<gpio_num_t>(kPowerHold);
        constexpr gpio_num_t kButtonPin = static_cast<gpio_num_t>(kPowerButton);
    }

    void Power::Hold()
    {
        // Après un simple redémarrage du programme, la broche est encore verrouillée à 1
        // (voir plus bas) ; après une mise sous tension, elle est à 0.
        const bool held = gpio_get_level(kHoldPin) == 1;

        // D'abord la valeur, ensuite le sens : la broche ne passe jamais par 0. Elle est
        // aussi lisible (INPUT_OUTPUT), pour la vérification ci-dessus.
        gpio_set_level(kHoldPin, 1);
        gpio_config_t hold = {};
        hold.pin_bit_mask = 1ULL << kPowerHold;
        hold.mode = GPIO_MODE_INPUT_OUTPUT;
        gpio_config(&hold);

        // Le verrou. Quand le programme redémarre, la puce remet ses broches à zéro : sur
        // batterie, la carte s'éteindrait. Une broche verrouillée garde sa valeur pendant
        // ce temps. On ouvre l'ancien verrou (la nouvelle valeur est déjà prête), puis on
        // referme.
        gpio_hold_dis(kHoldPin);
        gpio_hold_en(kHoldPin);

        // Le bouton PWR : une entrée. La carte a déjà une résistance qui la tient à 1
        // quand il est relâché.
        gpio_config_t button = {};
        button.pin_bit_mask = 1ULL << kPowerButton;
        button.mode = GPIO_MODE_INPUT;
        gpio_config(&button);

        ESP_LOGI(TAG, "Alimentation maintenue (%s)", held ? "elle l'etait deja" : "mise sous tension");
    }

    void Power::Release()
    {
        gpio_set_level(kHoldPin, 0);
        gpio_hold_dis(kHoldPin);   // la valeur 0 n'agit qu'une fois le verrou ouvert
    }

    bool Power::ButtonPressed() const
    {
        return gpio_get_level(kButtonPin) == 0;
    }

} // namespace rond::board

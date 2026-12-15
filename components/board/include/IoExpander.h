// ============================================================================
// IoExpander.h — L'extension de broches de la carte (puce TCA9554)
// ============================================================================
// Huit broches supplémentaires, EXIO1 à EXIO8, commandées par le bus I2C. Sur
// cette carte elles servent surtout à des signaux lents : la remise à zéro de
// l'écran et du tactile, la sélection de la carte microSD.
//
// La puce a quatre « registres » (des cases d'un octet, numérotées) ; chaque bit
// d'un registre correspond à une broche :
//     registre 1 : le niveau à sortir sur chaque broche (1 = 3,3 V, 0 = 0 V)
//     registre 3 : le sens de chaque broche (1 = entrée, 0 = sortie)
// Écrire dans un registre = envoyer deux octets sur le bus : son numéro, sa valeur.
// ============================================================================
#pragma once

#include <cstdint>

namespace rond::board {

    class IoExpander
    {
    public:
        // Ouvre le bus I2C de la carte et prépare la puce : les broches de remise à
        // zéro et de sélection deviennent des sorties, au niveau haut (= au repos).
        // false si la puce ne répond pas.
        bool Init();

        // Met la broche EXIO "pin" (1 à 8) au niveau haut (true) ou bas (false).
        bool Set(int pin, bool high);

    private:
        bool Write(uint8_t reg, uint8_t value);

        void* device_ = nullptr;    // la poignée de la puce sur le bus (i2c_master_dev_handle_t)
        uint8_t outputs_ = 0xFF;    // copie du registre des sorties : toutes hautes à la mise sous tension
    };

} // namespace rond::board

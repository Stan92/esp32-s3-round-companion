// ============================================================================
// Touch.h — La dalle tactile de la carte (puce CST816)
// ============================================================================
// Une petite puce collée sous le verre mesure où se pose le doigt. On lui parle
// par un bus I2C qui lui est réservé (deux broches, distinctes du bus principal).
//
// Elle range ses mesures dans des « registres » (des cases numérotées) :
//     registre 0x02        : le nombre de doigts posés (0 ou 1 sur cette puce)
//     registres 0x03, 0x04 : la position horizontale x, sur 12 bits
//     registres 0x05, 0x06 : la position verticale y, sur 12 bits
// Lire la position = demander cinq octets à partir du registre 0x02.
//
// Le repère est celui de l'écran : (0, 0) en haut à gauche, 360 points de côté.
// ============================================================================
#pragma once

#include "IoExpander.h"

namespace rond::board {

    class Touch
    {
    public:
        // Réveille la puce (remise à zéro par l'extension de broches) et ouvre son
        // bus. false si elle ne répond pas : la carte continue alors sans tactile.
        bool Init(IoExpander& expander);

        // Lit l'état du moment. true : un doigt est posé, et (x, y) reçoit sa
        // position. false : rien n'est posé (ou la lecture a échoué).
        bool Read(int& x, int& y);

        bool Ready() const { return device_ != nullptr; }

    private:
        void* device_ = nullptr;   // la poignée de la puce sur son bus (i2c_master_dev_handle_t)
    };

} // namespace rond::board

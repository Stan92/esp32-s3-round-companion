// ============================================================================
// Power.h — L'alimentation sur batterie et le bouton PWR
// ============================================================================
// Sur batterie, un interrupteur électronique alimente la carte. Deux choses le
// tiennent fermé (donc la carte allumée) : le doigt sur le bouton PWR, ou une
// broche de la puce mise à 1. D'où la marche à suivre :
//
//   - on appuie sur PWR : la carte reçoit du courant et démarre ;
//   - le programme met la broche à 1 dès que possible : on peut lâcher le bouton ;
//   - pour s'éteindre, il remet la broche à 0. La coupure n'a lieu que lorsque le
//     bouton est relâché, puisque lui aussi tient l'interrupteur.
//
// Branchée à l'USB, la carte ne passe pas par cet interrupteur : elle est toujours
// allumée, et le programme ne peut pas l'éteindre.
// ============================================================================
#pragma once

namespace rond::board {

    class Power
    {
    public:
        // Garde la carte allumée. À appeler en tout premier au démarrage.
        void Hold();

        // Ne garde plus la carte allumée : sur batterie, elle s'éteint dès que PWR est
        // relâché. Sur USB, il ne se passe rien.
        void Release();

        // Le bouton PWR est-il appuyé ?
        bool ButtonPressed() const;
    };

} // namespace rond::board

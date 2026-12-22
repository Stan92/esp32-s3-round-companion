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
// Branchée à l'USB, la carte ne passe pas par cet interrupteur : le programme ne peut
// pas couper le courant. Il la met donc en « sommeil profond » (Sleep) : tout s'arrête,
// sauf un tout petit circuit de la puce qui surveille le bouton PWR. Vu de l'extérieur,
// elle est éteinte, et la batterie continue de se charger. Si l'on débranche l'USB
// pendant ce sommeil, l'interrupteur est ouvert : elle s'éteint alors pour de bon.
// ============================================================================
#pragma once

namespace rond::board {

    class Power
    {
    public:
        // Garde la carte allumée. À appeler en tout premier au démarrage.
        void Hold();

        // Ne garde plus la carte allumée : sur batterie, elle s'éteint dès que PWR est
        // relâché. Sur USB, il ne se passe rien : appeler ensuite Sleep.
        void Release();

        // Le « faux arrêt », sur USB : dort jusqu'au prochain appui sur PWR. NE REVIENT
        // JAMAIS : la puce perd sa mémoire vive, et le réveil est un démarrage complet
        // (app_main reprend au début). À appeler bouton relâché, sinon elle se réveille
        // aussitôt. [[noreturn]] le dit au compilateur (≈ [DoesNotReturn] en C#).
        [[noreturn]] void Sleep();

        // Le bouton PWR est-il appuyé ?
        bool ButtonPressed() const;

        // Un ordinateur allumé est-il au bout du câble USB ? La puce le sait parce qu'il
        // lui envoie un signal chaque milliseconde. ATTENTION : false ne veut pas dire
        // « sur batterie ». Un chargeur mural n'envoie rien, et la carte n'a aucun fil
        // pour mesurer le courant de l'USB : le programme ne peut pas le voir.
        bool ComputerConnected() const;
    };

} // namespace rond::board

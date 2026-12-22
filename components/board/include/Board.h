// ============================================================================
// Board.h — Le câblage de la carte Waveshare ESP32-S3-Touch-LCD-1.85
// ============================================================================
// Quelle broche de la puce (GPIO) est reliée à quoi. Ces numéros viennent de la
// documentation et de l'exemple officiel Waveshare ; ils sont fixés par le
// circuit imprimé et ne changent jamais.
//
// Comparaison C# : une classe statique de constantes. "inline constexpr" = une
// constante connue à la compilation, déclarée dans un en-tête sans risque de
// doublon.
// ============================================================================
#pragma once

namespace rond::board {

    // --- Écran : dalle ronde de 360 × 360 points, puce ST77916 -----------------
    // Liaison « QSPI » : une horloge, une sélection, et QUATRE fils de données au
    // lieu d'un seul, pour envoyer les images quatre fois plus vite.
    inline constexpr int kLcdWidth = 360;
    inline constexpr int kLcdHeight = 360;
    inline constexpr int kLcdClock = 40;
    inline constexpr int kLcdChipSelect = 21;
    inline constexpr int kLcdData0 = 46;
    inline constexpr int kLcdData1 = 45;
    inline constexpr int kLcdData2 = 42;
    inline constexpr int kLcdData3 = 41;
    // Le rétroéclairage : les lampes derrière la dalle. Sans lui, l'image existe
    // mais on ne la voit pas.
    inline constexpr int kLcdBacklight = 5;

    // --- Bus I2C : deux fils partagés par plusieurs puces de la carte ----------
    // (extension de broches, horloge, capteur de mouvement). Chaque puce y a une adresse.
    inline constexpr int kI2cClock = 10;
    inline constexpr int kI2cData = 11;

    // --- Extension de broches (puce TCA9554, adresse 0x20 sur le bus I2C) ------
    // La puce principale n'a pas assez de broches : cette petite puce en ajoute
    // huit, numérotées EXIO1 à EXIO8, que l'on commande par le bus I2C.
    inline constexpr int kExpanderAddress = 0x20;
    inline constexpr int kExioTouchReset = 1;   // remise à zéro du tactile
    inline constexpr int kExioLcdReset = 2;     // remise à zéro de l'écran
    inline constexpr int kExioSdChipSelect = 3; // sélection de la carte microSD

    // --- Horloge (puce PCF85063, adresse 0x51 sur le bus I2C) ------------------
    // Elle garde la date et l'heure tant qu'elle est alimentée.
    inline constexpr int kRtcAddress = 0x51;

    // --- Capteur de mouvement (puce QMI8658, sur le bus I2C) -------------------
    // Son adresse dépend du câblage d'une de ses broches : 0x6B, sinon 0x6A.
    inline constexpr int kMotionAddress = 0x6B;
    inline constexpr int kMotionAddressAlt = 0x6A;

    // --- Tactile (puce CST816, adresse 0x15) -----------------------------------
    // Elle a son propre bus I2C, sur deux autres broches.
    inline constexpr int kTouchClock = 3;
    inline constexpr int kTouchData = 1;
    inline constexpr int kTouchAddress = 0x15;

    // --- Haut-parleur (convertisseur PCM5101, liaison I2S) ----------------------
    // Trois fils : les données, l'horloge des bits (BCK) et le fil qui dit
    // « gauche » ou « droite » (LRCK, aussi appelé WS pour « word select »).
    inline constexpr int kSpeakerData = 47;
    inline constexpr int kSpeakerBitClock = 48;
    inline constexpr int kSpeakerWordSelect = 38;

    // --- Bouton BOOT -----------------------------------------------------------
    // Relié à la masse quand on appuie : la broche lit 0 appuyé, 1 relâché.
    inline constexpr int kBootButton = 0;

    // --- Alimentation sur batterie ---------------------------------------------
    // Le bouton PWR se lit comme BOOT : 0 appuyé, 1 relâché. L'autre broche commande
    // l'interrupteur électronique de la batterie (voir Power.h).
    inline constexpr int kPowerButton = 6;
    inline constexpr int kPowerHold = 7;

    // La tension de la batterie, divisée par trois (pont de 200 kΩ et 100 kΩ), est
    // lue sur cette broche (voir Battery.h).
    inline constexpr int kBatteryVoltage = 8;

} // namespace rond::board

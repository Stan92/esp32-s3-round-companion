// ============================================================================
// Battery.h — La tension de la batterie
// ============================================================================
// La carte mène la tension de la batterie à une broche de la puce (GPIO8), à
// travers deux résistances (200 kΩ et 100 kΩ) qui la divisent par trois : la
// puce ne supporte pas plus de 3,3 V environ sur une broche, la batterie monte à
// 4,2 V. On mesure donc le tiers, et l'on multiplie par trois.
//
// La mesure est faite par le convertisseur analogique-numérique (ADC) de la puce :
// il transforme une tension en nombre. ESP-IDF fournit aussi une « calibration »,
// gravée en usine dans chaque puce, qui transforme ce nombre en millivolts.
//
// Comparaison C# : une classe qui enveloppe un capteur ; Millivolts() ≈ une
// propriété en lecture seule qui interroge le matériel.
// ============================================================================
#pragma once

namespace rond::board {

    class Battery
    {
    public:
        // Prépare la mesure. À appeler une fois au démarrage. false en cas d'échec.
        bool Init();

        bool Ready() const { return unit_ != nullptr; }

        // La tension de la batterie, en millivolts (moyenne de plusieurs mesures).
        // 0 si la mesure a échoué.
        int Millivolts();

    private:
        // adc_oneshot_unit_handle_t et adc_cali_handle_t, gardés en void* pour ne
        // pas imposer les en-têtes de l'ADC à ceux qui incluent ce fichier.
        void* unit_ = nullptr;
        void* calibration_ = nullptr;
        int channel_ = 0;   // le canal de l'ADC relié à GPIO8
    };

} // namespace rond::board

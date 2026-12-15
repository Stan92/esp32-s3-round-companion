// ============================================================================
// Motion.h — Le capteur de mouvement (puce QMI8658)
// ============================================================================
// La puce mesure deux choses :
//   - l'ACCÉLÉRATION sur trois axes. Au repos, la seule accélération est la
//     pesanteur : sa direction dit comment la carte est penchée ;
//   - la vitesse de ROTATION sur trois axes (le « gyroscope »).
//
// Pour un jeu où l'on penche la carte, l'accélération suffit : c'est la seule
// mesure lue ici. Le gyroscope est allumé lui aussi (la puce le demande pour
// fonctionner comme dans l'exemple du fabricant), mais on ne le lit pas.
//
// La puce est sur le même bus I2C que l'horloge et l'extension de broches.
//
// Comparaison C# : une classe qui enveloppe un périphérique ; Read() ≈ une
// méthode « bool TryRead(out float x, out float y, out float z) ».
// ============================================================================
#pragma once

namespace rond::board {

    class Motion
    {
    public:
        // Trouve la puce et allume la mesure de l'accélération. À appeler une fois,
        // après l'écran (qui ouvre le bus I2C). false si la puce ne répond pas.
        bool Init();

        bool Ready() const { return device_ != nullptr; }

        // L'accélération sur les trois axes de la puce, en « g » (1 g = la pesanteur).
        // Carte immobile, la longueur du vecteur (x, y, z) vaut à peu près 1.
        // false si la lecture a échoué.
        bool Read(float& x, float& y, float& z);

        // La carte vient-elle de bouger (prise en main, penchée) ? À appeler à
        // intervalles réguliers, une dizaine de fois par seconde : la réponse se
        // déduit de la comparaison avec les mesures précédentes.
        bool Moved();

    private:
        // i2c_master_dev_handle_t, gardé en void* pour ne pas imposer les en-têtes
        // I2C à ceux qui incluent ce fichier.
        void* device_ = nullptr;

        // Pour Moved() : la position de repos, qui suit lentement les mesures.
        float restX_ = 0;
        float restY_ = 0;
        float restZ_ = 0;
        int samples_ = 0;   // mesures déjà faites (les premières ne comptent pas)
        int moving_ = 0;    // mesures de suite loin de la position de repos
    };

} // namespace rond::board

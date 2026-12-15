// ============================================================================
// Speaker.h — Le haut-parleur de la carte
// ============================================================================
// Le son numérique est une suite de nombres : la position de la membrane du
// haut-parleur, mesurée 44 100 fois par seconde (par exemple). Chaque nombre
// est un « échantillon », ici un entier signé de 16 bits (short en C#).
// En stéréo, les échantillons vont par deux : gauche, droite.
//
// La puce PCM5101 de la carte transforme ces nombres en tension pour le
// haut-parleur. On les lui envoie par une liaison appelée I2S : trois fils
// (les données, une horloge par bit, un fil qui dit « gauche » ou « droite »).
//
// Cette puce n'a aucun réglage de volume : pour baisser le son, on multiplie
// chaque échantillon par un nombre plus petit que 1 avant de l'envoyer.
//
// Comparaison C# : une classe qui enveloppe un périphérique, comme un
// WaveOutEvent de NAudio dont on appellerait Write() avec un tableau de short.
// ============================================================================
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace rond::audio {

    class Speaker
    {
    public:
        // Prépare la liaison I2S. À appeler une fois, au démarrage.
        // Renvoie false si la liaison n'a pas pu être créée.
        bool Start();

        // Change le nombre d'échantillons par seconde (44 100, 48 000...) : chaque
        // radio a le sien. Sans effet si c'est déjà le bon.
        bool SetSampleRate(int sampleRate);

        // Envoie des échantillons stéréo au haut-parleur. « frames » = le nombre de
        // paires gauche/droite ; le tableau contient donc 2 × frames entiers.
        // Le volume est appliqué ici : LE TABLEAU EST MODIFIÉ.
        // Bloque le temps que la liaison accepte les données (c'est ce qui donne
        // son rythme à la lecture).
        void Write(int16_t* samples, size_t frames);

        // Volume de 0 (muet) à 100 (le plus fort). Peut être appelé de n'importe quelle tâche.
        void SetVolume(int percent);
        int Volume() const { return volume_.load(); }

        // Le nombre d'échantillons par seconde en cours.
        int SampleRate() const { return sampleRate_; }

        // La force du son envoyé en dernier, de 0 à 100 : pour animer l'écran.
        int Level() const { return level_.load(); }

        // Joue une note pure (un « bip ») : pour essayer le haut-parleur.
        // frequency en hertz (440 = le la du diapason), durée en millisecondes.
        void Beep(int frequency, int durationMs);

    private:
        // "void*" : le pilote I2S rend un pointeur opaque (i2s_chan_handle_t). Le
        // garder sous cette forme évite d'imposer les en-têtes I2S à ceux qui
        // incluent ce fichier.
        void* channel_ = nullptr;
        int sampleRate_ = 0;

        // std::atomic ≈ un champ lu et écrit avec Interlocked en C# : plusieurs
        // tâches peuvent y toucher sans verrou.
        std::atomic<int> volume_{50};
        std::atomic<int> level_{0};
    };

} // namespace rond::audio

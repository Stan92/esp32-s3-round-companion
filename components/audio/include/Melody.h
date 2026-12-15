// ============================================================================
// Melody.h — La mélodie du réveil
// ============================================================================
// Le début du Clair de lune de Claude Debussy (1905), joué en boucle jusqu'à Stop().
//
// Jouer une note bloque le temps qu'elle dure : la mélodie a donc sa propre
// tâche (≈ un thread en C#), pour ne pas figer l'écran. Play() et Stop() ne
// font que lever ou baisser un drapeau, que cette tâche regarde.
//
// Le volume est celui du haut-parleur (Speaker::SetVolume).
// ============================================================================
#pragma once

#include <atomic>
#include <vector>

#include "Speaker.h"

namespace rond::audio {

    class Melody
    {
    public:
        // Crée la tâche, au repos. À appeler une fois, après Speaker::Start.
        bool Start(Speaker& speaker);

        void Play() { playing_.store(true); }
        void Stop() { playing_.store(false); }
        bool Playing() const { return playing_.load(); }

    private:
        static void Run(void* self);   // le corps de la tâche
        void PlayNote(int frequency, int durationMs);

        Speaker* speaker_ = nullptr;
        std::vector<float> wave_;      // une période de l'onde, calculée une fois par Start
        std::atomic<bool> playing_{false};
    };

} // namespace rond::audio

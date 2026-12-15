// ============================================================================
// Melody.cpp — La mélodie du réveil (voir Melody.h)
// ============================================================================
// Le début du Clair de lune de Claude Debussy : la mélodie seule, sans
// l'accompagnement.
//
// Le son est fabriqué ici, échantillon par échantillon. Une note pure (une seule
// sinusoïde) sonne comme un bip ; on lui ajoute donc deux harmoniques (le double
// et le triple de sa fréquence), une attaque brève, et on la laisse faiblir peu
// à peu : c'est ce qui la rapproche d'une note de piano.
//
// Il faut 44 100 échantillons par seconde. Calculer des sinus pour chacun prenait
// deux fois plus de temps que la note n'en dure : le haut-parleur manquait de son et
// la mélodie était hachée. Une période de l'onde est donc calculée une seule fois, au
// démarrage, et rangée dans une table ; jouer une note, c'est relire cette table
// plus ou moins vite.
// ============================================================================
#include "Melody.h"

#include <algorithm>
#include <cmath>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rond::audio {

    namespace {

        // Les notes utilisées (fréquences en hertz ; « b » pour bémol). 0 = un silence.
        constexpr int kRest = 0;
        constexpr int kC4 = 262;
        constexpr int kDb4 = 277;
        constexpr int kEb4 = 311;
        constexpr int kF4 = 349;
        constexpr int kGb4 = 370;
        constexpr int kAb4 = 415;
        constexpr int kBb4 = 466;
        constexpr int kC5 = 523;
        constexpr int kDb5 = 554;
        constexpr int kEb5 = 622;
        constexpr int kF5 = 698;
        constexpr int kAb5 = 831;

        struct Note
        {
            int frequency;
            int ms;
        };

        // Les huit premières mesures, la voix du dessus. La mesure compte neuf
        // croches ; kE est la durée d'une croche. Une note « liée » à la suivante
        // est écrite ici d'un seul tenant (7 croches, par exemple).
        constexpr int kE = 400;
        constexpr Note kTune[] = {
            {kAb4, kE}, {kAb5, 4 * kE}, {kF5, 4 * kE},                                          // mesure 1
            {kEb5, kE}, {kF5, kE},      {kEb5, 7 * kE},                                         // 2
            {kDb5, kE}, {kEb5, kE},     {kDb5, kE * 3 / 2}, {kF5, 3 * kE}, {kDb5, kE * 5 / 2},  // 3
            {kC5, kE},  {kDb5, kE},     {kC5, 7 * kE},                                          // 4
            {kBb4, kE}, {kC5, kE},      {kBb4, kE},         {kEb5, kE},    {kBb4, kE},
            {kAb4, kE}, {kBb4, kE},     {kAb4, 2 * kE},                                         // 5
            {kGb4, kE}, {kAb4, kE},     {kGb4, 3 * kE},     {kF4, 4 * kE},                      // 6
            {kF4, kE},  {kGb4, kE},     {kF4, kE},          {kBb4, kE},    {kF4, kE},
            {kEb4, kE}, {kF4, kE},      {kEb4, 2 * kE},                                         // 7
            {kDb4, kE}, {kEb4, kE},     {kDb4, 3 * kE},     {kC4, 3 * kE},                      // 8
        };

        constexpr int kPauseMs = 1600;   // le silence avant de recommencer
        constexpr int kIdleMs = 50;      // au repos, la tâche regarde le drapeau à ce rythme

        constexpr float kTwoPi = 6.2831853f;
        constexpr int kWaveBits = 10;                // la table compte 2^10 = 1024 points
        constexpr int kWaveSize = 1 << kWaveBits;
        constexpr float kAmplitude = 20000.0f;   // sur 32 767 : la somme des harmoniques ne sature pas
        constexpr int kAttackMs = 12;            // la note s'installe vite, comme une corde frappée…
        constexpr int kReleaseMs = 90;           // …et s'éteint en douceur à la fin
    }

    bool Melody::Start(Speaker& speaker)
    {
        speaker_ = &speaker;

        // La table : une période de la note et de ses deux harmoniques. Le point de plus,
        // à la fin, répète le premier : PlayNote lit toujours un point et son suivant.
        wave_.resize(kWaveSize + 1);
        for (int i = 0; i <= kWaveSize; i++)
        {
            const float angle = kTwoPi * i / kWaveSize;
            wave_[i] = kAmplitude * (std::sin(angle) + 0.22f * std::sin(2.0f * angle) + 0.06f * std::sin(3.0f * angle));
        }

        // 4096 octets de pile : PlayNote garde un bloc d'un kilo-octet sur la pile.
        return xTaskCreate(Run, "melodie", 4096, this, 4, nullptr) == pdPASS;
    }

    // Joue une note (ou un silence). Rend la main dès que la mélodie est arrêtée.
    void Melody::PlayNote(int frequency, int durationMs)
    {
        if (frequency == kRest)
        {
            for (int waited = 0; waited < durationMs && playing_.load(); waited += kIdleMs)
            {
                vTaskDelay(pdMS_TO_TICKS(kIdleMs));
            }

            return;
        }

        constexpr size_t kBlock = 256;
        int16_t block[kBlock * 2];

        const int rate = speaker_->SampleRate();
        const size_t total = static_cast<size_t>(rate) * durationMs / 1000;
        const size_t attack = static_cast<size_t>(rate) * kAttackMs / 1000;
        const size_t release = static_cast<size_t>(rate) * kReleaseMs / 1000;

        // La place dans la période, sur 32 bits : 0 = le début, 2^32 = le tour complet.
        // L'addition qui dépasse repart de zéro toute seule (≈ unchecked en C#) : c'est
        // exactement ce qu'il faut pour passer à la période suivante.
        uint32_t phase = 0;
        const auto step = static_cast<uint32_t>((static_cast<uint64_t>(frequency) << 32) / rate);
        constexpr int kFractionBits = 32 - kWaveBits;   // ce qui reste une fois le point de la table choisi
        constexpr float kFraction = 1.0f / (1u << kFractionBits);

        // La note perd un peu de sa force à chaque échantillon (la moitié toutes les 0,7 s).
        float strength = 1.0f;
        const float decay = std::exp(-1.0f / rate);

        for (size_t done = 0; done < total && playing_.load();)
        {
            const size_t frames = std::min(kBlock, total - done);
            for (size_t index = 0; index < frames; index++)
            {
                const size_t position = done + index;

                // L'enveloppe : la force de la note au fil du temps. Elle monte très
                // vite, faiblit peu à peu, puis s'éteint.
                float envelope = strength;
                strength *= decay;
                if (position < attack)
                {
                    envelope *= static_cast<float>(position) / attack;
                }
                else if (total - position < release)
                {
                    envelope *= static_cast<float>(total - position) / release;
                }

                // L'onde, lue dans la table, entre deux points voisins.
                const uint32_t point = phase >> kFractionBits;
                const float between = (phase & ((1u << kFractionBits) - 1)) * kFraction;
                const float wave = wave_[point] + (wave_[point + 1] - wave_[point]) * between;
                phase += step;
                const auto value = static_cast<int16_t>(wave * envelope);
                block[index * 2] = value;       // gauche
                block[index * 2 + 1] = value;   // droite
            }

            speaker_->Write(block, frames);
            done += frames;
        }
    }

    void Melody::Run(void* self)
    {
        auto* melody = static_cast<Melody*>(self);
        while (true)
        {
            if (!melody->playing_.load())
            {
                vTaskDelay(pdMS_TO_TICKS(kIdleMs));
                continue;
            }

            // Arrêtée au milieu, la mélodie ne finit pas sa phrase.
            for (size_t i = 0; i < sizeof(kTune) / sizeof(Note) && melody->playing_.load(); i++)
            {
                melody->PlayNote(kTune[i].frequency, kTune[i].ms);
            }

            melody->PlayNote(kRest, kPauseMs);
        }
    }

} // namespace rond::audio

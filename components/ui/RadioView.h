// ============================================================================
// RadioView.h — L'écran de la radio, sous ses deux habillages
// ============================================================================
//   Anneau    : le volume est un anneau autour de l'écran, de la couleur de la
//               station ; au centre, des barres qui dansent et le nom.
//   Onde néon : une onde lumineuse traverse l'écran ; le volume est une réglette.
//
// Les deux montrent les mêmes commandes : station précédente et suivante,
// lecture ou pause, volume moins et plus.
//
// Comme pour le menu (MenuView), ces fonctions sont appelées par Screen, écran
// LVGL déjà verrouillé.
// ============================================================================
#pragma once

#include "Screen.h"

namespace rond::ui::radio {

    // Les polices dont l'écran a besoin (créées par Screen).
    struct Fonts
    {
        const void* small;    // 15, normale
        const void* strong;   // 15, grasse
        const void* title;    // 24, grasse
    };

    // Dessine l'écran entier.
    void Build(void* root, RadioSkin skin, const RadioInfo& info, const Fonts& fonts);

    // Met à jour ce qui change sans changer de station : le volume et l'état.
    void Update(const RadioInfo& info);

    // Fait danser les barres : level = la force du son, de 0 à 100.
    // À appeler régulièrement (dix fois par seconde).
    void SetLevel(int level);

    // Quel bouton se trouve sous le doigt ? false : aucun.
    bool HitTest(int x, int y, RadioAction& action);

    // L'écran va être effacé : oublier ses objets.
    void Stop();

} // namespace rond::ui::radio

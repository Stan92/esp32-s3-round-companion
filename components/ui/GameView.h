// ============================================================================
// GameView.h — Le jeu : le labyrinthe à bille
// ============================================================================
// Une bille roule du côté où l'on penche la carte. Le labyrinthe est fait
// d'anneaux, chacun percé d'une ouverture : il faut mener la bille du bord
// jusqu'au centre, sans tomber dans les trous. Cinq labyrinthes s'enchaînent ;
// le temps total est chronométré, le meilleur est retenu.
//
// Une bille qui roule doit être redessinée souvent : tout se passe donc dans la
// tâche de LVGL, grâce à un minuteur (≈ un System.Threading.Timer) qui, cinquante
// fois par seconde, lit le capteur, déplace la bille et la redessine. La boucle
// principale, qui ne tourne que dix fois par seconde, lit seulement où en est
// la partie (Read).
//
// Au premier lancement, le jeu demande de pencher la carte à droite puis vers
// soi : il apprend ainsi dans quel sens le capteur est monté.
// ============================================================================
#pragma once

#include "Motion.h"
#include "Screen.h"

namespace rond::ui::game {

    // Les polices dont l'écran a besoin (créées par Screen).
    struct Fonts
    {
        const void* small;    // 15, normale
        const void* strong;   // 15, grasse
        const void* text;     // 18, normale
        const void* title;    // 24, grasse
        const void* big;      // 56, grasse
    };

    // Affiche l'accueil du jeu et lance son minuteur.
    //   bestMs      : le meilleur temps connu, en millisecondes (0 = aucun) ;
    //   calibration : le sens du capteur appris lors d'une partie précédente (0 = inconnu).
    void Build(void* root, board::Motion& motion, int bestMs, int calibration, const Fonts& fonts);

    // Le doigt a touché l'écran en (x, y).
    void Click(int x, int y);

    // Où en est la partie (peut être appelée de n'importe quelle tâche).
    GameStatus Read();

    // L'écran va être effacé : arrêter le minuteur, oublier les objets.
    void Stop();

} // namespace rond::ui::game

// ============================================================================
// AlarmView.h — Les écrans du réveil
// ============================================================================
//   Liste     : un réveil par écran (heure, jours, son, interrupteur, « Modifier ») ;
//   Couronne  : l'heure se règle en tournant le doigt sur le bord de l'écran,
//               comme la couronne d'une montre ;
//   Options   : les jours et le son, puis « Enregistrer » ;
//   Sonnerie  : « Aube » : le ciel s'éclaire et le soleil se lève.
//
// Comme pour la radio (RadioView), ces fonctions sont appelées par Screen, écran
// LVGL déjà verrouillé.
// ============================================================================
#pragma once

#include "Screen.h"

namespace rond::ui::alarm {

    // Les polices dont les écrans ont besoin (créées par Screen).
    struct Fonts
    {
        const void* small;    // 15, normale
        const void* strong;   // 15, grasse
        const void* text;     // 18, normale
        const void* title;    // 24, grasse
        const void* big;      // 56, grasse
        const void* huge;     // 76, grasse
    };

    void BuildList(void* root, const AlarmInfo& info, const Fonts& fonts);
    void BuildCrown(void* root, int hour, int minute, const Fonts& fonts);
    void BuildOptions(void* root, const AlarmInfo& info, const Fonts& fonts);
    void BuildRinging(void* root, int hour, int minute, const std::string& line, const Fonts& fonts);

    // Sonnerie : où en est le lever du soleil, de 0 (nuit) à 1000 (jour levé).
    void SetDawn(int permille);

    // Ce qu'un appui a donné.
    enum class Hit
    {
        None,       // rien sous le doigt
        Consumed,   // traité par l'écran lui-même (la couronne, le choix heures / minutes)
        Action,     // un bouton : "action" dit lequel
    };
    Hit Click(int x, int y, AlarmAction& action);

    // Le doigt est posé en (x, y) : sur la couronne, il règle l'heure.
    void Drag(int x, int y);

    // Cet écran garde-t-il pour lui les glissements du doigt ? (la couronne, la sonnerie)
    bool OwnsGestures();

    // L'heure réglée sur la couronne. false si la couronne n'est pas à l'écran.
    bool ReadTime(int& hour, int& minute);

    // L'écran va être effacé : oublier ses objets.
    void Stop();

} // namespace rond::ui::alarm

// ============================================================================
// MenuView.h — Le menu « Carrousel »
// ============================================================================
// Six médaillons ronds sur une ligne. Celui du milieu est grand : c'est l'entrée
// choisie. Ses deux voisins sont petits et pâles, de chaque côté ; les autres
// attendent hors de l'écran. Changer d'entrée fait glisser toute la ligne.
//
// Les médaillons sont des images préparées sur le PC, rangées dans le même
// paquet que celles des cadrans (tools/faces/build_faces.py).
// ============================================================================
#pragma once

namespace rond::ui::menu {

    // Les deux fonctions s'appellent avec le verrou de LVGL déjà pris.

    // Les polices dont le menu a besoin (des lv_font_t*).
    struct Fonts
    {
        const void* title;    // le nom de l'entrée
        const void* big;      // la température, dans le médaillon de la Météo
        const void* medium;   // l'heure du réveil, dans le sien
        const void* small;    // les petites lignes
    };

    // Construit le menu dans "root" (un lv_obj_t*), l'entrée "selected" au milieu.
    void Build(void* root, int selected, const Fonts& fonts);

    // Amène l'entrée "selected" au milieu, en faisant glisser les médaillons.
    void Select(int selected);

    // Ce que montrent les médaillons « vivants ». Ces trois fonctions peuvent
    // être appelées menu fermé : le menu retient les valeurs pour plus tard.

    // L'heure de la prochaine sonnerie (« 07:00 », « sam 09:30 »). Vide : aucun
    // réveil armé.
    void SetAlarmText(const char* text);

    // La température et le risque de pluie. "known" à false : des tirets.
    void SetWeather(bool known, int temperature, int rainPercent);

    // La radio joue-t-elle ? Si oui, les barres de son médaillon bougent.
    void SetRadioPlaying(bool playing);

} // namespace rond::ui::menu

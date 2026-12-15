// ============================================================================
// WeatherScene.h — La scène météo animée, en haut de la page Météo
// ============================================================================
// Un petit paysage : un ciel, des collines, et selon le temps un soleil dont les
// rayons tournent, des nuages qui passent, de la pluie, de la neige, un éclair ou
// des bancs de brouillard. La nuit, le ciel s'assombrit et la lune apparaît, avec
// la forme qu'elle a ce soir-là.
//
// Tout est fait d'aplats de couleur que LVGL déplace, fait tourner ou rend plus
// ou moins transparents : pas d'image de fond, pas de vidéo. Les formes (nuage,
// lune, collines...) viennent de WeatherSprites.h, fabriqué sur le PC par
// tools/weather/build_sprites.py.
// ============================================================================
#pragma once

#include <cstdint>

#include "Screen.h"

namespace rond::ui {

    // Ce qu'il faut savoir pour dessiner la scène.
    struct SceneSpec
    {
        SceneSky sky = SceneSky::Clear;
        bool night = false;
        int moonPhase = 4;   // de 0 à 7 : 0 = nouvelle lune, 2 = premier quartier, 4 = pleine lune, 6 = dernier quartier
    };

    // La phase de la lune à un instant donné (secondes depuis le 1er janvier 1970,
    // UTC), de 0 à 7. Aucun réseau n'est nécessaire : la lune refait le même cycle
    // tous les 29,53 jours, il suffit de compter depuis une nouvelle lune connue.
    int MoonPhaseIndex(int64_t epochSeconds);

    namespace scene {

        inline constexpr int kWidth = 360;    // toute la largeur de l'écran
        inline constexpr int kHeight = 150;   // le haut de l'écran

        // Dessine la scène en haut de "parent" (un lv_obj_t*) et lance ses
        // animations. "groundColor" : la couleur de ce qui se trouve sous la scène ;
        // les collines de devant la prennent, et le paysage se fond dans la page.
        // À appeler avec le verrou de LVGL déjà pris. Supprimer les objets de
        // "parent" (lv_obj_clean) arrête tout.
        void Build(void* parent, const SceneSpec& spec, uint32_t groundColor);
    }

} // namespace rond::ui

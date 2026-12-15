// Fichier produit par tools/faces/build_faces.py : ne pas le modifier à la main.
// Il dit où se trouve chaque image dans faces.bin, et de quoi chaque cadran est fait.
#pragma once

#include "FaceEngine.h"

namespace rond::ui::assets {

    inline constexpr FaceSprite k_aurore_sprites[] = {
        {{1036800, 18, 95, true}, 180, 180, 9, 90, SpriteRole::Hour, 0},   // aurore_heures
        {{1043640, 16, 149, true}, 180, 180, 8, 144, SpriteRole::Minute, 0},   // aurore_minutes
        {{1053176, 24, 176, true}, 180, 180, 12, 164, SpriteRole::Second, 0},   // aurore_secondes
    };
    inline constexpr FaceText k_aurore_texts[] = {
        {180, 262, TextRole::DateShort, 0xFFFFFF},
    };
    inline constexpr FaceSpec k_aurore = {{0, 360, 360, false}, k_aurore_sprites, 3, k_aurore_texts, 1};

    inline constexpr FaceSprite k_atelier_sprites[] = {
        {{1070072, 14, 106, true}, 180, 180, 7, 88, SpriteRole::Hour, 0},   // atelier_heures
        {{1076008, 12, 156, true}, 180, 180, 6, 136, SpriteRole::Minute, 0},   // atelier_minutes
        {{1083496, 18, 193, true}, 180, 180, 9, 154, SpriteRole::Second, 0},   // atelier_secondes
    };
    inline constexpr FaceText k_atelier_texts[] = {
        {180, 252, TextRole::DateShort, 0x1B1A18},
    };
    inline constexpr FaceSpec k_atelier = {{259200, 360, 360, false}, k_atelier_sprites, 3, k_atelier_texts, 1};

    inline constexpr FaceSprite k_chrono_sprites[] = {
        {{1097392, 10, 42, true}, 108, 180, 5, 32, SpriteRole::Weekday, 0},   // chrono_petite
        {{1097392, 10, 42, true}, 252, 180, 5, 32, SpriteRole::Day24, 0},   // chrono_petite
        {{1097392, 10, 42, true}, 180, 252, 5, 32, SpriteRole::DateRing, 0},   // chrono_petite
        {{1099072, 18, 104, true}, 180, 180, 9, 86, SpriteRole::Hour, 0},   // chrono_heures
        {{1106560, 16, 158, true}, 180, 180, 8, 138, SpriteRole::Minute, 0},   // chrono_minutes
        {{1116672, 22, 188, true}, 180, 180, 11, 150, SpriteRole::Second, 0},   // chrono_secondes
    };
    inline constexpr FaceText k_chrono_texts[] = {
        {166, 108, TextRole::Temperature, 0xF2F4F7},
        {211, 108, TextRole::Rain, 0xF2F4F7},
    };
    inline constexpr FaceSpec k_chrono = {{518400, 360, 360, false}, k_chrono_sprites, 6, k_chrono_texts, 2};

    inline constexpr FaceSprite k_lune_sprites[] = {
        {{1133216, 42, 42, true}, 180, 112, 21, 21, SpriteRole::Moon, 0},   // lune_astre
        {{1140272, 8, 35, true}, 180, 252, 4, 26, SpriteRole::Second, 0},   // lune_petite
        {{1141392, 16, 108, true}, 180, 180, 8, 92, SpriteRole::Hour, 0},   // lune_heures
        {{1148304, 16, 162, true}, 180, 180, 8, 144, SpriteRole::Minute, 0},   // lune_minutes
    };
    inline constexpr FaceText k_lune_texts[] = {
        {283, 180, TextRole::DayNumber, 0x16130C},
    };
    inline constexpr FaceSpec k_lune = {{777600, 360, 360, false}, k_lune_sprites, 4, k_lune_texts, 1};

    // Les médaillons du menu, dans l'ordre de ses entrées.
    inline constexpr FaceImage k_menu[] = {
        {1158672, 160, 160, true},   // menu_montre
        {1261072, 160, 160, true},   // menu_meteo
        {1363472, 160, 160, true},   // menu_reveil
        {1465872, 160, 160, true},   // menu_radio
        {1568272, 160, 160, true},   // menu_reglages
        {1670672, 160, 160, true},   // menu_jeu
    };
    inline constexpr FaceImage k_menu_cover = {1773072, 154, 154, true};   // le fond d'un médaillon, sans dessin
    inline constexpr FaceImage k_menu_gear = {1867936, 96, 96, true};    // la roue dentée des Réglages, seule

} // namespace rond::ui::assets

// ============================================================================
// FaceEngine.h — Les cadrans faits d'images
// ============================================================================
// Les cadrans « riches » ne sont pas dessinés trait par trait : ils sont faits
// d'images préparées sur le PC (tools/faces/build_faces.py) et rangées dans le
// firmware :
//
//   - un FOND de 360 × 360 points, tout ce qui ne bouge pas ;
//   - des PIÈCES à fond transparent (roues, aiguilles, lune), posées sur le fond
//     et que l'on fait tourner autour de leur « pivot » ;
//   - quelques TEXTES (la date, la température), écrits par LVGL.
//
// Un cadran est donc une simple description (FaceSpec) : la même mécanique sert
// à tous. Les descriptions elles-mêmes sont dans FaceAssets.h, fichier produit
// par le script.
// ============================================================================
#pragma once

#include <cstdint>

#include "Screen.h"

namespace rond::ui {

    // Une image rangée dans le paquet faces.bin.
    struct FaceImage
    {
        uint32_t offset;    // position de son premier octet dans le paquet
        uint16_t width;
        uint16_t height;
        bool alpha;         // true : pièce transparente (4 octets par point) ; false : fond opaque (2 octets)
    };

    // Ce qui fait tourner une pièce.
    enum class SpriteRole
    {
        Fixed,      // ne tourne pas
        Gear,       // roue dentée : tourne sans arrêt, d'une dent par seconde
        Hour,       // aiguille des heures
        Minute,     // aiguille des minutes
        Second,     // aiguille des secondes
        Weekday,    // petite aiguille : jour de la semaine (lundi en haut)
        Day24,      // petite aiguille : un tour en 24 heures
        DateRing,   // petite aiguille : jour du mois, sur 31
        Moon,       // la lune, dans sa fenêtre ronde, avec son ombre
    };

    struct FaceSprite
    {
        FaceImage image;
        int16_t x;          // où se pose le pivot sur le cadran
        int16_t y;
        int16_t pivotX;     // où est le pivot dans l'image
        int16_t pivotY;
        SpriteRole role;
        int16_t param;      // pour une roue : son nombre de dents ; négatif = sens inverse
    };

    // Ce qu'un texte affiche.
    enum class TextRole
    {
        Temperature,   // la température (pas encore connue : « --° »)
        Rain,          // le risque de pluie (pas encore connu : « --% »)
        DateShort,     // « mar. 15 »
        DayNumber,     // « 15 »
    };

    struct FaceText
    {
        int16_t x;          // le centre du texte
        int16_t y;
        TextRole role;
        uint32_t color;
    };

    struct FaceSpec
    {
        FaceImage background;
        const FaceSprite* sprites;   // dans l'ordre : la dernière est dessinée par-dessus les autres
        int spriteCount;
        const FaceText* texts;
        int textCount;
    };

    // Les trois fonctions s'appellent avec le verrou de LVGL déjà pris.
    namespace faces {

        // Construit le cadran dans "root" (un lv_obj_t*) ; "font" (un lv_font_t*) sert aux textes.
        void Build(void* root, const FaceSpec& spec, const void* font);

        // Met aiguilles et textes à l'heure donnée.
        void Apply(const WatchTime& time);

        // À appeler avant d'effacer l'écran : arrête le mouvement des roues.
        void Stop();

        // La météo que les cadrans affichent (température, risque de pluie). Tant
        // qu'elle n'est pas connue, ils montrent « --° » et « --% ».
        void SetWeather(bool known, int temperature, int rainPercent);

        // L'adresse des points d'une image du paquet (pour qui veut l'afficher lui-même).
        const uint8_t* ImageData(const FaceImage& image);
    }

} // namespace rond::ui

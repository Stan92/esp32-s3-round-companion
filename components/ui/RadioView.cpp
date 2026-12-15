// ============================================================================
// RadioView.cpp — L'écran de la radio, sous ses deux habillages (voir RadioView.h)
// ============================================================================
#include "RadioView.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "lvgl.h"

namespace rond::ui::radio {

    namespace {

        constexpr int kMaxBars = 25;

        // Un bouton rond : son centre, son rayon, et ce qu'il commande.
        struct Zone
        {
            int x;
            int y;
            int radius;
            RadioAction action;
        };

        // Les couleurs de l'habillage Anneau : une par station, à tour de rôle.
        constexpr uint32_t kStationColors[] = {0xFF6B6B, 0xFFD23F, 0xFF7AC8, 0xB79CFF,
                                               0x7FD1FF, 0x9BE3A8, 0xFF9A76, 0xFFC857};

        // --- Anneau ---------------------------------------------------------------
        constexpr uint32_t kRingBackground = 0x05070B;
        constexpr uint32_t kRingTrack = 0x161D29;
        constexpr uint32_t kRingButton = 0x141A24;
        constexpr uint32_t kRingText = 0xF4F8FD;
        constexpr uint32_t kRingMuted = 0x9FB0BD;
        constexpr Zone kRingZones[] = {
            {46, 180, 22, RadioAction::Previous}, {314, 180, 22, RadioAction::Next},
            {180, 236, 32, RadioAction::Toggle},  {102, 284, 22, RadioAction::VolumeDown},
            {258, 284, 22, RadioAction::VolumeUp},
        };

        // --- Onde néon ------------------------------------------------------------
        constexpr uint32_t kWaveTop = 0x141C3D;
        constexpr uint32_t kWaveBottom = 0x05060F;
        constexpr uint32_t kWaveButton = 0x121A33;
        constexpr uint32_t kWaveTrack = 0x243466;
        constexpr uint32_t kWaveText = 0xEAF2FF;
        constexpr uint32_t kWaveMuted = 0x8FA3D6;
        constexpr uint32_t kNeonCyan = 0x22E3FF;
        constexpr uint32_t kNeonViolet = 0x8A7DFF;
        constexpr uint32_t kNeonPink = 0xFF4FD8;
        constexpr int kWaveVolumeLeft = 126;    // la réglette du volume
        constexpr int kWaveVolumeWidth = 108;
        constexpr Zone kWaveZones[] = {
            {98, 248, 22, RadioAction::Previous},   {262, 248, 22, RadioAction::Next},
            {180, 248, 32, RadioAction::Toggle},    {97, 307, 19, RadioAction::VolumeDown},
            {263, 307, 19, RadioAction::VolumeUp},
        };

        // Le doigt est moins précis qu'une souris : chaque bouton répond un peu au-delà de son bord.
        constexpr int kTouchMargin = 12;

        // Les objets de l'écran affiché, pour pouvoir les modifier ensuite.
        // Un seul écran radio existe à la fois : une variable suffit (≈ champs static en C#).
        struct Parts
        {
            bool built = false;
            RadioSkin skin = RadioSkin::Ring;
            int index = 0;
            int count = 1;
            lv_obj_t* arc = nullptr;           // Anneau : l'anneau du volume
            lv_obj_t* volumeLabel = nullptr;   // Anneau : « 60 % »
            lv_obj_t* volumeFill = nullptr;    // Onde : la partie pleine de la réglette
            lv_obj_t* volumeKnob = nullptr;    // Onde : son curseur
            lv_obj_t* statusDot = nullptr;
            lv_obj_t* statusLabel = nullptr;
            lv_obj_t* playGlyph = nullptr;
            lv_obj_t* bars[kMaxBars] = {};
            float heights[kMaxBars] = {};      // la hauteur affichée de chaque barre
            int barCount = 0;
            unsigned phase = 0;                // avance à chaque SetLevel : fait varier les barres
        };
        Parts parts;

        // Un rectangle nu : ni bordure ni marge, et le doigt passe au travers (les
        // appuis sont traités par Screen, d'après leur position).
        lv_obj_t* Box(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color, int radius)
        {
            lv_obj_t* box = lv_obj_create(parent);
            lv_obj_remove_style_all(box);
            lv_obj_set_pos(box, x, y);
            lv_obj_set_size(box, width, height);
            lv_obj_set_style_radius(box, radius, 0);
            lv_obj_set_style_bg_color(box, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
            lv_obj_set_clickable(box, false);
            lv_obj_set_scrollable(box, false);
            return box;
        }

        // Un disque, donné par son centre.
        lv_obj_t* Disc(lv_obj_t* parent, int centerX, int centerY, int diameter, uint32_t color)
        {
            return Box(parent, centerX - diameter / 2, centerY - diameter / 2, diameter, diameter, color, LV_RADIUS_CIRCLE);
        }

        // Un pictogramme au milieu d'un disque. Les symboles (flèches, lecture, plus,
        // moins) font partie de la police Montserrat fournie avec LVGL.
        lv_obj_t* Glyph(lv_obj_t* disc, const char* symbol, uint32_t color)
        {
            lv_obj_t* glyph = lv_label_create(disc);
            lv_obj_set_style_text_font(glyph, &lv_font_montserrat_28, 0);
            lv_obj_set_style_text_color(glyph, lv_color_hex(color), 0);
            lv_label_set_text(glyph, symbol);
            lv_obj_center(glyph);
            return glyph;
        }

        // Un texte d'une ligne, centré sur (centerX, y) ; trop long, il finit par « ... ».
        lv_obj_t* Text(lv_obj_t* parent, const char* text, const void* font, uint32_t color, int centerX, int y, int width)
        {
            lv_obj_t* label = lv_label_create(parent);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
            lv_obj_set_width(label, width);
            lv_obj_set_height(label, lv_font_get_line_height(static_cast<const lv_font_t*>(font)));
            lv_label_set_text(label, text);
            lv_obj_set_pos(label, centerX - width / 2, y);
            return label;
        }

        // La ligne d'état : une pastille de couleur et un texte, centrés en haut de l'écran.
        void StatusLine(lv_obj_t* root, const Fonts& fonts, int y, uint32_t textColor, bool pill)
        {
            // Un conteneur « flex » range ses enfants en ligne et prend leur taille
            // (≈ un StackPanel horizontal en WPF).
            lv_obj_t* line = lv_obj_create(root);
            lv_obj_remove_style_all(line);
            lv_obj_set_size(line, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(line, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(line, 7, 0);
            lv_obj_set_clickable(line, false);
            lv_obj_set_scrollable(line, false);
            if (pill)
            {
                lv_obj_set_style_bg_color(line, lv_color_hex(0x10151D), 0);
                lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
                lv_obj_set_style_radius(line, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_pad_hor(line, 12, 0);
                lv_obj_set_style_pad_ver(line, 3, 0);
            }

            lv_obj_align(line, LV_ALIGN_TOP_MID, 0, y);

            parts.statusDot = Box(line, 0, 0, 8, 8, 0x5A6472, LV_RADIUS_CIRCLE);
            parts.statusLabel = lv_label_create(line);
            lv_obj_set_style_text_font(parts.statusLabel, static_cast<const lv_font_t*>(fonts.strong), 0);
            lv_obj_set_style_text_color(parts.statusLabel, lv_color_hex(textColor), 0);
        }

        // Une couleur entre deux autres : share = 0 donne "from", 255 donne "to".
        lv_color_t Blend(uint32_t from, uint32_t to, int share)
        {
            return lv_color_mix(lv_color_hex(to), lv_color_hex(from), static_cast<uint8_t>(std::clamp(share, 0, 255)));
        }

        // Donne sa hauteur à une barre. Anneau : les barres sont posées sur une
        // ligne ; Onde : elles sont centrées sur l'axe.
        void PlaceBar(int index, int height)
        {
            lv_obj_t* bar = parts.bars[index];
            if (parts.skin == RadioSkin::Ring)
            {
                lv_obj_set_size(bar, 10, height);
                lv_obj_set_y(bar, 120 - height);
            }
            else
            {
                lv_obj_set_size(bar, 6, height);
                lv_obj_set_y(bar, 162 - height / 2);
            }
        }

        // -------------------------------------------------------------------------
        // Habillage 1 : Anneau
        // -------------------------------------------------------------------------
        void BuildRing(lv_obj_t* root, const RadioInfo& info, const Fonts& fonts)
        {
            const uint32_t color = kStationColors[info.index % (sizeof(kStationColors) / sizeof(kStationColors[0]))];

            // Le fond : presque noir, avec un soupçon de la couleur de la station.
            lv_obj_t* back = Box(root, 0, 0, 360, 360, kRingBackground, 0);
            lv_obj_set_style_bg_color(back, Blend(kRingBackground, color, 26), 0);

            // L'anneau du volume : trois quarts de tour, ouvert en bas. LVGL compte
            // les angles depuis « 3 heures », dans le sens des aiguilles : de 135° à 45°.
            lv_obj_t* arc = lv_arc_create(root);
            lv_obj_remove_style_all(arc);
            lv_obj_set_size(arc, 342, 342);
            lv_obj_center(arc);
            lv_arc_set_bg_angles(arc, 135, 45);
            lv_arc_set_range(arc, 0, 100);
            lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
            lv_obj_set_style_arc_color(arc, lv_color_hex(kRingTrack), LV_PART_MAIN);
            lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
            lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
            lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
            lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
            lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
            lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
            lv_obj_set_clickable(arc, false);
            parts.arc = arc;

            StatusLine(root, fonts, 36, 0xC9D3E0, true);

            // Sept barres, posées sur une ligne à y = 120.
            parts.barCount = 7;
            for (int i = 0; i < parts.barCount; i++)
            {
                parts.bars[i] = Box(root, 124 + i * 17, 116, 10, 4, color, 4);
                parts.heights[i] = 4;
            }

            Text(root, info.name.c_str(), fonts.title, kRingText, 180, 128, 216);

            char text[24];
            snprintf(text, sizeof(text), "%d / %d", info.index + 1, info.count);
            Text(root, text, fonts.small, kRingMuted, 180, 164, 120);

            Glyph(Disc(root, 46, 180, 44, kRingButton), LV_SYMBOL_LEFT, kRingText);
            Glyph(Disc(root, 314, 180, 44, kRingButton), LV_SYMBOL_RIGHT, kRingText);
            parts.playGlyph = Glyph(Disc(root, 180, 236, 64, color), LV_SYMBOL_PAUSE, kRingBackground);
            Glyph(Disc(root, 102, 284, 44, kRingButton), LV_SYMBOL_MINUS, kRingText);
            Glyph(Disc(root, 258, 284, 44, kRingButton), LV_SYMBOL_PLUS, kRingText);

            Text(root, "VOLUME", fonts.small, kRingMuted, 180, 284, 100);
            parts.volumeLabel = Text(root, "", fonts.strong, kRingText, 180, 304, 100);
        }

        // -------------------------------------------------------------------------
        // Habillage 2 : Onde néon
        // -------------------------------------------------------------------------
        void BuildWave(lv_obj_t* root, const RadioInfo& info, const Fonts& fonts)
        {
            // Le fond : un dégradé bleu nuit, plus clair en haut.
            lv_obj_t* back = Box(root, 0, 0, 360, 360, kWaveTop, 0);
            lv_obj_set_style_bg_grad_color(back, lv_color_hex(kWaveBottom), 0);
            lv_obj_set_style_bg_grad_dir(back, LV_GRAD_DIR_VER, 0);

            StatusLine(root, fonts, 32, kWaveMuted, false);

            // Le nom de la station au milieu ; celui d'avant et celui d'après se
            // devinent sur les bords, coupés par le rond de l'écran.
            Text(root, info.name.c_str(), fonts.title, kWaveText, 180, 66, 196);
            if (info.count > 1)
            {
                lv_obj_t* previous = Text(root, info.previous.c_str(), fonts.small, kWaveMuted, 30, 74, 110);
                lv_obj_t* next = Text(root, info.next.c_str(), fonts.small, kWaveMuted, 330, 74, 110);
                lv_label_set_long_mode(previous, LV_LABEL_LONG_CLIP);
                lv_label_set_long_mode(next, LV_LABEL_LONG_CLIP);
                lv_obj_set_style_text_align(previous, LV_TEXT_ALIGN_RIGHT, 0);
                lv_obj_set_style_text_align(next, LV_TEXT_ALIGN_LEFT, 0);
                lv_obj_set_style_text_opa(previous, LV_OPA_60, 0);
                lv_obj_set_style_text_opa(next, LV_OPA_60, 0);
            }

            // L'axe de l'onde, puis ses 25 barres : du cyan au rose en passant par le violet.
            Box(root, 20, 161, 320, 2, kWaveTrack, 0);
            parts.barCount = kMaxBars;
            for (int i = 0; i < parts.barCount; i++)
            {
                parts.bars[i] = Box(root, 27 + i * 25 / 2, 159, 6, 6, kNeonViolet, 3);
                const lv_color_t tint = i < 12 ? Blend(kNeonCyan, kNeonViolet, i * 255 / 12)
                                               : Blend(kNeonViolet, kNeonPink, (i - 12) * 255 / 12);
                lv_obj_set_style_bg_color(parts.bars[i], tint, 0);
                parts.heights[i] = 6;
            }

            Glyph(Disc(root, 98, 248, 44, kWaveButton), LV_SYMBOL_LEFT, kWaveText);
            Glyph(Disc(root, 262, 248, 44, kWaveButton), LV_SYMBOL_RIGHT, kWaveText);

            // Le bouton de lecture : un dégradé néon.
            lv_obj_t* play = Disc(root, 180, 248, 64, kNeonCyan);
            lv_obj_set_style_bg_grad_color(play, lv_color_hex(kNeonPink), 0);
            lv_obj_set_style_bg_grad_dir(play, LV_GRAD_DIR_HOR, 0);
            parts.playGlyph = Glyph(play, LV_SYMBOL_PAUSE, kWaveBottom);

            // Le volume : moins, une réglette, plus.
            Glyph(Disc(root, 97, 307, 38, kWaveButton), LV_SYMBOL_MINUS, kWaveText);
            Glyph(Disc(root, 263, 307, 38, kWaveButton), LV_SYMBOL_PLUS, kWaveText);
            Box(root, kWaveVolumeLeft, 304, kWaveVolumeWidth, 6, kWaveTrack, 3);
            parts.volumeFill = Box(root, kWaveVolumeLeft, 304, 1, 6, kNeonCyan, 3);
            parts.volumeKnob = Disc(root, kWaveVolumeLeft, 307, 16, kWaveText);
        }

        // Le texte de l'état, en capitales (elles se lisent mieux en petit).
        const char* StatusText(RadioStatus status)
        {
            switch (status)
            {
                case RadioStatus::Connecting: return "CONNEXION";
                case RadioStatus::Buffering:  return "CHARGEMENT";
                case RadioStatus::Playing:    return "EN DIRECT";
                case RadioStatus::Error:      return "PAS DE RÉPONSE";
                default:                      return "EN PAUSE";
            }
        }
    }

    void Build(void* root, RadioSkin skin, const RadioInfo& info, const Fonts& fonts)
    {
        parts = Parts{};   // tout remettre à zéro
        parts.skin = skin;
        parts.index = info.index;
        parts.count = info.count;

        auto* screen = static_cast<lv_obj_t*>(root);
        if (skin == RadioSkin::Ring)
        {
            BuildRing(screen, info, fonts);
        }
        else
        {
            BuildWave(screen, info, fonts);
        }

        parts.built = true;
        Update(info);
    }

    void Update(const RadioInfo& info)
    {
        if (!parts.built)
        {
            return;
        }

        // --- L'état : texte, pastille, et pictogramme du bouton central ---------
        const bool paused = info.status == RadioStatus::Paused;
        const uint32_t dot = info.status == RadioStatus::Playing ? 0xFF4D4D
                           : info.status == RadioStatus::Error ? 0xFF8A7A
                           : paused ? 0x5A6472 : 0xFFC857;
        lv_obj_set_style_bg_color(parts.statusDot, lv_color_hex(dot), 0);

        char text[48];
        if (parts.skin == RadioSkin::Wave)
        {
            // L'Onde n'a pas d'autre place pour « 2 / 5 » : il suit l'état.
            snprintf(text, sizeof(text), "%s  ·  %d / %d", StatusText(info.status), parts.index + 1, parts.count);
        }
        else
        {
            snprintf(text, sizeof(text), "%s", StatusText(info.status));
        }

        lv_label_set_text(parts.statusLabel, text);
        lv_label_set_text(parts.playGlyph, paused ? LV_SYMBOL_PLAY : LV_SYMBOL_PAUSE);

        // --- Le volume -----------------------------------------------------------
        const int volume = std::clamp(info.volume, 0, 100);
        if (parts.skin == RadioSkin::Ring)
        {
            lv_arc_set_value(parts.arc, volume);
            snprintf(text, sizeof(text), "%d %%", volume);
            lv_label_set_text(parts.volumeLabel, text);
        }
        else
        {
            const int width = kWaveVolumeWidth * volume / 100;
            lv_obj_set_width(parts.volumeFill, std::max(1, width));
            lv_obj_set_x(parts.volumeKnob, kWaveVolumeLeft + width - 8);
        }
    }

    void SetLevel(int level)
    {
        if (!parts.built)
        {
            return;
        }

        parts.phase++;
        const float strength = std::pow(std::clamp(level, 0, 100) / 100.0f, 0.7f);
        const float lowest = parts.skin == RadioSkin::Ring ? 4.0f : 6.0f;
        const float highest = parts.skin == RadioSkin::Ring ? 44.0f : 92.0f;

        for (int i = 0; i < parts.barCount; i++)
        {
            // Un nombre « au hasard » entre 0 et 1, différent pour chaque barre et à
            // chaque passage : c'est lui qui fait danser les barres.
            unsigned mixed = (parts.phase * 2654435761u) ^ (static_cast<unsigned>(i) * 40503u + 12345u);
            mixed ^= mixed >> 13;
            mixed *= 1274126177u;
            const float random = ((mixed >> 8) & 0xFFFF) / 65535.0f;

            // L'Onde est renflée au milieu et s'éteint aux deux bouts.
            const float envelope = parts.skin == RadioSkin::Wave
                                       ? std::sin(3.14159f * (i + 0.5f) / parts.barCount)
                                       : 1.0f;
            const float target = lowest + (highest - lowest) * strength * envelope * (0.3f + 0.7f * random);

            // Aller à mi-chemin de la cible : le mouvement est plus doux.
            parts.heights[i] += (target - parts.heights[i]) * 0.5f;
            PlaceBar(i, static_cast<int>(parts.heights[i] + 0.5f));
        }
    }

    bool HitTest(int x, int y, RadioAction& action)
    {
        if (!parts.built)
        {
            return false;
        }

        const Zone* zones = parts.skin == RadioSkin::Ring ? kRingZones : kWaveZones;
        const int count = parts.skin == RadioSkin::Ring ? sizeof(kRingZones) / sizeof(Zone) : sizeof(kWaveZones) / sizeof(Zone);
        for (int i = 0; i < count; i++)
        {
            const int dx = x - zones[i].x;
            const int dy = y - zones[i].y;
            const int reach = zones[i].radius + kTouchMargin;
            if (dx * dx + dy * dy <= reach * reach)
            {
                action = zones[i].action;
                return true;
            }
        }

        return false;
    }

    void Stop()
    {
        parts.built = false;   // les objets vont disparaître : ne plus y toucher
    }

} // namespace rond::ui::radio

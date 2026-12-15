// ============================================================================
// AlarmView.cpp — Les écrans du réveil (voir AlarmView.h)
// ============================================================================
#include "AlarmView.h"

#include <cmath>
#include <cstdio>

#include "lvgl.h"

namespace rond::ui::alarm {

    namespace {

        // --- Couleurs -----------------------------------------------------------
        constexpr uint32_t kBackground = 0x05070B;
        constexpr uint32_t kButton = 0x141A24;
        constexpr uint32_t kTag = 0x10151D;
        constexpr uint32_t kTrack = 0x161D29;
        constexpr uint32_t kOff = 0x2A3444;
        constexpr uint32_t kText = 0xF4F8FD;
        constexpr uint32_t kMuted = 0x9FB0BD;
        constexpr uint32_t kDim = 0x5A6472;
        constexpr uint32_t kAmber = 0xFFC857;
        constexpr uint32_t kSun = 0xFFD682;

        // --- La couronne ----------------------------------------------------------
        constexpr int kCenter = 180;
        constexpr int kCrownSize = 324;          // diamètre de l'anneau
        constexpr int kCrownWidth = 6;           // son épaisseur
        constexpr int kCrownRadius = (kCrownSize - kCrownWidth) / 2;   // le milieu du trait
        constexpr int kCrownReach = 110;         // plus loin du centre que cela, le doigt est « sur la couronne »
        constexpr int kKnobSize = 26;
        constexpr float kPi = 3.14159265f;

        // --- L'aube -----------------------------------------------------------------
        constexpr int kSunLow = 280;    // le centre du soleil, caché derrière la colline…
        constexpr int kSunHigh = 180;   // …puis levé
        constexpr int kSunSize = 68;

        // Le doigt est moins précis qu'une souris : chaque bouton répond un peu au-delà de son bord.
        constexpr int kTouchMargin = 8;

        enum class Page
        {
            None,
            List,
            Crown,
            Options,
            Ringing,
        };

        // Un bouton : son rectangle et ce qu'il commande.
        struct Zone
        {
            int x;
            int y;
            int width;
            int height;
            AlarmAction action;
        };

        constexpr Zone kListZones[] = {{95, 200, 170, 44, AlarmAction::Toggle}, {105, 258, 150, 46, AlarmAction::Edit}};
        constexpr Zone kOptionsZones[] = {{66, 78, 228, 58, AlarmAction::Days},
                                          {66, 146, 228, 58, AlarmAction::Sound},
                                          {95, 262, 170, 46, AlarmAction::Save}};
        constexpr Zone kRingingZones[] = {{85, 244, 190, 46, AlarmAction::Snooze}, {115, 298, 130, 40, AlarmAction::Stop}};

        // Les zones de la couronne, traitées ici même.
        constexpr Zone kCrownHours = {94, 122, 84, 70, AlarmAction::TimeDone};
        constexpr Zone kCrownMinutes = {182, 122, 84, 70, AlarmAction::TimeDone};
        constexpr Zone kCrownButton = {120, 214, 120, 44, AlarmAction::TimeDone};

        // Les objets de l'écran affiché. Un seul écran du réveil existe à la fois :
        // une variable suffit (≈ des champs static en C#).
        struct Parts
        {
            Page page = Page::None;

            // La couronne.
            int hour = 7;
            int minute = 0;
            bool hours = true;                 // true : on règle les heures ; false : les minutes
            lv_obj_t* arc = nullptr;
            lv_obj_t* knob = nullptr;
            lv_obj_t* caption = nullptr;
            lv_obj_t* hourLabel = nullptr;
            lv_obj_t* minuteLabel = nullptr;
            lv_obj_t* buttonLabel = nullptr;
            lv_obj_t* marks[4] = {};           // les repères : 0, 6, 12, 18 ou 0, 15, 30, 45

            // L'aube.
            lv_obj_t* sky = nullptr;
            lv_obj_t* sun = nullptr;
            lv_obj_t* glowWide = nullptr;
            lv_obj_t* glowNear = nullptr;
            int sunY = -1;                     // la hauteur affichée (-1 : aucune)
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

        // Un texte centré sur centerX, son haut en y. "wrap" : passer à la ligne s'il est trop long.
        lv_obj_t* Text(lv_obj_t* parent, const char* text, const void* font, uint32_t color, int centerX, int y, int width,
                       bool wrap = false)
        {
            lv_obj_t* label = lv_label_create(parent);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(label, width);
            if (wrap)
            {
                lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
            }
            else
            {
                lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
                lv_obj_set_height(label, lv_font_get_line_height(static_cast<const lv_font_t*>(font)));
            }

            lv_label_set_text(label, text);
            lv_obj_set_pos(label, centerX - width / 2, y);
            return label;
        }

        // Un bouton en forme de pilule, son texte au milieu. Rend le texte.
        lv_obj_t* Pill(lv_obj_t* parent, const Zone& zone, uint32_t color, const char* text, const void* font, uint32_t textColor)
        {
            lv_obj_t* box = Box(parent, zone.x, zone.y, zone.width, zone.height, color, zone.height / 2);
            lv_obj_t* label = lv_label_create(box);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(textColor), 0);
            lv_label_set_text(label, text);
            lv_obj_center(label);
            return label;
        }

        // La petite étiquette du haut : « RÉVEIL 1 / 3 ».
        void Tag(lv_obj_t* parent, const char* text, int y, const Fonts& fonts)
        {
            const Zone zone = {100, y, 160, 26, AlarmAction::Toggle};
            Pill(parent, zone, kTag, text, fonts.strong, 0xC9D3E0);
        }

        bool Inside(const Zone& zone, int x, int y)
        {
            return x >= zone.x - kTouchMargin && x < zone.x + zone.width + kTouchMargin && y >= zone.y - kTouchMargin &&
                   y < zone.y + zone.height + kTouchMargin;
        }

        bool Find(const Zone* zones, int count, int x, int y, AlarmAction& action)
        {
            for (int i = 0; i < count; i++)
            {
                if (Inside(zones[i], x, y))
                {
                    action = zones[i].action;
                    return true;
                }
            }

            return false;
        }

        // Le fond commun : noir, avec une lueur ambrée en haut.
        void Background(lv_obj_t* root)
        {
            Box(root, 0, 0, 360, 360, kBackground, 0);
            lv_obj_t* glow = Disc(root, kCenter, 130, 300, kAmber);
            lv_obj_set_style_bg_opa(glow, LV_OPA_10, 0);
        }

        // Met la couronne en accord avec parts.hour, parts.minute et parts.hours.
        void RefreshCrown()
        {
            const int count = parts.hours ? 24 : 60;
            const int value = parts.hours ? parts.hour : parts.minute;

            char text[8];
            snprintf(text, sizeof(text), "%02d", parts.hour);
            lv_label_set_text(parts.hourLabel, text);
            snprintf(text, sizeof(text), "%02d", parts.minute);
            lv_label_set_text(parts.minuteLabel, text);

            // Ce qu'on règle est en ambre.
            lv_obj_set_style_text_color(parts.hourLabel, lv_color_hex(parts.hours ? kAmber : kText), 0);
            lv_obj_set_style_text_color(parts.minuteLabel, lv_color_hex(parts.hours ? kText : kAmber), 0);
            lv_label_set_text(parts.caption, parts.hours ? "TOURNE POUR LES HEURES" : "TOURNE POUR LES MINUTES");
            lv_label_set_text(parts.buttonLabel, parts.hours ? "Minutes" : "OK");

            static const char* const kHourMarks[4] = {"0", "6", "12", "18"};
            static const char* const kMinuteMarks[4] = {"0", "15", "30", "45"};
            for (int i = 0; i < 4; i++)
            {
                lv_label_set_text(parts.marks[i], parts.hours ? kHourMarks[i] : kMinuteMarks[i]);
            }

            // L'arc part du haut et va jusqu'à la valeur ; le bouton rond est au bout.
            lv_arc_set_range(parts.arc, 0, count);
            lv_arc_set_value(parts.arc, value);
            const float angle = 2.0f * kPi * value / count;   // 0 = en haut, dans le sens des aiguilles
            const int x = kCenter + static_cast<int>(std::lround(kCrownRadius * std::sin(angle)));
            const int y = kCenter - static_cast<int>(std::lround(kCrownRadius * std::cos(angle)));
            lv_obj_set_pos(parts.knob, x - kKnobSize / 2, y - kKnobSize / 2);
        }

        // Un mélange de deux couleurs : amount = 0 donne "from", 1000 donne "to".
        lv_color_t Mix(uint32_t from, uint32_t to, int amount)
        {
            const auto channel = [&](int shift) {
                const int a = (from >> shift) & 0xFF;
                const int b = (to >> shift) & 0xFF;
                return static_cast<uint8_t>(a + (b - a) * amount / 1000);
            };
            return lv_color_make(channel(16), channel(8), channel(0));
        }
    }

    // =============================================================================
    // La liste : un réveil par écran
    // =============================================================================
    void BuildList(void* rootPointer, const AlarmInfo& info, const Fonts& fonts)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        parts = Parts{};
        Background(root);

        char text[32];
        snprintf(text, sizeof(text), "RÉVEIL %d / %d", info.index + 1, info.count);
        Tag(root, text, 38, fonts);

        // L'heure, en grand ; grisée si le réveil est coupé.
        snprintf(text, sizeof(text), "%02d:%02d", info.hour, info.minute);
        Text(root, text, fonts.huge, info.enabled ? kText : kDim, kCenter, 68, 250);
        Text(root, (info.days + "  ·  " + info.sound).c_str(), fonts.text, kMuted, kCenter, 164, 250);

        // L'interrupteur : une piste, un bouton rond à gauche (coupé) ou à droite (activé).
        Box(root, 104, 206, 58, 32, info.enabled ? kAmber : kOff, 16);
        Disc(root, info.enabled ? 146 : 120, 222, 24, kText);
        Text(root, info.enabled ? "Activé" : "Coupé", fonts.text, info.enabled ? kText : kMuted, 214, 211, 84);

        Pill(root, kListZones[1], kButton, "Modifier", fonts.text, kText);

        // Trois points : où l'on est parmi les réveils.
        for (int i = 0; i < info.count; i++)
        {
            Disc(root, kCenter + (i * 2 - (info.count - 1)) * 8, 326, 8, i == info.index ? kAmber : kOff);
        }

        parts.page = Page::List;
    }

    // =============================================================================
    // La couronne : régler l'heure en tournant le doigt
    // =============================================================================
    void BuildCrown(void* rootPointer, int hour, int minute, const Fonts& fonts)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        parts = Parts{};
        parts.hour = hour;
        parts.minute = minute;
        Background(root);

        // L'anneau : un tour complet. LVGL compte les angles depuis « 3 heures » ;
        // la rotation de 270° met le départ en haut, comme sur une montre.
        lv_obj_t* arc = lv_arc_create(root);
        lv_obj_remove_style_all(arc);
        lv_obj_set_size(arc, kCrownSize, kCrownSize);
        lv_obj_center(arc);
        lv_arc_set_rotation(arc, 270);
        lv_arc_set_bg_angles(arc, 0, 360);
        lv_obj_set_style_arc_width(arc, kCrownWidth, LV_PART_MAIN);
        lv_obj_set_style_arc_color(arc, lv_color_hex(kTrack), LV_PART_MAIN);
        lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_arc_width(arc, kCrownWidth, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(arc, lv_color_hex(kAmber), LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
        lv_obj_set_clickable(arc, false);
        parts.arc = arc;

        // Quatre repères, juste à l'intérieur de l'anneau : haut, droite, bas, gauche.
        constexpr int kMarkRadius = 132;
        const int markX[4] = {kCenter, kCenter + kMarkRadius, kCenter, kCenter - kMarkRadius};
        const int markY[4] = {kCenter - kMarkRadius, kCenter, kCenter + kMarkRadius, kCenter};
        for (int i = 0; i < 4; i++)
        {
            parts.marks[i] = Text(root, "", fonts.small, kMuted, markX[i], markY[i] - 9, 30);   // 9 : la demi-hauteur du texte
        }

        parts.caption = Text(root, "", fonts.strong, kMuted, kCenter, 96, 240);

        // L'heure : deux nombres séparés, pour colorer celui qu'on règle.
        parts.hourLabel = Text(root, "", fonts.big, kText, 136, 122, 84);
        Text(root, ":", fonts.big, kDim, kCenter, 118, 20);
        parts.minuteLabel = Text(root, "", fonts.big, kText, 224, 122, 84);

        parts.buttonLabel = Pill(root, kCrownButton, kAmber, "", fonts.text, kBackground);
        parts.knob = Disc(root, kCenter, kCenter - kCrownRadius, kKnobSize, kAmber);

        parts.page = Page::Crown;
        RefreshCrown();
    }

    // =============================================================================
    // Les options : jours et son
    // =============================================================================
    void BuildOptions(void* rootPointer, const AlarmInfo& info, const Fonts& fonts)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        parts = Parts{};
        Background(root);

        char text[32];
        snprintf(text, sizeof(text), "RÉVEIL DE %02d:%02d", info.hour, info.minute);
        Tag(root, text, 36, fonts);

        // Deux grandes touches : un appui passe au choix suivant.
        const Zone& days = kOptionsZones[0];
        Box(root, days.x, days.y, days.width, days.height, kButton, 16);
        Text(root, "JOURS", fonts.strong, kMuted, kCenter, days.y + 5, 200);
        Text(root, info.days.c_str(), fonts.title, kText, kCenter, days.y + 24, 210);

        const Zone& sound = kOptionsZones[1];
        Box(root, sound.x, sound.y, sound.width, sound.height, kButton, 16);
        Text(root, "SON", fonts.strong, kMuted, kCenter, sound.y + 5, 200);
        Text(root, info.sound.c_str(), fonts.title, kText, kCenter, sound.y + 24, 210);

        Text(root, info.hint.c_str(), fonts.small, kMuted, kCenter, 212, 230, true);
        Pill(root, kOptionsZones[2], kAmber, "Enregistrer", fonts.text, kBackground);

        parts.page = Page::Options;
    }

    // =============================================================================
    // La sonnerie : l'aube
    // =============================================================================
    void BuildRinging(void* rootPointer, int hour, int minute, const std::string& line, const Fonts& fonts)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        parts = Parts{};

        // Le ciel : un dégradé du haut vers le bas, dont SetDawn change les couleurs.
        parts.sky = Box(root, 0, 0, 360, 360, kBackground, 0);
        lv_obj_set_style_bg_grad_dir(parts.sky, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_main_stop(parts.sky, 0, 0);
        lv_obj_set_style_bg_grad_stop(parts.sky, 170, 0);   // sur 255 : le bas du dégradé est aux deux tiers

        // Le soleil et son halo : deux disques translucides autour d'un disque plein.
        parts.glowWide = Disc(root, kCenter, kSunLow, 170, kSun);
        lv_obj_set_style_bg_opa(parts.glowWide, LV_OPA_20, 0);
        parts.glowNear = Disc(root, kCenter, kSunLow, 112, kSun);
        lv_obj_set_style_bg_opa(parts.glowNear, LV_OPA_30, 0);
        parts.sun = Disc(root, kCenter, kSunLow, kSunSize, kSun);

        // La colline : un très grand disque sombre dont on ne voit que le sommet.
        Disc(root, kCenter, 226 + 450, 900, kBackground);

        char text[16];
        snprintf(text, sizeof(text), "%02d:%02d", hour, minute);
        Text(root, text, fonts.huge, kText, kCenter, 28, 250);
        Text(root, line.c_str(), fonts.text, kText, kCenter, 118, 240);

        Pill(root, kRingingZones[0], kButton, "Encore 5 min", fonts.text, kText);
        Pill(root, kRingingZones[1], kAmber, "Arrêter", fonts.text, kBackground);

        parts.page = Page::Ringing;
        SetDawn(0);
    }

    void SetDawn(int permille)
    {
        if (parts.page != Page::Ringing)
        {
            return;
        }

        const int amount = permille < 0 ? 0 : permille > 1000 ? 1000 : permille;
        const int y = kSunLow - (kSunLow - kSunHigh) * amount / 1000;
        if (y == parts.sunY)
        {
            return;   // rien n'a bougé d'un point : inutile de tout redessiner
        }

        parts.sunY = y;
        lv_obj_set_y(parts.sun, y - kSunSize / 2);
        lv_obj_set_y(parts.glowNear, y - 112 / 2);
        lv_obj_set_y(parts.glowWide, y - 170 / 2);

        // De la nuit (bleu très sombre) à l'aube (bleu en haut, orangé à l'horizon).
        lv_obj_set_style_bg_color(parts.sky, Mix(0x080A20, 0x3A60A8, amount), 0);
        lv_obj_set_style_bg_grad_color(parts.sky, Mix(0x141034, 0xFF965C, amount), 0);
    }

    // =============================================================================
    // Le doigt
    // =============================================================================
    Hit Click(int x, int y, AlarmAction& action)
    {
        switch (parts.page)
        {
            case Page::List:
                return Find(kListZones, 2, x, y, action) ? Hit::Action : Hit::None;

            case Page::Options:
                return Find(kOptionsZones, 3, x, y, action) ? Hit::Action : Hit::None;

            case Page::Ringing:
                return Find(kRingingZones, 2, x, y, action) ? Hit::Action : Hit::None;

            case Page::Crown:
            {
                const int dx = x - kCenter;
                const int dy = y - kCenter;
                if (dx * dx + dy * dy >= kCrownReach * kCrownReach)
                {
                    Drag(x, y);   // un simple appui sur la couronne règle aussi
                    return Hit::Consumed;
                }

                if (Inside(kCrownButton, x, y))
                {
                    if (!parts.hours)
                    {
                        action = AlarmAction::TimeDone;
                        return Hit::Action;
                    }

                    parts.hours = false;   // « Minutes » : on passe aux minutes
                    RefreshCrown();
                    return Hit::Consumed;
                }

                if (Inside(kCrownHours, x, y) || Inside(kCrownMinutes, x, y))
                {
                    parts.hours = Inside(kCrownHours, x, y);
                    RefreshCrown();
                    return Hit::Consumed;
                }

                return Hit::None;
            }

            default:
                return Hit::None;
        }
    }

    void Drag(int x, int y)
    {
        if (parts.page != Page::Crown)
        {
            return;
        }

        const int dx = x - kCenter;
        const int dy = y - kCenter;
        if (dx * dx + dy * dy < kCrownReach * kCrownReach)
        {
            return;   // le doigt est au milieu : ce n'est pas la couronne
        }

        // L'angle du doigt, 0 en haut, dans le sens des aiguilles (atan2 ≈ Math.Atan2).
        float turn = std::atan2(static_cast<float>(dx), static_cast<float>(-dy)) / (2.0f * kPi);
        if (turn < 0)
        {
            turn += 1.0f;
        }

        const int count = parts.hours ? 24 : 60;
        const int value = static_cast<int>(turn * count + 0.5f) % count;
        int& target = parts.hours ? parts.hour : parts.minute;
        if (value != target)
        {
            target = value;
            RefreshCrown();
        }
    }

    bool OwnsGestures()
    {
        return parts.page == Page::Crown || parts.page == Page::Ringing;
    }

    bool ReadTime(int& hour, int& minute)
    {
        if (parts.page != Page::Crown)
        {
            return false;
        }

        hour = parts.hour;
        minute = parts.minute;
        return true;
    }

    void Stop()
    {
        parts.page = Page::None;   // les objets vont disparaître : ne plus y toucher
    }

} // namespace rond::ui::alarm

// ============================================================================
// MenuView.cpp — Le menu « Carrousel »
// ============================================================================
// Chaque médaillon a une « place » par rapport à l'entrée choisie : 0 = au
// milieu, -1 = le voisin de gauche, +1 = celui de droite, et au-delà : hors de
// l'écran. De sa place découlent trois valeurs : sa position, sa taille et son
// opacité. Changer d'entrée, c'est donner à chacun sa nouvelle place et laisser
// LVGL passer en douceur des anciennes valeurs aux nouvelles : une ANIMATION
// (≈ un DoubleAnimation de WPF).
// ============================================================================
#include "MenuView.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "FaceAssets.h"
#include "FaceEngine.h"
#include "Screen.h"
#include "lvgl.h"

namespace rond::ui::menu {

    namespace {

        // La couleur de chaque entrée : le cercle de son médaillon, son point en bas
        // de l'écran, et la teinte du fond quand elle est choisie.
        constexpr uint32_t kColors[kMenuCount] = {0x8FD3FF, 0xFFC857, 0xFF9A76, 0x9BE3A8, 0xD5DEEA, 0xE2A8FF};
        constexpr uint32_t kBackground = 0x05070B;
        constexpr uint32_t kDotOff = 0x3A4250;
        constexpr uint32_t kText = 0xF4F8FD;

        constexpr int kCenter = 180;        // le milieu de l'écran
        constexpr int kMedal = 160;         // diamètre d'un médaillon, en grand
        constexpr int kTop = 54;            // distance entre le haut de l'écran et les médaillons
        constexpr int kStep = 138;          // distance entre deux médaillons voisins
        constexpr int kFullScale = 256;     // pour LVGL, 256 = taille réelle
        constexpr int kSideScale = 128;     // les voisins : moitié de la taille
        constexpr int kSideOpacity = 130;   // et à demi transparents (255 = opaque)
        constexpr int kTintShare = 46;      // part de la couleur de l'entrée dans le fond, sur 255
        constexpr int kSlideMs = 320;       // durée du glissement
        constexpr int kFadeMs = 260;        // durée du fondu du médaillon vivant

        lv_image_dsc_t images[kMenuCount];      // la « fiche » que LVGL attend pour chaque image
        lv_obj_t* medals[kMenuCount] = {};
        lv_obj_t* dots[kMenuCount] = {};
        lv_obj_t* nameLabel = nullptr;
        lv_obj_t* rootObject = nullptr;
        int current = 0;                        // l'entrée au milieu
        char alarmText[24] = "";                // la prochaine sonnerie (vide : aucune)
        bool weatherKnown = false;              // la météo du moment
        int weatherTemperature = 0;
        int weatherRain = 0;
        bool radioPlaying = false;
        Fonts fonts = {};

        // ---------------------------------------------------------------------------
        // Le médaillon « vivant »
        // ---------------------------------------------------------------------------
        // Les six médaillons sont des images fixes. Par-dessus celui du milieu, on
        // pose un calque : le fond du médaillon (qui cache le dessin fixe), puis des
        // objets que la carte anime : les aiguilles à l'heure, la température, etc.
        // Il n'y a qu'un calque à la fois ; il est refait à chaque changement d'entrée.
        constexpr int kLiveCenter = kMedal / 2;   // le milieu du calque
        constexpr uint32_t kGrey = 0x5A6472;
        constexpr uint32_t kGoal = 0x5BD08A;
        constexpr uint32_t kBallColor = 0xFFC857;

        lv_obj_t* live = nullptr;                 // le calque (nullptr : menu fermé)
        lv_timer_t* clockTimer = nullptr;         // fait avancer les aiguilles
        lv_obj_t* hands[3] = {};                  // heures, minutes, secondes
        lv_point_precise_t handPoints[3][2];      // LVGL garde l'adresse des points : ils vivent ici
        lv_image_dsc_t coverImage;
        lv_image_dsc_t gearImage;

        // Remplit la « fiche » que LVGL attend pour une image du paquet.
        void FillImage(lv_image_dsc_t& target, const FaceImage& image)
        {
            memset(&target, 0, sizeof(target));
            target.header.magic = LV_IMAGE_HEADER_MAGIC;
            target.header.cf = LV_COLOR_FORMAT_ARGB8888;   // 4 octets par point, dont la transparence
            target.header.w = image.width;
            target.header.h = image.height;
            target.header.stride = image.width * 4;
            target.data_size = image.width * image.height * 4;
            target.data = faces::ImageData(image);
        }

        // Un texte du calque, centré, à "y" points sous le milieu (négatif : au-dessus).
        lv_obj_t* LiveText(const char* text, const lv_font_t* font, uint32_t color, int y)
        {
            lv_obj_t* label = lv_label_create(live);
            lv_obj_set_style_text_font(label, font, 0);
            lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
            lv_label_set_text(label, text);
            lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
            return label;
        }

        // Un disque du calque, centré en (x, y).
        lv_obj_t* LiveDot(int x, int y, int diameter, uint32_t color)
        {
            lv_obj_t* dot = lv_obj_create(live);
            lv_obj_remove_style_all(dot);
            lv_obj_set_size(dot, diameter, diameter);
            lv_obj_set_pos(dot, x - diameter / 2, y - diameter / 2);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_set_clickable(dot, false);
            return dot;
        }

        // Lance une animation sans fin sur un objet. Elle s'arrête toute seule quand
        // l'objet est supprimé.
        void Loop(lv_obj_t* object, lv_anim_exec_xcb_t apply, int from, int to, int durationMs, bool backAndForth)
        {
            lv_anim_t animation;
            lv_anim_init(&animation);
            lv_anim_set_var(&animation, object);
            lv_anim_set_exec_cb(&animation, apply);
            lv_anim_set_values(&animation, from, to);
            lv_anim_set_duration(&animation, durationMs);
            lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
            if (backAndForth)
            {
                lv_anim_set_reverse_duration(&animation, durationMs);   // aller, puis retour
                lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
            }

            lv_anim_start(&animation);
        }

        // --- Montre : les aiguilles à l'heure --------------------------------------
        void UpdateClock(lv_timer_t*)
        {
            // L'heure locale, par la bibliothèque standard (≈ DateTime.Now).
            const time_t now = time(nullptr);
            struct tm local = {};
            localtime_r(&now, &local);
            if (local.tm_year < 120)
            {
                // L'heure n'est pas encore connue : 10 h 10, comme en vitrine.
                local.tm_hour = 10;
                local.tm_min = 10;
                local.tm_sec = 30;
            }

            // Pour chaque aiguille : son angle (en degrés depuis midi), sa longueur
            // et ce qui dépasse de l'autre côté de l'axe.
            const float angles[3] = {(local.tm_hour % 12) * 30.0f + local.tm_min * 0.5f, local.tm_min * 6.0f + local.tm_sec * 0.1f,
                                     local.tm_sec * 6.0f};
            const float lengths[3] = {29.0f, 46.0f, 52.0f};
            const float tails[3] = {5.0f, 5.0f, 11.0f};
            for (int i = 0; i < 3; i++)
            {
                const float radians = angles[i] * 3.14159265f / 180.0f;
                const float dx = std::sin(radians);
                const float dy = -std::cos(radians);
                handPoints[i][0].x = static_cast<lv_value_precise_t>(kLiveCenter - dx * tails[i]);
                handPoints[i][0].y = static_cast<lv_value_precise_t>(kLiveCenter - dy * tails[i]);
                handPoints[i][1].x = static_cast<lv_value_precise_t>(kLiveCenter + dx * lengths[i]);
                handPoints[i][1].y = static_cast<lv_value_precise_t>(kLiveCenter + dy * lengths[i]);
                lv_line_set_points(hands[i], handPoints[i], 2);
            }
        }

        void BuildClock(uint32_t color)
        {
            // Les douze repères.
            for (int hour = 0; hour < 12; hour++)
            {
                const float radians = hour * 30.0f * 3.14159265f / 180.0f;
                LiveDot(kLiveCenter + static_cast<int>(std::lround(57.0f * std::sin(radians))),
                        kLiveCenter - static_cast<int>(std::lround(57.0f * std::cos(radians))), hour % 3 == 0 ? 6 : 4, color);
            }

            const int widths[3] = {6, 4, 2};
            const uint32_t colors[3] = {kText, kText, color};
            for (int i = 0; i < 3; i++)
            {
                hands[i] = lv_line_create(live);
                lv_obj_set_style_line_width(hands[i], widths[i], 0);
                lv_obj_set_style_line_color(hands[i], lv_color_hex(colors[i]), 0);
                lv_obj_set_style_line_rounded(hands[i], true, 0);
            }

            LiveDot(kLiveCenter, kLiveCenter, 8, color);   // l'axe
            UpdateClock(nullptr);
            clockTimer = lv_timer_create(UpdateClock, 1000, nullptr);
        }

        // --- Météo : la température et le risque de pluie ----------------------------
        void BuildWeather(uint32_t color)
        {
            char text[24];
            if (!weatherKnown)
            {
                LiveText("--°", static_cast<const lv_font_t*>(fonts.big), kText, -4);
                return;
            }

            snprintf(text, sizeof(text), "%d°", weatherTemperature);
            LiveText(text, static_cast<const lv_font_t*>(fonts.big), kText, -10);
            snprintf(text, sizeof(text), "pluie %d %%", weatherRain);
            LiveText(text, static_cast<const lv_font_t*>(fonts.small), color, 36);
        }

        // --- Réveil : la prochaine sonnerie ------------------------------------------
        void BuildAlarm(uint32_t color)
        {
            // La cloche vient de la police d'origine de LVGL : nos polices ne l'ont pas.
            const bool armed = alarmText[0] != '\0';
            LiveText(LV_SYMBOL_BELL, &lv_font_montserrat_28, armed ? color : kGrey, -40);
            if (!armed)
            {
                LiveText("Coupé", static_cast<const lv_font_t*>(fonts.title), kGrey, 10);
                return;
            }

            // « sam 09:30 » : le jour en petit sous l'heure ; « 07:00 » : l'heure seule.
            const char* space = strchr(alarmText, ' ');
            LiveText(space != nullptr ? space + 1 : alarmText, static_cast<const lv_font_t*>(fonts.medium), kText, 6);
            if (space != nullptr)
            {
                char day[8];
                snprintf(day, sizeof(day), "%.*s", static_cast<int>(space - alarmText), alarmText);
                LiveText(day, static_cast<const lv_font_t*>(fonts.small), color, 40);
            }
        }

        // --- Radio : cinq barres, qui bougent quand elle joue -------------------------
        constexpr int kBarBase = kLiveCenter + 31;   // la ligne où les barres sont posées

        void SetBarHeight(void* bar, int32_t height)
        {
            lv_obj_set_height(static_cast<lv_obj_t*>(bar), height);
            lv_obj_set_y(static_cast<lv_obj_t*>(bar), kBarBase - height);   // le pied ne bouge pas
        }

        void BuildRadio(uint32_t color)
        {
            constexpr int kBarX[5] = {-40, -23, -6, 11, 28};
            constexpr int kBarHeight[5] = {39, 68, 52, 29, 60};
            for (int i = 0; i < 5; i++)
            {
                lv_obj_t* bar = LiveDot(0, 0, 12, color);
                lv_obj_set_style_radius(bar, 4, 0);
                lv_obj_set_x(bar, kLiveCenter + kBarX[i]);
                SetBarHeight(bar, kBarHeight[i]);
                if (radioPlaying)
                {
                    // Chaque barre a son rythme : l'ensemble ne bat pas d'un seul bloc.
                    Loop(bar, SetBarHeight, kBarHeight[i], 14 + (i * 23) % 30, 380 + i * 90, true);
                }
            }
        }

        // --- Réglages : la roue dentée tourne ------------------------------------------
        void SetRotation(void* image, int32_t tenths)
        {
            lv_image_set_rotation(static_cast<lv_obj_t*>(image), tenths);   // en dixièmes de degré
        }

        void BuildSettings()
        {
            FillImage(gearImage, assets::k_menu_gear);
            lv_obj_t* gear = lv_image_create(live);
            lv_image_set_src(gear, &gearImage);
            lv_image_set_pivot(gear, assets::k_menu_gear.width / 2, assets::k_menu_gear.height / 2);
            lv_image_set_antialias(gear, true);
            lv_obj_center(gear);
            Loop(gear, SetRotation, 0, 3600, 12000, false);   // un tour en douze secondes
        }

        // --- Jeu : la bille fait le tour du labyrinthe -----------------------------------
        constexpr int kOrbit = 40;   // le rayon du couloir où roule la bille
        constexpr int kMarble = 12;  // son diamètre

        void SetMarbleAngle(void* marble, int32_t degrees)
        {
            const float radians = degrees * 3.14159265f / 180.0f;
            lv_obj_set_pos(static_cast<lv_obj_t*>(marble),
                           kLiveCenter + static_cast<int>(std::lround(kOrbit * std::cos(radians))) - kMarble / 2,
                           kLiveCenter + static_cast<int>(std::lround(kOrbit * std::sin(radians))) - kMarble / 2);
        }

        void BuildGame(uint32_t color)
        {
            // Deux murs en anneau, chacun avec son ouverture (début et fin, en degrés).
            constexpr int kRings[2][3] = {{52, 294, 246}, {29, 124, 56}};
            for (const auto& ring : kRings)
            {
                lv_obj_t* arc = lv_arc_create(live);
                lv_obj_remove_style_all(arc);
                const int size = ring[0] * 2 + 5;
                lv_obj_set_size(arc, size, size);
                lv_obj_center(arc);
                lv_arc_set_bg_angles(arc, ring[1], ring[2]);
                lv_obj_set_style_arc_width(arc, 5, LV_PART_MAIN);
                lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_MAIN);
                lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
                lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
                lv_obj_set_clickable(arc, false);
            }

            LiveDot(kLiveCenter, kLiveCenter, 12, kGoal);   // l'arrivée
            lv_obj_t* marble = LiveDot(0, 0, kMarble, kBallColor);
            SetMarbleAngle(marble, 0);
            Loop(marble, SetMarbleAngle, 0, 360, 5000, false);
        }

        // Le calque vient d'être supprimé (changement d'entrée, ou sortie du menu) :
        // on arrête ce qui s'en servait.
        void OnLiveDeleted(lv_event_t*)
        {
            if (clockTimer != nullptr)
            {
                lv_timer_delete(clockTimer);
                clockTimer = nullptr;
            }

            live = nullptr;
        }

        void SetLiveOpacity(void* layer, int32_t value)
        {
            lv_obj_set_style_opa(static_cast<lv_obj_t*>(layer), static_cast<lv_opa_t>(value), 0);
        }

        // Refait le calque pour l'entrée "selected". "afterSlide" : il apparaît en
        // fondu, quand le médaillon arrive au milieu.
        void BuildLive(int selected, bool afterSlide)
        {
            if (live != nullptr)
            {
                lv_obj_delete(live);   // appelle OnLiveDeleted
            }

            live = lv_obj_create(rootObject);
            lv_obj_remove_style_all(live);
            lv_obj_set_size(live, kMedal, kMedal);
            lv_obj_set_pos(live, kCenter - kMedal / 2, kTop);
            lv_obj_set_clickable(live, false);   // l'appui traverse jusqu'au fond de l'écran
            lv_obj_add_event_cb(live, OnLiveDeleted, LV_EVENT_DELETE, nullptr);

            // Le fond, qui cache le dessin fixe du médaillon.
            FillImage(coverImage, assets::k_menu_cover);
            lv_obj_t* cover = lv_image_create(live);
            lv_image_set_src(cover, &coverImage);
            lv_obj_center(cover);

            const uint32_t color = kColors[selected];
            switch (static_cast<MenuItem>(selected))
            {
                case MenuItem::Watch:    BuildClock(color); break;
                case MenuItem::Weather:  BuildWeather(color); break;
                case MenuItem::Alarm:    BuildAlarm(color); break;
                case MenuItem::Radio:    BuildRadio(color); break;
                case MenuItem::Settings: BuildSettings(); break;
                case MenuItem::Game:     BuildGame(color); break;
                default: break;
            }

            if (afterSlide)
            {
                // Invisible pendant le glissement, puis un fondu : le dessin fixe
                // laisse place en douceur au médaillon vivant (≈ une animation
                // d'Opacity en WPF).
                SetLiveOpacity(live, 0);
                lv_anim_t fade;
                lv_anim_init(&fade);
                lv_anim_set_var(&fade, live);
                lv_anim_set_exec_cb(&fade, SetLiveOpacity);
                lv_anim_set_values(&fade, 0, 255);
                lv_anim_set_duration(&fade, kFadeMs);
                lv_anim_set_delay(&fade, kSlideMs - 40);
                lv_anim_set_path_cb(&fade, lv_anim_path_ease_out);
                lv_anim_start(&fade);
            }
        }

        // Une valeur montrée par le médaillon "item" a changé : s'il est à l'écran,
        // on le refait.
        void RefreshLive(MenuItem item)
        {
            if (live != nullptr && current == static_cast<int>(item))
            {
                BuildLive(current, false);
            }
        }

        // La place de l'entrée "index" quand "selected" est au milieu : de -2 à +3.
        // La ligne est une boucle : après la dernière entrée revient la première.
        int Offset(int index, int selected)
        {
            int offset = ((index - selected) % kMenuCount + kMenuCount) % kMenuCount;
            return offset > kMenuCount / 2 ? offset - kMenuCount : offset;
        }

        // Les trois valeurs qu'une animation fait varier. LVGL appelle ces fonctions
        // à chaque image de l'animation, avec la valeur du moment.
        void SetX(void* object, int32_t value)
        {
            lv_obj_set_x(static_cast<lv_obj_t*>(object), value);
        }

        void SetScale(void* object, int32_t value)
        {
            lv_image_set_scale(static_cast<lv_obj_t*>(object), static_cast<uint32_t>(value));
        }

        void SetOpacity(void* object, int32_t value)
        {
            lv_obj_set_style_opa(static_cast<lv_obj_t*>(object), static_cast<lv_opa_t>(value), 0);
        }

        // Fait passer une valeur de "from" à "to" : en douceur si "animated", d'un
        // coup sinon.
        void Move(lv_obj_t* object, lv_anim_exec_xcb_t apply, int32_t from, int32_t to, bool animated)
        {
            lv_anim_delete(object, apply);   // une animation précédente, pas encore finie, s'arrête
            if (!animated || from == to)
            {
                apply(object, to);
                return;
            }

            lv_anim_t animation;
            lv_anim_init(&animation);
            lv_anim_set_var(&animation, object);
            lv_anim_set_exec_cb(&animation, apply);
            lv_anim_set_values(&animation, from, to);
            lv_anim_set_duration(&animation, kSlideMs);
            lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);   // rapide au début, doux à l'arrivée
            lv_anim_start(&animation);
        }

        // Donne à chaque objet la place qui correspond à l'entrée "selected".
        void Place(int selected, bool animated)
        {
            for (int i = 0; i < kMenuCount; i++)
            {
                const int offset = Offset(i, selected);

                // Un médaillon qui passe d'un bout de la boucle à l'autre (hors de
                // l'écran des deux côtés) ne glisse pas : il traverserait tout l'écran.
                const bool glide = animated && std::abs(offset - Offset(i, current)) <= 1;
                const bool middle = offset == 0;
                const bool neighbour = offset == -1 || offset == 1;

                lv_obj_t* medal = medals[i];
                Move(medal, SetX, lv_obj_get_style_x(medal, LV_PART_MAIN), kCenter + offset * kStep - kMedal / 2, glide);
                Move(medal, SetScale, lv_image_get_scale(medal), middle ? kFullScale : kSideScale, glide);
                Move(medal, SetOpacity, lv_obj_get_style_opa(medal, LV_PART_MAIN), middle ? 255 : neighbour ? kSideOpacity : 0, glide);

                // En bas, un point par entrée : celui de l'entrée choisie est plus
                // large, et de sa couleur.
                lv_obj_set_width(dots[i], middle ? 18 : 6);
                lv_obj_set_style_bg_color(dots[i], lv_color_hex(middle ? kColors[i] : kDotOff), 0);
            }

            lv_label_set_text(nameLabel, kMenuNames[selected]);

            // Le fond prend un peu de la couleur de l'entrée choisie.
            const lv_color_t tint = lv_color_mix(lv_color_hex(kColors[selected]), lv_color_hex(kBackground), kTintShare);
            lv_obj_set_style_bg_color(rootObject, tint, 0);
            current = selected;
            BuildLive(selected, animated);
        }
    }

    void Build(void* rootPointer, int selected, const Fonts& menuFonts)
    {
        rootObject = static_cast<lv_obj_t*>(rootPointer);
        fonts = menuFonts;
        live = nullptr;   // l'ancien calque a disparu avec l'écran précédent

        // 1. Les médaillons. Ce sont des images : LVGL sait les réduire et les
        //    rendre transparentes sans qu'on ait à les redessiner.
        for (int i = 0; i < kMenuCount; i++)
        {
            FillImage(images[i], assets::k_menu[i]);

            lv_obj_t* medal = lv_image_create(rootObject);
            lv_image_set_src(medal, &images[i]);
            lv_obj_set_pos(medal, 0, kTop);
            lv_image_set_pivot(medal, kMedal / 2, kMedal / 2);   // il rétrécit autour de son centre
            lv_image_set_antialias(medal, true);
            medals[i] = medal;
        }

        // 2. Le nom de l'entrée choisie, sous le médaillon du milieu.
        nameLabel = lv_label_create(rootObject);
        lv_obj_set_width(nameLabel, 220);
        lv_obj_set_style_text_align(nameLabel, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(nameLabel, static_cast<const lv_font_t*>(fonts.title), 0);
        lv_obj_set_style_text_color(nameLabel, lv_color_hex(kText), 0);
        lv_obj_align(nameLabel, LV_ALIGN_TOP_MID, 0, kTop + kMedal + 14);

        // 3. Les points, sur une ligne centrée (≈ un StackPanel horizontal). Ils ne
        //    sont pas « cliquables » : l'appui les traverse jusqu'au fond de l'écran.
        lv_obj_t* row = lv_obj_create(rootObject);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 308);
        lv_obj_set_clickable(row, false);
        for (int i = 0; i < kMenuCount; i++)
        {
            lv_obj_t* dot = lv_obj_create(row);
            lv_obj_remove_style_all(dot);
            lv_obj_set_size(dot, 6, 6);
            lv_obj_set_style_radius(dot, 3, 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_set_clickable(dot, false);
            dots[i] = dot;
        }

        current = selected;
        Place(selected, false);
    }

    void SetAlarmText(const char* text)
    {
        snprintf(alarmText, sizeof(alarmText), "%s", text);
        RefreshLive(MenuItem::Alarm);
    }

    void SetWeather(bool known, int temperature, int rainPercent)
    {
        weatherKnown = known;
        weatherTemperature = temperature;
        weatherRain = rainPercent;
        RefreshLive(MenuItem::Weather);
    }

    void SetRadioPlaying(bool playing)
    {
        if (playing != radioPlaying)
        {
            radioPlaying = playing;
            RefreshLive(MenuItem::Radio);
        }
    }

    void Select(int selected)
    {
        if (rootObject != nullptr && selected >= 0 && selected < kMenuCount)
        {
            Place(selected, true);
        }
    }

} // namespace rond::ui::menu

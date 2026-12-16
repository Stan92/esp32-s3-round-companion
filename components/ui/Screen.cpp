// ============================================================================
// Screen.cpp — Les écrans de la carte, dessinés avec LVGL
// ============================================================================
// LVGL fonctionne comme un arbre de contrôles (≈ WPF ou WinForms) : un écran,
// qui contient des objets (texte, anneau, code QR…), chacun avec un parent, une
// position et un style. On crée les objets, LVGL les redessine tout seul.
//
// Pour rester simple, chaque Show… efface tout et reconstruit l'écran : il n'y a
// que quelques objets, cela ne se voit pas.
//
// Repère : l'écran fait 360 × 360 points, le point (0, 0) est en haut à gauche.
// LV_ALIGN_TOP_MID / LV_ALIGN_CENTER placent un objet par rapport à son parent ;
// les deux nombres qui suivent le décalent (x vers la droite, y vers le bas).
// ============================================================================
#include "Screen.h"

#include "AlarmView.h"
#include "FaceAssets.h"
#include "FaceEngine.h"
#include "GameView.h"
#include "MenuView.h"
#include "RadioView.h"
#include "WeatherScene.h"

#include <cmath>
#include <cstdio>
#include <ctime>

#include "esp_heap_caps.h"                    // choisir dans quelle mémoire on réserve
#include "lvgl.h"
#include "src/draw/lv_draw_buf_private.h"   // LVGL : qui réserve la place des dessins

namespace rond::ui {

    namespace {

        // --- Couleurs (rouge, vert, bleu en hexadécimal) ---------------------------
        constexpr uint32_t kColorBackground = 0x0E141B;
        constexpr uint32_t kColorText = 0xEEF2F5;
        constexpr uint32_t kColorMuted = 0x9FB0BD;
        constexpr uint32_t kColorBlue = 0x7CC4F0;
        constexpr uint32_t kColorGreen = 0x5BD08A;
        constexpr uint32_t kColorRed = 0xFF8A7A;
        constexpr uint32_t kColorTrack = 0x1D2B38;

        // --- Dimensions --------------------------------------------------------------
        // L'écran est rond : plus on s'éloigne du milieu, moins il y a de largeur.
        // Les textes sont donc étroits en haut et en bas, plus larges au centre.
        constexpr int kQrSize = 160;        // côté du code QR
        constexpr int kQrPadding = 8;       // marge blanche autour : les lecteurs en ont besoin
        constexpr int kWidthCenter = 280;   // largeur d'un texte près du centre
        constexpr int kWidthEdge = 210;     // largeur d'un texte près du haut ou du bas
        constexpr int kButtonHeight = 48;   // assez haut pour un doigt

        // Les polices, rangées dans le firmware par l'éditeur de liens (EMBED_FILES
        // dans CMakeLists.txt). Ces noms marquent le premier octet du fichier et
        // celui qui suit le dernier.
        extern const uint8_t kFontMediumStart[] asm("_binary_Inter_500_ttf_start");
        extern const uint8_t kFontMediumEnd[] asm("_binary_Inter_500_ttf_end");
        extern const uint8_t kFontBoldStart[] asm("_binary_Inter_600_ttf_start");
        extern const uint8_t kFontBoldEnd[] asm("_binary_Inter_600_ttf_end");

        // Crée un texte centré, de largeur fixe : s'il est trop long, il passe à la ligne.
        lv_obj_t* AddLabel(lv_obj_t* parent, const std::string& text, void* font, uint32_t color, int width)
        {
            lv_obj_t* label = lv_label_create(parent);
            lv_obj_set_width(label, width);
            lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
            lv_label_set_text(label, text.c_str());
            return label;
        }

        // Le pictogramme d'un message : un anneau qui tourne, ou un disque de couleur
        // avec un symbole. Les symboles (coche, croix, Wi-Fi) viennent de la police
        // d'origine de LVGL, qui les contient ; nos polices Inter ne les ont pas.
        lv_obj_t* AddIcon(lv_obj_t* parent, Icon icon)
        {
            if (icon == Icon::Busy)
            {
                lv_obj_t* spinner = lv_spinner_create(parent);
                lv_obj_set_size(spinner, 64, 64);
                lv_spinner_set_anim_params(spinner, 1000, 200);   // un tour par seconde, arc de 200 degrés
                lv_obj_set_style_arc_width(spinner, 6, LV_PART_MAIN);
                lv_obj_set_style_arc_width(spinner, 6, LV_PART_INDICATOR);
                lv_obj_set_style_arc_color(spinner, lv_color_hex(kColorTrack), LV_PART_MAIN);
                lv_obj_set_style_arc_color(spinner, lv_color_hex(kColorBlue), LV_PART_INDICATOR);
                return spinner;
            }

            const uint32_t color = icon == Icon::Ok ? kColorGreen : icon == Icon::Error ? kColorRed : kColorBlue;
            const char* symbol = icon == Icon::Ok ? LV_SYMBOL_OK : icon == Icon::Error ? LV_SYMBOL_CLOSE : LV_SYMBOL_WIFI;

            // Un disque : un objet carré aux coins entièrement arrondis.
            lv_obj_t* disc = lv_obj_create(parent);
            lv_obj_remove_style_all(disc);
            lv_obj_set_size(disc, 72, 72);
            lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(disc, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(disc, LV_OPA_20, 0);   // fond à 20 % d'opacité : un halo discret

            lv_obj_t* glyph = lv_label_create(disc);
            lv_obj_set_style_text_font(glyph, &lv_font_montserrat_28, 0);
            lv_obj_set_style_text_color(glyph, lv_color_hex(color), 0);
            lv_label_set_text(glyph, symbol);
            lv_obj_center(glyph);
            return disc;
        }

        // Réserve la place du dessin d'un caractère. LVGL garde les caractères déjà
        // dessinés (jusqu'à 128 par taille de police) pour ne pas les refaire. Chacun
        // est petit, et les petites réservations vont d'ordinaire dans la mémoire
        // rapide, qu'ils finissaient par remplir. On les met dans la PSRAM, la grande
        // mémoire ; "prefer" : si elle manque, on prend ce qu'il y a.
        // Rien à écrire pour la libération : free() reconnaît les deux mémoires.
        void* AllocateGlyph(size_t bytes, lv_color_format_t)
        {
            return heap_caps_malloc_prefer(bytes + LV_DRAW_BUF_ALIGN - 1, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT);
        }

        // Vide l'écran et rend son objet racine, fond peint.
        lv_obj_t* ClearScreen()
        {
            faces::Stop();        // si un cadran à images était affiché : ses roues s'arrêtent
            radio::Stop();        // si la radio était affichée : on oublie ses objets
            alarm::Stop();        // de même pour un écran du réveil
            game::Stop();         // et pour le jeu, dont le minuteur s'arrête
            lv_obj_t* root = lv_screen_active();
            lv_obj_clean(root);   // supprime tous les enfants
            lv_obj_set_style_bg_color(root, lv_color_hex(kColorBackground), 0);
            lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
            lv_obj_set_scrollable(root, false);   // pas de défilement : tout tient à l'écran
            return root;
        }
    }

    void Screen::Start(board::Display& display)
    {
        display_ = &display;
        if (!display.Lock())
        {
            return;
        }

        // Avant de créer les polices : leurs caractères iront dans la grande mémoire.
        lv_draw_buf_get_font_handlers()->buf_malloc_cb = AllocateGlyph;

        // Une police = un fichier .ttf + une taille. LVGL dessine chaque caractère
        // à la demande et garde les plus récents en mémoire.
        const size_t mediumSize = static_cast<size_t>(kFontMediumEnd - kFontMediumStart);
        const size_t boldSize = static_cast<size_t>(kFontBoldEnd - kFontBoldStart);
        fontSmall_ = lv_tiny_ttf_create_data(kFontMediumStart, mediumSize, 15);
        fontText_ = lv_tiny_ttf_create_data(kFontMediumStart, mediumSize, 18);
        fontTitle_ = lv_tiny_ttf_create_data(kFontBoldStart, boldSize, 24);
        fontHuge_ = lv_tiny_ttf_create_data(kFontBoldStart, boldSize, 76);
        fontBig_ = lv_tiny_ttf_create_data(kFontBoldStart, boldSize, 56);
        fontMedium_ = lv_tiny_ttf_create_data(kFontBoldStart, boldSize, 40);
        fontDial_ = lv_tiny_ttf_create_data(kFontBoldStart, boldSize, 15);

        // Les appuis et les glissements sur le fond de l'écran (là où il n'y a pas
        // de bouton) : c'est ainsi qu'on touche un cadran. LVGL reconnaît lui-même un
        // glissement : le doigt a parcouru une certaine distance, assez vite.
        // L'abonnement est fait une fois pour toutes ; les deux fonctions ignorent
        // les gestes quand l'écran montre autre chose.
        lv_obj_t* root = lv_screen_active();
        lv_obj_set_clickable(root, true);
        lv_obj_add_event_cb(root, [](lv_event_t* event) { OnScreenClicked(event); }, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(root, [](lv_event_t* event) { OnScreenGesture(event); }, LV_EVENT_GESTURE, this);
        lv_obj_add_event_cb(root, [](lv_event_t* event) { OnScreenPressing(event); }, LV_EVENT_PRESSING, this);

        ClearScreen();
        display.Unlock();
    }

    void Screen::AddButton(void* parent, const std::string& text, Button which, bool accent, int width)
    {
        // Un bouton en forme de pilule : fond de couleur, coins entièrement arrondis.
        lv_obj_t* button = lv_button_create(static_cast<lv_obj_t*>(parent));
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, width, kButtonHeight);
        lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(button, lv_color_hex(accent ? kColorRed : kColorTrack), 0);
        // Pendant l'appui, le bouton s'éclaircit : on voit que le doigt a été compris.
        lv_obj_set_style_bg_color(button, lv_color_hex(accent ? 0xFFB3A8 : 0x2C4052), LV_STATE_PRESSED);

        lv_obj_t* label = lv_label_create(button);
        lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(fontText_), 0);
        lv_obj_set_style_text_color(label, lv_color_hex(accent ? kColorBackground : kColorText), 0);
        lv_label_set_text(label, text.c_str());
        lv_obj_center(label);

        // S'abonner à l'événement « touché puis relâché » (≈ button.Click += …).
        // Deux renseignements voyagent avec l'abonnement : l'écran (this), dans les
        // données de l'événement, et le rôle du bouton, dans celles de l'objet.
        lv_obj_set_user_data(button, reinterpret_cast<void*>(static_cast<intptr_t>(which)));
        lv_obj_add_event_cb(button, [](lv_event_t* event) { OnButtonClicked(event); }, LV_EVENT_CLICKED, this);
    }

    void Screen::OnButtonClicked(void* event)
    {
        auto* e = static_cast<lv_event_t*>(event);
        auto* screen = static_cast<Screen*>(lv_event_get_user_data(e));
        auto* button = static_cast<lv_obj_t*>(lv_event_get_target(e));
        const auto which = static_cast<Button>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(button)));
        if (screen->handler_ != nullptr)
        {
            screen->handler_(which);
        }
    }

    // primaryAccent : le premier bouton est-il mis en avant (couleur vive) ? Oui pour
    // une confirmation ; non quand les deux boutons sont de simples choix.
    void Screen::ShowQuestion(const std::string& title, const std::string& text, const std::string& primary,
                              const std::string& secondary, bool primaryAccent)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        mode_ = Mode::Other;   // ni un cadran ni le menu
        lv_obj_t* root = ClearScreen();

        lv_obj_t* column = lv_obj_create(root);
        lv_obj_remove_style_all(column);
        lv_obj_set_size(column, kWidthCenter, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(column, 16, 0);
        lv_obj_center(column);
        // Le doigt passe au travers de ce conteneur : un appui à côté des boutons
        // arrive au fond de l'écran, qui reconnaît les doubles appuis.
        lv_obj_set_clickable(column, false);

        AddLabel(column, title, fontTitle_, kColorText, kWidthCenter);
        AddLabel(column, text, fontText_, kColorMuted, kWidthCenter - 20);

        // Les deux boutons côte à côte (≈ un StackPanel horizontal).
        lv_obj_t* row = lv_obj_create(column);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, 14, 0);
        lv_obj_set_style_pad_top(row, 8, 0);
        lv_obj_set_clickable(row, false);
        AddButton(row, primary, Button::Primary, primaryAccent, 116);
        AddButton(row, secondary, Button::Secondary, false, 116);

        display_->Unlock();
    }

    void Screen::ShowMessage(Icon icon, const std::string& title, const std::string& text, const std::string& detail,
                             const std::string& button)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        mode_ = Mode::Other;   // ni un cadran ni le menu
        lv_obj_t* root = ClearScreen();

        // Une colonne centrée : les objets s'empilent de haut en bas, avec un écart
        // régulier (≈ un StackPanel vertical). Elle prend la hauteur de son contenu.
        lv_obj_t* column = lv_obj_create(root);
        lv_obj_remove_style_all(column);
        lv_obj_set_size(column, kWidthCenter, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(column, 12, 0);
        lv_obj_center(column);
        // Le doigt passe au travers de ce conteneur : un appui à côté des boutons
        // arrive au fond de l'écran, qui reconnaît les doubles appuis.
        lv_obj_set_clickable(column, false);

        if (icon != Icon::None)
        {
            AddIcon(column, icon);
        }
        AddLabel(column, title, fontTitle_, kColorText, kWidthCenter);
        if (!text.empty())
        {
            AddLabel(column, text, fontText_, kColorMuted, kWidthCenter - 20);
        }
        if (!detail.empty())
        {
            AddLabel(column, detail, fontText_, kColorBlue, kWidthCenter - 20);
        }
        if (!button.empty())
        {
            AddButton(column, button, Button::Primary, false, 210);
        }

        display_->Unlock();
    }

    void Screen::ShowAdjust(const std::string& title, const std::string& value, const std::string& detail)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        mode_ = Mode::Other;   // ni un cadran ni le menu
        lv_obj_t* root = ClearScreen();

        lv_obj_t* column = lv_obj_create(root);
        lv_obj_remove_style_all(column);
        lv_obj_set_size(column, kWidthCenter, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(column, 18, 0);
        lv_obj_center(column);
        lv_obj_set_clickable(column, false);

        AddLabel(column, title, fontTitle_, kColorText, kWidthCenter);

        // Sur une ligne : « − », la valeur, « + ».
        lv_obj_t* row = lv_obj_create(column);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 10, 0);
        lv_obj_set_clickable(row, false);
        AddButton(row, "−", Button::Secondary, false, 72);
        AddLabel(row, value, fontTitle_, kColorText, 96);
        AddButton(row, "+", Button::Primary, false, 72);

        if (!detail.empty())
        {
            AddLabel(column, detail, fontText_, kColorBlue, kWidthCenter - 20);
        }

        display_->Unlock();
    }

    void Screen::ShowQr(const std::string& step, const std::string& title, const std::string& payload,
                        const std::string& line1, const std::string& line2, const std::string& hint)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        mode_ = Mode::Other;   // ni un cadran ni le menu
        lv_obj_t* root = ClearScreen();

        // En haut : l'étape, puis ce qu'il faut faire.
        lv_obj_t* stepLabel = AddLabel(root, step, fontSmall_, kColorBlue, kWidthEdge - 30);
        lv_obj_align(stepLabel, LV_ALIGN_TOP_MID, 0, 22);
        lv_obj_t* titleLabel = AddLabel(root, title, fontTitle_, kColorText, kWidthEdge + 30);
        lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, 44);

        // Au milieu : un carré blanc, et le code QR dedans. Le code est noir sur
        // blanc, avec une marge : c'est ainsi que les téléphones le lisent le mieux.
        const int boxSize = kQrSize + 2 * kQrPadding;
        lv_obj_t* box = lv_obj_create(root);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, boxSize, boxSize);
        lv_obj_set_style_bg_color(box, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(box, 10, 0);
        lv_obj_align(box, LV_ALIGN_CENTER, 0, 6);
        lv_obj_set_clickable(box, false);   // un appui sur le code compte comme un appui sur le fond

        lv_obj_t* qr = lv_qrcode_create(box);
        lv_qrcode_set_size(qr, kQrSize);
        lv_qrcode_set_dark_color(qr, lv_color_black());
        lv_qrcode_set_light_color(qr, lv_color_white());
        lv_qrcode_update(qr, payload.c_str(), static_cast<uint32_t>(payload.size()));
        lv_obj_center(qr);

        // En bas : deux lignes pour ceux qui ne peuvent pas scanner.
        lv_obj_t* first = AddLabel(root, line1, fontText_, kColorText, kWidthEdge + 20);
        lv_obj_align(first, LV_ALIGN_TOP_MID, 0, 282);
        if (!line2.empty())
        {
            lv_obj_t* second = AddLabel(root, line2, fontSmall_, kColorMuted, kWidthEdge - 10);
            lv_obj_align(second, LV_ALIGN_TOP_MID, 0, 306);
        }
        if (!hint.empty())
        {
            // Tout en bas, le rond n'offre plus que 157 points de large : texte court.
            lv_obj_t* third = AddLabel(root, hint, fontSmall_, kColorBlue, 157);
            lv_obj_align(third, LV_ALIGN_TOP_MID, 0, 324);
        }

        display_->Unlock();
    }

    // =============================================================================
    // Les cadrans de la montre
    // =============================================================================
    // Contrairement aux autres écrans, un cadran n'est pas reconstruit à chaque
    // changement : ShowWatch crée ses objets une fois, puis UpdateWatch les déplace
    // à chaque seconde. LVGL ne redessine que ce qui a bougé.

    namespace {

        // --- Couleurs des cadrans ----------------------------------------------------
        constexpr uint32_t kOrbitsBackground = 0x080C14;
        constexpr uint32_t kOrbitsTrack = 0x141D2E;      // la partie éteinte d'un anneau
        constexpr uint32_t kOrbitsHours = 0xE8EEF8;
        constexpr uint32_t kOrbitsMinutes = 0x5FB4FF;
        constexpr uint32_t kOrbitsSeconds = 0xFF7A4D;
        constexpr uint32_t kOrbitsDate = 0x9FB2CC;
        constexpr uint32_t kLume = 0xB6FF5C;             // le vert fluorescent
        constexpr uint32_t kLumeStem = 0x3A3D42;         // la tige grise qui relie l'aiguille à l'axe
        constexpr uint32_t kLumeSecond = 0x8A8F98;

        constexpr int kCenter = 180;                     // le milieu de l'écran, en x comme en y
        constexpr double kPi = 3.14159265358979;

        const char* const kDays[] = {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."};
        const char* const kMonths[] = {"janvier", "février", "mars", "avril", "mai", "juin",
                                       "juillet", "août", "septembre", "octobre", "novembre", "décembre"};

        // Les objets du cadran affiché, pour pouvoir les déplacer ensuite.
        // Il n'y a qu'un écran : une seule copie suffit (≈ des champs "static").
        // Une aiguille est un trait entre deux points ; LVGL ne copie pas les points,
        // il garde leur adresse : ils doivent donc vivre ici, pas dans une fonction.
        struct WatchParts
        {
            // Cadran « Orbites »
            lv_obj_t* hourArc = nullptr;
            lv_obj_t* minuteArc = nullptr;
            lv_obj_t* secondArc = nullptr;
            lv_obj_t* timeLabel = nullptr;
            lv_obj_t* dateLabel = nullptr;
            lv_obj_t* infoSun = nullptr;     // la ligne sous l'heure : soleil, température,
            lv_obj_t* infoTemp = nullptr;
            lv_obj_t* infoBar = nullptr;     // trait,
            lv_obj_t* infoBell = nullptr;    // cloche et heure de la prochaine sonnerie
            lv_obj_t* infoAlarm = nullptr;
            int shownMinute = -1;   // ce que les textes affichent : on ne les réécrit que s'ils changent
            int shownDay = -1;

            // Cadran « Lume » : chaque aiguille a une tige, un halo et un bâton lumineux.
            lv_obj_t* hourStem = nullptr;
            lv_obj_t* hourGlow = nullptr;
            lv_obj_t* hourHand = nullptr;
            lv_obj_t* minuteStem = nullptr;
            lv_obj_t* minuteGlow = nullptr;
            lv_obj_t* minuteHand = nullptr;
            lv_obj_t* secondHand = nullptr;
            lv_obj_t* secondDot = nullptr;
            lv_point_precise_t hourStemPoints[2] = {};
            lv_point_precise_t hourPoints[2] = {};
            lv_point_precise_t minuteStemPoints[2] = {};
            lv_point_precise_t minutePoints[2] = {};
            lv_point_precise_t secondPoints[2] = {};
        };
        WatchParts parts;

        // --- La ligne d'informations du cadran « Orbites » ------------------------
        // Sous l'heure : un petit soleil et la température, un trait, une cloche et
        // l'heure de la prochaine sonnerie. Chaque moitié n'apparaît que si elle a
        // quelque chose à dire.
        constexpr uint32_t kOrbitsSun = 0xFFC857;
        constexpr uint32_t kOrbitsBar = 0x26344D;
        constexpr uint32_t kOrbitsBell = 0x5FB4FF;

        void ApplyOrbitsInfo(bool weatherKnown, int temperature, const std::string& alarmText)
        {
            if (parts.infoTemp == nullptr)
            {
                return;   // un autre cadran est à l'écran
            }

            const bool hasAlarm = !alarmText.empty();
            lv_label_set_text_fmt(parts.infoTemp, "%d°", temperature);
            lv_label_set_text(parts.infoAlarm, alarmText.c_str());

            // Un objet caché ne prend pas de place dans la ligne : ce qui reste se
            // recentre tout seul (≈ Visibility.Collapsed dans un StackPanel).
            lv_obj_set_hidden(parts.infoSun, !weatherKnown);
            lv_obj_set_hidden(parts.infoTemp, !weatherKnown);
            lv_obj_set_hidden(parts.infoBar, !(weatherKnown && hasAlarm));
            lv_obj_set_hidden(parts.infoBell, !hasAlarm);
            lv_obj_set_hidden(parts.infoAlarm, !hasAlarm);
        }

        // Le point situé à "radius" points du centre, dans la direction "degrees"
        // (0 = vers le haut, 90 = vers la droite : le sens des aiguilles).
        lv_point_precise_t Polar(double degrees, double radius)
        {
            const double angle = degrees * kPi / 180.0;
            lv_point_precise_t point;
            point.x = static_cast<lv_value_precise_t>(std::lround(kCenter + radius * std::sin(angle)));
            point.y = static_cast<lv_value_precise_t>(std::lround(kCenter - radius * std::cos(angle)));
            return point;
        }

        // Un anneau de progression : une piste sombre, et un arc de couleur dessus.
        lv_obj_t* AddRing(lv_obj_t* parent, int diameter, uint32_t color, int maximum)
        {
            lv_obj_t* arc = lv_arc_create(parent);
            lv_obj_set_size(arc, diameter, diameter);
            lv_obj_center(arc);
            lv_arc_set_rotation(arc, 270);        // le zéro en haut (LVGL le met à droite)
            lv_arc_set_bg_angles(arc, 0, 360);    // la piste fait le tour complet
            lv_arc_set_range(arc, 0, maximum);
            lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);   // pas de poignée : ce n'est pas un curseur
            lv_obj_set_clickable(arc, false);   // l'appui traverse jusqu'au fond de l'écran
            lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
            lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
            lv_obj_set_style_arc_color(arc, lv_color_hex(kOrbitsTrack), LV_PART_MAIN);
            lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
            lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
            return arc;
        }

        // Un pavé plein aux bouts arrondis, centré en (x, y) : un point si la largeur
        // égale la hauteur, un bâtonnet sinon.
        lv_obj_t* AddBlock(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color)
        {
            lv_obj_t* block = lv_obj_create(parent);
            lv_obj_remove_style_all(block);
            lv_obj_set_size(block, width, height);
            lv_obj_set_pos(block, x - width / 2, y - height / 2);
            lv_obj_set_style_radius(block, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(block, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
            lv_obj_set_clickable(block, false);
            return block;
        }

        // Un trait aux bouts arrondis, pour l'instant sans points.
        lv_obj_t* AddLine(lv_obj_t* parent, int width, uint32_t color, lv_opa_t opacity)
        {
            lv_obj_t* line = lv_line_create(parent);
            lv_obj_set_style_line_width(line, width, 0);
            lv_obj_set_style_line_color(line, lv_color_hex(color), 0);
            lv_obj_set_style_line_opa(line, opacity, 0);
            lv_obj_set_style_line_rounded(line, true, 0);
            return line;
        }

        // Tourne une aiguille : son trait va de "from" à "to" points du centre.
        // Redonner les points à LVGL lui signale qu'ils ont changé.
        void TurnHand(lv_obj_t* line, lv_point_precise_t* points, double degrees, int from, int to)
        {
            points[0] = Polar(degrees, from);
            points[1] = Polar(degrees, to);
            lv_line_set_points_mutable(line, points, 2);
        }
    }

    void Screen::BuildOrbits(void* rootPointer)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        lv_obj_set_style_bg_color(root, lv_color_hex(kOrbitsBackground), 0);

        // Trois anneaux emboîtés. Le dernier nombre est la valeur d'un tour complet :
        // 60 secondes, 3600 secondes d'une heure, 720 minutes d'un demi-jour.
        parts.secondArc = AddRing(root, 342, kOrbitsSeconds, 60);
        parts.minuteArc = AddRing(root, 310, kOrbitsMinutes, 3600);
        parts.hourArc = AddRing(root, 278, kOrbitsHours, 720);

        parts.dateLabel = AddLabel(root, "", fontText_, kOrbitsDate, 220);
        lv_obj_align(parts.dateLabel, LV_ALIGN_CENTER, 0, -62);

        parts.timeLabel = AddLabel(root, "", fontHuge_, kColorText, 250);
        lv_obj_align(parts.timeLabel, LV_ALIGN_CENTER, 0, 6);

        // La ligne d'informations, sous l'heure : une rangée dont la largeur suit
        // son contenu, centrée (≈ un StackPanel horizontal).
        lv_obj_t* row = lv_obj_create(root);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_set_clickable(row, false);   // l'appui traverse jusqu'au cadran
        lv_obj_align(row, LV_ALIGN_CENTER, 0, 64);

        // Le soleil : un petit anneau.
        parts.infoSun = lv_obj_create(row);
        lv_obj_remove_style_all(parts.infoSun);
        lv_obj_set_size(parts.infoSun, 13, 13);
        lv_obj_set_style_radius(parts.infoSun, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(parts.infoSun, 2, 0);
        lv_obj_set_style_border_color(parts.infoSun, lv_color_hex(kOrbitsSun), 0);
        lv_obj_set_clickable(parts.infoSun, false);

        parts.infoTemp = lv_label_create(row);
        lv_obj_set_style_text_font(parts.infoTemp, static_cast<const lv_font_t*>(fontText_), 0);
        lv_obj_set_style_text_color(parts.infoTemp, lv_color_hex(kOrbitsHours), 0);

        // Le trait entre les deux moitiés.
        parts.infoBar = lv_obj_create(row);
        lv_obj_remove_style_all(parts.infoBar);
        lv_obj_set_size(parts.infoBar, 2, 18);
        lv_obj_set_style_bg_color(parts.infoBar, lv_color_hex(kOrbitsBar), 0);
        lv_obj_set_style_bg_opa(parts.infoBar, LV_OPA_COVER, 0);
        lv_obj_set_clickable(parts.infoBar, false);

        // La cloche vient de la police d'origine de LVGL : nos polices ne l'ont pas.
        parts.infoBell = lv_label_create(row);
        lv_obj_set_style_text_font(parts.infoBell, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(parts.infoBell, lv_color_hex(kOrbitsBell), 0);
        lv_label_set_text(parts.infoBell, LV_SYMBOL_BELL);

        parts.infoAlarm = lv_label_create(row);
        lv_obj_set_style_text_font(parts.infoAlarm, static_cast<const lv_font_t*>(fontText_), 0);
        lv_obj_set_style_text_color(parts.infoAlarm, lv_color_hex(kOrbitsHours), 0);

        ApplyOrbitsInfo(dialWeatherKnown_, dialTemperature_, alarmText_);
    }

    void Screen::BuildLume(void* rootPointer)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        lv_obj_set_style_bg_color(root, lv_color_black(), 0);

        // Les douze repères : un double bâton à 12 h, un bâton à 3, 6 et 9 h, un
        // point ailleurs.
        AddBlock(root, kCenter - 5, 23, 6, 22, kLume);
        AddBlock(root, kCenter + 5, 23, 6, 22, kLume);
        AddBlock(root, 337, kCenter, 22, 6, kLume);
        AddBlock(root, kCenter, 337, 6, 22, kLume);
        AddBlock(root, 23, kCenter, 22, 6, kLume);
        for (int hour = 1; hour < 12; hour++)
        {
            if (hour % 3 != 0)
            {
                const lv_point_precise_t spot = Polar(hour * 30, 161);
                AddBlock(root, static_cast<int>(spot.x), static_cast<int>(spot.y), 8, 8, kLume);
            }
        }

        // Les aiguilles, de la plus basse à la plus haute (le dernier objet créé est
        // dessiné par-dessus les autres). Le halo est un trait plus large et presque
        // transparent, sous le bâton lumineux.
        parts.hourStem = AddLine(root, 4, kLumeStem, LV_OPA_COVER);
        parts.hourGlow = AddLine(root, 21, kLume, LV_OPA_20);
        parts.hourHand = AddLine(root, 11, kLume, LV_OPA_COVER);
        parts.minuteStem = AddLine(root, 4, kLumeStem, LV_OPA_COVER);
        parts.minuteGlow = AddLine(root, 18, kLume, LV_OPA_20);
        parts.minuteHand = AddLine(root, 8, kLume, LV_OPA_COVER);
        parts.secondHand = AddLine(root, 2, kLumeSecond, LV_OPA_COVER);
        parts.secondDot = AddBlock(root, kCenter, kCenter, 10, 10, kLume);

        // L'axe, par-dessus tout.
        AddBlock(root, kCenter, kCenter, 12, 12, kLumeStem);
        AddBlock(root, kCenter, kCenter, 4, 4, 0x000000);
    }

    void Screen::ApplyTime(const WatchTime& time)
    {
        if (face_ != Face::Orbits && face_ != Face::Lume)
        {
            faces::Apply(time);   // cadran fait d'images
            return;
        }

        if (face_ == Face::Orbits)
        {
            lv_arc_set_value(parts.secondArc, time.second);
            lv_arc_set_value(parts.minuteArc, time.minute * 60 + time.second);
            lv_arc_set_value(parts.hourArc, (time.hour % 12) * 60 + time.minute);

            // Les textes ne changent qu'une fois par minute ou par jour : inutile de
            // les redessiner à chaque seconde.
            if (time.minute != parts.shownMinute)
            {
                char text[8];
                snprintf(text, sizeof(text), "%02d:%02d", time.hour, time.minute);
                lv_label_set_text(parts.timeLabel, text);
                parts.shownMinute = time.minute;
            }

            if (time.day != parts.shownDay)
            {
                char text[40];
                snprintf(text, sizeof(text), "%s %d %s", kDays[time.weekday % 7], time.day,
                         kMonths[(time.month + 11) % 12]);
                lv_label_set_text(parts.dateLabel, text);
                parts.shownDay = time.day;
            }

            return;
        }

        // Cadran « Lume ». Un tour fait 360 degrés : l'aiguille des heures avance de
        // 30 degrés par heure et d'un demi-degré par minute ; celle des minutes de
        // 6 degrés par minute et d'un dixième de degré par seconde.
        const double hourAngle = (time.hour % 12) * 30.0 + time.minute * 0.5;
        const double minuteAngle = time.minute * 6.0 + time.second * 0.1;
        const double secondAngle = time.second * 6.0;

        TurnHand(parts.hourStem, parts.hourStemPoints, hourAngle, 0, 30);
        TurnHand(parts.hourGlow, parts.hourPoints, hourAngle, 34, 86);
        TurnHand(parts.hourHand, parts.hourPoints, hourAngle, 34, 86);
        TurnHand(parts.minuteStem, parts.minuteStemPoints, minuteAngle, 0, 30);
        TurnHand(parts.minuteGlow, parts.minutePoints, minuteAngle, 32, 136);
        TurnHand(parts.minuteHand, parts.minutePoints, minuteAngle, 32, 136);
        TurnHand(parts.secondHand, parts.secondPoints, secondAngle, -26, 150);

        const lv_point_precise_t dot = Polar(secondAngle, 126);
        lv_obj_set_pos(parts.secondDot, static_cast<int>(dot.x) - 5, static_cast<int>(dot.y) - 5);
    }

    void Screen::ShowWatch(Face face, const WatchTime& time)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        parts = {};   // les anciens objets viennent d'être supprimés : on oublie leurs adresses
        face_ = face;
        switch (face)
        {
            case Face::Orbits:   BuildOrbits(root); break;
            case Face::Lume:     BuildLume(root); break;
            case Face::Aurora:   faces::Build(root, assets::k_aurore, fontDial_); break;
            case Face::Atelier:  faces::Build(root, assets::k_atelier, fontDial_); break;
            case Face::Chrono:   faces::Build(root, assets::k_chrono, fontDial_); break;
            case Face::Moon:     faces::Build(root, assets::k_lune, fontDial_); break;
        }

        // La cloche du réveil : un petit symbole, à un endroit libre de chaque
        // cadran (x, y = son centre) et d'une couleur qui s'y lit bien. Elle est
        // toujours créée ; SetAlarmHint la montre ou la cache.
        struct BellSpot
        {
            int x;
            int y;
            uint32_t color;
        };
        static constexpr BellSpot kBellSpots[kFaceCount] = {
            {180, 92, 0xFFFFFF},    // Aurore : sous le repère de midi
            {180, 252, 0xFFC857},   // Orbites : jamais montrée, ce cadran a sa propre ligne (voir BuildOrbits)
            {180, 112, 0x3A3A36},   // Atelier : sous le 12, en sombre sur le cadran clair
            {180, 74, 0xFFC857},    // Chronographe : entre le repère de midi et la météo
            {100, 180, 0xE8C97A},   // Lune : à gauche, en face de la date
            {180, 112, 0xFFC857},   // Lume : sous le repère de midi
        };
        const BellSpot& spot = kBellSpots[static_cast<int>(face)];
        lv_obj_t* bell = lv_label_create(root);
        lv_obj_set_style_text_font(bell, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(bell, lv_color_hex(spot.color), 0);
        lv_label_set_text(bell, LV_SYMBOL_BELL);
        lv_obj_update_layout(bell);   // pour connaître sa taille, et la centrer
        lv_obj_set_pos(bell, spot.x - lv_obj_get_width(bell) / 2, spot.y - lv_obj_get_height(bell) / 2);
        lv_obj_set_hidden(bell, !alarmArmed_ || face == Face::Orbits);
        bell_ = bell;

        ApplyTime(time);
        mode_ = Mode::Watch;
        display_->Unlock();
    }

    void Screen::SetMenuRadio(bool playing)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        menu::SetRadioPlaying(playing);
        display_->Unlock();
    }

    void Screen::SetAlarmHint(bool armed, const std::string& next)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        alarmArmed_ = armed;
        alarmText_ = armed ? next : "";
        menu::SetAlarmText(alarmText_.c_str());

        // Un cadran est à l'écran : sa cloche suit tout de suite.
        if (mode_ == Mode::Watch && bell_ != nullptr)
        {
            lv_obj_set_hidden(static_cast<lv_obj_t*>(bell_), !armed || face_ == Face::Orbits);
            ApplyOrbitsInfo(dialWeatherKnown_, dialTemperature_, alarmText_);
        }

        display_->Unlock();
    }

    void Screen::UpdateWatch(const WatchTime& time)
    {
        if (mode_ != Mode::Watch || display_ == nullptr || !display_->Lock())
        {
            return;
        }

        ApplyTime(time);
        display_->Unlock();
    }

    // =============================================================================
    // Le menu
    // =============================================================================

    void Screen::ShowMenu(int selected)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        menu::Build(root, selected, menu::Fonts{fontTitle_, fontBig_, fontMedium_, fontSmall_});
        mode_ = Mode::Menu;
        display_->Unlock();
    }

    void Screen::SelectMenu(int selected)
    {
        if (mode_ != Mode::Menu || display_ == nullptr || !display_->Lock())
        {
            return;
        }

        menu::Select(selected);
        display_->Unlock();
    }

    // =============================================================================
    // La météo
    // =============================================================================

    void Screen::ShowWeather(const WeatherInfo& info)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        mode_ = Mode::Other;
        lv_obj_t* root = ClearScreen();

        // En haut : le paysage animé. Ses collines de devant ont la couleur de la
        // page : le bas de l'écran en est le prolongement.
        SceneSpec spec;
        spec.sky = info.sky;
        spec.night = info.night;
        spec.moonPhase = MoonPhaseIndex(static_cast<int64_t>(std::time(nullptr)));
        scene::Build(root, spec, kColorBackground);

        // Dessous, de haut en bas : la température en grand, le temps qu'il fait, le
        // lieu, les extrêmes du jour, puis les deux jours suivants. L'écran est rond :
        // plus on descend, plus les lignes doivent être courtes.
        char text[48];
        snprintf(text, sizeof(text), "%d°", info.temperature);
        lv_obj_t* temperature = AddLabel(root, text, fontBig_, kColorText, 240);
        lv_obj_align(temperature, LV_ALIGN_TOP_MID, 0, scene::kHeight - 2);

        lv_obj_t* summary = AddLabel(root, info.summary, fontText_, kColorText, 240);
        lv_obj_align(summary, LV_ALIGN_TOP_MID, 0, 214);

        if (!info.city.empty())
        {
            lv_obj_t* city = AddLabel(root, info.city, fontSmall_, kColorMuted, 280);
            lv_obj_align(city, LV_ALIGN_TOP_MID, 0, 238);
        }

        snprintf(text, sizeof(text), "%d° / %d°  ·  pluie %d %%", info.low, info.high, info.rainPercent);
        lv_obj_t* detail = AddLabel(root, text, fontSmall_, kColorBlue, 260);
        lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, 260);

        // Les jours suivants, côte à côte : le nom du jour, et dessous ses extrêmes.
        for (int i = 0; i < info.nextCount && i < 2; i++)
        {
            const int x = info.nextCount == 1 ? 0 : (i == 0 ? -50 : 50);
            lv_obj_t* name = AddLabel(root, info.next[i].label, fontSmall_, kColorMuted, 96);
            lv_obj_align(name, LV_ALIGN_TOP_MID, x, 286);

            snprintf(text, sizeof(text), "%d° / %d°", info.next[i].low, info.next[i].high);
            lv_obj_t* range = AddLabel(root, text, fontDial_, kColorText, 96);
            lv_obj_align(range, LV_ALIGN_TOP_MID, x, 304);
        }

        display_->Unlock();
    }

    void Screen::SetDialWeather(bool known, int temperature, int rainPercent)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        faces::SetWeather(known, temperature, rainPercent);
        menu::SetWeather(known, temperature, rainPercent);   // le médaillon de la Météo, dans le menu

        // Le cadran Orbites écrit lui aussi la température.
        dialWeatherKnown_ = known;
        dialTemperature_ = temperature;
        if (mode_ == Mode::Watch)
        {
            ApplyOrbitsInfo(dialWeatherKnown_, dialTemperature_, alarmText_);
        }
        display_->Unlock();
    }

    // =============================================================================
    // La radio
    // =============================================================================

    void Screen::ShowRadio(RadioSkin skin, const RadioInfo& info)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        radio::Build(root, skin, info, radio::Fonts{fontSmall_, fontDial_, fontTitle_});
        mode_ = Mode::Radio;
        display_->Unlock();
    }

    void Screen::UpdateRadio(const RadioInfo& info)
    {
        if (mode_ != Mode::Radio || display_ == nullptr || !display_->Lock())
        {
            return;
        }

        radio::Update(info);
        display_->Unlock();
    }

    void Screen::SetRadioLevel(int level)
    {
        if (mode_ != Mode::Radio || display_ == nullptr || !display_->Lock())
        {
            return;
        }

        radio::SetLevel(level);
        display_->Unlock();
    }

    // =============================================================================
    // Le jeu
    // =============================================================================

    void Screen::ShowGame(board::Motion& motion, int bestMs, int calibration)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        game::Build(root, motion, bestMs, calibration, game::Fonts{fontSmall_, fontDial_, fontText_, fontTitle_, fontBig_});
        mode_ = Mode::Game;
        display_->Unlock();
    }

    GameStatus Screen::ReadGame()
    {
        return game::Read();   // des valeurs « atomiques » : pas besoin du verrou de l'écran
    }

    // =============================================================================
    // Le réveil
    // =============================================================================

    void Screen::ShowAlarm(const AlarmInfo& info)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        alarm::BuildList(root, info, alarm::Fonts{fontSmall_, fontDial_, fontText_, fontTitle_, fontBig_, fontHuge_});
        mode_ = Mode::Alarm;
        display_->Unlock();
    }

    void Screen::ShowAlarmTime(int hour, int minute)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        alarm::BuildCrown(root, hour, minute, alarm::Fonts{fontSmall_, fontDial_, fontText_, fontTitle_, fontBig_, fontHuge_});
        mode_ = Mode::Alarm;
        display_->Unlock();
    }

    bool Screen::ReadAlarmTime(int& hour, int& minute)
    {
        if (mode_ != Mode::Alarm || display_ == nullptr || !display_->Lock())
        {
            return false;
        }

        const bool known = alarm::ReadTime(hour, minute);
        display_->Unlock();
        return known;
    }

    void Screen::ShowAlarmOptions(const AlarmInfo& info)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        alarm::BuildOptions(root, info, alarm::Fonts{fontSmall_, fontDial_, fontText_, fontTitle_, fontBig_, fontHuge_});
        mode_ = Mode::Alarm;
        display_->Unlock();
    }

    void Screen::ShowAlarmRinging(int hour, int minute, const std::string& line)
    {
        if (display_ == nullptr || !display_->Lock())
        {
            return;
        }

        lv_obj_t* root = ClearScreen();
        alarm::BuildRinging(root, hour, minute, line,
                            alarm::Fonts{fontSmall_, fontDial_, fontText_, fontTitle_, fontBig_, fontHuge_});
        mode_ = Mode::Alarm;
        display_->Unlock();
    }

    void Screen::SetAlarmDawn(int permille)
    {
        if (mode_ != Mode::Alarm || display_ == nullptr || !display_->Lock())
        {
            return;
        }

        alarm::SetDawn(permille);
        display_->Unlock();
    }

    // =============================================================================
    // Les gestes
    // =============================================================================

    void Screen::OnScreenPressing(void* event)
    {
        auto* screen = static_cast<Screen*>(lv_event_get_user_data(static_cast<lv_event_t*>(event)));
        if (screen->mode_ != Mode::Alarm)
        {
            return;
        }

        // Nous sommes dans la tâche de LVGL, écran déjà verrouillé : la couronne
        // peut être redessinée tout de suite, elle suit ainsi le doigt sans retard.
        lv_point_t point;
        lv_indev_get_point(lv_indev_active(), &point);
        alarm::Drag(point.x, point.y);
    }

    void Screen::OnScreenClicked(void* event)
    {
        auto* screen = static_cast<Screen*>(lv_event_get_user_data(static_cast<lv_event_t*>(event)));

        if (screen->mode_ == Mode::Radio)
        {
            // La radio : le bouton est reconnu d'après l'endroit où le doigt s'est posé.
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            RadioAction action;
            if (radio::HitTest(point.x, point.y, action))
            {
                if (screen->radioHandler_ != nullptr)
                {
                    screen->radioHandler_(action);
                }
            }
            else if (screen->gestureHandler_ != nullptr)
            {
                // À côté des boutons : un simple appui, comme sur un cadran.
                screen->gestureHandler_(Gesture::Tap);
            }

            return;
        }

        if (screen->mode_ == Mode::Game)
        {
            // Le jeu traite lui-même ses appuis (nous sommes dans la tâche de LVGL).
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            game::Click(point.x, point.y);
            return;
        }

        if (screen->mode_ == Mode::Alarm)
        {
            // Le réveil : un bouton, la couronne, ou un simple appui à côté.
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            AlarmAction action;
            const alarm::Hit hit = alarm::Click(point.x, point.y, action);
            if (hit == alarm::Hit::Action && screen->alarmHandler_ != nullptr)
            {
                screen->alarmHandler_(action);
            }
            else if (hit == alarm::Hit::None && screen->gestureHandler_ != nullptr)
            {
                screen->gestureHandler_(Gesture::Tap);
            }

            return;
        }

        if (screen->gestureHandler_ == nullptr)
        {
            return;
        }

        // Un cadran, ou une page sans bouton sous le doigt (la météo, par exemple) :
        // un simple appui. C'est le programme qui compte s'il y en a deux de suite.
        if (screen->mode_ == Mode::Watch || screen->mode_ == Mode::Other)
        {
            screen->gestureHandler_(Gesture::Tap);
            return;
        }

        if (screen->mode_ == Mode::Menu)
        {
            // Où le doigt s'est-il posé ? Sur un petit médaillon de côté : on y va.
            // Sur le grand médaillon du milieu : on ouvre l'entrée. Ailleurs (le
            // nom de l'entrée, les points du bas) : rien, pour ne pas ouvrir une
            // entrée par mégarde.
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);

            // Le grand médaillon : un disque de 80 de rayon, centré en (180, 134),
            // avec une petite marge pour le doigt (mêmes mesures que MenuView).
            constexpr int kMedalX = 180, kMedalY = 134, kMedalReach = 86;
            constexpr int kBandTop = 54, kBandBottom = 214;   // la hauteur occupée par les médaillons
            const int dx = point.x - kMedalX;
            const int dy = point.y - kMedalY;
            if (dx * dx + dy * dy <= kMedalReach * kMedalReach)
            {
                screen->gestureHandler_(Gesture::Tap);
            }
            else if (point.y >= kBandTop && point.y <= kBandBottom && (point.x < 95 || point.x > 265))
            {
                screen->gestureHandler_(point.x < 95 ? Gesture::Previous : Gesture::Next);
            }
        }
    }

    void Screen::OnScreenGesture(void* event)
    {
        auto* screen = static_cast<Screen*>(lv_event_get_user_data(static_cast<lv_event_t*>(event)));
        if (screen->gestureHandler_ == nullptr)
        {
            return;
        }

        // La couronne et la sonnerie du réveil gardent les glissements pour elles :
        // tourner le doigt sur le bord ne doit pas faire quitter l'écran.
        if (screen->mode_ == Mode::Alarm && alarm::OwnsGestures())
        {
            return;
        }

        // Le périphérique d'entrée en cours (le tactile) dit dans quel sens le doigt a glissé.
        lv_indev_t* input = lv_indev_active();
        Gesture gesture;
        switch (lv_indev_get_gesture_dir(input))
        {
            case LV_DIR_LEFT:   gesture = Gesture::Next; break;
            case LV_DIR_RIGHT:  gesture = Gesture::Previous; break;
            case LV_DIR_TOP:
            case LV_DIR_BOTTOM: gesture = Gesture::Back; break;
            default: return;
        }

        // « Attends que le doigt se lève » : sans cela, LVGL enverrait aussi un appui
        // à la fin du glissement.
        lv_indev_wait_release(input);
        screen->gestureHandler_(gesture);
    }

} // namespace rond::ui

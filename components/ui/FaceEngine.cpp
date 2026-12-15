// ============================================================================
// FaceEngine.cpp — Les cadrans faits d'images
// ============================================================================
// LVGL sait afficher une image et la faire tourner autour d'un point. Une
// aiguille est donc une image étroite, dessinée pointe en haut ; pour la mettre
// à 3 heures, on la tourne de 90 degrés autour de son pivot. Les angles se
// donnent en DIXIÈMES de degré : un tour = 3600.
// ============================================================================
#include "FaceEngine.h"

#include <cstdio>
#include <cstring>
#include <ctime>

#include "lvgl.h"

namespace rond::ui::faces {

    namespace {

        // Le paquet d'images, rangé dans le firmware par l'éditeur de liens
        // (EMBED_FILES dans CMakeLists.txt). Il reste dans la mémoire flash : les
        // images ne prennent pas de mémoire vive.
        extern const uint8_t kPackStart[] asm("_binary_faces_bin_start");

        constexpr int kMaxSprites = 12;
        constexpr int kMaxTexts = 4;
        constexpr int kGearPeriodMs = 100;     // les roues avancent dix fois par seconde
        constexpr int kFullTurn = 3600;        // un tour, en dixièmes de degré
        constexpr int kMoonWindow = 62;        // diamètre de la fenêtre de la lune
        constexpr uint32_t kMoonSky = 0x0A1736;

        // Une lunaison dure 29,53 jours. Repère : la nouvelle lune du 6 janvier 2000
        // à 18 h 14 (temps universel), soit 10 962,76 jours après le 1er janvier 1970.
        constexpr double kLunarMonthDays = 29.530588853;
        constexpr double kNewMoonDay = 10962.76;

        const char* const kShortDays[] = {"dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam."};

        // L'état du cadran affiché (un seul à la fois).
        const FaceSpec* current = nullptr;
        lv_image_dsc_t backgroundImage;                // la « fiche » que LVGL attend pour chaque image
        lv_image_dsc_t spriteImages[kMaxSprites];
        lv_obj_t* spriteObjects[kMaxSprites];
        lv_obj_t* textLabels[kMaxTexts];
        lv_obj_t* moonShadow = nullptr;
        lv_timer_t* gearTimer = nullptr;
        int shownDay = -1;

        // La météo du moment, gardée ici pour que chaque cadran construit l'affiche.
        bool weatherKnown = false;
        int weatherTemperature = 0;
        int weatherRain = 0;

        // Écrit la température ou le risque de pluie dans un texte du cadran.
        void WriteWeather(lv_obj_t* label, TextRole role)
        {
            char text[12] = "";
            if (role == TextRole::Temperature)
            {
                weatherKnown ? snprintf(text, sizeof(text), "%d°", weatherTemperature) : snprintf(text, sizeof(text), "--°");
            }
            else if (role == TextRole::Rain)
            {
                weatherKnown ? snprintf(text, sizeof(text), "%d%%", weatherRain) : snprintf(text, sizeof(text), "--%%");
            }

            lv_label_set_text(label, text);
        }

        // Remplit la fiche d'une image : son format, ses dimensions, et l'adresse de
        // ses points dans le paquet.
        void Describe(lv_image_dsc_t& description, const FaceImage& image)
        {
            const uint32_t bytesPerPoint = image.alpha ? 4 : 2;
            memset(&description, 0, sizeof(description));
            description.header.magic = LV_IMAGE_HEADER_MAGIC;
            description.header.cf = image.alpha ? LV_COLOR_FORMAT_ARGB8888 : LV_COLOR_FORMAT_RGB565;
            description.header.w = image.width;
            description.header.h = image.height;
            description.header.stride = image.width * bytesPerPoint;   // octets par ligne
            description.data_size = image.width * image.height * bytesPerPoint;
            description.data = kPackStart + image.offset;
        }

        // Appelée par LVGL dix fois par seconde : tourne chaque roue selon le temps
        // écoulé. Une roue de N dents avance d'une dent par seconde : elle fait donc
        // un tour en N secondes, quelle que soit sa taille.
        void TurnGears(lv_timer_t*)
        {
            if (current == nullptr)
            {
                return;
            }

            const int64_t elapsedMs = lv_tick_get();   // millisecondes depuis le démarrage de LVGL
            for (int i = 0; i < current->spriteCount; i++)
            {
                const FaceSprite& sprite = current->sprites[i];
                if (sprite.role != SpriteRole::Gear || sprite.param == 0)
                {
                    continue;
                }

                const int teeth = sprite.param > 0 ? sprite.param : -sprite.param;
                int angle = static_cast<int>((elapsedMs * kFullTurn / (1000LL * teeth)) % kFullTurn);
                if (sprite.param < 0)
                {
                    angle = kFullTurn - angle;   // sens inverse
                }

                lv_image_set_rotation(spriteObjects[i], angle);
            }
        }

        // La part de la lunaison écoulée : 0 = nouvelle lune, 0,5 = pleine lune.
        double MoonPhase()
        {
            const double days = static_cast<double>(std::time(nullptr)) / 86400.0;
            double phase = (days - kNewMoonDay) / kLunarMonthDays;
            phase -= static_cast<long>(phase);   // ne garde que la partie après la virgule
            return phase < 0 ? phase + 1 : phase;
        }
    }

    void Build(void* rootPointer, const FaceSpec& spec, const void* font)
    {
        Stop();
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        lv_obj_set_style_bg_color(root, lv_color_black(), 0);

        // 1. Le fond.
        Describe(backgroundImage, spec.background);
        lv_obj_t* background = lv_image_create(root);
        lv_image_set_src(background, &backgroundImage);
        lv_obj_set_pos(background, 0, 0);

        // 2. Les textes, sous les aiguilles.
        for (int i = 0; i < spec.textCount && i < kMaxTexts; i++)
        {
            const FaceText& text = spec.texts[i];
            lv_obj_t* label = lv_label_create(root);
            lv_obj_set_width(label, 80);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(text.color), 0);
            lv_obj_set_pos(label, text.x - 40, text.y - 9);
            WriteWeather(label, text.role);   // vide pour les autres textes, que Apply remplira
            textLabels[i] = label;
        }

        // 3. Les pièces, dans l'ordre : chacune recouvre les précédentes.
        bool hasGears = false;
        for (int i = 0; i < spec.spriteCount && i < kMaxSprites; i++)
        {
            const FaceSprite& sprite = spec.sprites[i];
            Describe(spriteImages[i], sprite.image);
            lv_obj_t* parent = root;
            int x = sprite.x - sprite.pivotX;
            int y = sprite.y - sprite.pivotY;

            if (sprite.role == SpriteRole::Moon)
            {
                // La lune vit dans une fenêtre ronde : un conteneur qui coupe tout ce
                // qui dépasse de son cercle (≈ ClipToBounds en WPF). L'ombre, un disque
                // de la couleur du ciel, y glissera devant la lune.
                lv_obj_t* window = lv_obj_create(root);
                lv_obj_remove_style_all(window);
                lv_obj_set_size(window, kMoonWindow, kMoonWindow);
                lv_obj_set_pos(window, sprite.x - kMoonWindow / 2, sprite.y - kMoonWindow / 2);
                lv_obj_set_style_radius(window, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_clip_corner(window, true, 0);
                lv_obj_set_clickable(window, false);
                lv_obj_set_scrollable(window, false);
                parent = window;
                x = kMoonWindow / 2 - sprite.pivotX;
                y = kMoonWindow / 2 - sprite.pivotY;
            }

            lv_obj_t* image = lv_image_create(parent);
            lv_image_set_src(image, &spriteImages[i]);
            lv_obj_set_pos(image, x, y);
            lv_image_set_pivot(image, sprite.pivotX, sprite.pivotY);
            lv_image_set_antialias(image, true);   // lisse les bords quand l'image est tournée
            spriteObjects[i] = image;
            hasGears = hasGears || sprite.role == SpriteRole::Gear;

            if (sprite.role == SpriteRole::Moon)
            {
                moonShadow = lv_obj_create(parent);
                lv_obj_remove_style_all(moonShadow);
                lv_obj_set_size(moonShadow, 42, 42);
                lv_obj_set_style_radius(moonShadow, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_color(moonShadow, lv_color_hex(kMoonSky), 0);
                lv_obj_set_style_bg_opa(moonShadow, LV_OPA_COVER, 0);
                lv_obj_set_clickable(moonShadow, false);
            }
        }

        current = &spec;
        shownDay = -1;
        if (hasGears)
        {
            // Un minuteur de LVGL (≈ DispatcherTimer) : il appelle TurnGears dans la
            // tâche de LVGL, sans que la tâche principale ait à s'en occuper.
            gearTimer = lv_timer_create(TurnGears, kGearPeriodMs, nullptr);
            TurnGears(nullptr);
        }
    }

    void Apply(const WatchTime& time)
    {
        if (current == nullptr)
        {
            return;
        }

        // Les aiguilles. Rappel : les angles sont en dixièmes de degré.
        for (int i = 0; i < current->spriteCount && i < kMaxSprites; i++)
        {
            int angle = 0;
            switch (current->sprites[i].role)
            {
                case SpriteRole::Hour:     angle = (time.hour % 12) * 300 + time.minute * 5; break;   // 30° par heure, 0,5° par minute
                case SpriteRole::Minute:   angle = time.minute * 60 + time.second; break;            // 6° par minute, 0,1° par seconde
                case SpriteRole::Second:   angle = time.second * 60; break;                          // 6° par seconde
                case SpriteRole::Weekday:  angle = ((time.weekday + 6) % 7) * kFullTurn / 7; break;  // lundi en haut
                case SpriteRole::Day24:    angle = (time.hour * 60 + time.minute) * 5 / 2; break;    // un tour en 1440 minutes
                case SpriteRole::DateRing: angle = time.day * kFullTurn / 31; break;
                default: continue;   // roues, lune, pièces fixes : rien à faire ici
            }

            lv_image_set_rotation(spriteObjects[i], angle);
        }

        // Ce qui ne change qu'une fois par jour : la date et la lune.
        if (time.day == shownDay)
        {
            return;
        }

        shownDay = time.day;
        for (int i = 0; i < current->textCount && i < kMaxTexts; i++)
        {
            char text[16];
            if (current->texts[i].role == TextRole::DateShort)
            {
                snprintf(text, sizeof(text), "%s %d", kShortDays[time.weekday % 7], time.day);
            }
            else if (current->texts[i].role == TextRole::DayNumber)
            {
                snprintf(text, sizeof(text), "%d", time.day);
            }
            else
            {
                continue;
            }

            lv_label_set_text(textLabels[i], text);
        }

        if (moonShadow != nullptr)
        {
            // L'ombre recouvre toute la lune à la nouvelle lune, puis s'en va vers la
            // gauche jusqu'à la pleine lune ; elle revient ensuite par la droite.
            const double phase = MoonPhase();
            const double shift = phase < 0.5 ? -80.0 * phase : 80.0 * (1.0 - phase);
            lv_obj_set_pos(moonShadow, kMoonWindow / 2 - 21 + static_cast<int>(shift), kMoonWindow / 2 - 21);
        }
    }

    void SetWeather(bool known, int temperature, int rainPercent)
    {
        weatherKnown = known;
        weatherTemperature = temperature;
        weatherRain = rainPercent;

        // Un cadran à images est à l'écran : ses textes de météo se mettent à jour.
        for (int i = 0; current != nullptr && i < current->textCount && i < kMaxTexts; i++)
        {
            const TextRole role = current->texts[i].role;
            if (role == TextRole::Temperature || role == TextRole::Rain)
            {
                WriteWeather(textLabels[i], role);
            }
        }
    }

    const uint8_t* ImageData(const FaceImage& image)
    {
        return kPackStart + image.offset;
    }

    void Stop()
    {
        if (gearTimer != nullptr)
        {
            lv_timer_delete(gearTimer);
            gearTimer = nullptr;
        }

        current = nullptr;
        moonShadow = nullptr;
    }

} // namespace rond::ui::faces

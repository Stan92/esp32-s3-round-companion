// ============================================================================
// WeatherScene.cpp — La scène météo animée
// ============================================================================
// Principe : Build() crée les objets de la scène dans l'ordre où ils se
// recouvrent (le ciel, les étoiles, la lune ou le soleil, les collines, puis la
// pluie, les nuages...) et lance pour chacun une animation LVGL sans fin. Quand
// l'écran est effacé, ces objets sont supprimés ; LVGL arrête alors d'elle-même
// leurs animations.
//
// Une animation LVGL (lv_anim) fait varier un nombre entre deux valeurs pendant
// une durée, et appelle à chaque image une petite fonction qui applique ce nombre
// à l'objet : un décalage, une opacité, un angle. Comparaison C# : une
// DoubleAnimation WPF avec RepeatBehavior.Forever.
//
// L'écran est rond : en haut, il est étroit. Ce qui compte est donc placé vers le
// milieu de la scène ; ce qui passe dans les coins disparaît derrière le bord.
// ============================================================================
#include "WeatherScene.h"

#include <cmath>

#include "lvgl.h"
#include "WeatherSprites.h"   // les dessins, fabriqués par tools/weather/build_sprites.py

namespace rond::ui {

    int MoonPhaseIndex(int64_t epochSeconds)
    {
        // Une nouvelle lune de référence : le 6 janvier 2000 à 18 h 14 UTC.
        constexpr double kReferenceNewMoon = 947182440.0;
        // La durée d'un cycle (d'une nouvelle lune à la suivante) : 29,530588853 jours.
        constexpr double kCycleSeconds = 29.530588853 * 86400.0;

        double age = std::fmod(static_cast<double>(epochSeconds) - kReferenceNewMoon, kCycleSeconds);
        if (age < 0)
        {
            age += kCycleSeconds;
        }

        // Le cycle est découpé en huit parts égales, centrées sur les huit phases : la
        // nouvelle lune couvre le dernier seizième du cycle et le premier.
        return static_cast<int>(age / kCycleSeconds * 8.0 + 0.5) % 8;
    }

    namespace scene {

        namespace {
            // ---- Les couleurs ----
            // Le ciel, pour chaque temps, de jour puis de nuit (dans l'ordre de SceneSky).
            constexpr uint32_t kSkyDay[6] = {0x2A6FA8, 0x4A6A85, 0x3A5166, 0x5B7388, 0x2A3441, 0x56687A};
            constexpr uint32_t kSkyNight[6] = {0x0C1626, 0x111B28, 0x0F1822, 0x172330, 0x0A1018, 0x151E28};
            constexpr uint32_t kColorSun = 0xFFC857;
            constexpr uint32_t kColorMoonLit = 0xFFE9A6;     // la partie éclairée de la lune : jaune pâle
            constexpr uint32_t kColorMoonDark = 0x2B3D4F;    // sa partie dans l'ombre
            constexpr uint32_t kColorStar = 0xEEF2F5;
            constexpr uint32_t kColorDrop = 0x7CC4F0;
            constexpr uint32_t kColorFog = 0xB7C5D0;

            // ---- Les positions ----
            constexpr int kCenterX = 180;          // le soleil ou la lune par ciel dégagé : au milieu
            constexpr int kCenterY = 76;
            constexpr int kCornerX = 258;          // sinon : en haut à droite, à côté des nuages
            constexpr int kCornerY = 64;
            constexpr int kHillsTop = kHeight - sprites::kHillsFrontHeight;
            constexpr int kFallTop = 84;           // d'où partent les gouttes et les flocons (derrière les nuages)
            constexpr int kFallDistance = 62;      // de quoi sortir par le bas de la scène
            constexpr int kDrift = 18;             // l'amplitude du va-et-vient des nuages et du brouillard
            constexpr int kCloudFrom = -130;       // un nuage qui traverse entre par la gauche…
            constexpr int kCloudTo = 370;          // …et sort par la droite

            // ---- Les dessins ----
            // LVGL décrit une image par une petite structure (taille, format, adresse des
            // points). Elle ne recopie pas les points : ces structures vivent autant que
            // le programme.
            struct Sprite
            {
                lv_image_dsc_t description = {};
                int width = 0;
                int height = 0;
            };

            Sprite MakeSprite(const uint8_t* data, int width, int height)
            {
                Sprite sprite;
                sprite.width = width;
                sprite.height = height;
                sprite.description.header.magic = LV_IMAGE_HEADER_MAGIC;
                sprite.description.header.cf = LV_COLOR_FORMAT_A8;   // un octet d'opacité par point
                sprite.description.header.w = width;
                sprite.description.header.h = height;
                sprite.description.header.stride = width;            // octets par ligne
                sprite.description.data_size = width * height;
                sprite.description.data = data;
                return sprite;
            }

            // Tous les dessins, préparés au premier appel (une variable « static » locale
            // n'est construite qu'une fois ; ≈ Lazy<T> en C#).
            struct Sprites
            {
                Sprite cloud[3];   // petit, moyen, grand
                Sprite hillsBack, hillsFront, rays, bolt, drop, dropFar;
                Sprite moon[8];    // la partie éclairée, par phase ; la case 0 (nouvelle lune) reste vide
            };

            const Sprites& AllSprites()
            {
                using namespace sprites;
                static const Sprites all = [] {
                    Sprites s;
                    s.cloud[0] = MakeSprite(kCloudSmall, kCloudSmallWidth, kCloudSmallHeight);
                    s.cloud[1] = MakeSprite(kCloudMedium, kCloudMediumWidth, kCloudMediumHeight);
                    s.cloud[2] = MakeSprite(kCloudLarge, kCloudLargeWidth, kCloudLargeHeight);
                    s.hillsBack = MakeSprite(kHillsBack, kHillsBackWidth, kHillsBackHeight);
                    s.hillsFront = MakeSprite(kHillsFront, kHillsFrontWidth, kHillsFrontHeight);
                    s.rays = MakeSprite(kRays, kRaysWidth, kRaysHeight);
                    s.bolt = MakeSprite(kBolt, kBoltWidth, kBoltHeight);
                    s.drop = MakeSprite(kDrop, kDropWidth, kDropHeight);
                    s.dropFar = MakeSprite(kDropFar, kDropFarWidth, kDropFarHeight);
                    s.moon[1] = MakeSprite(kMoon1, kMoon1Width, kMoon1Height);
                    s.moon[2] = MakeSprite(kMoon2, kMoon2Width, kMoon2Height);
                    s.moon[3] = MakeSprite(kMoon3, kMoon3Width, kMoon3Height);
                    s.moon[4] = MakeSprite(kMoon4, kMoon4Width, kMoon4Height);
                    s.moon[5] = MakeSprite(kMoon5, kMoon5Width, kMoon5Height);
                    s.moon[6] = MakeSprite(kMoon6, kMoon6Width, kMoon6Height);
                    s.moon[7] = MakeSprite(kMoon7, kMoon7Width, kMoon7Height);
                    return s;
                }();
                return all;
            }

            // Les objets de l'orage, que son animation doit retrouver.
            lv_obj_t* stormFlash = nullptr;   // le voile blanc qui illumine le ciel
            lv_obj_t* stormBolt = nullptr;    // l'éclair

            // ---- Les briques ----

            // Un rectangle nu : sans bordure ni marge, qui ne défile pas et ne capte pas
            // le doigt. opacity : de 0 (invisible) à 255 (plein).
            lv_obj_t* AddBox(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color, int opacity, int radius)
            {
                lv_obj_t* box = lv_obj_create(parent);
                lv_obj_remove_style_all(box);
                lv_obj_set_pos(box, x, y);
                lv_obj_set_size(box, width, height);
                lv_obj_set_style_bg_color(box, lv_color_hex(color), 0);
                lv_obj_set_style_bg_opa(box, static_cast<lv_opa_t>(opacity), 0);
                lv_obj_set_style_radius(box, radius, 0);
                lv_obj_set_scrollable(box, false);
                lv_obj_set_clickable(box, false);
                return box;
            }

            // Un disque, donné par son centre et son rayon.
            lv_obj_t* AddDisc(lv_obj_t* parent, int centerX, int centerY, int radius, uint32_t color, int opacity)
            {
                return AddBox(parent, centerX - radius, centerY - radius, 2 * radius, 2 * radius, color, opacity,
                              LV_RADIUS_CIRCLE);
            }

            // Un dessin, peint de la couleur donnée (un dessin A8 n'a pas de couleur à lui).
            lv_obj_t* AddSprite(lv_obj_t* parent, const Sprite& sprite, int x, int y, uint32_t color, int opacity = 255)
            {
                lv_obj_t* image = lv_image_create(parent);
                lv_image_set_src(image, &sprite.description);
                lv_obj_set_pos(image, x, y);
                lv_obj_set_style_image_recolor(image, lv_color_hex(color), 0);
                lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
                lv_obj_set_style_image_opa(image, static_cast<lv_opa_t>(opacity), 0);
                return image;
            }

            // Un nuage à deux tons : la même forme deux fois, la sombre décalée de
            // 4 points vers le bas (c'est l'ombre du dessous), la claire par-dessus. Les
            // deux sont rangées dans une boîte invisible : déplacer la boîte déplace le
            // nuage entier.   size : 0 petit, 1 moyen, 2 grand.
            lv_obj_t* AddCloud(lv_obj_t* parent, int size, int x, int y, uint32_t light, uint32_t dark)
            {
                const Sprite& sprite = AllSprites().cloud[size];
                lv_obj_t* box = AddBox(parent, x, y, sprite.width, sprite.height + 4, 0, 0, 0);
                AddSprite(box, sprite, 0, 4, dark);
                AddSprite(box, sprite, 0, 0, light);
                return box;
            }

            // ---- Les fonctions appelées par LVGL à chaque image d'une animation ----
            // Chacune reçoit l'objet animé et la valeur du moment.

            void AnimateX(void* object, int32_t offset)
            {
                lv_obj_set_style_translate_x(static_cast<lv_obj_t*>(object), offset, 0);
            }

            void AnimateY(void* object, int32_t offset)
            {
                lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(object), offset, 0);
            }

            void AnimateBoxOpacity(void* object, int32_t opacity)
            {
                lv_obj_set_style_bg_opa(static_cast<lv_obj_t*>(object), static_cast<lv_opa_t>(opacity), 0);
            }

            void AnimateRotation(void* object, int32_t degrees)
            {
                // LVGL compte les angles en dixièmes de degré. La valeur reçue avance par
                // degrés entiers : l'image n'est redessinée que quand l'angle a changé.
                auto* image = static_cast<lv_obj_t*>(object);
                if (lv_image_get_rotation(image) != degrees * 10)
                {
                    lv_image_set_rotation(image, degrees * 10);
                }
            }

            // Lance une animation sans fin.
            //   from, to   : les deux valeurs extrêmes ;
            //   durationMs : le temps pour aller de l'une à l'autre ;
            //   backAndForth : true = aller puis retour, en douceur (un balancement) ;
            //                  false = aller seulement, à vitesse constante, puis on repart ;
            //   startAtMs  : l'animation démarre comme si ce temps était déjà écoulé. Deux
            //                objets animés de la même façon ne bougent ainsi pas à l'unisson.
            void Loop(void* object, lv_anim_exec_xcb_t apply, int from, int to, int durationMs, bool backAndForth,
                      int startAtMs = 0)
            {
                lv_anim_t animation;
                lv_anim_init(&animation);
                lv_anim_set_var(&animation, object);
                lv_anim_set_exec_cb(&animation, apply);
                lv_anim_set_values(&animation, from, to);
                lv_anim_set_duration(&animation, durationMs);
                if (backAndForth)
                {
                    lv_anim_set_reverse_duration(&animation, durationMs);
                    lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
                }
                else
                {
                    lv_anim_set_path_cb(&animation, lv_anim_path_linear);
                }
                lv_anim_set_repeat_count(&animation, LV_ANIM_REPEAT_INFINITE);
                animation.act_time = startAtMs % durationMs;   // le temps déjà écoulé au départ
                lv_anim_start(&animation);                     // LVGL recopie la structure
            }

            // Un tirage « au hasard » mais toujours le même d'un démarrage à l'autre : la
            // scène a ainsi la même allure à chaque fois. (Générateur congruentiel : une
            // multiplication, une addition.)
            int Scatter(uint32_t& seed, int maximum)
            {
                seed = seed * 1664525u + 1013904223u;
                return static_cast<int>((seed >> 8) % static_cast<uint32_t>(maximum));
            }

            // La valeur d'une courbe faite de segments, donnée par ses points (instant en
            // pour cent du cycle, valeur), à l'instant « percent ».
            struct Key
            {
                int percent;
                int value;
            };

            int Interpolate(const Key* keys, int count, int percent)
            {
                for (int i = 1; i < count; i++)
                {
                    if (percent <= keys[i].percent)
                    {
                        const int span = keys[i].percent - keys[i - 1].percent;
                        return keys[i - 1].value + (keys[i].value - keys[i - 1].value) * (percent - keys[i - 1].percent) / span;
                    }
                }
                return keys[count - 1].value;
            }

            // -----------------------------------------------------------------------
            // Les éléments de la scène
            // -----------------------------------------------------------------------
            void AddStars(lv_obj_t* root)
            {
                // Seize étoiles à des places fixes ; une sur deux scintille, chacune à son rythme.
                constexpr int kStars[16][2] = {
                    {88, 52}, {117, 88}, {135, 44}, {232, 54}, {258, 100}, {284, 74}, {99, 110}, {75, 80},
                    {157, 64}, {211, 92}, {188, 40}, {245, 42}, {144, 104}, {289, 106}, {109, 66}, {219, 68},
                };
                uint32_t seed = 3;
                for (int i = 0; i < 16; i++)
                {
                    const int size = i % 4 == 0 ? 3 : 2;
                    lv_obj_t* star = AddBox(root, kStars[i][0], kStars[i][1], size, size, kColorStar, 200, LV_RADIUS_CIRCLE);
                    if (i % 2 == 0)
                    {
                        Loop(star, AnimateBoxOpacity, 200, 40, 1300, true, Scatter(seed, 2600));
                    }
                }
            }

            void AddMoon(lv_obj_t* root, int centerX, int centerY, int phase)
            {
                // Deux halos, puis le disque entier dans l'ombre, puis la partie éclairée par-dessus.
                AddDisc(root, centerX, centerY, 44, kColorMoonLit, 18);
                AddDisc(root, centerX, centerY, 32, kColorMoonLit, 30);
                AddDisc(root, centerX, centerY, 19, kColorMoonDark, 255);
                if (phase >= 1 && phase <= 7)
                {
                    const Sprite& lit = AllSprites().moon[phase];
                    AddSprite(root, lit, centerX - lit.width / 2, centerY - lit.height / 2, kColorMoonLit);
                }
                // Phase 0 : nouvelle lune, rien n'est éclairé.
            }

            void AddSun(lv_obj_t* root, int centerX, int centerY, bool rays, int opacityPercent)
            {
                const int full = 255 * opacityPercent / 100;

                // Le grand halo « respire » : son opacité monte et redescend lentement.
                lv_obj_t* halo = AddDisc(root, centerX, centerY, 44, kColorSun, 18 * opacityPercent / 100);
                Loop(halo, AnimateBoxOpacity, 12 * opacityPercent / 100, 34 * opacityPercent / 100, 2000, true);
                AddDisc(root, centerX, centerY, 32, kColorSun, 30 * opacityPercent / 100);

                if (rays)
                {
                    // Les rayons : une image qui fait un tour sur elle-même en 24 secondes.
                    const Sprite& sprite = AllSprites().rays;
                    lv_obj_t* image = AddSprite(root, sprite, centerX - sprite.width / 2, centerY - sprite.height / 2, kColorSun);
                    lv_image_set_pivot(image, sprite.width / 2, sprite.height / 2);   // elle tourne autour de son centre
                    Loop(image, AnimateRotation, 0, 360, 24000, false);
                }

                AddDisc(root, centerX, centerY, 18, kColorSun, full);
            }

            void AddHills(lv_obj_t* root, uint32_t groundColor)
            {
                // Deux silhouettes : celle du fond éclaircit un peu le ciel (du blanc très
                // transparent : elle va avec tous les ciels) ; celle de devant a la couleur
                // de la page, qui commence juste dessous.
                AddSprite(root, AllSprites().hillsBack, 0, kHillsTop, 0xFFFFFF, 18);
                AddSprite(root, AllSprites().hillsFront, 0, kHillsTop, groundColor, 255);
            }

            void AddClouds(lv_obj_t* root)
            {
                // Trois nuages qui traversent la scène de gauche à droite, à des hauteurs,
                // des vitesses et des teintes différentes ; le plus clair, le plus gros,
                // passe devant.
                Loop(AddCloud(root, 1, 0, 36, 0x7F94A6, 0x5C7184), AnimateX, kCloudFrom, kCloudTo, 46000, false, 30000);
                Loop(AddCloud(root, 0, 0, 72, 0x62788B, 0x475B6D), AnimateX, kCloudFrom, kCloudTo, 38000, false, 6000);
                Loop(AddCloud(root, 2, 0, 48, 0xD3DEE7, 0x9DB0BF), AnimateX, kCloudFrom, kCloudTo, 30000, false, 14000);
            }

            void AddRain(lv_obj_t* root, int count)
            {
                // Les gouttes partent de derrière les nuages et sortent par le bas. Une sur
                // trois est « au loin » : plus petite, plus pâle et plus lente, ce qui donne
                // de la profondeur.
                const Sprites& all = AllSprites();
                uint32_t seed = 7;
                for (int i = 0; i < count; i++)
                {
                    const int x = 76 + (284 - 76) * i / (count - 1) + Scatter(seed, 11) - 5;
                    const bool far = i % 3 == 1;
                    lv_obj_t* drop = AddSprite(root, far ? all.dropFar : all.drop, x, kFallTop, kColorDrop, far ? 115 : 255);
                    const int duration = far ? 1400 : 900;
                    Loop(drop, AnimateY, 0, kFallDistance, duration, false, Scatter(seed, duration));
                }
            }

            void AddSnow(lv_obj_t* root)
            {
                // Les flocons descendent lentement en se balançant ; les petits, plus pâles,
                // sont « au loin » et tombent moins vite.
                constexpr int kSizes[5] = {4, 6, 3, 7, 5};
                constexpr int kCount = 13;
                uint32_t seed = 11;
                for (int i = 0; i < kCount; i++)
                {
                    const int x = 74 + (286 - 74) * i / (kCount - 1) + Scatter(seed, 13) - 6;
                    const int size = kSizes[i % 5];
                    const bool far = size < 5;
                    lv_obj_t* flake = AddBox(root, x, kFallTop, size, size, kColorStar, far ? 150 : 255, LV_RADIUS_CIRCLE);
                    const int duration = far ? 5000 : 3400;
                    Loop(flake, AnimateY, 0, kFallDistance, duration, false, Scatter(seed, duration));
                    Loop(flake, AnimateX, -4, 5, 1100 + Scatter(seed, 600), true, Scatter(seed, 1000));
                }
            }

            // Appelée par LVGL à chaque image de l'orage : règle l'éclair et le voile.
            void AnimateStorm(void*, int32_t elapsedMs)
            {
                if (stormFlash == nullptr || stormBolt == nullptr)
                {
                    return;
                }

                // Rien pendant 84 % du cycle, puis un éclair double : fort, presque éteint, fort, fini.
                constexpr Key kBolt[] = {{0, 0}, {84, 0}, {86, 255}, {89, 64}, {92, 255}, {100, 0}};
                constexpr Key kFlash[] = {{0, 0}, {84, 0}, {86, 46}, {89, 8}, {92, 31}, {100, 0}};
                const int percent = elapsedMs * 100 / 3400;
                lv_obj_set_style_image_opa(stormBolt, static_cast<lv_opa_t>(Interpolate(kBolt, 6, percent)), 0);
                lv_obj_set_style_bg_opa(stormFlash, static_cast<lv_opa_t>(Interpolate(kFlash, 6, percent)), 0);
            }

            void AddStorm(lv_obj_t* root)
            {
                // Le voile blanc, invisible sauf pendant l'éclair : il illumine tout le ciel.
                stormFlash = AddBox(root, 0, 0, kWidth, kHeight, 0xFFFFFF, 0, 0);

                AddRain(root, 11);

                stormBolt = AddSprite(root, AllSprites().bolt, 182, 86, kColorSun, 0);

                // Des nuages sombres, immobiles : ils cachent le départ de l'éclair et des gouttes.
                AddCloud(root, 2, 62, 28, 0x55697B, 0x3B4D5E);
                AddCloud(root, 2, 168, 34, 0x63788A, 0x445768);

                // Une seule animation pour l'éclair et le voile : la valeur est le temps
                // écoulé dans un cycle de 3,4 secondes, et AnimateStorm en déduit les deux
                // opacités. Elle est attachée au voile : elle s'arrêtera avec lui.
                Loop(stormFlash, AnimateStorm, 0, 3400, 3400, false);
            }

            void AddFog(lv_obj_t* root)
            {
                // Cinq bancs de brouillard : des bandes arrondies, plus ou moins
                // transparentes, qui glissent lentement les unes par rapport aux autres.
                struct Band
                {
                    int x, y, width, height, opacity, durationMs;
                };
                constexpr Band kBands[5] = {
                    {72, 40, 190, 12, 76, 9000}, {106, 60, 196, 14, 128, 13000}, {52, 82, 250, 14, 107, 11000},
                    {82, 104, 230, 12, 87, 13000}, {40, 124, 260, 12, 66, 9000},
                };
                for (int i = 0; i < 5; i++)
                {
                    const Band& band = kBands[i];
                    lv_obj_t* box = AddBox(root, band.x, band.y, band.width, band.height, kColorFog, band.opacity, 8);
                    // Une bande sur deux part dans l'autre sens.
                    const int from = i % 2 == 0 ? -kDrift : kDrift;
                    Loop(box, AnimateX, from, -from, band.durationMs, true);
                }
            }
        } // namespace

        void Build(void* parent, const SceneSpec& spec, uint32_t groundColor)
        {
            stormFlash = nullptr;
            stormBolt = nullptr;

            // Le ciel : un rectangle. Tout le reste est dedans, et ce qui en dépasse
            // n'est pas dessiné (≈ ClipToBounds en WPF).
            const int sky = static_cast<int>(spec.sky);
            lv_obj_t* root = AddBox(static_cast<lv_obj_t*>(parent), 0, 0, kWidth, kHeight,
                                    spec.night ? kSkyNight[sky] : kSkyDay[sky], 255, 0);

            // L'ordre de création est l'ordre d'empilement : le premier créé est au fond.
            const bool clear = spec.sky == SceneSky::Clear;
            if (spec.night)
            {
                // Des étoiles seulement quand le ciel en laisse voir.
                if (clear || spec.sky == SceneSky::Clouds)
                {
                    AddStars(root);
                }
                AddMoon(root, clear ? kCenterX : kCornerX, clear ? kCenterY : kCornerY, spec.moonPhase);
            }
            else if (clear)
            {
                AddSun(root, kCenterX, kCenterY, /*rays*/ true, 100);
            }
            else
            {
                // Derrière les nuages : un soleil franc, avec ses rayons. Sous la pluie, la
                // neige, l'orage ou le brouillard : un soleil voilé, pâle et sans rayons.
                const bool bright = spec.sky == SceneSky::Clouds;
                AddSun(root, kCornerX, kCornerY, bright, bright ? 100 : 55);
            }

            AddHills(root, groundColor);

            switch (spec.sky)
            {
            case SceneSky::Clear:
                if (!spec.night)
                {
                    // Un petit nuage blanc qui traverse, pour que le ciel bleu ne soit pas figé.
                    Loop(AddCloud(root, 0, 0, 92, 0xDCE6EE, 0xA9BBC9), AnimateX, kCloudFrom, kCloudTo, 34000, false, 9000);
                }
                break;
            case SceneSky::Clouds:
                AddClouds(root);
                break;
            case SceneSky::Rain:
                AddRain(root, 14);
                Loop(AddCloud(root, 2, 66, 30, 0x8FA3B3, 0x677C8E), AnimateX, kDrift, -kDrift, 13000, true);
                Loop(AddCloud(root, 2, 170, 36, 0xA3B5C3, 0x74899B), AnimateX, -kDrift, kDrift, 9000, true);
                break;
            case SceneSky::Snow:
                AddSnow(root);
                Loop(AddCloud(root, 2, 66, 30, 0xC2CFDA, 0x93A6B6), AnimateX, kDrift, -kDrift, 13000, true);
                Loop(AddCloud(root, 2, 170, 36, 0xDCE6EE, 0xA9BBC9), AnimateX, -kDrift, kDrift, 9000, true);
                break;
            case SceneSky::Storm:
                AddStorm(root);
                break;
            case SceneSky::Fog:
                AddFog(root);
                break;
            }
        }

    } // namespace scene

} // namespace rond::ui

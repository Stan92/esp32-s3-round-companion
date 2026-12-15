// ============================================================================
// GameView.cpp — Le labyrinthe à bille (voir GameView.h)
// ============================================================================
// Repère : le centre de l'écran est en (180, 180). Une position se dit de deux
// façons, et le code passe de l'une à l'autre :
//   - (x, y), comme partout à l'écran ;
//   - (rayon, angle) autour du centre : c'est le repère naturel d'un labyrinthe
//     fait d'anneaux. L'angle 0 pointe vers la droite (« 3 heures ») et grandit
//     dans le sens des aiguilles d'une montre, comme les angles de LVGL.
// ============================================================================
#include "GameView.h"

#include <atomic>
#include <cmath>
#include <cstdio>

#include "lvgl.h"

namespace rond::ui::game {

    namespace {

        // --- Couleurs -----------------------------------------------------------
        constexpr uint32_t kBackground = 0x05070B;
        constexpr uint32_t kFloor = 0x0E141B;
        constexpr uint32_t kWallColor = 0x7CC4F0;
        constexpr uint32_t kButton = 0x141A24;
        constexpr uint32_t kText = 0xF4F8FD;
        constexpr uint32_t kMuted = 0x9FB0BD;
        constexpr uint32_t kAmber = 0xFFC857;
        constexpr uint32_t kGreen = 0x5BD08A;
        constexpr uint32_t kRed = 0xFF8A7A;

        // --- Dimensions (en points d'écran) ----------------------------------------
        constexpr float kCenter = 180.0f;
        constexpr float kOuter = 176.0f;      // le bord du plateau
        constexpr float kBall = 9.0f;         // le rayon de la bille
        constexpr int kWallWidth = 6;         // l'épaisseur d'un mur
        constexpr float kBand = kBall + kWallWidth / 2.0f;   // distance bille–mur en dessous de laquelle ils se touchent
        constexpr float kGoal = 14.0f;        // la bille est arrivée quand elle est à moins de cela du centre
        constexpr float kHoleKill = 8.0f;     // elle tombe quand son centre est à moins de cela d'un trou

        // --- Le mouvement -----------------------------------------------------------
        constexpr float kGravity = 1500.0f;   // accélération pour une carte penchée à 90° (points par seconde²)
        constexpr float kFriction = 1.6f;     // le frottement : la part de vitesse perdue par seconde
        constexpr float kMaxSpeed = 420.0f;   // points par seconde
        constexpr float kBounce = 0.25f;      // la part de vitesse rendue par un choc contre un mur
        constexpr float kPi = 3.14159265f;
        constexpr int kFrameMs = 20;          // cinquante images par seconde

        // --- Le réglage du sens ------------------------------------------------------
        constexpr float kTiltSeen = 0.30f;    // pencher au moins autant (en g, environ 17°) pour être reconnu
        constexpr float kTiltFlat = 0.12f;    // en dessous : la carte est revenue à plat
        constexpr int kTiltFrames = 15;       // …pendant ce nombre d'images de suite

        // Le sens appris tient dans un octet (voir GameStatus::calibration).
        constexpr int kCalValid = 0x80;
        constexpr int kCalSwap = 0x01;        // la gauche-droite de l'écran est l'axe y du capteur
        constexpr int kCalFlipX = 0x02;
        constexpr int kCalFlipY = 0x04;

        // --- Les labyrinthes -----------------------------------------------------------
        struct Wall
        {
            int radius;      // le rayon de l'anneau
            int gapCenter;   // où est son ouverture (angle en degrés)
            int gapHalf;     // la demi-largeur de l'ouverture (degrés)
        };

        struct Hole
        {
            int radius;      // sa position : rayon et angle
            int angle;
        };

        struct Level
        {
            int wallCount;
            Wall walls[4];
            int holeCount;
            Hole holes[6];
            int startAngle;  // la bille part du couloir extérieur, à cet angle
        };

        // Du plus simple au plus serré. Les trous sont posés contre un mur : il
        // reste toujours un passage de l'autre côté du couloir.
        constexpr Level kLevels[] = {
            {2, {{130, 90, 22}, {70, 270, 30}}, 0, {}, 270},
            {3, {{140, 0, 18}, {98, 180, 22}, {56, 0, 30}}, 0, {}, 180},
            {3, {{140, 135, 18}, {98, 315, 22}, {56, 135, 30}}, 3, {{150, 225}, {109, 45}, {109, 225}}, 315},
            {4, {{148, 60, 15}, {116, 240, 18}, {84, 60, 24}, {52, 240, 36}}, 3, {{154, 330}, {124, 150}, {92, 330}}, 240},
            {4, {{148, 0, 14}, {116, 180, 17}, {84, 0, 22}, {52, 180, 34}}, 6,
             {{154, 100}, {154, 260}, {124, 80}, {124, 280}, {92, 100}, {92, 260}}, 180},
        };
        constexpr int kLevelCount = sizeof(kLevels) / sizeof(Level);

        constexpr int kStartRadius = 162;     // le milieu du couloir extérieur
        constexpr int kLevelPauseMs = 1600;   // durée de l'écran entre deux labyrinthes
        constexpr int kHoleDiameter = 16;

        // Le bouton « Régler le sens », sur l'accueil.
        constexpr int kSetupX = 100, kSetupY = 268, kSetupWidth = 160, kSetupHeight = 42;

        enum class State
        {
            Off,         // l'écran du jeu n'est pas affiché
            Intro,       // l'accueil
            SetupFlat,   // réglage : « tiens la carte à plat »
            SetupRight,  // réglage : « penche à droite »
            SetupBack,   // réglage : « reviens à plat »
            SetupDown,   // réglage : « penche vers toi »
            Playing,
            LevelDone,   // entre deux labyrinthes
            Finished,    // les cinq sont faits
        };

        // Tout l'état du jeu. Un seul jeu existe à la fois : une variable suffit
        // (≈ des champs static en C#). Seule la tâche de LVGL y touche.
        struct Game
        {
            State state = State::Off;
            Fonts fonts = {};
            board::Motion* motion = nullptr;
            lv_obj_t* layer = nullptr;    // le conteneur de tout ce qui est dessiné
            lv_obj_t* ball = nullptr;
            lv_timer_t* timer = nullptr;
            uint32_t lastTick = 0;

            // Le sens du capteur.
            int axisX = 0;                // l'axe du capteur qui fait la gauche-droite de l'écran (0 ou 1)
            float signX = 1.0f;
            float signY = 1.0f;
            float neutral[2] = {0, 0};    // la mesure « carte à plat », retirée de toutes les autres
            float tiltX = 0;              // l'inclinaison du moment, adoucie, dans le repère de l'écran
            float tiltY = 0;
            int steady = 0;               // réglage : nombre d'images où le geste attendu est vu

            // La partie.
            int level = 0;
            float x = 0, y = 0;           // la bille
            float vx = 0, vy = 0;         // sa vitesse
            uint32_t runMs = 0;           // le temps de jeu écoulé
            uint32_t pauseMs = 0;         // le temps passé sur l'écran entre deux labyrinthes
        };
        Game game;

        // Ce que la boucle principale lit : des « atomiques », car elle est dans une autre tâche.
        std::atomic<bool> sharedPlaying{false};
        std::atomic<int> sharedBest{0};
        std::atomic<int> sharedCalibration{0};
        std::atomic<int> sharedActivity{0};
        std::atomic<int> sharedSound{0};
        std::atomic<int> sharedTaps{0};

        // --- Petits outils de dessin ---------------------------------------------------
        lv_obj_t* Box(lv_obj_t* parent, int x, int y, int width, int height, uint32_t color, int radius)
        {
            lv_obj_t* box = lv_obj_create(parent);
            lv_obj_remove_style_all(box);
            lv_obj_set_pos(box, x, y);
            lv_obj_set_size(box, width, height);
            lv_obj_set_style_radius(box, radius, 0);
            lv_obj_set_style_bg_color(box, lv_color_hex(color), 0);
            lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
            lv_obj_set_clickable(box, false);   // le doigt passe au travers : Screen traite les appuis
            lv_obj_set_scrollable(box, false);
            return box;
        }

        lv_obj_t* Disc(lv_obj_t* parent, float centerX, float centerY, int diameter, uint32_t color)
        {
            return Box(parent, static_cast<int>(std::lround(centerX)) - diameter / 2,
                       static_cast<int>(std::lround(centerY)) - diameter / 2, diameter, diameter, color, LV_RADIUS_CIRCLE);
        }

        // Un texte centré, qui passe à la ligne s'il est trop long.
        lv_obj_t* Text(lv_obj_t* parent, const char* text, const void* font, uint32_t color, int y, int width)
        {
            lv_obj_t* label = lv_label_create(parent);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(font), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
            lv_obj_set_width(label, width);
            lv_label_set_text(label, text);
            lv_obj_set_pos(label, 180 - width / 2, y);
            return label;
        }

        // « 1:23,4 » pour 83 400 millisecondes.
        void FormatTime(uint32_t ms, char* text, size_t size)
        {
            snprintf(text, size, "%u:%02u,%u", static_cast<unsigned>(ms / 60000), static_cast<unsigned>(ms / 1000 % 60),
                     static_cast<unsigned>(ms / 100 % 10));
        }

        // Un écran de texte : une petite ligne, un titre, un texte.
        void DrawPage(const char* caption, const char* title, const char* text)
        {
            lv_obj_clean(game.layer);
            game.ball = nullptr;
            Box(game.layer, 0, 0, 360, 360, kBackground, 0);
            Text(game.layer, caption, game.fonts.strong, kMuted, 66, 220);
            Text(game.layer, title, game.fonts.title, kText, 96, 260);
            Text(game.layer, text, game.fonts.text, kMuted, 146, 250);
        }

        void DrawIntro()
        {
            DrawPage("LE JEU", "Labyrinthe", "Tiens la carte à plat, puis touche l'écran pour jouer.");

            const int best = sharedBest.load();
            if (best > 0)
            {
                char time[16];
                char text[40];
                FormatTime(static_cast<uint32_t>(best), time, sizeof(time));
                snprintf(text, sizeof(text), "Meilleur temps  %s", time);
                Text(game.layer, text, game.fonts.small, kAmber, 236, 240);
            }

            lv_obj_t* button = Box(game.layer, kSetupX, kSetupY, kSetupWidth, kSetupHeight, kButton, kSetupHeight / 2);
            lv_obj_t* label = lv_label_create(button);
            lv_obj_set_style_text_font(label, static_cast<const lv_font_t*>(game.fonts.small), 0);
            lv_obj_set_style_text_color(label, lv_color_hex(kText), 0);
            lv_label_set_text(label, "Régler le sens");
            lv_obj_center(label);
            game.state = State::Intro;
        }

        // Dessine le labyrinthe numéro game.level et pose la bille au départ.
        void DrawLevel()
        {
            const Level& level = kLevels[game.level];
            lv_obj_clean(game.layer);
            Box(game.layer, 0, 0, 360, 360, kBackground, 0);
            Disc(game.layer, kCenter, kCenter, static_cast<int>(kOuter * 2), kFloor);

            // Chaque mur est un arc de cercle qui fait presque le tour : il va de la
            // fin de l'ouverture jusqu'à son début.
            for (int i = 0; i < level.wallCount; i++)
            {
                const Wall& wall = level.walls[i];
                lv_obj_t* arc = lv_arc_create(game.layer);
                lv_obj_remove_style_all(arc);
                const int size = wall.radius * 2 + kWallWidth;
                lv_obj_set_size(arc, size, size);
                lv_obj_set_pos(arc, 180 - size / 2, 180 - size / 2);
                lv_arc_set_bg_angles(arc, (wall.gapCenter + wall.gapHalf) % 360, (wall.gapCenter - wall.gapHalf + 360) % 360);
                lv_obj_set_style_arc_width(arc, kWallWidth, LV_PART_MAIN);
                lv_obj_set_style_arc_color(arc, lv_color_hex(kWallColor), LV_PART_MAIN);
                lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
                lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
                lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);   // seule la piste est dessinée
                lv_obj_set_clickable(arc, false);
            }

            // Les trous : un disque noir cerclé de rouge.
            for (int i = 0; i < level.holeCount; i++)
            {
                const float angle = level.holes[i].angle * kPi / 180.0f;
                const float x = kCenter + level.holes[i].radius * std::cos(angle);
                const float y = kCenter + level.holes[i].radius * std::sin(angle);
                Disc(game.layer, x, y, kHoleDiameter + 4, kRed);
                Disc(game.layer, x, y, kHoleDiameter, 0x000000);
            }

            // L'arrivée, au centre.
            Disc(game.layer, kCenter, kCenter, 40, kGreen);
            Disc(game.layer, kCenter, kCenter, 26, kFloor);
            Disc(game.layer, kCenter, kCenter, 12, kGreen);

            const float start = level.startAngle * kPi / 180.0f;
            game.x = kCenter + kStartRadius * std::cos(start);
            game.y = kCenter + kStartRadius * std::sin(start);
            game.vx = 0;
            game.vy = 0;
            game.ball = Disc(game.layer, game.x, game.y, static_cast<int>(kBall * 2), kAmber);
            game.state = State::Playing;
        }

        // --- Le capteur ---------------------------------------------------------------
        // Lit les deux axes du plan de la carte. false si le capteur ne répond pas.
        bool ReadAxes(float& a0, float& a1)
        {
            float z = 0;
            return game.motion != nullptr && game.motion->Read(a0, a1, z);
        }

        // Retient la position actuelle comme « à plat » : on peut ainsi jouer en
        // tenant la carte un peu inclinée, comme un livre.
        void CaptureNeutral()
        {
            float a0 = 0, a1 = 0;
            if (ReadAxes(a0, a1))
            {
                game.neutral[0] = a0;
                game.neutral[1] = a1;
            }

            game.tiltX = 0;
            game.tiltY = 0;
        }

        void ApplyCalibration(int calibration)
        {
            game.axisX = (calibration & kCalSwap) != 0 ? 1 : 0;
            game.signX = (calibration & kCalFlipX) != 0 ? -1.0f : 1.0f;
            game.signY = (calibration & kCalFlipY) != 0 ? -1.0f : 1.0f;
        }

        // Le réglage du sens : on attend le geste demandé, puis on note quel axe du
        // capteur a bougé, et dans quel sens.
        void StepSetup()
        {
            float a[2] = {0, 0};
            if (!ReadAxes(a[0], a[1]))
            {
                return;
            }

            const float d[2] = {a[0] - game.neutral[0], a[1] - game.neutral[1]};
            switch (game.state)
            {
                case State::SetupRight:
                {
                    // L'axe qui bouge le plus est celui de la gauche-droite.
                    const int axis = std::fabs(d[0]) >= std::fabs(d[1]) ? 0 : 1;
                    game.steady = std::fabs(d[axis]) > kTiltSeen ? game.steady + 1 : 0;
                    if (game.steady >= kTiltFrames)
                    {
                        game.axisX = axis;
                        game.signX = d[axis] > 0 ? 1.0f : -1.0f;
                        game.steady = 0;
                        game.state = State::SetupBack;
                        DrawPage("RÉGLAGE 2 / 3", "Bien !", "Remets la carte à plat.");
                    }
                    break;
                }

                case State::SetupBack:
                    game.steady = std::fabs(d[0]) < kTiltFlat && std::fabs(d[1]) < kTiltFlat ? game.steady + 1 : 0;
                    if (game.steady >= kTiltFrames)
                    {
                        game.steady = 0;
                        game.state = State::SetupDown;
                        DrawPage("RÉGLAGE 3 / 3", "Vers toi", "Penche la carte vers toi : le bas de l'écran descend.");
                    }
                    break;

                case State::SetupDown:
                {
                    const int axis = 1 - game.axisX;
                    game.steady = std::fabs(d[axis]) > kTiltSeen ? game.steady + 1 : 0;
                    if (game.steady >= kTiltFrames)
                    {
                        game.signY = d[axis] > 0 ? 1.0f : -1.0f;
                        game.steady = 0;
                        sharedCalibration.store(kCalValid | (game.axisX == 1 ? kCalSwap : 0) | (game.signX < 0 ? kCalFlipX : 0) |
                                                (game.signY < 0 ? kCalFlipY : 0));
                        sharedSound.store(2);
                        DrawIntro();
                    }
                    break;
                }

                default:
                    break;
            }
        }

        // --- La bille ----------------------------------------------------------------
        // L'écart entre deux angles, ramené entre -180 et +180 degrés.
        float AngleGap(float a, float b)
        {
            float d = std::fmod(a - b, 360.0f);
            if (d > 180.0f)
            {
                d -= 360.0f;
            }
            else if (d < -180.0f)
            {
                d += 360.0f;
            }

            return d;
        }

        // Retire à la vitesse sa part dirigée le long de (ux, uy) si elle va « vers
        // le mur », et la rend affaiblie dans l'autre sens : c'est le rebond.
        void BounceAlong(float ux, float uy, float towards)
        {
            const float speed = game.vx * ux + game.vy * uy;   // la vitesse le long de cette direction
            if (speed * towards > 0)
            {
                const float change = -(1.0f + kBounce) * speed;
                game.vx += change * ux;
                game.vy += change * uy;
            }
        }

        // La bille vient d'aller de (fromX, fromY) à (game.x, game.y) : on la remet
        // à sa place si elle a traversé le bord ou un mur.
        void Collide(float fromX, float fromY)
        {
            const Level& level = kLevels[game.level];

            float dx = game.x - kCenter;
            float dy = game.y - kCenter;
            float radius = std::sqrt(dx * dx + dy * dy);
            float angle = std::atan2(dy, dx) * 180.0f / kPi;
            const float fromRadius = std::sqrt((fromX - kCenter) * (fromX - kCenter) + (fromY - kCenter) * (fromY - kCenter));
            const float fromAngle = std::atan2(fromY - kCenter, fromX - kCenter) * 180.0f / kPi;
            bool moved = false;

            // Les deux directions utiles : « vers l'extérieur » et « le long du cercle ».
            const auto outward = [&](float& ux, float& uy) {
                ux = std::cos(angle * kPi / 180.0f);
                uy = std::sin(angle * kPi / 180.0f);
            };

            // Le bord du plateau.
            if (radius > kOuter - kBall)
            {
                radius = kOuter - kBall;
                float ux, uy;
                outward(ux, uy);
                BounceAlong(ux, uy, 1.0f);
                moved = true;
            }

            for (int i = 0; i < level.wallCount; i++)
            {
                const Wall& wall = level.walls[i];
                if (std::fabs(radius - wall.radius) >= kBand)
                {
                    continue;   // loin de ce mur
                }

                // Dans l'ouverture, la bille passe. L'ouverture utile est un peu plus
                // étroite que l'ouverture dessinée : la bille a une épaisseur.
                const float usable = wall.gapHalf - std::asin(kBall / wall.radius) * 180.0f / kPi;
                const float offset = AngleGap(angle, static_cast<float>(wall.gapCenter));
                if (std::fabs(offset) <= usable)
                {
                    continue;
                }

                float ux, uy;
                const bool wasInGap = std::fabs(fromRadius - wall.radius) < kBand &&
                                      std::fabs(AngleGap(fromAngle, static_cast<float>(wall.gapCenter))) <= usable + 0.5f;
                if (wasInGap)
                {
                    // Elle était dans l'ouverture et a buté contre son montant : on
                    // la retient au bord de l'ouverture.
                    const float side = offset > 0 ? 1.0f : -1.0f;
                    angle = wall.gapCenter + side * usable;
                    outward(ux, uy);
                    BounceAlong(-uy, ux, side);   // (-uy, ux) : la direction « le long du cercle »
                }
                else
                {
                    // Elle a heurté le mur de face : on la repose du côté d'où elle vient.
                    const float side = fromRadius >= wall.radius ? 1.0f : -1.0f;
                    radius = wall.radius + side * kBand;
                    outward(ux, uy);
                    BounceAlong(ux, uy, -side);
                }

                moved = true;
            }

            if (moved)
            {
                game.x = kCenter + radius * std::cos(angle * kPi / 180.0f);
                game.y = kCenter + radius * std::sin(angle * kPi / 180.0f);
            }
        }

        // Fait avancer la partie de "seconds" (une fraction de seconde).
        void StepPlay(float seconds)
        {
            // L'inclinaison, dans le repère de l'écran, adoucie pour gommer les tremblements.
            float a[2] = {0, 0};
            if (ReadAxes(a[0], a[1]))
            {
                const float tiltX = game.signX * (a[game.axisX] - game.neutral[game.axisX]);
                const float tiltY = game.signY * (a[1 - game.axisX] - game.neutral[1 - game.axisX]);
                game.tiltX += (tiltX - game.tiltX) * 0.35f;
                game.tiltY += (tiltY - game.tiltY) * 0.35f;
            }

            // La pente accélère la bille ; le frottement la freine.
            game.vx += game.tiltX * kGravity * seconds;
            game.vy += game.tiltY * kGravity * seconds;
            const float keep = 1.0f - kFriction * seconds;
            game.vx *= keep;
            game.vy *= keep;

            const float speed = std::sqrt(game.vx * game.vx + game.vy * game.vy);
            if (speed > kMaxSpeed)
            {
                game.vx *= kMaxSpeed / speed;
                game.vy *= kMaxSpeed / speed;
            }

            if (speed > 25.0f)
            {
                sharedActivity.fetch_add(1);   // on joue : l'écran ne doit pas se refermer
            }

            // Deux demi-pas : une bille rapide ne saute pas par-dessus un mur.
            for (int i = 0; i < 2; i++)
            {
                const float fromX = game.x;
                const float fromY = game.y;
                game.x += game.vx * seconds / 2;
                game.y += game.vy * seconds / 2;
                Collide(fromX, fromY);
            }

            // Un trou ?
            const Level& level = kLevels[game.level];
            for (int i = 0; i < level.holeCount; i++)
            {
                const float angle = level.holes[i].angle * kPi / 180.0f;
                const float hx = kCenter + level.holes[i].radius * std::cos(angle);
                const float hy = kCenter + level.holes[i].radius * std::sin(angle);
                if ((game.x - hx) * (game.x - hx) + (game.y - hy) * (game.y - hy) < kHoleKill * kHoleKill)
                {
                    // Tombée : retour au départ du labyrinthe ; le chronomètre continue.
                    const float start = level.startAngle * kPi / 180.0f;
                    game.x = kCenter + kStartRadius * std::cos(start);
                    game.y = kCenter + kStartRadius * std::sin(start);
                    game.vx = 0;
                    game.vy = 0;
                    sharedSound.store(1);
                    break;
                }
            }

            if (game.ball != nullptr)
            {
                lv_obj_set_pos(game.ball, static_cast<int>(std::lround(game.x - kBall)), static_cast<int>(std::lround(game.y - kBall)));
            }

            // L'arrivée ?
            const float dx = game.x - kCenter;
            const float dy = game.y - kCenter;
            if (dx * dx + dy * dy >= kGoal * kGoal)
            {
                return;
            }

            char time[16];
            FormatTime(game.runMs, time, sizeof(time));
            game.level++;
            if (game.level < kLevelCount)
            {
                char title[32];
                snprintf(title, sizeof(title), "Labyrinthe %d / %d", game.level + 1, kLevelCount);
                DrawPage("BRAVO", title, time);
                game.pauseMs = 0;
                game.state = State::LevelDone;
                sharedSound.store(2);
                return;
            }

            // Les cinq sont faits : est-ce le meilleur temps ?
            const int best = sharedBest.load();
            const bool record = best == 0 || static_cast<int>(game.runMs) < best;
            if (record)
            {
                sharedBest.store(static_cast<int>(game.runMs));
            }

            DrawPage(record ? "NOUVEAU RECORD" : "TERMINÉ", time, "Touche l'écran pour rejouer.");
            game.state = State::Finished;
            sharedPlaying.store(false);
            sharedSound.store(3);
        }

        // Le minuteur : appelé par LVGL toutes les 20 millisecondes.
        void OnTimer(lv_timer_t*)
        {
            const uint32_t now = lv_tick_get();
            uint32_t elapsed = now - game.lastTick;
            game.lastTick = now;
            if (elapsed > 50)
            {
                elapsed = 50;   // l'écran a été occupé un moment : la bille ne fait pas un bond
            }

            switch (game.state)
            {
                case State::Playing:
                    game.runMs += elapsed;
                    StepPlay(elapsed / 1000.0f);
                    break;

                case State::LevelDone:
                    game.pauseMs += elapsed;
                    if (game.pauseMs >= kLevelPauseMs)
                    {
                        CaptureNeutral();
                        DrawLevel();
                    }
                    break;

                case State::SetupRight:
                case State::SetupBack:
                case State::SetupDown:
                    StepSetup();
                    break;

                default:
                    break;
            }
        }
    }

    void Build(void* rootPointer, board::Motion& motion, int bestMs, int calibration, const Fonts& fonts)
    {
        auto* root = static_cast<lv_obj_t*>(rootPointer);
        game = Game{};
        game.fonts = fonts;
        game.motion = &motion;
        sharedBest.store(bestMs);
        sharedCalibration.store(calibration);
        sharedPlaying.store(false);
        sharedSound.store(0);
        sharedTaps.store(0);

        // Tout est dessiné dans ce conteneur, que le jeu vide et remplit à sa guise.
        game.layer = Box(root, 0, 0, 360, 360, kBackground, 0);

        if (!motion.Ready())
        {
            DrawPage("LE JEU", "Labyrinthe", "Le capteur de mouvement ne répond pas : le jeu ne peut pas démarrer.");
            game.state = State::Finished;   // un appui ne fera que réafficher l'accueil
            return;
        }

        if ((calibration & kCalValid) != 0)
        {
            ApplyCalibration(calibration);
            DrawIntro();
        }
        else
        {
            // Première fois : on apprend d'abord le sens du capteur.
            DrawPage("RÉGLAGE", "Avant de jouer", "Tiens la carte à plat, écran vers le haut, puis touche l'écran.");
            game.state = State::SetupFlat;
        }

        game.lastTick = lv_tick_get();
        game.timer = lv_timer_create(OnTimer, kFrameMs, nullptr);
    }

    void Click(int x, int y)
    {
        sharedActivity.fetch_add(1);
        sharedTaps.fetch_add(1);   // le programme principal y reconnaît les doubles appuis
        switch (game.state)
        {
            case State::Intro:
                if (x >= kSetupX && x < kSetupX + kSetupWidth && y >= kSetupY - 6 && y < kSetupY + kSetupHeight + 6)
                {
                    DrawPage("RÉGLAGE", "Le sens", "Tiens la carte à plat, écran vers le haut, puis touche l'écran.");
                    game.state = State::SetupFlat;
                    break;
                }

                // Partout ailleurs : la partie commence.
                CaptureNeutral();
                game.level = 0;
                game.runMs = 0;
                sharedPlaying.store(true);
                DrawLevel();
                break;

            case State::SetupFlat:
                CaptureNeutral();
                game.steady = 0;
                game.state = State::SetupRight;
                DrawPage("RÉGLAGE 1 / 3", "À droite", "Penche la carte vers la droite : le bord droit descend.");
                break;

            case State::Finished:
                if (game.motion != nullptr && game.motion->Ready())
                {
                    DrawIntro();
                }
                break;

            default:
                break;   // pendant la partie, le doigt ne sert à rien
        }
    }

    GameStatus Read()
    {
        GameStatus status;
        status.playing = sharedPlaying.load();
        status.bestMs = sharedBest.load();
        status.calibration = sharedCalibration.load();
        status.activity = sharedActivity.load();
        status.taps = sharedTaps.load();
        status.sound = sharedSound.exchange(0);   // un son n'est rendu qu'une fois
        return status;
    }

    void Stop()
    {
        if (game.timer != nullptr)
        {
            lv_timer_delete(game.timer);
            game.timer = nullptr;
        }

        game.state = State::Off;   // les objets vont disparaître : ne plus y toucher
        game.layer = nullptr;
        game.ball = nullptr;
        sharedPlaying.store(false);
    }

} // namespace rond::ui::game

// ============================================================================
// Screen.h — Ce que la carte affiche
// ============================================================================
// Cinq sortes d'écrans, pensés pour une dalle RONDE (tout est centré, rien dans
// les coins, qui n'existent pas) :
//
//   - un MESSAGE : un pictogramme, un titre, une ou deux lignes de texte ;
//   - un CODE QR : un titre, le code, et un texte dessous pour ceux qui ne
//     peuvent pas le scanner ;
//   - un CADRAN de la montre ;
//   - le MENU : six médaillons qui défilent ;
//   - la MÉTÉO : un petit paysage animé, le temps du moment et des deux jours
//     suivants.
//
// Chaque méthode prend elle-même le verrou de LVGL : on peut les appeler depuis
// n'importe quelle tâche.
//
// Les textes sont en UTF-8 : les lettres accentuées s'écrivent normalement.
// ============================================================================
#pragma once

#include <string>

#include "Display.h"
#include "Motion.h"

namespace rond::ui {

    // Le pictogramme d'un message.
    enum class Icon
    {
        Busy,    // un anneau qui tourne : la carte travaille
        Ok,      // une coche verte
        Error,   // une croix rouge
        Wifi,    // le symbole Wi-Fi
        None,    // pas de pictogramme
    };

    // Le bouton que l'utilisateur a touché.
    enum class Button
    {
        Primary,     // le bouton d'un message, ou le premier d'une question
        Secondary,   // le second bouton d'une question
    };

    // La fonction appelée quand un bouton est touché (≈ un delegate C# :
    // « void Handler(Button button) »).
    // ATTENTION : elle s'exécute dans la tâche de LVGL. Elle doit être brève et ne
    // pas appeler les méthodes de Screen : le mieux est d'y noter le bouton, et de
    // laisser la tâche principale agir.
    using ButtonHandler = void (*)(Button button);

    // Les cadrans de la montre, dans l'ordre où on les parcourt du doigt.
    // Orbites et Lume sont dessinés par la carte ; les autres sont faits d'images
    // préparées sur le PC (voir FaceEngine.h).
    enum class Face
    {
        Aurora,     // nappes de couleur sur fond nuit, aiguilles blanches
        Orbits,     // l'heure en chiffres, trois anneaux : heures, minutes, secondes
        Atelier,    // esprit Bauhaus : cadran sable, chiffres fins, trotteuse orange
        Chrono,     // chronographe noir et orange, à trois compteurs
        Moon,       // vert et or, avec la phase de la lune
        Lume,       // fond noir, aiguilles et repères fluorescents
    };
    inline constexpr int kFaceCount = 6;

    // Ce qu'un cadran affiche (≈ un petit DateTime).
    struct WatchTime
    {
        int hour = 0;      // 0 à 23
        int minute = 0;
        int second = 0;
        int day = 1;       // jour du mois
        int month = 1;     // 1 à 12
        int weekday = 0;   // 0 = dimanche
    };

    // Les entrées du menu, dans l'ordre où elles défilent.
    enum class MenuItem
    {
        Watch,
        Weather,
        Alarm,
        Radio,
        Settings,
        Game,
    };
    inline constexpr int kMenuCount = 6;
    inline constexpr const char* kMenuNames[kMenuCount] = {"Montre", "Météo", "Réveil", "Radio", "Réglages", "Jeu"};

    // Ce que le doigt a fait sur l'écran.
    enum class Gesture
    {
        Tap,        // un appui bref, sans bouger (sur un cadran, ou sur le médaillon du milieu du menu)
        Next,       // un glissement vers la gauche : le suivant arrive par la droite
        Previous,   // un glissement vers la droite : le précédent
        Back,       // un glissement vers le haut ou le bas : on revient en arrière
    };

    // La fonction appelée à chaque geste. Les glissements sont annoncés sur tous
    // les écrans, les appuis seulement sur un cadran et sur le menu. Même mise en
    // garde que pour ButtonHandler : elle s'exécute dans la tâche de LVGL.
    using GestureHandler = void (*)(Gesture gesture);

    // Le ciel de la scène animée, en haut de la page Météo.
    enum class SceneSky
    {
        Clear,    // ciel dégagé : le soleil et ses rayons, ou la lune et les étoiles
        Clouds,
        Rain,
        Snow,
        Storm,
        Fog,
    };

    // Un des jours suivants, sur la page Météo.
    struct WeatherDayInfo
    {
        std::string label;   // « mercredi »
        int low = 0;
        int high = 0;
    };

    // Ce que la page Météo affiche.
    struct WeatherInfo
    {
        SceneSky sky = SceneSky::Clouds;
        bool night = false;    // fait-il nuit ? (la lune remplace le soleil)
        std::string city;      // peut être vide
        std::string summary;   // « Nuageux »
        int temperature = 0;   // maintenant, en degrés
        int low = 0;           // aujourd'hui
        int high = 0;
        int rainPercent = 0;   // risque de pluie aujourd'hui
        int nextCount = 0;     // nombre de jours suivants remplis (2 au plus)
        WeatherDayInfo next[2];
    };

    // -------------------------------------------------------------------------
    // La radio
    // -------------------------------------------------------------------------
    // Les habillages de l'écran de la radio. On passe de l'un à l'autre comme on
    // change de cadran : en glissant le doigt vers la gauche ou la droite.
    enum class RadioSkin
    {
        Ring,   // Anneau : le volume fait le tour de l'écran
        Wave,   // Onde néon : une onde lumineuse traverse l'écran
    };

    inline constexpr int kRadioSkinCount = 2;

    // Où en est la lecture, vue de l'écran.
    enum class RadioStatus
    {
        Paused,       // l'utilisateur a mis en pause
        Connecting,   // connexion à la station
        Buffering,    // la réserve de son se remplit
        Playing,      // on entend la station
        Error,        // la station ne répond pas
    };

    // Ce que l'écran de la radio affiche.
    struct RadioInfo
    {
        std::string name;       // la station choisie
        std::string previous;   // ses voisines dans la liste (pour l'Onde néon)
        std::string next;
        int index = 0;          // son rang, à partir de 0
        int count = 1;          // le nombre de stations
        int volume = 50;        // 0 à 100
        RadioStatus status = RadioStatus::Paused;
    };

    // Les boutons de l'écran de la radio.
    enum class RadioAction
    {
        Previous,     // station précédente
        Next,         // station suivante
        Toggle,       // lecture ou pause
        VolumeDown,
        VolumeUp,
    };

    // La fonction appelée quand un bouton de la radio est touché. Comme pour les
    // autres : elle s'exécute dans la tâche de LVGL et doit seulement noter.
    using RadioHandler = void (*)(RadioAction action);

    // -------------------------------------------------------------------------
    // Le réveil
    // -------------------------------------------------------------------------

    // Ce que les écrans du réveil affichent.
    struct AlarmInfo
    {
        int index = 0;         // son rang, à partir de 0
        int count = 1;         // le nombre de réveils
        int hour = 7;
        int minute = 0;
        bool enabled = false;
        std::string days;      // « Lun – ven »
        std::string sound;     // « Radio », « Mélodie »
        std::string hint;      // une explication sous les options
    };

    // Les boutons des écrans du réveil.
    enum class AlarmAction
    {
        Toggle,     // liste : activer ou couper le réveil
        Edit,       // liste : « Modifier »
        TimeDone,   // couronne : « OK », l'heure est réglée
        Days,       // options : formule de jours suivante
        Sound,      // options : radio ou mélodie
        Save,       // options : « Enregistrer »
        Snooze,     // sonnerie : « Encore 5 min »
        Stop,       // sonnerie : « Arrêter »
    };

    // La fonction appelée quand un bouton du réveil est touché. Comme pour les
    // autres : elle s'exécute dans la tâche de LVGL et doit seulement noter.
    using AlarmHandler = void (*)(AlarmAction action);

    // -------------------------------------------------------------------------
    // Le jeu
    // -------------------------------------------------------------------------

    // Où en est le jeu. Le jeu se déroule tout seul dans la tâche de LVGL ; le
    // programme principal lit ceci pour savoir quoi retenir et quel son jouer.
    struct GameStatus
    {
        bool playing = false;   // une partie est en cours
        int bestMs = 0;         // le meilleur temps, en millisecondes (0 = aucun)
        int calibration = 0;    // le sens du capteur appris par le jeu (0 = inconnu)
        int activity = 0;       // un compteur qui avance tant qu'on joue ou qu'on touche l'écran
        int taps = 0;           // le nombre d'appuis sur l'écran depuis l'ouverture du jeu
        int sound = 0;          // un son à jouer : 0 = aucun, 1 = trou, 2 = labyrinthe fini, 3 = tout fini
    };

    class Screen
    {
    public:
        // À appeler une fois, après Display::Init : charge les polices, peint le fond.
        void Start(board::Display& display);

        // La fonction à prévenir quand un bouton est touché.
        void SetButtonHandler(ButtonHandler handler) { handler_ = handler; }

        // Affiche un message. "text" peut être vide ; "detail" est une ligne
        // discrète sous le texte (une adresse, par exemple) ; "button", s'il n'est
        // pas vide, ajoute un bouton sous le message (Button::Primary).
        void ShowMessage(Icon icon, const std::string& title, const std::string& text = "",
                         const std::string& detail = "", const std::string& button = "");

        // Pose une question à deux réponses. "primary" est le bouton de gauche,
        // coloré (Button::Primary) ; "secondary" celui de droite (Button::Secondary).
        void ShowQuestion(const std::string& title, const std::string& text, const std::string& primary,
                          const std::string& secondary, bool primaryAccent = true);

        // Affiche un code QR.
        //   step    : petite ligne du haut (« Étape 1 sur 2 ») ;
        //   title   : ce qu'il faut faire ;
        //   payload : le texte contenu dans le code QR ;
        //   line1, line2 : deux lignes sous le code.
        // Un réglage à augmenter ou diminuer : un titre, la valeur entre deux boutons
        // « − » (Button::Secondary) et « + » (Button::Primary), et une ligne de détail.
        void ShowAdjust(const std::string& title, const std::string& value, const std::string& detail = "");

        //   hint : une troisième ligne, tout en bas (facultative).
        void ShowQr(const std::string& step, const std::string& title, const std::string& payload,
                    const std::string& line1, const std::string& line2 = "", const std::string& hint = "");

        // La fonction à prévenir quand un cadran est touché ou balayé du doigt.
        void SetGestureHandler(GestureHandler handler) { gestureHandler_ = handler; }

        // Affiche un cadran, à l'heure donnée.
        void ShowWatch(Face face, const WatchTime& time);

        // Met le cadran affiché à l'heure donnée : à appeler à chaque seconde.
        // Sans effet si l'écran montre autre chose qu'un cadran.
        void UpdateWatch(const WatchTime& time);

        // Affiche le menu, l'entrée "selected" (0 à kMenuCount - 1) au milieu.
        void ShowMenu(int selected);

        // Fait glisser le menu jusqu'à l'entrée "selected".
        // Sans effet si l'écran montre autre chose que le menu.
        void SelectMenu(int selected);

        // Affiche la page Météo.
        void ShowWeather(const WeatherInfo& info);

        // Dit si un réveil est armé, et l'heure de sa prochaine sonnerie (« 07:00 »).
        // Armé : une petite cloche apparaît sur les cadrans, et l'heure est écrite
        // à côté de l'entrée Réveil du menu.
        void SetAlarmHint(bool armed, const std::string& next);

        // Dit au menu si la radio joue : les barres de son médaillon bougent alors.
        void SetMenuRadio(bool playing);

        // Donne aux cadrans la température et le risque de pluie à afficher.
        // "known" à false : ils montrent des tirets.
        void SetDialWeather(bool known, int temperature, int rainPercent);

        // --- La radio ----------------------------------------------------------
        void SetRadioHandler(RadioHandler handler) { radioHandler_ = handler; }

        // Affiche l'écran de la radio (à appeler aussi quand la station ou l'habillage change).
        void ShowRadio(RadioSkin skin, const RadioInfo& info);

        // Met à jour le volume et l'état, sans tout redessiner. Sans effet si la
        // radio n'est pas à l'écran.
        void UpdateRadio(const RadioInfo& info);

        // Fait danser les barres : la force du son, de 0 à 100.
        void SetRadioLevel(int level);

        // --- Le réveil ---------------------------------------------------------
        void SetAlarmHandler(AlarmHandler handler) { alarmHandler_ = handler; }

        // Un réveil de la liste : son heure, ses jours, son interrupteur.
        void ShowAlarm(const AlarmInfo& info);

        // La couronne : l'heure se règle en tournant le doigt sur le bord de l'écran.
        void ShowAlarmTime(int hour, int minute);

        // L'heure réglée sur la couronne. false si elle n'est pas à l'écran.
        bool ReadAlarmTime(int& hour, int& minute);

        // Les jours et le son du réveil en cours de réglage.
        void ShowAlarmOptions(const AlarmInfo& info);

        // Le réveil sonne : l'heure, une ligne (la station), « Encore 5 min » et « Arrêter ».
        void ShowAlarmRinging(int hour, int minute, const std::string& line);

        // Le lever du soleil de l'écran de sonnerie, de 0 (nuit) à 1000 (jour levé).
        void SetAlarmDawn(int permille);

        // --- Le jeu ------------------------------------------------------------
        // Affiche le jeu. "bestMs" et "calibration" : ce qui a été retenu d'une
        // partie précédente (voir GameStatus).
        void ShowGame(board::Motion& motion, int bestMs, int calibration);

        // Où en est le jeu. Le son éventuel n'est rendu qu'une fois.
        GameStatus ReadGame();

    private:
        // Ce que l'écran montre : cela décide du sens d'un appui.
        enum class Mode
        {
            Other,   // un message, une question, un code QR
            Watch,   // un cadran
            Menu,    // le menu
            Radio,   // la radio
            Alarm,   // un écran du réveil
            Game,    // le jeu
        };

        // Dessine chacun des cadrans (appelées par ShowWatch, verrou déjà pris).
        void BuildOrbits(void* root);
        void BuildLume(void* root);

        // Place aiguilles, anneaux et textes du cadran affiché (verrou déjà pris).
        void ApplyTime(const WatchTime& time);

        // Reçoivent de LVGL les appuis et les glissements sur le fond de l'écran, et
        // préviennent gestureHandler_.
        static void OnScreenClicked(void* event);
        static void OnScreenGesture(void* event);

        // Reçoit de LVGL la position du doigt tant qu'il est posé : c'est ce qui
        // fait tourner la couronne du réveil.
        static void OnScreenPressing(void* event);

        // Ajoute un bouton à "parent". "which" : ce qu'il annonce quand on le touche.
        void AddButton(void* parent, const std::string& text, Button which, bool accent, int width);

        // Reçoit les appuis de LVGL sur nos boutons, et prévient handler_.
        static void OnButtonClicked(void* event);

        board::Display* display_ = nullptr;
        ButtonHandler handler_ = nullptr;
        GestureHandler gestureHandler_ = nullptr;
        RadioHandler radioHandler_ = nullptr;
        AlarmHandler alarmHandler_ = nullptr;
        bool alarmArmed_ = false;        // un réveil est armé : la cloche des cadrans est visible
        void* bell_ = nullptr;           // la cloche du cadran affiché (valable seulement en mode cadran)
        std::string alarmText_;          // l'heure de la prochaine sonnerie (vide : aucun réveil armé)
        bool dialWeatherKnown_ = false;  // la météo donnée aux cadrans
        int dialTemperature_ = 0;
        Mode mode_ = Mode::Other;
        Face face_ = Face::Orbits;       // lequel
        void* fontHuge_ = nullptr;       // les grands chiffres de l'heure
        void* fontBig_ = nullptr;        // la température de la page Météo
        void* fontMedium_ = nullptr;     // l'heure du réveil, dans son médaillon du menu
        void* fontDial_ = nullptr;       // les petits textes des cadrans (date, température)

        // Les polices, à trois tailles (lv_font_t*, déclarées void* pour ne pas
        // imposer les en-têtes de LVGL à ceux qui incluent ce fichier).
        void* fontSmall_ = nullptr;
        void* fontText_ = nullptr;
        void* fontTitle_ = nullptr;
    };

} // namespace rond::ui

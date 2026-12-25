// ============================================================================
// main.cpp — Le programme de la carte
// ============================================================================
// Ce que fait la carte, vu de l'utilisateur :
//
//   1. Au démarrage, elle essaie de rejoindre le réseau Wi-Fi qu'elle connaît.
//   2. Si elle n'en connaît pas, ou n'y arrive pas, elle crée SON PROPRE réseau
//      (un « point d'accès ») et affiche un code QR. Le téléphone qui le scanne
//      rejoint ce réseau.
//   3. Une page web s'ouvre alors sur le téléphone (un second code QR l'ouvre si
//      elle ne vient pas toute seule). On y choisit le réseau de la maison et on
//      donne son mot de passe.
//   4. La carte s'y connecte, retient ce réseau, et ferme le sien.
//
//   5. Connectée et à l'heure, elle devient une montre. Un glissement du doigt
//      change de cadran ; deux appuis ouvrent le menu.
//
//   Pour lui faire oublier le réseau retenu : le bouton « Oublier ce réseau » des
//   Réglages (dans le menu), ou le bouton BOOT de la carte appuyé trois secondes.
//
//   Sur batterie : appuyer sur PWR jusqu'à « Démarrage » l'allume, le tenir deux
//   secondes l'éteint.
//
// Organisation : chaque brique est un composant (dossier "components") ; ce
// fichier les fait travailler ensemble. Il y a trois tâches (≈ threads) :
//   - la tâche principale, qui exécute app_main puis la boucle de Tick ;
//   - la tâche du serveur web, qui appelle les méthodes de la classe Source ;
//   - la tâche de LVGL, qui redessine l'écran.
// Ce que les deux premières partagent est soit « atomique », soit sous verrou.
// ============================================================================
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include "Alarm.h"
#include "CaptiveDns.h"
#include "Battery.h"
#include "BatteryLevel.h"
#include "Board.h"
#include "Clock.h"
#include "Display.h"
#include "HoldButton.h"
#include "KiwibiLink.h"
#include "Melody.h"
#include "Motion.h"
#include "Power.h"
#include "RadioPlayer.h"
#include "Screen.h"
#include "Speaker.h"
#include "StationList.h"
#include "WeatherService.h"
#include "WebServer.h"
#include "WebText.h"
#include "WifiService.h"

#include "driver/gpio.h"
#include "esp_app_desc.h"    // la version du programme
#include "esp_heap_caps.h"   // la mémoire libre
#include "esp_log.h"
#include "mdns.h"            // le nom de la carte sur le réseau local
#include "esp_system.h"      // esp_restart
#include "esp_mac.h"      // l'identifiant matériel de la carte
#include "esp_random.h"   // le générateur de nombres aléatoires de la puce
#include "esp_timer.h"    // l'horloge depuis le démarrage
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

using namespace rond;

// Espace de noms anonyme : tout ce qu'il contient n'est visible que dans ce
// fichier (≈ "private" ou "internal" en C#).
namespace {

    const char* TAG = "main";

    // --- Réglages ------------------------------------------------------------------
    constexpr int kTickMs = 100;                  // la boucle principale tourne dix fois par seconde
    constexpr int kForgetHoldMs = 3000;           // durée d'appui sur BOOT pour oublier le réseau
    constexpr int kPowerOffHoldMs = 2000;         // durée d'appui sur PWR pour éteindre la carte
    constexpr int kPowerCutMs = 1500;             // PWR relâché : délai au-delà duquel on sait qu'elle ne s'éteindra pas (USB)
    constexpr int kPowerFadeMs = 1000;            // le temps que l'écran s'éteigne en fondu avant le sommeil profond
    constexpr int kMessageMs = 5000;              // durée d'affichage d'un message avant de revenir au code QR
    constexpr int kQuestionMs = 15000;            // une question sans réponse s'efface au bout de ce délai
    constexpr int kPortalCloseMs = 20000;         // après une réussite, la carte ferme son réseau au bout de ce délai…
    constexpr int kPortalCloseSeenMs = 4000;      // …ou de celui-ci, dès que la page a affiché la réussite
    constexpr int kRetrySavedMs = 120000;         // sans téléphone connecté, nouvel essai du réseau retenu
    constexpr int kRetryTimeoutMs = 8000;
    constexpr int kOfflineRetryMs = 60000;        // montre sans Wi-Fi : un essai du réseau retenu chaque minute
    constexpr int kWeatherStaleMs = 3600000;      // sans Internet depuis une heure : la météo ne vaut plus rien
    constexpr int kAloneReplyMs = 1500;           // le temps que la page du téléphone reçoive sa réponse
    constexpr int kConnectedMs = 4000;            // durée de l'écran « Connecté » avant de montrer la montre
    constexpr int kMenuIdleMs = 20000;            // le menu, laissé sans y toucher, rend la place à la montre
    constexpr int kSettingsIdleMs = 30000;        // les réglages aussi
    constexpr int kBatteryRefreshMs = 5000;       // le réglage « Batterie » se met à jour toutes les cinq secondes
    constexpr int kNoBatteryMv = 3000;            // sous cette tension, on suppose qu'aucune batterie n'est branchée
    constexpr int kSoonMs = 2500;                 // durée du message « Bientôt disponible »
    constexpr int kWeatherIdleMs = 60000;         // la page Météo, laissée seule, rend la place à la montre
    constexpr int kWebQrMs = 120000;              // le code QR de la page web reste deux minutes
    constexpr int kVolumeStep = 10;               // ce qu'un appui sur « + » ou « − » ajoute au volume
    constexpr int kAlarmIdleMs = 60000;           // les écrans du réveil, laissés seuls, rendent la place à la montre
    constexpr int kRingStartVolume = 10;          // la sonnerie commence à ce volume…
    constexpr int kRingMinVolume = 50;            // …et monte jusqu'à celui de la radio, sans rester en dessous de celui-ci
    constexpr int kRingRampMs = 30000;            // durée de la montée du volume
    constexpr int kDawnMs = 60000;                // durée du lever du soleil à l'écran
    constexpr int kRingRadioWaitMs = 15000;       // radio muette pendant ce temps : la mélodie prend le relais
    constexpr int kRingMaxMs = 600000;            // sans réponse, la sonnerie s'arrête au bout de dix minutes
    constexpr int kSnoozeMs = 300000;             // « Encore 5 min »
    constexpr int kSnoozeMessageMs = 3000;        // durée du message qui l'annonce
    constexpr int kGameIdleMs = 120000;           // le jeu, laissé seul, rend la place à la montre
    constexpr int kDoubleTapMs = 600;             // deux appuis plus rapprochés que cela ouvrent le menu

    // Mémoire permanente (NVS) : le mot de passe du réseau de la carte.
    constexpr const char* kNamespace = "rond";
    constexpr const char* kApPasswordKey = "ap_pass";
    constexpr const char* kFaceKey = "face";      // le cadran choisi
    constexpr const char* kRadioIndexKey = "radio_idx";    // la station choisie
    constexpr const char* kRadioSkinKey = "radio_skin";    // l'habillage de la radio
    constexpr const char* kRadioVolumeKey = "radio_vol";   // le volume
    constexpr const char* kNameKey = "name";               // le nom donné à la carte
    constexpr const char* kGameBestKey = "maze_best";      // le meilleur temps du jeu
    constexpr const char* kGameSenseKey = "maze_sense";    // le sens du capteur de mouvement, appris par le jeu
    constexpr const char* kBrightnessKey = "bright";       // la luminosité de l'écran
    constexpr const char* kSleepKey = "sleep_min";         // le délai avant la veille de l'écran, en minutes (0 = jamais)
    constexpr const char* kAloneKey = "sans_wifi";         // la carte doit vivre sans Wi-Fi (1 = oui)
    constexpr const char* kBootSoundKey = "boot_snd";      // les deux notes du démarrage (0 = non)

    // --- Les briques ---------------------------------------------------------------
    // Des objets globaux : ils vivent aussi longtemps que le programme
    // (≈ des singletons enregistrés au démarrage d'une application .NET).
    board::Display display;
    board::Touch touch;
    board::Motion motion;
    board::Power power;
    board::Battery battery;
    ui::Screen screen;
    timekeeping::Clock timeKeeper;
    weather::WeatherService forecast;
    audio::Speaker speaker;
    audio::RadioPlayer radio;
    audio::StationList stationList;
    audio::Melody melody;
    remote::KiwibiLink kiwibiLink;   // la liaison avec Kiwibi, facultative
    alarm::AlarmList alarms;
    wifi::WifiService wifiLink;
    web::WebServer server;
    web::CaptiveDns dns;

    std::string boardName;    // « rond-9cf8 » : le nom de la carte, et celui du réseau qu'elle crée
    std::string apPassword;   // le mot de passe de ce réseau, propre à chaque carte

    // --- Ce que la tâche principale et celle du serveur web partagent ----------------
    // std::mutex + std::lock_guard ≈ l'instruction "lock" du C# : le verrou est pris à
    // la création du lock_guard, et rendu tout seul à la fin du bloc.
    std::mutex sharedLock;
    struct
    {
        std::string network;                 // le réseau rejoint ou en cours d'essai
        std::string address;                 // l'adresse IP obtenue
        std::string attempt;                 // "", "en cours", "connecte", "mot_de_passe", "introuvable", "echec"
        bool hasRequest = false;             // la page a demandé une connexion, pas encore traitée
        wifi::WifiCredentials request;
    } shared;

    // std::atomic<bool> : un booléen lu et écrit sans risque par plusieurs tâches.
    std::atomic<bool> portalActive{false};   // la carte a son propre réseau
    std::atomic<bool> resultSeen{false};     // la page a affiché la réussite

    // Le bouton de l'écran qui vient d'être touché, noté par la tâche de LVGL et lu
    // par la tâche principale. -1 : aucun.
    constexpr int kNoButton = -1;
    std::atomic<int> touchedButton{kNoButton};

    // Le geste qui vient d'être fait sur le cadran, noté par la tâche de LVGL et lu
    // par la tâche principale. -1 : aucun.
    constexpr int kNoGesture = -1;
    std::atomic<int> watchGesture{kNoGesture};

    // Ce que la carte montre une fois connectée et à l'heure.
    enum class View
    {
        None,       // rien de tout cela : un message, une question, un code QR
        Watch,      // un cadran
        Menu,       // le menu
        Settings,   // les réglages
        Weather,    // la page Météo
        Soon,       // « Bientôt disponible » : une entrée du menu pas encore faite
        Radio,      // la radio
        WebQr,      // le code QR qui mène à la page web de la carte
        Alarm,      // les réveils : la liste, ou le réglage de l'un d'eux
        Ringing,    // un réveil sonne
        Game,       // le jeu
    };

    // --- L'état de la tâche principale (elle seule y touche) --------------------------
    int shownStep = 0;                               // l'étape du code QR à l'écran : 0 = aucune, 1 ou 2
    wifi::WifiState shownState = wifi::WifiState::Off;
    int64_t messageUntil = 0;                        // un message occupe l'écran jusqu'à cet instant
    int64_t questionUntil = 0;                       // la question « Oublier ? » est à l'écran jusqu'à cet instant (0 = non)
    int64_t portalCloseAt = 0;                       // instant de fermeture du réseau de la carte (0 = pas prévu)
    int64_t lastRetry = 0;                           // dernier essai du réseau retenu
    bool alone = false;                              // l'utilisateur a choisi de se passer de Wi-Fi (gardé en NVS)
    int64_t aloneAt = 0;                             // la page a demandé « sans Wi-Fi » : instant où l'on s'exécute (0 = non)
    int64_t lastOnline = 0;                          // dernier instant où la carte était connectée (0 = jamais)
    bool weatherStale = false;                       // la météo connue est trop vieille pour être montrée
    int64_t buttonDownSince = 0;                     // début de l'appui en cours sur BOOT (0 = relâché)
    bool buttonHandled = false;                      // l'appui en cours a déjà produit son effet
    board::HoldButton powerButton(kPowerOffHoldMs);  // reconnaît l'appui long sur PWR
    View view = View::None;                          // ce que l'écran montre
    int64_t viewUntil = 0;                           // instant où le menu ou une de ses pages se referme tout seul
    std::vector<audio::Station> stations;            // les stations (copie de celles de stationList)
    int stationsVersion = -1;                        // la version de cette copie (voir StationList::Version)
    int radioIndex = 0;                              // la station choisie (rang dans stations)
    int radioSkin = 0;                               // l'habillage choisi (numéro dans ui::RadioSkin)
    int radioVolume = 50;                            // le volume, de 0 à 100
    bool radioOn = false;                            // l'utilisateur veut entendre la radio
    int brightness = 80;                             // la luminosité de l'écran, de 10 à 100
    bool bootSound = true;                           // deux notes au démarrage

    // La veille de l'écran.
    constexpr int kSleepChoices[] = {0, 1, 2, 5, 10, 30};   // les délais proposés, en minutes (0 = jamais)
    constexpr int kSleepChoiceCount = sizeof(kSleepChoices) / sizeof(kSleepChoices[0]);
    int sleepMinutes = 5;                            // le délai choisi
    bool asleep = false;                             // l'écran est éteint
    int64_t asleepSince = 0;                         // depuis quand
    int64_t lastActivity = 0;                        // dernier signe de présence : doigt, mouvement, demande de la page

    // Le rang d'un délai dans kSleepChoices, ou -1 s'il n'est pas proposé.
    int SleepChoiceIndex(int minutes)
    {
        for (int i = 0; i < kSleepChoiceCount; i++)
        {
            if (kSleepChoices[i] == minutes)
            {
                return i;
            }
        }

        return -1;
    }

    int64_t restartAt = 0;                           // instant d'un redémarrage demandé (0 = aucun)
    int settingsIndex = 0;                           // le réglage affiché (numéro dans Setting)
    bool wifiPaused = false;                         // l'utilisateur a coupé le Wi-Fi (jusqu'au redémarrage)
    int64_t lastPageTap = 0;                         // instant du dernier appui sur une page du menu (0 = aucun en attente)
    int64_t lastRadioTap = 0;                        // instant du dernier appui hors des boutons (0 = aucun en attente)
    int shownRadioStatus = -1;                       // l'état que l'écran de la radio affiche (-1 = aucun)
    int menuIndex = 0;                               // l'entrée du menu au milieu (numéro dans ui::MenuItem)
    int shownWeatherVersion = -1;                    // la météo que les cadrans affichent (voir WeatherService::Version)
    int64_t watchAt = 0;                             // instant où la montre remplacera l'écran « Connecté »
    int shownFace = 0;                               // le cadran choisi (numéro dans ui::Face)
    int shownSecond = -1;                            // la seconde que le cadran affiche
    int64_t lastWatchTap = 0;                        // instant du dernier appui sur le cadran (0 = aucun en attente)

    // Le temps écoulé depuis le démarrage, en millisecondes.
    int64_t NowMs()
    {
        return esp_timer_get_time() / 1000;   // la puce compte en microsecondes
    }

    // Écrit l'état que la page web lira.
    void Publish(const std::string& attempt, const std::string& network, const std::string& address)
    {
        std::lock_guard<std::mutex> lock(sharedLock);
        shared.attempt = attempt;
        shared.network = network;
        shared.address = address;
    }

    // -----------------------------------------------------------------------------
    // Ce que le serveur web demande au programme. Ces méthodes sont appelées par la
    // tâche du serveur : elles ne touchent ni à l'écran ni à l'état de la tâche
    // principale, seulement à ce qui est partagé.
    // -----------------------------------------------------------------------------
    // --- La télécommande de la page web ---------------------------------------
    // Deux choses partagées avec la tâche du serveur, sous un même verrou :
    //   - l'état de la radio, recopié par la tâche principale à chaque passage ;
    //   - les commandes déposées par la page, que la tâche principale exécutera.
    struct RemoteCommand
    {
        std::string name;
        int value;
        std::string text;
    };

    std::mutex remoteLock;
    web::WebStatus remoteStatus;
    std::vector<RemoteCommand> remoteCommands;
    constexpr size_t kMaxRemoteCommands = 8;   // au-delà, les touches en trop sont ignorées

    class Source : public web::IWebSource
    {
    public:
        void Wifi(web::WebWifi& wifi) override
        {
            wifi.accessPoint = portalActive.load();
            wifi.connected = wifiLink.IsConnected();
            std::lock_guard<std::mutex> lock(sharedLock);
            wifi.board = boardName;   // sous verrou : le nom peut être changé depuis l'application
            wifi.network = shared.network;
            wifi.address = shared.address;
            wifi.attempt = shared.attempt;
        }

        void Networks(std::vector<web::WebNetwork>& networks) override
        {
            std::vector<wifi::WifiNetwork> found;
            wifiLink.Scan(found);
            for (const wifi::WifiNetwork& network : found)
            {
                networks.push_back({network.ssid, network.rssi, network.secured});
            }
        }

        // La connexion prend jusqu'à vingt secondes : on ne la fait pas ici, on la
        // dépose. La tâche principale la prendra à son prochain passage, et la page
        // suivra le résultat en relisant l'état.
        void Connect(const std::string& network, const std::string& password) override
        {
            std::lock_guard<std::mutex> lock(sharedLock);
            shared.request = {network, password, password.empty(), false};
            shared.hasRequest = true;
            shared.attempt = "en cours";
            shared.network = network;
            shared.address.clear();
        }

        void ResultSeen() override
        {
            resultSeen.store(true);
        }

        void Stations(std::vector<web::WebStation>& list) override
        {
            for (const audio::Station& station : stationList.Get())
            {
                list.push_back({station.name, station.url});
            }
        }

        void Status(web::WebStatus& status) override
        {
            {
                std::lock_guard<std::mutex> lock(remoteLock);
                status = remoteStatus;
            }

            std::lock_guard<std::mutex> lock(sharedLock);
            status.board = boardName;
            status.network = shared.network;
            status.address = shared.address;
        }

        // Les mêmes conditions que dans HandleRemote, qui exécutera la commande : ici, elles
        // servent à répondre tout de suite si elle sera ignorée.
        bool Command(const std::string& name, int value, const std::string& text) override
        {
            const bool forAlarm = name.starts_with("reveil");
            const bool forScreen = name == "ouvrir" || name == "menu" || name == "cadran";
            std::lock_guard<std::mutex> lock(remoteLock);
            if (remoteCommands.size() >= kMaxRemoteCommands || (remoteStatus.ringing && !forAlarm) ||
                (forScreen && !remoteStatus.home))
            {
                return false;
            }

            remoteCommands.push_back({name, value, text});
            return true;
        }

        void Kiwibi(bool& configured, bool& connected, std::string& lastError, unsigned& errorCount) override
        {
            kiwibiLink.State(configured, connected);
            if (const auto last = kiwibi::LastConnectionError(); last && !connected)
            {
                lastError = kiwibi::CodeOf(last->error);
                errorCount = last->count;
            }
        }

        bool ConnectKiwibi(const std::string& code) override
        {
            return kiwibiLink.SetCode(code);
        }

        // La liste est enregistrée tout de suite ; la tâche principale verra, à son
        // prochain passage, que sa version a changé.
        void SetStations(const std::vector<web::WebStation>& list) override
        {
            std::vector<audio::Station> wanted;
            for (const web::WebStation& station : list)
            {
                wanted.push_back({station.name, station.url});
            }

            stationList.Set(wanted);
        }
    };

    Source source;

    // -----------------------------------------------------------------------------
    // Le nom de la carte et le mot de passe de son réseau
    // -----------------------------------------------------------------------------

    // « rond- » suivi de la fin de l'identifiant matériel de la puce (son adresse
    // MAC, unique au monde) : deux cartes n'auront pas le même nom.
    std::string MakeBoardName()
    {
        uint8_t mac[6] = {};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        char name[16];
        snprintf(name, sizeof(name), "rond-%02x%02x", mac[4], mac[5]);
        return name;
    }

    // Le nom de la carte : celui qu'on lui a donné, sinon celui fabriqué d'après son identifiant.
    std::string LoadBoardName()
    {
        std::string name = MakeBoardName();
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) == ESP_OK)
        {
            char saved[32] = {};
            size_t size = sizeof(saved);
            if (nvs_get_str(handle, kNameKey, saved, &size) == ESP_OK && web::IsValidBoardName(saved))
            {
                name = saved;
            }

            nvs_close(handle);
        }

        return name;
    }

    // Annonce la carte sur le réseau local sous son nom : « http://nom.local » mène
    // alors à elle, sans connaître son adresse IP. Le mécanisme s'appelle mDNS ; les
    // iPhone, les Mac et Windows 10/11 le comprennent, certains Android non.
    void StartLocalName()
    {
        if (mdns_init() != ESP_OK || mdns_hostname_set(boardName.c_str()) != ESP_OK)
        {
            ESP_LOGW(TAG, "Nom local indisponible");
            return;
        }

        // Dire aussi qu'un serveur web écoute sur le port 80.
        mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
        ESP_LOGI(TAG, "Nom local : %s.local", boardName.c_str());
    }

    // Donne un nouveau nom à la carte : gardé en mémoire permanente, et pris tout de
    // suite comme adresse. Le réseau que la carte crée le portera à sa prochaine création.
    void RenameBoard(const std::string& name)
    {
        if (!web::IsValidBoardName(name))
        {
            ESP_LOGW(TAG, "Nom de carte refuse");
            return;
        }

        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) == ESP_OK)
        {
            nvs_set_str(handle, kNameKey, name.c_str());
            nvs_commit(handle);
            nvs_close(handle);
        }

        {
            std::lock_guard<std::mutex> lock(sharedLock);   // la tâche du serveur web le lit
            boardName = name;
        }

        mdns_hostname_set(name.c_str());
        ESP_LOGI(TAG, "Carte renommee : %s", name.c_str());
    }

    // Le mot de passe du réseau de la carte : dix caractères tirés au hasard la
    // première fois, puis gardés en mémoire permanente. Il est propre à chaque carte
    // et n'apparaît que sur son écran : jamais dans un log.
    std::string LoadOrCreateApPassword()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            ESP_LOGW(TAG, "Memoire permanente inaccessible : mot de passe provisoire");
            handle = 0;
        }

        char saved[16] = {};
        size_t size = sizeof(saved);
        if (handle != 0 && nvs_get_str(handle, kApPasswordKey, saved, &size) == ESP_OK && std::string(saved).size() == 10)
        {
            nvs_close(handle);
            return saved;
        }

        // Un alphabet sans caractères qui se confondent (pas de l, 1, o, 0, i).
        static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
        std::string password;
        for (int i = 0; i < 10; i++)
        {
            password += alphabet[esp_random() % (sizeof(alphabet) - 1)];
        }

        if (handle != 0)
        {
            nvs_set_str(handle, kApPasswordKey, password.c_str());
            nvs_commit(handle);
            nvs_close(handle);
        }

        return password;
    }

    // -----------------------------------------------------------------------------
    // Les écrans
    // -----------------------------------------------------------------------------

    void ShowConnected()
    {
        screen.ShowMessage(ui::Icon::Ok, "Connecté", "Réseau " + wifiLink.Ssid(), wifiLink.IpAddress());
        shownStep = 0;
        shownState = wifi::WifiState::Connected;

        // Cet écran ne reste que quelques secondes : la montre le remplace ensuite.
        view = View::None;
        watchAt = NowMs() + kConnectedMs;
    }

    // Les réglages : pour l'instant, le réseau rejoint et le bouton pour l'oublier.
    // Les réglages : un réglage par écran. On passe de l'un à l'autre en glissant le
    // doigt vers la gauche ou la droite, comme dans le menu ; le bouton agit.
    enum class Setting
    {
        Battery,      // le niveau de la batterie (rien à régler : on le lit)
        WebPage,      // le code QR de l'application web
        Brightness,   // la luminosité de l'écran
        Sleep,        // le délai avant que l'écran s'éteigne
        Wifi,         // couper ou rallumer le Wi-Fi
        OtherNetwork, // donner un autre réseau à la carte
        Forget,       // oublier le réseau retenu
    };
    constexpr int kSettingCount = 7;

    // Le texte du réglage « Batterie » : le pourcentage, puis la tension, par exemple
    // « 78 % » et « 3,95 V ».
    std::string BatteryText()
    {
        if (!battery.Ready())
        {
            return "Mesure impossible.";
        }

        const int millivolts = battery.Millivolts();
        if (millivolts < kNoBatteryMv)
        {
            return "Aucune batterie branchée.";
        }

        // La tension arrondie au centième de volt (3 954 mV → 395), puis écrite avec
        // une virgule : %d,%02d donne « 3,95 ». %% écrit le signe %.
        const int centivolts = (millivolts + 5) / 10;
        char text[40];
        snprintf(text, sizeof(text), "%d %%\n%d,%02d V", board::BatteryPercent(millivolts), centivolts / 100,
                 centivolts % 100);
        return text;
    }

    void ShowSettings()
    {
        view = View::Settings;
        viewUntil = NowMs() + kSettingsIdleMs;

        // Sans tactile, pas de boutons : on montre seulement le réseau.
        if (!touch.Ready())
        {
            screen.ShowMessage(ui::Icon::Wifi, "Réglages", "Réseau " + wifiLink.Ssid(), wifiLink.IpAddress());
            return;
        }

        // « ‹ 2 / 5 › » : où l'on est, et le rappel qu'on peut glisser.
        char position[40];   // les chevrons prennent trois octets chacun en UTF-8
        snprintf(position, sizeof(position), "‹  %d / %d  ›", settingsIndex + 1, kSettingCount);

        switch (static_cast<Setting>(settingsIndex))
        {
            case Setting::Battery:
                screen.ShowMessage(ui::Icon::None, "Batterie", BatteryText(), position);
                break;

            case Setting::WebPage:
                if (!wifiLink.IsConnected())
                {
                    screen.ShowMessage(ui::Icon::None, "Page web", "Elle a besoin du Wi-Fi.", position);
                    break;
                }

                screen.ShowMessage(ui::Icon::None, "Page web", "Télécommande, stations et réglages sur ton téléphone.",
                                   position, "Afficher le code");
                break;

            case Setting::Brightness:
                screen.ShowAdjust("Luminosité", std::to_string(brightness) + " %", position);
                break;

            case Setting::Sleep:
                screen.ShowAdjust("Veille de l'écran", sleepMinutes == 0 ? "Jamais" : std::to_string(sleepMinutes) + " min",
                                  position);
                break;

            case Setting::Wifi:
                if (wifiPaused)
                {
                    screen.ShowMessage(ui::Icon::None, "Wi-Fi coupé", "Ni météo ni radio. L'heure continue.", position,
                                       "Rallumer");
                }
                else if (!wifiLink.IsConnected() && wifiLink.Ssid().empty())
                {
                    screen.ShowMessage(ui::Icon::None, "Sans Wi-Fi", "Ni météo ni radio. L'heure continue.", position,
                                       "Choisir un réseau");
                }
                else if (!wifiLink.IsConnected())
                {
                    screen.ShowMessage(ui::Icon::None, "Hors connexion", wifiLink.Ssid() + "\nJ'essaie chaque minute.", position,
                                       "Essayer");
                }
                else
                {
                    screen.ShowMessage(ui::Icon::None, "Wi-Fi", wifiLink.Ssid() + "\n" + wifiLink.IpAddress(), position,
                                       "Couper le Wi-Fi");
                }
                break;

            case Setting::OtherNetwork:
                screen.ShowMessage(ui::Icon::None, "Autre réseau", "Je crée mon Wi-Fi pour en recevoir un nouveau.", position,
                                   "Changer");
                break;

            case Setting::Forget:
                if (wifiLink.Ssid().empty())
                {
                    screen.ShowMessage(ui::Icon::None, "Oublier le réseau", "Je n'en retiens aucun.", position);
                    break;
                }

                screen.ShowMessage(ui::Icon::None, "Oublier le réseau", wifiLink.Ssid(), position, "Oublier");
                break;
        }
    }

    // Le code QR de la page web de la carte : on le vise avec un téléphone relié au
    // même Wi-Fi, et la page s'ouvre (télécommande, stations de radio, réglages).
    void ShowWebQr()
    {
        const std::string address = wifiLink.IpAddress();
        screen.ShowQr("Sur le même Wi-Fi", "Page de la carte", "http://" + address, address,
                      boardName.size() <= 16 ? boardName + ".local" : std::string());   // un nom long ne tiendrait pas dans le rond
        view = View::WebQr;
        viewUntil = NowMs() + kWebQrMs;
    }

    // Le code QR du moment. Étape 1 : personne n'a rejoint le réseau de la carte, on
    // montre comment le rejoindre. Étape 2 : un téléphone y est, on montre la page.
    void ShowPortal(int step)
    {
        if (step == 1)
        {
            // Le format que tous les téléphones comprennent pour « rejoins ce Wi-Fi » :
            // WIFI:T:<protection>;S:<nom>;P:<mot de passe>;;
            screen.ShowQr("Étape 1 sur 2", "Rejoins mon Wi-Fi",
                          "WIFI:T:WPA;S:" + boardName + ";P:" + apPassword + ";;",
                          boardName, "Clé : " + apPassword, timeKeeper.HasTime() ? "2 appuis : sans Wi-Fi" : "");
        }
        else
        {
            const std::string url = std::string("http://") + wifi::WifiService::kAccessPointAddress + "/wifi";
            screen.ShowQr("Étape 2 sur 2", "Ouvre la page", url, wifi::WifiService::kAccessPointAddress,
                          "si rien ne s'ouvre seul");
        }

        shownStep = step;
        view = View::None;
    }

    // Un message qui reste quelques secondes ; l'écran normal revient ensuite.
    void ShowBriefly(ui::Icon icon, const std::string& title, const std::string& text)
    {
        screen.ShowMessage(icon, title, text);
        messageUntil = NowMs() + kMessageMs;
        shownStep = 0;
        shownState = wifi::WifiState::Off;
        view = View::None;
    }

    // -----------------------------------------------------------------------------
    // Le réseau de la carte (« portail »)
    // -----------------------------------------------------------------------------

    void StartPortal()
    {
        if (portalActive.load())
        {
            return;
        }

        if (!wifiLink.StartAccessPoint(boardName, apPassword))
        {
            screen.ShowMessage(ui::Icon::Error, "Wi-Fi en panne", "Le réseau de la carte n'a pas pu être créé.");
            return;
        }

        // Le serveur de noms répond « c'est moi » à tout, et le serveur web renvoie
        // toute adresse inconnue vers la page : c'est ce qui la fait s'ouvrir seule.
        const uint8_t address[4] = {192, 168, 4, 1};
        dns.Start(address);
        server.SetCaptive(true);

        portalActive.store(true);
        portalCloseAt = 0;
        lastRetry = NowMs();
        shownStep = 0;
        ESP_LOGI(TAG, "Reseau de la carte cree : %s", boardName.c_str());
    }

    void StopPortal()
    {
        if (!portalActive.load())
        {
            return;
        }

        server.SetCaptive(false);
        dns.Stop();
        wifiLink.StopAccessPoint();
        portalActive.store(false);
        portalCloseAt = 0;
        ESP_LOGI(TAG, "Reseau de la carte ferme");
    }

    // Retient (ou oublie) que la carte doit vivre sans Wi-Fi : au prochain démarrage,
    // elle montrera l'heure au lieu de son code QR.
    void SaveAlone(bool value)
    {
        if (alone == value)
        {
            return;   // rien à écrire : la mémoire permanente s'use un peu à chaque fois
        }

        alone = value;
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) == ESP_OK)
        {
            nvs_set_u8(handle, kAloneKey, value ? 1 : 0);
            nvs_commit(handle);
            nvs_close(handle);
        }
    }

    void LoadAlone()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) == ESP_OK)
        {
            uint8_t value = 0;
            alone = nvs_get_u8(handle, kAloneKey, &value) == ESP_OK && value != 0;
            nvs_close(handle);
        }
    }

    // Quitte le code QR : la carte ferme son réseau et montre l'heure. Si elle retient
    // un réseau, elle continuera de l'essayer en arrière-plan (voir KeepTrying).
    void GoAlone()
    {
        if (!timeKeeper.HasTime())
        {
            ShowBriefly(ui::Icon::None, "Il me manque l'heure", "Rejoins mon Wi-Fi : ton téléphone me la donnera.");
            return;
        }

        ESP_LOGI(TAG, "La carte continue sans Wi-Fi");
        SaveAlone(true);
        StopPortal();
        Publish("", wifiLink.Ssid(), "");
        lastRetry = NowMs();
        messageUntil = 0;
        shownStep = 0;
        view = View::None;   // la boucle principale montrera le cadran
    }

    // Hors connexion, sans code QR : un essai du réseau retenu chaque minute. L'essai
    // se passe dans les tâches du Wi-Fi : l'aiguille des secondes ne s'arrête pas.
    void KeepTrying(int64_t now)
    {
        if (now - lastRetry >= kOfflineRetryMs)
        {
            lastRetry = now;
            wifiLink.StartConnectSaved();   // ne fait rien si aucun réseau n'est retenu
        }
    }

    // Le texte d'un échec, pour l'écran (titre) et pour la page (code).
    struct Failure
    {
        const char* title;
        const char* code;
    };

    Failure Describe(wifi::WifiState state)
    {
        switch (state)
        {
            case wifi::WifiState::WrongPassword: return {"Mot de passe refusé", "mot_de_passe"};
            case wifi::WifiState::NotFound:      return {"Réseau introuvable", "introuvable"};
            default:                             return {"Connexion impossible", "echec"};
        }
    }

    // La page a donné un réseau : on tente la connexion (bloquant, vingt secondes au plus).
    void Attempt(const wifi::WifiCredentials& request)
    {
        screen.ShowMessage(ui::Icon::Busy, "Connexion", request.ssid);
        const wifi::WifiState state = wifiLink.Connect(request);

        if (state == wifi::WifiState::Connected)
        {
            SaveAlone(false);
            Publish("connecte", request.ssid, wifiLink.IpAddress());
            ShowConnected();
            // Le réseau de la carte reste ouvert un moment : la page doit pouvoir
            // lire le résultat avant qu'il disparaisse.
            resultSeen.store(false);
            portalCloseAt = NowMs() + kPortalCloseMs;
            return;
        }

        const Failure failure = Describe(state);
        Publish(failure.code, request.ssid, "");
        ShowBriefly(ui::Icon::Error, failure.title, "Recommence depuis la page.");
    }

    // -----------------------------------------------------------------------------
    // Oublier le réseau retenu : la carte crée alors le sien
    // -----------------------------------------------------------------------------
    void ForgetNetwork()
    {
        wifiLink.Forget();
        SaveAlone(false);
        forecast.ForgetLocation();   // un autre réseau, c'est peut-être un autre lieu
        wifiPaused = false;
        radioOn = false;             // plus de réseau : plus de radio
        radio.Stop();
        Publish("", "", "");
        StartPortal();
        ShowBriefly(ui::Icon::Wifi, "Réseau oublié", "Je crée mon propre Wi-Fi.");
    }

    // -----------------------------------------------------------------------------
    // Les boutons de l'écran
    // -----------------------------------------------------------------------------

    // Appelée par la tâche de LVGL quand un bouton est touché : elle ne fait que
    // noter lequel. C'est la tâche principale qui agira, à son prochain passage.
    void OnScreenButton(ui::Button button)
    {
        touchedButton.store(static_cast<int>(button));
    }

    // Traite le bouton touché depuis le dernier passage. Renvoie true si l'écran
    // est occupé par la question : le reste de la boucle doit alors attendre.
    void SaveSettings();   // définie plus bas

    // Donner un autre réseau à la carte, sans oublier l'actuel : elle le quitte et
    // crée son propre Wi-Fi, avec ses codes QR. Si personne ne le rejoint, elle
    // retourne d'elle-même sur le réseau retenu au bout de deux minutes.
    void ChangeNetwork()
    {
        ESP_LOGI(TAG, "Autre reseau demande");
        wifiPaused = false;
        radioOn = false;
        radio.Stop();
        wifiLink.Disconnect();
        Publish("", "", "");
        StartPortal();
        ShowBriefly(ui::Icon::Wifi, "Autre réseau", "Je crée mon propre Wi-Fi.");
    }

    // Le bouton du réglage affiché vient d'être touché. Renvoie true si l'écran a
    // été confié à autre chose que les réglages (le reste du passage est alors sauté).
    bool RunSettingsAction()
    {
        switch (static_cast<Setting>(settingsIndex))
        {
            case Setting::Battery:
                return false;   // pas de bouton : on ne fait que lire

            case Setting::WebPage:
                ShowWebQr();
                return false;

            case Setting::Brightness:
            case Setting::Sleep:
                return false;   // leurs boutons « − » et « + » sont traités dans HandleScreenButtons

            case Setting::Wifi:
                if (!wifiPaused && wifiLink.Ssid().empty())
                {
                    ChangeNetwork();   // aucun réseau retenu : la carte crée le sien pour en recevoir un
                    return true;
                }

                if (!wifiPaused && wifiLink.IsConnected())
                {
                    // Couper : la montre continue grâce à sa puce d'horloge.
                    ESP_LOGI(TAG, "Wi-Fi coupe");
                    wifiPaused = true;
                    radioOn = false;
                    radio.Stop();
                    wifiLink.Disconnect();
                    Publish("", wifiLink.Ssid(), "");
                    ShowSettings();
                    return false;
                }

                // Rallumer : la connexion prend quelques secondes (bloquant).
                ESP_LOGI(TAG, "Wi-Fi rallume");
                wifiPaused = false;
                screen.ShowMessage(ui::Icon::Busy, "Connexion", wifiLink.Ssid());
                view = View::None;
                if (wifiLink.ConnectSaved() == wifi::WifiState::Connected)
                {
                    Publish("", wifiLink.Ssid(), wifiLink.IpAddress());
                    shownState = wifi::WifiState::Connected;
                    ShowConnected();
                }
                else
                {
                    // Le réseau ne répond pas : la montre continue, et réessaiera seule.
                    // Pour un autre réseau, il y a le réglage « Autre réseau ».
                    lastRetry = NowMs();
                    Publish("", wifiLink.Ssid(), "");
                    ShowBriefly(ui::Icon::Error, "Connexion impossible", "Je réessaierai chaque minute.");
                }
                return true;

            case Setting::OtherNetwork:
                ChangeNetwork();
                return true;

            default:
                return false;   // « Oublier » passe par une question : voir HandleScreenButtons
        }
    }

    bool HandleScreenButtons(int64_t now)
    {
        // exchange : lit la valeur et la remplace, en une seule opération indivisible.
        const int touched = touchedButton.exchange(kNoButton);

        if (questionUntil == 0)
        {
            // La luminosité : « − » et « + », de 10 en 10, entre 10 et 100.
            if (view == View::Settings && settingsIndex == static_cast<int>(Setting::Brightness) &&
                (touched == static_cast<int>(ui::Button::Primary) || touched == static_cast<int>(ui::Button::Secondary)))
            {
                const int wanted = brightness + (touched == static_cast<int>(ui::Button::Primary) ? 10 : -10);
                brightness = wanted < 10 ? 10 : wanted > 100 ? 100 : wanted;
                display.SetBrightness(brightness);
                SaveSettings();
                ShowSettings();
                return false;
            }

            // La veille : « − » et « + » passent d'un délai proposé au suivant.
            if (view == View::Settings && settingsIndex == static_cast<int>(Setting::Sleep) &&
                (touched == static_cast<int>(ui::Button::Primary) || touched == static_cast<int>(ui::Button::Secondary)))
            {
                const int wanted = SleepChoiceIndex(sleepMinutes) + (touched == static_cast<int>(ui::Button::Primary) ? 1 : -1);
                sleepMinutes = kSleepChoices[wanted < 0 ? 0 : wanted >= kSleepChoiceCount ? kSleepChoiceCount - 1 : wanted];
                SaveSettings();
                ShowSettings();
                return false;
            }

            // Les réglages : le bouton du réglage affiché.
            if (touched == static_cast<int>(ui::Button::Primary) && view == View::Settings &&
                settingsIndex != static_cast<int>(Setting::Forget))
            {
                return RunSettingsAction();
            }

            // « Oublier » : on demande confirmation, pour qu'un appui par mégarde ne coûte rien.
            if (touched == static_cast<int>(ui::Button::Primary) && view == View::Settings)
            {
                screen.ShowQuestion("Oublier ce réseau ?", "La carte créera son propre Wi-Fi.", "Oublier", "Annuler");
                questionUntil = now + kQuestionMs;
                view = View::None;
                return true;
            }

            return false;
        }

        // La question est à l'écran.
        if (touched == static_cast<int>(ui::Button::Primary))
        {
            questionUntil = 0;
            ESP_LOGI(TAG, "Ecran : reseau oublie");
            ForgetNetwork();
            return true;
        }

        if (touched == static_cast<int>(ui::Button::Secondary) || now >= questionUntil)
        {
            // « Annuler », ou pas de réponse : retour aux réglages.
            questionUntil = 0;
            if (!portalActive.load())
            {
                ShowSettings();
            }
            else
            {
                shownState = wifi::WifiState::Off;   // force la boucle à redessiner l'état du moment
                shownStep = 0;
            }

            return false;
        }

        return true;
    }

    // -----------------------------------------------------------------------------
    // Le bouton BOOT : trois secondes d'appui = oublier le réseau retenu
    // -----------------------------------------------------------------------------
    void WatchButton(int64_t now)
    {
        const bool pressed = gpio_get_level(static_cast<gpio_num_t>(board::kBootButton)) == 0;
        if (!pressed)
        {
            buttonDownSince = 0;
            buttonHandled = false;
            return;
        }

        lastActivity = now;   // un bouton appuyé rallume aussi l'écran
        if (buttonDownSince == 0)
        {
            buttonDownSince = now;
        }

        if (!buttonHandled && now - buttonDownSince >= kForgetHoldMs)
        {
            buttonHandled = true;   // un seul effet par appui, même s'il dure
            ESP_LOGI(TAG, "Bouton BOOT : reseau oublie");
            questionUntil = 0;
            ForgetNetwork();
        }
    }

    // -----------------------------------------------------------------------------
    // La montre
    // -----------------------------------------------------------------------------

    // Appelée par la tâche de LVGL à chaque geste sur l'écran : elle ne fait que
    // le noter. C'est la tâche principale qui agira, à son prochain passage.
    void OnWatchGesture(ui::Gesture gesture)
    {
        watchGesture.store(static_cast<int>(gesture));
    }

    // Le cadran choisi est gardé en mémoire permanente : on le retrouve après un
    // redémarrage.
    void LoadFace()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return;   // rien n'a encore été enregistré
        }

        uint8_t saved = 0;
        if (nvs_get_u8(handle, kFaceKey, &saved) == ESP_OK && saved < ui::kFaceCount)
        {
            shownFace = saved;
        }

        nvs_close(handle);
    }

    void SaveFace()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            return;
        }

        nvs_set_u8(handle, kFaceKey, static_cast<uint8_t>(shownFace));
        nvs_commit(handle);
        nvs_close(handle);
    }

    // L'heure du moment, sous la forme que les cadrans attendent.
    ui::WatchTime ReadWatchTime()
    {
        const std::tm now = timekeeping::Clock::Now();
        ui::WatchTime time;
        time.hour = now.tm_hour;
        time.minute = now.tm_min;
        time.second = now.tm_sec;
        time.day = now.tm_mday;
        time.month = now.tm_mon + 1;   // tm compte les mois à partir de 0
        time.weekday = now.tm_wday;
        return time;
    }

    void ShowWatch()
    {
        const ui::WatchTime time = ReadWatchTime();
        screen.ShowWatch(static_cast<ui::Face>(shownFace), time);
        shownSecond = time.second;
        lastWatchTap = 0;
        view = View::Watch;
    }

    void OpenMenu(int64_t now)
    {
        screen.ShowMenu(menuIndex);
        view = View::Menu;
        viewUntil = now + kMenuIdleMs;
    }

    // Le cadran est à l'écran.
    //   - un glissement vers la gauche ou la droite : cadran suivant ou précédent ;
    //   - deux appuis rapprochés : le menu. Un appui seul ne fait rien : on pose
    //     trop facilement le doigt sur l'écran par mégarde.
    void RunWatch(int64_t now, int gesture)
    {
        if (gesture == static_cast<int>(ui::Gesture::Tap))
        {
            // Premier appui : on note seulement son instant. Le menu ne s'ouvre que
            // si un second arrive assez vite ; il s'ouvre alors tout de suite.
            if (lastWatchTap == 0 || now - lastWatchTap > kDoubleTapMs)
            {
                lastWatchTap = now;
                return;
            }

            ESP_LOGI(TAG, "Cadran : double appui, menu");
            OpenMenu(now);
            return;
        }

        if (gesture == static_cast<int>(ui::Gesture::Next) || gesture == static_cast<int>(ui::Gesture::Previous))
        {
            // "+ kFaceCount" avant le reste de la division : en C++, -1 % 6 vaut -1,
            // pas 5. On évite ainsi un numéro de cadran négatif.
            const int step = gesture == static_cast<int>(ui::Gesture::Next) ? 1 : -1;
            shownFace = (shownFace + step + ui::kFaceCount) % ui::kFaceCount;
            ESP_LOGI(TAG, "Cadran : glissement, cadran %d", shownFace);
            SaveFace();
            ShowWatch();
            return;
        }

        // Une nouvelle seconde ? La boucle passe dix fois par seconde : on ne
        // redessine que lorsque l'heure a changé.
        const ui::WatchTime time = ReadWatchTime();
        if (time.second != shownSecond)
        {
            screen.UpdateWatch(time);
            shownSecond = time.second;
        }
    }

    // -----------------------------------------------------------------------------
    // La météo
    // -----------------------------------------------------------------------------

    // Donne aux cadrans la température et le risque de pluie, quand la météo a
    // changé. Le service la reçoit dans sa propre tâche : ici, on ne fait que lire.
    void SyncWeather()
    {
        const int version = forecast.Version();
        if (version == shownWeatherVersion)
        {
            return;
        }

        shownWeatherVersion = version;
        weather::Weather now;
        if (!weatherStale && forecast.Get(now))
        {
            screen.SetDialWeather(true, now.temperature, now.dayCount > 0 ? now.days[0].rainPercent : 0);
        }
        else
        {
            screen.SetDialWeather(false, 0, 0);
        }
    }

    // La page Météo, ouverte depuis le menu.
    void ShowWeatherPage(int64_t now)
    {
        weather::Weather current;
        if (weatherStale || !forecast.Get(current))
        {
            // Pas d'Internet, ou pas encore de réponse (la carte vient de démarrer).
            if (wifiLink.IsConnected())
            {
                screen.ShowMessage(ui::Icon::None, "Météo", "Pas encore de réponse.", "Réessaie dans un instant");
            }
            else
            {
                screen.ShowMessage(ui::Icon::None, "Météo", "Elle a besoin du Wi-Fi.");
            }

            view = View::Soon;
            viewUntil = now + kSoonMs;
            return;
        }

        ui::WeatherInfo info;
        info.city = current.city;
        info.temperature = current.temperature;
        info.night = !current.isDay;
        switch (current.sky)
        {
            case weather::Sky::Clear:
                info.sky = ui::SceneSky::Clear;
                info.summary = current.isDay ? "Ciel dégagé" : "Nuit claire";
                break;
            case weather::Sky::Fog:   info.sky = ui::SceneSky::Fog;    info.summary = "Brouillard"; break;
            case weather::Sky::Rain:  info.sky = ui::SceneSky::Rain;   info.summary = "Pluie"; break;
            case weather::Sky::Snow:  info.sky = ui::SceneSky::Snow;   info.summary = "Neige"; break;
            case weather::Sky::Storm: info.sky = ui::SceneSky::Storm;  info.summary = "Orage"; break;
            default:                  info.sky = ui::SceneSky::Clouds; info.summary = "Nuageux"; break;
        }

        if (current.dayCount > 0)
        {
            info.low = current.days[0].low;
            info.high = current.days[0].high;
            info.rainPercent = current.days[0].rainPercent;
        }

        // Les jours suivants : demain est le jour de la semaine d'après aujourd'hui.
        static const char* const kDayNames[] = {"dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"};
        const int today = timekeeping::Clock::Now().tm_wday;   // 0 = dimanche
        for (int i = 1; i < current.dayCount && info.nextCount < 2; i++)
        {
            ui::WeatherDayInfo& next = info.next[info.nextCount++];
            next.label = i == 1 ? "demain" : kDayNames[(today + i) % 7];
            next.low = current.days[i].low;
            next.high = current.days[i].high;
        }

        screen.ShowWeather(info);
        view = View::Weather;
        viewUntil = now + kWeatherIdleMs;
    }

    // -----------------------------------------------------------------------------
    // La radio
    // -----------------------------------------------------------------------------
    // La radio continue de jouer quand on quitte son écran (pour regarder l'heure,
    // par exemple) : c'est le bouton pause qui l'arrête.

    // Appelée par la tâche de LVGL quand un bouton de la radio est touché : elle
    // ne fait que le noter.
    constexpr int kNoAction = -1;
    std::atomic<int> radioAction{kNoAction};

    void OnRadioAction(ui::RadioAction action)
    {
        radioAction.store(static_cast<int>(action));
    }

    // Les réglages de la radio gardés en mémoire permanente : la station,
    // l'habillage et le volume.
    void LoadRadio()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return;   // rien n'a encore été enregistré
        }

        uint8_t saved = 0;
        if (nvs_get_u8(handle, kRadioIndexKey, &saved) == ESP_OK)
        {
            radioIndex = saved;   // ramené dans la liste par SyncStations
        }

        if (nvs_get_u8(handle, kRadioSkinKey, &saved) == ESP_OK && saved < ui::kRadioSkinCount)
        {
            radioSkin = saved;
        }

        if (nvs_get_u8(handle, kRadioVolumeKey, &saved) == ESP_OK && saved <= 100)
        {
            radioVolume = saved;
        }

        nvs_close(handle);
    }

    void SaveRadio()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            return;
        }

        // NVS n'écrit réellement que les valeurs qui ont changé.
        nvs_set_u8(handle, kRadioIndexKey, static_cast<uint8_t>(radioIndex));
        nvs_set_u8(handle, kRadioSkinKey, static_cast<uint8_t>(radioSkin));
        nvs_set_u8(handle, kRadioVolumeKey, static_cast<uint8_t>(radioVolume));
        nvs_commit(handle);
        nvs_close(handle);
    }

    // Où en est la lecture, dans les termes de l'écran.
    ui::RadioStatus RadioStatusNow()
    {
        if (!radioOn)
        {
            return ui::RadioStatus::Paused;
        }

        switch (radio.State())
        {
            case audio::RadioState::Buffering: return ui::RadioStatus::Buffering;
            case audio::RadioState::Playing:   return ui::RadioStatus::Playing;
            case audio::RadioState::Error:     return ui::RadioStatus::Error;
            default:                           return ui::RadioStatus::Connecting;
        }
    }

    // Ce que l'écran de la radio doit afficher en ce moment.
    ui::RadioInfo ReadRadioInfo()
    {
        const int count = static_cast<int>(stations.size());
        ui::RadioInfo info;
        info.name = stations[radioIndex].name;
        info.previous = stations[(radioIndex + count - 1) % count].name;
        info.next = stations[(radioIndex + 1) % count].name;
        info.index = radioIndex;
        info.count = count;
        info.volume = radioVolume;
        info.status = RadioStatusNow();
        return info;
    }

    // Lance la station choisie (si la radio est en marche).
    void PlayStation()
    {
        if (radioOn)
        {
            ESP_LOGI(TAG, "Radio : %s", stations[radioIndex].name.c_str());
            radio.Play(stations[radioIndex].url);
        }
    }

    // Dessine l'écran de la radio en entier.
    void DrawRadio()
    {
        const ui::RadioInfo info = ReadRadioInfo();
        screen.ShowRadio(static_cast<ui::RadioSkin>(radioSkin), info);
        shownRadioStatus = static_cast<int>(info.status);
        view = View::Radio;
    }

    // Reprend la liste des stations si elle a changé (au démarrage, puis à chaque
    // enregistrement depuis la page web).
    void SyncStations()
    {
        const int version = stationList.Version();
        if (version == stationsVersion)
        {
            return;
        }

        // La station écoutée est-elle toujours dans la liste ? On la retrouve par
        // son adresse, car son rang a pu changer.
        const std::string playing = radioIndex < static_cast<int>(stations.size()) ? stations[radioIndex].url : "";
        const bool first = stationsVersion < 0;
        stations = stationList.Get();   // jamais vide
        stationsVersion = version;

        const int count = static_cast<int>(stations.size());
        int found = -1;
        for (int i = 0; i < count && found < 0; i++)
        {
            if (stations[i].url == playing)
            {
                found = i;
            }
        }

        if (first)
        {
            radioIndex = radioIndex < count ? radioIndex : 0;   // le rang relu en mémoire
            return;
        }

        if (found >= 0)
        {
            radioIndex = found;   // même station, peut-être à un autre rang : la musique continue
        }
        else
        {
            radioIndex = radioIndex < count ? radioIndex : 0;
            PlayStation();        // la station écoutée a été retirée : on passe à une autre
        }

        if (view == View::Radio)
        {
            DrawRadio();
        }
    }

    // Une fonction définie plus bas, dont la télécommande a besoin. En C++, une
    // fonction doit être annoncée avant d'être appelée (le C# n'a pas cette contrainte).
    void OpenMenuItem(int64_t now);

    // Les réglages gardés en mémoire permanente : la luminosité et les notes du démarrage.
    void LoadSettings()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return;   // rien n'a encore été enregistré
        }

        uint8_t saved = 0;
        if (nvs_get_u8(handle, kBrightnessKey, &saved) == ESP_OK && saved >= 10 && saved <= 100)
        {
            brightness = saved;
        }

        if (nvs_get_u8(handle, kBootSoundKey, &saved) == ESP_OK)
        {
            bootSound = saved != 0;
        }

        if (nvs_get_u8(handle, kSleepKey, &saved) == ESP_OK && SleepChoiceIndex(saved) >= 0)
        {
            sleepMinutes = saved;
        }

        nvs_close(handle);
    }

    void SaveSettings()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            return;
        }

        nvs_set_u8(handle, kBrightnessKey, static_cast<uint8_t>(brightness));
        nvs_set_u8(handle, kBootSoundKey, bootSound ? 1 : 0);
        nvs_set_u8(handle, kSleepKey, static_cast<uint8_t>(sleepMinutes));
        nvs_commit(handle);
        nvs_close(handle);
    }

    // Exécute une commande de la radio, qu'elle vienne de l'écran ou de la page web.
    // Elle agit même si la radio n'est pas à l'écran.
    void ApplyRadioAction(ui::RadioAction action)
    {
        const int count = static_cast<int>(stations.size());
        switch (action)
        {
            case ui::RadioAction::Previous:
            case ui::RadioAction::Next:
                radioIndex = (radioIndex + (action == ui::RadioAction::Next ? 1 : count - 1)) % count;
                radioOn = true;   // changer de station relance la lecture
                PlayStation();
                SaveRadio();
                if (view == View::Radio)
                {
                    DrawRadio();   // le nom change : tout est redessiné
                }

                return;

            case ui::RadioAction::Toggle:
                radioOn = !radioOn;
                if (radioOn)
                {
                    PlayStation();
                }
                else
                {
                    radio.Stop();
                }
                break;

            case ui::RadioAction::VolumeDown:
            case ui::RadioAction::VolumeUp:
            {
                const int step = action == ui::RadioAction::VolumeUp ? kVolumeStep : -kVolumeStep;
                radioVolume = radioVolume + step < 0 ? 0 : radioVolume + step > 100 ? 100 : radioVolume + step;
                speaker.SetVolume(radioVolume);
                SaveRadio();
                break;
            }
        }

        if (view == View::Radio)
        {
            screen.UpdateRadio(ReadRadioInfo());
            shownRadioStatus = static_cast<int>(RadioStatusNow());
        }
    }

    // Règle le volume sur une valeur précise (la glissière de l'application web).
    void SetRadioVolume(int percent)
    {
        radioVolume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
        speaker.SetVolume(radioVolume);
        SaveRadio();
        if (view == View::Radio)
        {
            screen.UpdateRadio(ReadRadioInfo());
        }
    }

    // Passe à l'autre habillage de la radio.
    void ChangeRadioSkin(int step)
    {
        radioSkin = (radioSkin + step + ui::kRadioSkinCount) % ui::kRadioSkinCount;
        SaveRadio();
        if (view == View::Radio)
        {
            DrawRadio();
        }
    }

    // -----------------------------------------------------------------------------
    // Le réveil
    // -----------------------------------------------------------------------------

    // Appelée par la tâche de LVGL quand un bouton du réveil est touché : elle note.
    std::atomic<int> alarmAction{kNoAction};

    void OnAlarmAction(ui::AlarmAction action)
    {
        alarmAction.store(static_cast<int>(action));
    }

    // Les pages du réveil, dans l'ordre où on les traverse.
    enum class AlarmPage
    {
        List,      // un réveil : heure, jours, interrupteur
        Time,      // la couronne : régler l'heure
        Options,   // les jours et le son
    };

    AlarmPage alarmPage = AlarmPage::List;
    int alarmIndex = 0;            // le réveil affiché
    alarm::Alarm alarmDraft;       // le réveil en cours de réglage (enregistré seulement à la fin)

    // Ce qu'un réveil donne à lire sur l'écran.
    ui::AlarmInfo ReadAlarmInfo(const alarm::Alarm& item)
    {
        ui::AlarmInfo info;
        info.index = alarmIndex;
        info.count = alarm::kAlarmCount;
        info.hour = item.hour;
        info.minute = item.minute;
        info.enabled = item.enabled;
        info.days = alarm::DaysText(item.days);
        const bool radioSound = item.sound == alarm::Sound::Radio;
        info.sound = radioSound ? "Radio" : "Mélodie";
        info.hint = radioSound ? "La dernière station écoutée, le volume monte doucement."
                               : "Clair de lune, de Debussy, de plus en plus fort.";

        return info;
    }

    // Affiche le réveil numéro alarmIndex (depuis le menu, ou en revenant d'un réglage).
    void ShowAlarm()
    {
        alarmAction.store(kNoAction);   // un appui fait sur un autre écran ne compte pas
        lastPageTap = 0;
        alarmPage = AlarmPage::List;
        screen.ShowAlarm(ReadAlarmInfo(alarms.Get(alarmIndex)));
        view = View::Alarm;
        viewUntil = NowMs() + kAlarmIdleMs;
    }

    // Un écran du réveil est affiché.
    //   Liste    : glisser à gauche ou à droite = réveil voisin ; l'interrupteur ;
    //              « Modifier » ouvre la couronne ;
    //   Couronne : « OK » mène aux options ;
    //   Options  : « Enregistrer » retient le réveil et l'active.
    // Deux appuis à côté des boutons : on revient d'un cran (au menu depuis la liste,
    // à la liste sans rien enregistrer depuis un réglage).
    void RunAlarm(int64_t now, int gesture)
    {
        bool doubleTap = false;
        if (gesture == static_cast<int>(ui::Gesture::Tap))
        {
            doubleTap = lastPageTap != 0 && now - lastPageTap <= kDoubleTapMs;
            lastPageTap = doubleTap ? 0 : now;
        }

        const int action = alarmAction.exchange(kNoAction);
        if (gesture != kNoGesture || action != kNoAction)
        {
            viewUntil = now + kAlarmIdleMs;   // on y touche : le délai repart
        }

        const bool back = doubleTap || gesture == static_cast<int>(ui::Gesture::Back);
        switch (alarmPage)
        {
            case AlarmPage::List:
                if (back)
                {
                    OpenMenu(now);
                }
                else if (gesture == static_cast<int>(ui::Gesture::Next) || gesture == static_cast<int>(ui::Gesture::Previous))
                {
                    const int step = gesture == static_cast<int>(ui::Gesture::Next) ? 1 : -1;
                    alarmIndex = (alarmIndex + step + alarm::kAlarmCount) % alarm::kAlarmCount;
                    ShowAlarm();
                }
                else if (action == static_cast<int>(ui::AlarmAction::Toggle))
                {
                    alarm::Alarm item = alarms.Get(alarmIndex);
                    item.enabled = !item.enabled;
                    alarms.Set(alarmIndex, item);
                    ShowAlarm();
                }
                else if (action == static_cast<int>(ui::AlarmAction::Edit))
                {
                    alarmDraft = alarms.Get(alarmIndex);
                    alarmPage = AlarmPage::Time;
                    screen.ShowAlarmTime(alarmDraft.hour, alarmDraft.minute);
                }
                else if (now >= viewUntil)
                {
                    ShowWatch();
                }
                break;

            case AlarmPage::Time:
                if (action == static_cast<int>(ui::AlarmAction::TimeDone))
                {
                    int hour = alarmDraft.hour;
                    int minute = alarmDraft.minute;
                    screen.ReadAlarmTime(hour, minute);
                    alarmDraft.hour = static_cast<uint8_t>(hour);
                    alarmDraft.minute = static_cast<uint8_t>(minute);
                    alarmPage = AlarmPage::Options;
                    screen.ShowAlarmOptions(ReadAlarmInfo(alarmDraft));
                }
                else if (doubleTap || now >= viewUntil)
                {
                    ShowAlarm();   // abandon : rien n'est enregistré
                }
                break;

            case AlarmPage::Options:
                if (action == static_cast<int>(ui::AlarmAction::Days))
                {
                    alarmDraft.days = alarm::NextDaysPreset(alarmDraft.days);
                    screen.ShowAlarmOptions(ReadAlarmInfo(alarmDraft));
                }
                else if (action == static_cast<int>(ui::AlarmAction::Sound))
                {
                    alarmDraft.sound = alarmDraft.sound == alarm::Sound::Radio ? alarm::Sound::Melody : alarm::Sound::Radio;
                    screen.ShowAlarmOptions(ReadAlarmInfo(alarmDraft));
                }
                else if (action == static_cast<int>(ui::AlarmAction::Save))
                {
                    alarmDraft.enabled = true;   // un réveil qu'on vient de régler est armé
                    alarms.Set(alarmIndex, alarmDraft);
                    ESP_LOGI(TAG, "Reveil %d regle : %02d:%02d", alarmIndex + 1, alarmDraft.hour, alarmDraft.minute);
                    ShowAlarm();
                }
                else if (back || now >= viewUntil)
                {
                    ShowAlarm();   // abandon : rien n'est enregistré
                }
                break;
        }
    }

    // --- La prochaine sonnerie -------------------------------------------------------
    // Cherche, parmi les réveils armés, celui qui sonnera le premier, et le dit à
    // l'écran : une cloche sur les cadrans, l'heure à côté de « Réveil » dans le menu.
    std::string shownAlarmHint = "?";   // ce que l'écran sait déjà (« ? » : rien encore)

    void SyncAlarmHint()
    {
        std::string hint;   // vide : aucun réveil armé
        if (timeKeeper.HasTime())
        {
            const std::tm time = timekeeping::Clock::Now();
            const int nowMinutes = time.tm_hour * 60 + time.tm_min;
            const int today = (time.tm_wday + 6) % 7;   // 0 = lundi, comme dans les réveils
            int bestWait = -1;                          // minutes d'attente du plus proche
            int bestHour = 0;
            int bestMinute = 0;
            for (int i = 0; i < alarm::kAlarmCount; i++)
            {
                const alarm::Alarm& item = alarms.Get(i);
                if (!item.enabled)
                {
                    continue;
                }

                // On essaie aujourd'hui, demain... jusqu'à dans une semaine.
                for (int ahead = 0; ahead <= 7; ahead++)
                {
                    const int wait = ahead * 1440 + item.hour * 60 + item.minute - nowMinutes;
                    const bool rightDay = item.days == alarm::kOnce || (item.days & (1 << ((today + ahead) % 7))) != 0;
                    if (wait > 0 && rightDay)
                    {
                        if (bestWait < 0 || wait < bestWait)
                        {
                            bestWait = wait;
                            bestHour = item.hour;
                            bestMinute = item.minute;
                        }

                        break;   // les jours suivants sont plus loin
                    }
                }
            }

            if (bestWait >= 0)
            {
                // Dans plus d'un jour : on dit aussi lequel (« sam 09:30 »).
                static const char* const kDays[7] = {"lun", "mar", "mer", "jeu", "ven", "sam", "dim"};
                char text[24];
                if (bestWait > 1440)
                {
                    snprintf(text, sizeof(text), "%s %02d:%02d", kDays[(today + (nowMinutes + bestWait) / 1440) % 7], bestHour,
                             bestMinute);
                }
                else
                {
                    snprintf(text, sizeof(text), "%02d:%02d", bestHour, bestMinute);
                }

                hint = text;
            }
        }

        if (hint != shownAlarmHint)
        {
            shownAlarmHint = hint;
            screen.SetAlarmHint(!hint.empty(), hint);
        }
    }

    // --- La sonnerie ---------------------------------------------------------------
    bool ringing = false;            // un réveil sonne : il occupe l'écran et le haut-parleur
    int64_t ringStart = 0;           // depuis quand
    bool ringMelody = false;         // une mélodie joue (sinon : la radio)
    alarm::Sound ringSound = alarm::Sound::Melody;   // le son demandé par le réveil qui sonne
    bool ringRadioWasOn = false;     // la radio jouait déjà avant la sonnerie : on la laissera
    int64_t ringSilentSince = 0;     // depuis quand la radio de la sonnerie ne donne pas de son (0 = elle joue)
    int ringTargetVolume = 50;       // le volume à atteindre
    int ringVolume = -1;             // le volume du moment
    int lastAlarmMinute = -1;        // la minute déjà examinée (pour ne sonner qu'une fois par minute)
    int64_t snoozeAt = 0;            // « Encore 5 min » : l'instant de la prochaine sonnerie (0 = aucune)

    // Fait sonner. Si le réveil demande la radio et qu'elle est impossible : la mélodie.
    void StartRinging(int64_t now, alarm::Sound sound)
    {
        ESP_LOGI(TAG, "Le reveil sonne");
        ringing = true;
        ringStart = now;
        ringSilentSince = 0;
        ringVolume = -1;
        ringTargetVolume = radioVolume > kRingMinVolume ? radioVolume : kRingMinVolume;
        snoozeAt = 0;
        questionUntil = 0;   // la sonnerie passe devant une question ou un message
        messageUntil = 0;
        speaker.SetVolume(kRingStartVolume);   // on commence doucement

        std::string line = "Réveil";
        ringRadioWasOn = radioOn;
        ringSound = sound;
        ringMelody = !(sound == alarm::Sound::Radio && wifiLink.IsConnected() && !stations.empty());
        if (ringMelody)
        {
            radioOn = false;
            radio.Stop();
            melody.Play();
        }
        else
        {
            line = stations[radioIndex].name;
            if (!radioOn)
            {
                radioOn = true;
                PlayStation();
            }
        }

        const ui::WatchTime time = ReadWatchTime();
        screen.ShowAlarmRinging(time.hour, time.minute, line);
        alarmAction.store(kNoAction);
        view = View::Ringing;
    }

    // Fait taire la sonnerie et rend l'écran à ce qui l'occupait.
    void StopRinging()
    {
        melody.Stop();
        if (!ringMelody && !ringRadioWasOn)
        {
            radioOn = false;   // la radio n'était là que pour le réveil
            radio.Stop();
        }

        speaker.SetVolume(radioVolume);
        ringing = false;
        touchedButton.store(kNoButton);
        watchGesture.store(kNoGesture);

        // L'écran d'avant est redessiné par la boucle principale : la montre si la
        // carte est connectée, le code QR si elle attend sur son propre réseau.
        view = View::None;
        shownStep = 0;
        if (!wifiLink.IsConnected())
        {
            shownState = wifi::WifiState::Off;
        }
    }

    // À chaque passage : un réveil doit-il sonner maintenant ?
    void CheckAlarms(int64_t now)
    {
        if (ringing || !timeKeeper.HasTime())
        {
            return;
        }

        if (snoozeAt != 0 && now >= snoozeAt)
        {
            StartRinging(now, ringSound);   // comme la première fois
            return;
        }

        // Les réveils ne sont examinés qu'une fois par minute.
        const std::tm time = timekeeping::Clock::Now();
        const int minute = time.tm_yday * 1440 + time.tm_hour * 60 + time.tm_min;
        if (minute == lastAlarmMinute)
        {
            return;
        }

        lastAlarmMinute = minute;
        for (int i = 0; i < alarm::kAlarmCount; i++)
        {
            alarm::Alarm item = alarms.Get(i);
            if (!alarm::RingsAt(item, time))
            {
                continue;
            }

            if (item.days == alarm::kOnce)
            {
                item.enabled = false;   // « une fois » : il se coupe après avoir sonné
                alarms.Set(i, item);
            }

            StartRinging(now, item.sound);
            return;
        }
    }

    // Le réveil sonne : le volume monte, le soleil se lève, et l'on attend un bouton.
    void RunRinging(int64_t now)
    {
        const int64_t elapsed = now - ringStart;

        // Le volume monte du plus doux au volume voulu.
        const int64_t ramp = elapsed < kRingRampMs ? elapsed : kRingRampMs;
        const int volume = kRingStartVolume + static_cast<int>((ringTargetVolume - kRingStartVolume) * ramp / kRingRampMs);
        if (volume != ringVolume)
        {
            ringVolume = volume;
            speaker.SetVolume(volume);
        }

        screen.SetAlarmDawn(static_cast<int>((elapsed < kDawnMs ? elapsed : kDawnMs) * 1000 / kDawnMs));

        // La radio ne donne rien (station en panne, Wi-Fi tombé) : la mélodie prend
        // le relais. Un réveil doit toujours sonner.
        if (!ringMelody)
        {
            if (radio.State() == audio::RadioState::Playing)
            {
                ringSilentSince = 0;
            }
            else if (ringSilentSince == 0)
            {
                ringSilentSince = now;
            }
            else if (now - ringSilentSince >= kRingRadioWaitMs)
            {
                ESP_LOGW(TAG, "Reveil : la radio ne repond pas, melodie");
                radioOn = false;
                radio.Stop();
                ringMelody = true;
                melody.Play();
            }
        }

        const int action = alarmAction.exchange(kNoAction);
        if (action == static_cast<int>(ui::AlarmAction::Snooze))
        {
            StopRinging();   // ringSound est gardé : CheckAlarms resonnera de la même façon
            snoozeAt = now + kSnoozeMs;

            // L'heure de la prochaine sonnerie, pour le dire.
            std::time_t later = std::time(nullptr) + kSnoozeMs / 1000;
            std::tm local = {};
            localtime_r(&later, &local);
            char text[40];
            snprintf(text, sizeof(text), "Je resonne à %02d:%02d", local.tm_hour, local.tm_min);
            screen.ShowMessage(ui::Icon::None, "Encore 5 min", text);
            messageUntil = now + kSnoozeMessageMs;
            ESP_LOGI(TAG, "Reveil repousse");
        }
        else if (action == static_cast<int>(ui::AlarmAction::Stop) || elapsed >= kRingMaxMs)
        {
            ESP_LOGI(TAG, "Reveil arrete");
            StopRinging();
        }
    }

    // -----------------------------------------------------------------------------
    // Le jeu : le labyrinthe à bille
    // -----------------------------------------------------------------------------
    // Le jeu se déroule dans la tâche de LVGL (voir GameView.h). Ici, on ne fait
    // que l'ouvrir, retenir son meilleur temps et le sens du capteur, jouer ses
    // sons, et le refermer.

    int gameBestMs = 0;        // le meilleur temps, en millisecondes (0 = aucun)
    int gameCalibration = 0;   // le sens du capteur appris par le jeu (0 = inconnu)
    int gameActivity = 0;      // la dernière valeur lue du compteur d'activité
    int gameTaps = 0;          // le nombre d'appuis déjà comptés
    int64_t lastGameTap = 0;   // instant du dernier appui (0 = aucun en attente)

    void LoadGame()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK)
        {
            return;
        }

        uint32_t best = 0;
        uint8_t calibration = 0;
        if (nvs_get_u32(handle, kGameBestKey, &best) == ESP_OK)
        {
            gameBestMs = static_cast<int>(best);
        }

        if (nvs_get_u8(handle, kGameSenseKey, &calibration) == ESP_OK)
        {
            gameCalibration = calibration;
        }

        nvs_close(handle);
    }

    void SaveGame()
    {
        nvs_handle_t handle = 0;
        if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
        {
            return;
        }

        nvs_set_u32(handle, kGameBestKey, static_cast<uint32_t>(gameBestMs));
        nvs_set_u8(handle, kGameSenseKey, static_cast<uint8_t>(gameCalibration));
        nvs_commit(handle);
        nvs_close(handle);
    }

    void ShowGame()
    {
        screen.ShowGame(motion, gameBestMs, gameCalibration);
        gameActivity = screen.ReadGame().activity;
        gameTaps = 0;
        lastGameTap = 0;
        view = View::Game;
        viewUntil = NowMs() + kGameIdleMs;
    }

    // Le jeu est à l'écran. Deux appuis rapprochés, ou un glissement vers le haut
    // ou le bas, ramènent au menu ;
    // laissé seul deux minutes, il rend la place à la montre.
    void RunGame(int64_t now, int gesture)
    {
        if (gesture == static_cast<int>(ui::Gesture::Back))
        {
            OpenMenu(now);
            return;
        }

        const ui::GameStatus status = screen.ReadGame();

        // Deux appuis rapprochés ramènent au menu, comme partout ailleurs. Le jeu
        // compte ses appuis ; on regarde ici si deux se suivent de près.
        if (status.taps != gameTaps)
        {
            const bool twoAtOnce = status.taps - gameTaps >= 2;
            const bool doubleTap = twoAtOnce || (lastGameTap != 0 && now - lastGameTap <= kDoubleTapMs);
            gameTaps = status.taps;
            lastGameTap = now;
            if (doubleTap)
            {
                OpenMenu(now);
                return;
            }
        }

        if (status.activity != gameActivity)
        {
            gameActivity = status.activity;
            viewUntil = now + kGameIdleMs;   // on joue : le délai repart
        }

        // Un record, ou le sens du capteur qui vient d'être réglé : on le retient.
        if (status.bestMs != gameBestMs || status.calibration != gameCalibration)
        {
            gameBestMs = status.bestMs;
            gameCalibration = status.calibration;
            SaveGame();
        }

        // Les sons du jeu, sauf si la radio joue (elle occupe le haut-parleur).
        if (!radioOn)
        {
            switch (status.sound)
            {
                case 1:   // tombée dans un trou
                    speaker.Beep(196, 150);
                    break;

                case 2:   // un labyrinthe fini
                    speaker.Beep(784, 70);
                    speaker.Beep(1047, 90);
                    break;

                case 3:   // les cinq sont finis
                    speaker.Beep(784, 80);
                    speaker.Beep(988, 80);
                    speaker.Beep(1319, 160);
                    break;

                default:
                    break;
            }
        }

        if (now >= viewUntil)
        {
            ShowWatch();
        }
    }

    // Recopie l'état de la carte pour l'application web.
    void PublishStatus(int64_t now)
    {
        const char* text = "en pause";
        switch (RadioStatusNow())
        {
            case ui::RadioStatus::Connecting: text = "connexion..."; break;
            case ui::RadioStatus::Buffering:  text = "chargement..."; break;
            case ui::RadioStatus::Playing:    text = "en direct"; break;
            case ui::RadioStatus::Error:      text = "pas de réponse"; break;
            default: break;
        }

        const char* shown = "autre";
        switch (view)
        {
            case View::Watch:    shown = "montre"; break;
            case View::Menu:     shown = "menu"; break;
            case View::Weather:  shown = "meteo"; break;
            case View::Radio:    shown = "radio"; break;
            case View::Settings:
            case View::WebQr:    shown = "reglages"; break;
            case View::Alarm:    shown = "reveil"; break;
            case View::Ringing:  shown = "sonnerie"; break;
            case View::Game:     shown = "jeu"; break;
            default: break;
        }

        std::lock_guard<std::mutex> lock(remoteLock);
        remoteStatus.screen = shown;
        remoteStatus.face = shownFace;
        remoteStatus.brightness = brightness;
        remoteStatus.bootSound = bootSound;
        remoteStatus.sleepMinutes = sleepMinutes;
        remoteStatus.asleep = asleep;
        remoteStatus.home = view != View::None && wifiLink.IsConnected();
        remoteStatus.version = esp_app_get_description()->version;
        remoteStatus.freeMemoryKb = static_cast<int>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
        remoteStatus.uptimeSeconds = static_cast<int>(now / 1000);
        remoteStatus.radio.on = radioOn;
        remoteStatus.radio.status = text;
        remoteStatus.radio.station = radioIndex;
        remoteStatus.radio.volume = radioVolume;
        remoteStatus.radio.skin = radioSkin;
        remoteStatus.ringing = ringing;
        for (int i = 0; i < alarm::kAlarmCount && i < web::kWebAlarmCount; i++)
        {
            const alarm::Alarm& item = alarms.Get(i);
            remoteStatus.alarms[i] = {item.enabled, item.hour, item.minute, item.days, static_cast<int>(item.sound)};
        }
    }

    // Exécute les commandes déposées par la page web. Celles de la radio agissent
    // toujours ; celles de l'écran (gauche, droite, ok, retour, menu) seulement quand
    // la montre, le menu ou une de ses pages est affiché : elles sont alors traitées
    // comme un geste du doigt.
    void HandleRemote(int64_t now)
    {
        std::vector<RemoteCommand> pending;
        {
            std::lock_guard<std::mutex> lock(remoteLock);
            pending.swap(remoteCommands);   // on prend tout, la file est vide de nouveau
        }

        const bool home = view != View::None && wifiLink.IsConnected();
        for (const RemoteCommand& command : pending)
        {
            // Un réveil sonne : l'application ne peut que l'arrêter ou le repousser, ou
            // changer l'heure d'un réveil (ce qui ne touche pas à la sonnerie en cours).
            if (ringing && command.name != "reveil")
            {
                if (command.name == "reveil_arreter")
                {
                    alarmAction.store(static_cast<int>(ui::AlarmAction::Stop));
                }
                else if (command.name == "reveil_encore")
                {
                    alarmAction.store(static_cast<int>(ui::AlarmAction::Snooze));
                }

                continue;
            }

            const std::string& name = command.name;
            ESP_LOGI(TAG, "Telecommande : %s", name.c_str());

            // Ce qui change l'image rallume l'écran ; la radio et les réveils, non.
            if (name == "ouvrir" || name == "menu" || name == "cadran" || name == "habillage" || name == "luminosite")
            {
                lastActivity = now;
            }

            if (name == "precedente") ApplyRadioAction(ui::RadioAction::Previous);
            else if (name == "suivante") ApplyRadioAction(ui::RadioAction::Next);
            else if (name == "lecture") ApplyRadioAction(ui::RadioAction::Toggle);
            else if (name == "moins") ApplyRadioAction(ui::RadioAction::VolumeDown);
            else if (name == "plus") ApplyRadioAction(ui::RadioAction::VolumeUp);
            else if (name == "volume") SetRadioVolume(command.value);
            else if (name == "habillage")
            {
                // La page donne le numéro de l'habillage voulu ; on avance de l'écart.
                if (command.value >= 0 && command.value < ui::kRadioSkinCount && command.value != radioSkin)
                {
                    ChangeRadioSkin(command.value - radioSkin);
                }
            }
            else if (name == "station")
            {
                if (command.value >= 0 && command.value < static_cast<int>(stations.size()))
                {
                    radioIndex = command.value;
                    radioOn = true;
                    PlayStation();
                    SaveRadio();
                    if (view == View::Radio)
                    {
                        DrawRadio();
                    }
                }
            }
            else if (name == "luminosite")
            {
                brightness = command.value < 10 ? 10 : command.value > 100 ? 100 : command.value;
                display.SetBrightness(brightness);
                SaveSettings();
            }
            else if (name == "veille")
            {
                if (SleepChoiceIndex(command.value) >= 0)
                {
                    sleepMinutes = command.value;
                    SaveSettings();
                    if (view == View::Settings)
                    {
                        ShowSettings();   // le réglage affiché sur la carte suit
                    }
                }
            }
            else if (name == "sons")
            {
                bootSound = command.value != 0;
                SaveSettings();
            }
            else if (name == "nom")
            {
                RenameBoard(command.text);
            }
            else if (name == "redemarrer")
            {
                restartAt = now + 800;
            }
            else if (name == "sans_wifi")
            {
                // La page du téléphone : « utiliser la carte sans Wi-Fi », avec l'heure du
                // téléphone en secondes depuis 1970. Seulement par le réseau de la carte.
                if (portalActive.load() && !wifiLink.IsConnected())
                {
                    timeKeeper.Set(static_cast<std::time_t>(strtoll(command.text.c_str(), nullptr, 10)));
                    aloneAt = now + kAloneReplyMs;
                }
            }
            else if (name == "reveil")
            {
                // Placé avant le test "home" : un réveil se règle quoi que montre l'écran,
                // y compris dans l'instant qui suit une sonnerie ou un démarrage.
                // Le texte : « actif,heure,minute,jours,son », cinq nombres.
                int enabled = 0, hour = 0, minute = 0, days = 0, sound = 0;
                if (command.value >= 0 && command.value < alarm::kAlarmCount &&
                    sscanf(command.text.c_str(), "%d,%d,%d,%d,%d", &enabled, &hour, &minute, &days, &sound) == 5 &&
                    hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59 && days >= 0 && days <= 127)
                {
                    alarms.Set(command.value, {enabled != 0, static_cast<uint8_t>(hour), static_cast<uint8_t>(minute),
                                               static_cast<uint8_t>(days),
                                               sound == 0 ? alarm::Sound::Radio : alarm::Sound::Melody});
                    if (view == View::Alarm && alarmPage == AlarmPage::List)
                    {
                        ShowAlarm();   // l'écran montre peut-être ce réveil
                    }
                }
            }
            else if (!home)
            {
                // L'écran montre autre chose (le Wi-Fi, une question) : on n'y touche pas.
            }
            else if (name == "reseau")
            {
                ChangeNetwork();
                return;   // l'écran appartient maintenant au Wi-Fi
            }
            else if (name == "oublier")
            {
                ESP_LOGI(TAG, "Application : reseau oublie");
                ForgetNetwork();
                return;   // l'écran appartient maintenant au Wi-Fi : le reste est abandonné
            }
            else if (name == "ouvrir")
            {
                // Une entrée du menu, comme si on l'avait choisie sur la carte.
                if (command.value >= 0 && command.value < ui::kMenuCount)
                {
                    menuIndex = command.value;
                    OpenMenuItem(now);
                }
            }
            else if (name == "cadran")
            {
                if (command.value >= 0 && command.value < ui::kFaceCount)
                {
                    shownFace = command.value;
                    SaveFace();
                    ShowWatch();
                }
            }
            else if (name == "menu")
            {
                OpenMenu(now);
            }
        }
    }

    // Ouvre l'écran de la radio depuis le menu : la lecture démarre.
    void ShowRadio()
    {
        if (!radioOn && !wifiLink.IsConnected())
        {
            screen.ShowMessage(ui::Icon::None, "Radio", "Elle a besoin du Wi-Fi.");
            view = View::Soon;   // ce message rend bientôt la place au menu
            viewUntil = NowMs() + kSoonMs;
            return;
        }

        radioAction.store(kNoAction);   // un appui fait sur un autre écran ne compte pas
        lastRadioTap = 0;
        if (!radioOn)
        {
            radioOn = true;
            PlayStation();
        }

        DrawRadio();
    }

    // La radio est à l'écran.
    //   - les boutons : station précédente ou suivante, lecture ou pause, volume ;
    //   - un glissement vers la gauche ou la droite : l'autre habillage ;
    //   - deux appuis à côté des boutons, ou un glissement vers le haut ou le bas :
    //     retour au menu (la radio continue).
    void RunRadio(int64_t now, int gesture)
    {
        // Deux appuis rapprochés, comme sur un cadran. Le premier est seulement noté.
        bool doubleTap = false;
        if (gesture == static_cast<int>(ui::Gesture::Tap))
        {
            doubleTap = lastRadioTap != 0 && now - lastRadioTap <= kDoubleTapMs;
            lastRadioTap = doubleTap ? 0 : now;
        }

        if (doubleTap || gesture == static_cast<int>(ui::Gesture::Back))
        {
            SaveRadio();
            OpenMenu(now);
            return;
        }

        if (gesture == static_cast<int>(ui::Gesture::Next) || gesture == static_cast<int>(ui::Gesture::Previous))
        {
            ChangeRadioSkin(gesture == static_cast<int>(ui::Gesture::Next) ? 1 : -1);
            return;
        }

        const int action = radioAction.exchange(kNoAction);
        if (action != kNoAction)
        {
            ApplyRadioAction(static_cast<ui::RadioAction>(action));
            if (action == static_cast<int>(ui::RadioAction::Previous) || action == static_cast<int>(ui::RadioAction::Next))
            {
                return;   // l'écran vient d'être redessiné en entier
            }
        }

        // L'écran n'est retouché que si quelque chose a changé : un bouton, ou
        // l'état de la lecture (« connexion », « en direct »...).
        const ui::RadioStatus status = RadioStatusNow();
        if (action != kNoAction || static_cast<int>(status) != shownRadioStatus)
        {
            screen.UpdateRadio(ReadRadioInfo());
            shownRadioStatus = static_cast<int>(status);
        }

        // Les barres suivent la force du son ; en pause ou en attente, elles retombent.
        screen.SetRadioLevel(status == ui::RadioStatus::Playing ? speaker.Level() : 0);
    }

    // Le menu est à l'écran.
    //   - un glissement vers la gauche ou la droite, ou un appui sur un médaillon
    //     de côté : entrée suivante ou précédente ;
    //   - un appui au milieu : on ouvre l'entrée ;
    //   - un glissement vers le haut ou le bas, ou vingt secondes sans y toucher :
    //     retour à la montre.
    void RunMenu(int64_t now, int gesture)
    {
        if (gesture == kNoGesture)
        {
            if (now >= viewUntil)
            {
                ShowWatch();
            }

            return;
        }

        viewUntil = now + kMenuIdleMs;   // on y touche : le délai repart
        if (gesture == static_cast<int>(ui::Gesture::Back))
        {
            ShowWatch();
            return;
        }

        if (gesture != static_cast<int>(ui::Gesture::Tap))
        {
            const int step = gesture == static_cast<int>(ui::Gesture::Next) ? 1 : -1;
            menuIndex = (menuIndex + step + ui::kMenuCount) % ui::kMenuCount;
            screen.SelectMenu(menuIndex);
            return;
        }

        // Un appui au milieu : on ouvre l'entrée.
        OpenMenuItem(now);
    }

    // Ouvre l'entrée du menu numéro menuIndex (choisie sur la carte ou depuis l'application web).
    void OpenMenuItem(int64_t now)
    {
        ESP_LOGI(TAG, "Menu : %s", ui::kMenuNames[menuIndex]);
        switch (static_cast<ui::MenuItem>(menuIndex))
        {
            case ui::MenuItem::Watch:
                ShowWatch();
                break;

            case ui::MenuItem::Weather:
                ShowWeatherPage(now);
                break;

            case ui::MenuItem::Settings:
                ShowSettings();
                break;

            case ui::MenuItem::Radio:
                ShowRadio();
                break;

            case ui::MenuItem::Alarm:
                ShowAlarm();
                break;

            case ui::MenuItem::Game:
                ShowGame();
                break;

            default:
                break;   // toutes les entrées ont leur écran
        }
    }

    // Une page ouverte depuis le menu est à l'écran : un glissement vers le haut ou
    // le bas ramène au menu. Laissée seule, elle se referme : « Bientôt disponible »
    // rend la place au menu, les réglages et la météo à la montre.
    void RunPage(int64_t now, int gesture)
    {
        // Deux appuis rapprochés ramènent au menu, comme sur un cadran et sur la radio.
        bool doubleTap = false;
        if (gesture == static_cast<int>(ui::Gesture::Tap))
        {
            doubleTap = lastPageTap != 0 && now - lastPageTap <= kDoubleTapMs;
            lastPageTap = doubleTap ? 0 : now;
            viewUntil = now > viewUntil - 10000 ? now + 10000 : viewUntil;   // on y touche : la page reste encore un peu
        }

        // Le code QR : deux appuis le referment, et l'on retrouve le réglage qui l'a affiché.
        if (view == View::WebQr && doubleTap)
        {
            ShowSettings();
            return;
        }

        // Les réglages : glisser vers la gauche ou la droite passe au réglage voisin.
        if (view == View::Settings &&
            (gesture == static_cast<int>(ui::Gesture::Next) || gesture == static_cast<int>(ui::Gesture::Previous)))
        {
            const int step = gesture == static_cast<int>(ui::Gesture::Next) ? 1 : -1;
            settingsIndex = (settingsIndex + step + kSettingCount) % kSettingCount;
            ShowSettings();
            return;
        }

        if (doubleTap || gesture == static_cast<int>(ui::Gesture::Back) || (view == View::Soon && now >= viewUntil))
        {
            OpenMenu(now);
        }
        else if (now >= viewUntil)
        {
            ShowWatch();
        }
    }

    // Fait vivre la montre et son menu, quand la carte est connectée et que rien
    // d'autre n'occupe l'écran.
    void RunHome(int64_t now)
    {
        if (view == View::None)
        {
            // L'écran « Connecté » reste un moment ; et sans heure, pas de montre.
            if (now < watchAt || !timeKeeper.HasTime())
            {
                return;
            }

            watchGesture.store(kNoGesture);   // un geste fait sur un autre écran ne compte pas
            ShowWatch();
            return;
        }

        const int gesture = watchGesture.exchange(kNoGesture);
        switch (view)
        {
            case View::Watch: RunWatch(now, gesture); break;
            case View::Menu:  RunMenu(now, gesture); break;
            case View::Radio: RunRadio(now, gesture); break;
            case View::Alarm: RunAlarm(now, gesture); break;
            case View::Game:  RunGame(now, gesture); break;
            default:          RunPage(now, gesture); break;
        }
    }

    // -----------------------------------------------------------------------------
    // La mise en veille de l'écran
    // -----------------------------------------------------------------------------
    // Seul l'écran s'éteint : l'heure, la radio, les réveils et la page web continuent.
    // Il se rallume au toucher, quand on prend la carte en main, quand un réveil sonne
    // ou quand la page web demande à voir quelque chose.

    void RunStandby(int64_t now)
    {
        // Ce qui prouve que quelqu'un est là : un doigt, ou la carte qui bouge.
        const int64_t touched = display.LastTouchMs();
        if (touched > lastActivity)
        {
            lastActivity = touched;
        }

        const bool moved = motion.Moved();
        if (moved)
        {
            kiwibiLink.Moved(now);
            lastActivity = now;
        }

        // Un réveil qui sonne et les codes QR du Wi-Fi doivent rester visibles.
        if (ringing || portalActive.load())
        {
            lastActivity = now;
        }

        if (asleep)
        {
            if (lastActivity > asleepSince || sleepMinutes == 0)
            {
                ESP_LOGI(TAG, "Ecran rallume (%s)", ringing ? "reveil" : moved ? "mouvement" : touched > asleepSince ? "toucher" : "demande");
                asleep = false;
                display.Wake(brightness);
            }
        }
        else if (sleepMinutes > 0 && now - lastActivity >= sleepMinutes * 60000LL)
        {
            ESP_LOGI(TAG, "Ecran en veille");
            asleep = true;
            asleepSince = now;
            display.Sleep();
        }
    }

    // -----------------------------------------------------------------------------
    // Le bouton PWR : deux secondes d'appui = éteindre la carte
    // -----------------------------------------------------------------------------

    // Éteint la carte, et ne revient jamais : sur batterie, le courant est coupé ; sur
    // USB, la puce s'endort profondément.
    // Rien à enregistrer : chaque réglage l'est au moment où on le change.
    [[noreturn]] void PowerOff()
    {
        ESP_LOGI(TAG, "Bouton PWR : extinction");
        if (ringing)
        {
            StopRinging();
        }

        radioOn = false;
        radio.Stop();
        if (asleep)
        {
            display.Wake(brightness);
        }

        // Le bouton tient encore la carte allumée : le dire, et attendre qu'on le lâche.
        screen.ShowMessage(ui::Icon::None, "À bientôt", "Relâche le bouton.");
        kiwibiLink.Stop();   // Kiwibi voit la carte partir, au lieu de constater son silence
        power.Release();
        while (power.ButtonPressed())
        {
            vTaskDelay(pdMS_TO_TICKS(50));
        }

        // Sur batterie, le courant vient d'être coupé : la suite ne s'exécute pas.
        // Toujours là : l'USB est branché. Le programme ne peut pas couper ce courant-là,
        // il fait donc un « faux arrêt » (voir Power.h) : écran noir, radio et Wi-Fi
        // éteints, puis sommeil profond jusqu'au prochain appui sur PWR.
        screen.ShowMessage(ui::Icon::None, "À bientôt", "PWR pour rallumer.");
        vTaskDelay(pdMS_TO_TICKS(kPowerCutMs));
        display.Sleep();
        wifiLink.Stop();
        vTaskDelay(pdMS_TO_TICKS(kPowerFadeMs));

        // Un appui pendant le fondu réveillerait la carte aussitôt : attendre qu'il cesse.
        while (power.ButtonPressed())
        {
            vTaskDelay(pdMS_TO_TICKS(50));
        }

        power.Sleep();
    }

    // Le réglage « Batterie » à l'écran : on relit la tension toutes les cinq secondes.
    void RefreshBattery(int64_t now)
    {
        // "static" dans une fonction : la variable garde sa valeur d'un appel à l'autre
        // (≈ un champ privé de la classe en C#).
        static int64_t lastRefresh = 0;
        if (view != View::Settings || settingsIndex != static_cast<int>(Setting::Battery) ||
            now - lastRefresh < kBatteryRefreshMs)
        {
            return;
        }

        lastRefresh = now;

        // ShowSettings repousse le retour à la montre : on garde l'échéance d'avant,
        // pour que les réglages se referment quand même s'ils restent sans qu'on y touche.
        const int64_t until = viewUntil;
        ShowSettings();
        viewUntil = until;
    }

    // Ce que Kiwibi apprend de l'alimentation : le niveau de la batterie toutes les cinq
    // minutes, et si un ordinateur est branché. Sans batterie, aucun niveau n'est envoyé.
    void ReportPower(int64_t now)
    {
        kiwibiLink.Computer(now, power.ComputerConnected());
        if (!battery.Ready() || !kiwibiLink.BatteryDue(now))
        {
            return;
        }

        const int millivolts = battery.Millivolts();
        if (millivolts >= kNoBatteryMv)
        {
            kiwibiLink.Battery(board::BatteryPercent(millivolts), millivolts);
        }
    }

    void WatchPower(int64_t now)
    {
        const bool pressed = power.ButtonPressed();
        if (pressed)
        {
            lastActivity = now;   // un appui, même court, rallume l'écran
        }

        if (powerButton.Update(pressed, now))
        {
            PowerOff();
        }
    }

    // -----------------------------------------------------------------------------
    // Un passage de la boucle principale
    // -----------------------------------------------------------------------------
    void Tick()
    {
        const int64_t now = NowMs();
        timeKeeper.Poll();   // recopie l'heure d'Internet dans la puce d'horloge, quand elle arrive
        const bool online = wifiLink.IsConnected();
        forecast.SetOnline(online);   // sans Internet, le service météo attend

        // Une météo d'il y a plus d'une heure n'est plus montrée : mieux vaut rien
        // qu'un temps faux. Elle revient d'elle-même avec la connexion.
        if (online)
        {
            lastOnline = now;
        }

        const bool stale = now - lastOnline >= kWeatherStaleMs;
        if (stale != weatherStale)
        {
            weatherStale = stale;
            shownWeatherVersion = -1;   // force SyncWeather à refaire les cadrans
        }

        SyncStations();   // la liste des stations a-t-elle été changée depuis la page web ?
        HandleRemote(now);   // les commandes de l'application web
        PublishStatus(now);
        ReportPower(now);
        kiwibiLink.Tick(now, online);

        // Un redémarrage demandé depuis l'application : un instant de délai, pour
        // que la réponse à la page ait le temps de partir.
        if (restartAt != 0 && now >= restartAt)
        {
            kiwibiLink.Stop();
            esp_restart();
        }

        WatchPower(now);   // avant le réveil : on peut éteindre la carte même s'il sonne
        RefreshBattery(now);

        // Le réveil passe avant tout le reste : quand il sonne, il garde l'écran.
        CheckAlarms(now);
        RunStandby(now);
        SyncAlarmHint();

        // Le médaillon de la Radio, dans le menu, bouge quand elle joue.
        static bool menuRadio = false;   // ce que le menu sait déjà ("static" : gardé d'un appel à l'autre)
        if (menuRadio != radioOn)
        {
            menuRadio = radioOn;
            screen.SetMenuRadio(radioOn);
        }
        if (ringing)
        {
            RunRinging(now);
            return;
        }

        SyncWeather();
        WatchButton(now);
        if (HandleScreenButtons(now))
        {
            return;
        }

        // 1. La page a-t-elle déposé une demande de connexion ?
        wifi::WifiCredentials request;
        bool hasRequest = false;
        {
            std::lock_guard<std::mutex> lock(sharedLock);
            if (shared.hasRequest)
            {
                request = shared.request;
                shared.request = {};   // ne pas garder le mot de passe plus longtemps qu'il ne faut
                shared.hasRequest = false;
                hasRequest = true;
            }
        }

        if (hasRequest && portalActive.load())
        {
            Attempt(request);
            return;
        }

        // Un message est à l'écran : on le laisse lire.
        if (messageUntil != 0)
        {
            if (now < messageUntil)
            {
                return;
            }

            messageUntil = 0;
        }

        // 2. La carte n'a pas son propre réseau : elle montre l'état de sa connexion.
        if (!portalActive.load())
        {
            // Wi-Fi coupé à la demande : la montre et le menu continuent, sans Internet.
            if (wifiPaused)
            {
                RunHome(now);
                return;
            }

            const wifi::WifiState state = wifiLink.State();
            if (state != wifi::WifiState::Connected)
            {
                if (shownState == wifi::WifiState::Connected)
                {
                    // Le réseau vient de disparaître (box redémarrée…). WifiService insiste
                    // quelques secondes ; KeepTrying prend le relais ensuite.
                    ESP_LOGI(TAG, "Hors connexion");
                    Publish("", wifiLink.Ssid(), "");
                    lastRetry = now;
                }

                shownState = state;
                KeepTrying(now);
                RunHome(now);   // la montre et le menu continuent, sans Internet
                return;
            }

            if (shownState != wifi::WifiState::Connected)
            {
                // Le réseau est là, ou il est revenu. On ne dérange pas ce qui est à l'écran.
                shownState = wifi::WifiState::Connected;
                SaveAlone(false);
                Publish("", wifiLink.Ssid(), wifiLink.IpAddress());
                if (view == View::Settings)
                {
                    ShowSettings();   // il affiche peut-être l'état du Wi-Fi
                }
            }

            RunHome(now);
            return;
        }

        // 3. La carte a son propre réseau ET vient de rejoindre celui de la maison :
        //    elle ferme le sien, tout de suite après que la page a montré la réussite,
        //    ou au bout du délai si la page ne le dit pas.
        if (wifiLink.IsConnected())
        {
            if (resultSeen.load() && portalCloseAt > now + kPortalCloseSeenMs)
            {
                portalCloseAt = now + kPortalCloseSeenMs;
            }

            if (portalCloseAt == 0 || now >= portalCloseAt)
            {
                StopPortal();
                ShowConnected();
            }

            return;
        }

        // Deux façons de se passer de Wi-Fi : la page du téléphone l'a demandé, ou deux
        // appuis rapprochés sur le code QR.
        bool leave = aloneAt != 0 && now >= aloneAt;
        if (watchGesture.exchange(kNoGesture) == static_cast<int>(ui::Gesture::Tap))
        {
            leave = leave || (lastPageTap != 0 && now - lastPageTap <= kDoubleTapMs);
            lastPageTap = now;
        }

        if (leave)
        {
            aloneAt = 0;
            lastPageTap = 0;
            GoAlone();
            return;
        }

        // 4. La carte attend sur son propre réseau : le code QR suit ce qui se passe.
        const int clients = wifiLink.AccessPointClients();
        const int step = clients > 0 ? 2 : 1;
        if (step != shownStep)
        {
            ShowPortal(step);
        }

        // 5. Elle connaît un réseau mais n'a pas pu le rejoindre (box éteinte au
        //    démarrage, par exemple) : tant qu'aucun téléphone n'est là, elle réessaie
        //    de temps en temps. Pendant l'essai, son propre réseau est perturbé : c'est
        //    pourquoi elle ne le fait pas quand quelqu'un y est connecté.
        if (clients == 0 && now - lastRetry >= kRetrySavedMs)
        {
            lastRetry = now;
            if (wifiLink.HasSaved() && wifiLink.ConnectSaved(kRetryTimeoutMs) == wifi::WifiState::Connected)
            {
                Publish("", wifiLink.Ssid(), wifiLink.IpAddress());
                StopPortal();
                ShowConnected();
            }
        }
    }

} // namespace

// -----------------------------------------------------------------------------
// Le point d'entrée (≈ static void Main). ESP-IDF est écrit en C et cherche une
// fonction C nommée app_main : d'où extern "C".
// -----------------------------------------------------------------------------
extern "C" void app_main(void)
{
    // 0. Sur batterie, la carte ne vit que tant qu'on appuie sur PWR : prendre le relais
    //    du doigt avant toute autre chose.
    power.Hold();

    // 1. La mémoire permanente. Si son format a changé (nouvelle version d'ESP-IDF)
    //    ou qu'elle est pleine, on l'efface et on recommence.
    esp_err_t error = nvs_flash_init();
    if (error == ESP_ERR_NVS_NO_FREE_PAGES || error == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        nvs_flash_erase();
        error = nvs_flash_init();
    }
    if (error != ESP_OK)
    {
        ESP_LOGE(TAG, "Memoire permanente : %s", esp_err_to_name(error));
    }

    // 2. L'écran. S'il ne démarre pas, la carte continue : le Wi-Fi fonctionne
    //    quand même, et les logs disent ce qui s'est passé.
    if (display.Init())
    {
        screen.Start(display);
        screen.ShowMessage(ui::Icon::Busy, "Démarrage");

        // Le tactile. S'il ne répond pas, la carte fonctionne quand même : il reste
        // le bouton BOOT.
        if (touch.Init(display.Expander()) && display.AttachTouch(touch))
        {
            screen.SetButtonHandler(OnScreenButton);
            screen.SetGestureHandler(OnWatchGesture);
        }
        else
        {
            ESP_LOGW(TAG, "Pas de tactile");
        }
    }
    else
    {
        ESP_LOGE(TAG, "L'ecran n'a pas demarre");
    }

    // L'heure : celle de la puce d'horloge, si elle en a une. Après l'écran, qui
    // ouvre le bus I2C dont la puce d'horloge a besoin.
    timeKeeper.Init();

    // Le capteur de mouvement, sur le même bus : il sert au jeu.
    motion.Init();

    // La mesure de la tension de la batterie (réglage « Batterie »).
    battery.Init();

    // 3. Le bouton BOOT : une entrée, tenue au niveau haut par une résistance
    //    interne quand le bouton est relâché.
    gpio_config_t button = {};
    button.pin_bit_mask = 1ULL << board::kBootButton;
    button.mode = GPIO_MODE_INPUT;
    button.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&button);

    // 4. Le Wi-Fi et le serveur web.
    boardName = LoadBoardName();
    ESP_LOGI(TAG, "Carte %s", boardName.c_str());
    if (!wifiLink.Init())
    {
        screen.ShowMessage(ui::Icon::Error, "Wi-Fi en panne", "Le Wi-Fi n'a pas démarré.");
        return;   // rien d'autre à faire ; l'écran garde le message
    }
    kiwibi::WatchConnection();   // avant la connexion : Kiwibi saura pourquoi la carte n'a pas pu le joindre

    apPassword = LoadOrCreateApPassword();   // après le Wi-Fi : la radio nourrit le hasard
    LoadFace();                              // le cadran choisi la dernière fois
    timeKeeper.StartSync();                  // l'heure d'Internet, dès qu'une connexion existera
    server.Start(source);
    StartLocalName();
    forecast.Start();                        // la météo, dans sa propre tâche

    // Le son : le haut-parleur, les stations retenues, et le lecteur de radio.
    stationList.Load();
    alarms.Load();
    LoadGame();
    LoadRadio();
    LoadSettings();
    LoadAlone();
    display.SetBrightness(brightness);
    screen.SetRadioHandler(OnRadioAction);
    screen.SetAlarmHandler(OnAlarmAction);
    if (speaker.Start())
    {
        // Deux notes brèves : la carte dit qu'elle a démarré (et que le son marche).
        speaker.SetVolume(radioVolume);
        if (bootSound)
        {
            speaker.Beep(659, 90);   // mi
            speaker.Beep(988, 140);  // si
        }

        radio.Start(speaker);
        melody.Start(speaker);   // la mélodie du réveil, au repos jusqu'à une sonnerie
    }

    kiwibiLink.Start(source, esp_app_get_description()->version);

    // 5. Le réseau retenu, s'il y en a un.
    wifi::WifiState state = wifi::WifiState::Off;
    if (wifiLink.HasSaved())
    {
        screen.ShowMessage(ui::Icon::Busy, "Connexion", wifiLink.Ssid());
        state = wifiLink.ConnectSaved();
    }

    if (state == wifi::WifiState::Connected)
    {
        Publish("", wifiLink.Ssid(), wifiLink.IpAddress());
        ShowConnected();
    }
    else if (timeKeeper.HasTime() &&
             (state == wifi::WifiState::Off ? alone : state != wifi::WifiState::WrongPassword))
    {
        // Pas de Wi-Fi, mais la carte connaît l'heure : elle sert de montre. C'est le cas
        // si l'on a choisi de se passer de Wi-Fi, ou si le réseau retenu ne répond pas
        // (box éteinte, carte emportée ailleurs) : il sera réessayé chaque minute.
        lastRetry = NowMs();
        Publish("", wifiLink.Ssid(), "");
        if (state != wifi::WifiState::Off)
        {
            ShowBriefly(ui::Icon::Wifi, Describe(state).title, "Je continue sans Wi-Fi.");
        }
    }
    else
    {
        // Pas d'heure, pas de réseau connu, ou mot de passe refusé : la carte crée son
        // propre réseau, pour qu'un téléphone lui donne ce qui lui manque.
        StartPortal();
        if (state != wifi::WifiState::Off)
        {
            ShowBriefly(ui::Icon::Error, Describe(state).title, "Je crée mon propre Wi-Fi.");
        }
    }

    // 6. La boucle principale. vTaskDelay rend la main aux autres tâches pendant
    //    l'attente (≈ await Task.Delay).
    while (true)
    {
        Tick();
        vTaskDelay(pdMS_TO_TICKS(kTickMs));
    }
}

// ============================================================================
// WebServer.h — Le petit serveur web de la carte
// ============================================================================
// Il sert UNE page, la page « Wi-Fi », par laquelle on donne à la carte le réseau
// de la maison, et les quelques adresses que le programme de cette page interroge :
//
//     /  et  /wifi     la page
//     /api/wifi        lue : l'état du Wi-Fi ; écrite : le réseau à rejoindre
//     /api/wifi/vu     écrite quand la page a affiché la réussite
//     /api/reseaux     les réseaux à portée de la carte
//
// Le serveur ne sait rien du Wi-Fi lui-même : il passe par l'interface IWebSource,
// que le programme principal implémente. C'est une inversion de dépendance, comme
// en C# : le composant "web" ne dépend pas du composant "wifi".
// ============================================================================
#pragma once

#include <string>
#include <vector>

namespace rond::web {

    // L'état du Wi-Fi, tel que la page le montre.
    struct WebWifi
    {
        std::string board;          // le nom de la carte (« rond-9cf8 »)
        bool accessPoint = false;   // true : la carte a créé son propre réseau
        bool connected = false;     // true : elle est connectée à un réseau
        std::string network;        // le réseau rejoint, ou en cours d'essai
        std::string address;        // son adresse IP sur ce réseau
        // Le résultat de la dernière tentative demandée par la page :
        // "" (aucune), "en cours", "connecte", "mot_de_passe", "introuvable", "echec".
        std::string attempt;
    };

    // Un réseau à portée de la carte.
    struct WebNetwork
    {
        std::string name;
        int signal = 0;         // en dBm : -50 = très bon, -85 = faible
        bool secured = false;   // true : il demande un mot de passe
    };

    // Ce que le serveur demande au reste du programme (≈ une interface C#).
    // ATTENTION : ces méthodes sont appelées par la tâche du serveur, pas par la
    // tâche principale. Elles doivent protéger ce qu'elles partagent.
    // Une station de radio, telle que la page Radio la montre.
    struct WebStation
    {
        std::string name;
        std::string url;   // l'adresse du flux
    };

    // Où en est la radio, pour la télécommande de la page.
    struct WebRadio
    {
        bool on = false;       // l'utilisateur veut l'entendre
        std::string status;    // « en direct », « en pause »...
        int station = 0;       // le rang de la station choisie, à partir de 0
        int volume = 0;        // 0 à 100
        int skin = 0;          // l'habillage de son écran : 0 = Anneau, 1 = Onde néon
    };

    // Un réveil, pour l'onglet Réveils de la page.
    struct WebAlarm
    {
        bool enabled = false;
        int hour = 0;
        int minute = 0;
        int days = 0;      // un bit par jour, lundi = 1 ; 0 = une seule fois
        int sound = 0;     // 0 = radio, 1 = mélodie (Clair de lune)
    };
    inline constexpr int kWebAlarmCount = 3;

    // Tout ce que l'application web montre de la carte.
    struct WebStatus
    {
        std::string board;         // le nom de la carte
        std::string screen;        // l'écran affiché : montre, menu, meteo, radio, reglages, autre
        int face = 0;              // le cadran choisi
        int brightness = 0;        // la luminosité de l'écran, de 10 à 100
        bool bootSound = true;     // deux notes au démarrage ?
        int sleepMinutes = 0;      // le délai avant la veille de l'écran, en minutes (0 = jamais)
        bool asleep = false;       // l'écran est en veille
        bool home = false;         // la montre, le menu ou une de ses pages : l'écran se pilote à distance
        std::string network;       // le réseau Wi-Fi rejoint
        std::string address;       // l'adresse de la carte sur ce réseau
        std::string version;       // la version du programme
        int freeMemoryKb = 0;      // la mémoire rapide libre
        int uptimeSeconds = 0;     // le temps écoulé depuis le démarrage
        WebRadio radio;
        bool ringing = false;      // un réveil est en train de sonner
        WebAlarm alarms[kWebAlarmCount];
    };

    class IWebSource
    {
    public:
        virtual ~IWebSource() = default;

        // Remplit l'état du Wi-Fi.
        virtual void Wifi(WebWifi& wifi) = 0;

        // Cherche les réseaux à portée (deux à trois secondes).
        virtual void Networks(std::vector<WebNetwork>& networks) = 0;

        // La page demande de rejoindre ce réseau. Ne doit pas attendre le résultat :
        // la page le suivra en relisant /api/wifi.
        virtual void Connect(const std::string& network, const std::string& password) = 0;

        // La page a affiché « La carte est connectée ».
        virtual void ResultSeen() = 0;

        // Les stations de radio retenues par la carte.
        virtual void Stations(std::vector<WebStation>& stations) = 0;

        // Remplace les stations retenues (la carte écarte celles qui sont incorrectes).
        virtual void SetStations(const std::vector<WebStation>& stations) = 0;

        // L'état de la carte.
        virtual void Status(WebStatus& status) = 0;

        // Une commande de l'application : son nom (« suivante », « ouvrir », « cadran »...)
        // et, pour certaines, une valeur (le rang voulu, la luminosité...). Elle est seulement déposée : la tâche
        // principale l'exécutera.
        // « text » : le texte qui accompagne certaines commandes (le nouveau nom de la carte).
        // false : la carte ne peut pas l'exécuter en ce moment (un réveil sonne, par exemple).
        virtual bool Command(const std::string& name, int value, const std::string& text) = 0;

        // La liaison avec Kiwibi, le service qui permet de suivre la carte de partout :
        // "configured" = un code a été donné, "connected" = la liaison marche, "lastError" = pourquoi
        // la carte n'a pas pu joindre Kiwibi depuis sa dernière liaison (« wifi_password »…), vide sinon.
        virtual void Kiwibi(bool& configured, bool& connected, std::string& lastError, unsigned& errorCount) = 0;

        // Donne à la carte son code de connexion ; vide pour l'oublier. false : code
        // incorrect. LE CODE CONTIENT UNE CLÉ : il n'est jamais relu ni écrit dans un log.
        virtual bool ConnectKiwibi(const std::string& code) = 0;
    };

    class WebServer
    {
    public:
        // Lance le serveur sur le port 80. "source" doit vivre aussi longtemps que lui.
        bool Start(IWebSource& source);

        // Mode « page d'accueil » (portail captif) : toute adresse inconnue est
        // renvoyée vers la page Wi-Fi. C'est ce qui fait s'ouvrir la page toute
        // seule sur un téléphone qui vient de rejoindre le réseau de la carte.
        void SetCaptive(bool on);

    private:
        void* server_ = nullptr;   // la poignée du serveur (httpd_handle_t)
    };

} // namespace rond::web

// ============================================================================
// WifiService.h — La connexion Wi-Fi de la carte
// ============================================================================
// La radio Wi-Fi est dans la puce ESP32-S3 elle-même. Elle ne connaît que la
// bande des 2,4 GHz : un réseau qui n'émet qu'en 5 GHz lui est invisible.
//
// Ce service :
//   - connecte la carte à un réseau (nom + mot de passe) ;
//   - dit POURQUOI une connexion échoue (mot de passe refusé, réseau introuvable) ;
//   - garde le réseau en mémoire permanente (NVS) pour le retrouver au démarrage ;
//   - se reconnecte seul si le réseau disparaît puis revient ;
//   - peut faire de la carte un point d'accès : elle crée alors son propre réseau,
//     pour qu'un téléphone la joigne quand elle n'a pas de réseau où se connecter.
//
// RÈGLE : le mot de passe n'est jamais écrit dans un log.
//
// Comparaison C# : un service singleton avec des gestionnaires d'événements
// (≈ NetworkChange.NetworkAvailabilityChanged), sauf que les événements arrivent
// dans une autre tâche : d'où les std::atomic pour l'état partagé.
// ============================================================================
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace rond::wifi {

    // Ce qu'il faut pour rejoindre un réseau (≈ un record C#).
    struct WifiCredentials
    {
        std::string ssid;       // le nom du réseau (32 octets au plus)
        std::string password;   // son mot de passe (8 à 64 caractères), vide pour un réseau ouvert
        bool open = false;      // true : réseau sans mot de passe
        bool hidden = false;    // true : réseau qui n'annonce pas son nom
    };

    enum class WifiState
    {
        Off,            // pas encore démarré, ou aucune connexion demandée
        Connecting,     // connexion en cours
        Connected,      // connecté, adresse IP obtenue
        WrongPassword,  // le réseau a refusé le mot de passe
        NotFound,       // réseau introuvable (trop loin, éteint, ou en 5 GHz seulement)
        Failed,         // autre échec (délai dépassé, puce Wi-Fi muette…)
    };

    // Un réseau vu par la carte lors d'une recherche.
    struct WifiNetwork
    {
        std::string ssid;       // son nom
        int rssi = 0;           // la force du signal, en dBm : -50 = très bon, -85 = faible
        bool secured = false;   // true : il demande un mot de passe
    };

    class WifiService
    {
    public:
        // Démarre la pile réseau et la puce Wi-Fi. À appeler une fois, après nvs_flash_init().
        // Renvoie false si le Wi-Fi ne démarre pas ; la carte continue sans réseau.
        bool Init();

        // Un réseau est-il enregistré en mémoire permanente ?
        bool HasSaved() const;

        // Se connecte au réseau enregistré. Bloquant (voir Connect).
        WifiState ConnectSaved(int timeoutMs = 20000);

        // Se connecte au réseau donné et ATTEND le résultat (au plus timeoutMs).
        // En cas de succès, le réseau est enregistré en mémoire permanente.
        WifiState Connect(const WifiCredentials& credentials, int timeoutMs = 20000);

        // Essaie de rejoindre le réseau enregistré SANS attendre le résultat : il
        // arrivera plus tard dans State(). La montre continue de vivre pendant ce temps.
        // (≈ lancer une Task sans l'attendre.) false s'il n'y a pas de réseau enregistré.
        bool StartConnectSaved();

        // Oublie le réseau enregistré et se déconnecte.
        void Forget();

        // Quitte le réseau SANS l'oublier, et ne cherche plus à s'y reconnecter.
        // ConnectSaved() y revient.
        void Disconnect();

        // Éteint la radio Wi-Fi. À appeler juste avant le sommeil profond.
        void Stop();

        // Fait de la carte un POINT D'ACCÈS : elle crée son propre réseau Wi-Fi, auquel un
        // téléphone peut se connecter directement, sans box. La carte y a l'adresse
        // 192.168.4.1 et distribue elle-même les adresses à ceux qui la rejoignent.
        // Elle reste en même temps capable de se connecter à un réseau (mode « les deux »).
        //   name     : le nom du réseau créé (32 octets au plus) ;
        //   password : 8 à 63 caractères (WPA2) ; vide = réseau ouvert.
        // false si la puce Wi-Fi refuse.
        bool StartAccessPoint(const std::string& name, const std::string& password);

        // Supprime le réseau créé par la carte ; elle redevient un simple appareil.
        void StopAccessPoint();

        // La carte a-t-elle son propre réseau en ce moment ?
        bool AccessPointActive() const { return apActive_.load(); }

        // Le nombre d'appareils connectés au réseau de la carte.
        int AccessPointClients() const { return apClients_.load(); }

        // L'adresse de la carte sur le réseau qu'elle crée : toujours la même.
        static constexpr const char* kAccessPointAddress = "192.168.4.1";

        // Cherche les réseaux à portée (2 à 3 secondes) et les range dans "networks", du
        // signal le plus fort au plus faible, un seul par nom, "most" au plus. Renvoie
        // leur nombre, ou -1 si la recherche est impossible (une connexion est en cours).
        int Scan(std::vector<WifiNetwork>& networks, size_t most = 12);

        // Compte les réseaux visibles (essai de la liaison avec la puce Wi-Fi). -1 en cas d'échec.
        int ScanCount();

        WifiState State() const { return state_.load(); }
        bool IsConnected() const { return state_.load() == WifiState::Connected; }

        // Le nom du réseau courant ou enregistré (vide s'il n'y en a pas).
        const std::string& Ssid() const { return ssid_; }

        // L'adresse IP obtenue, « 192.168.1.42 » (vide hors connexion).
        std::string IpAddress() const;

        // Texte court pour l'écran : « Wi-Fi : connecté », « Wi-Fi : mot de passe refusé »…
        static const char* Describe(WifiState state);

    private:
        bool initialized_ = false;
        std::string ssid_;

        // État partagé entre la tâche qui appelle Connect et celle qui reçoit les événements.
        // std::atomic<T> : lecture et écriture indivisibles, sans verrou (≈ Volatile / Interlocked).
        std::atomic<WifiState> state_{WifiState::Off};
        std::atomic<uint32_t> ip_{0};                 // l'adresse IP, 4 octets
        std::atomic<bool> wantConnection_{false};     // true : se reconnecter si le réseau tombe
        std::atomic<int> retries_{0};                 // tentatives depuis la dernière réussite
        std::atomic<int> apClients_{0};               // appareils connectés à notre point d'accès
        std::atomic<bool> apActive_{false};           // notre point d'accès existe
        void* apNetif_ = nullptr;                     // son interface réseau (esp_netif_t*), créée une fois

        // Poignée du « groupe d'événements » FreeRTOS qui réveille Connect quand le résultat
        // arrive. Déclarée void* pour ne pas imposer les en-têtes FreeRTOS à ceux qui incluent ce fichier.
        void* events_ = nullptr;

        // Les gestionnaires d'événements d'ESP-IDF sont des fonctions C : des méthodes
        // « static » qui reçoivent l'objet dans leur premier paramètre (≈ object sender).
        static void OnWifiEvent(void* self, const char* base, int32_t id, void* data);
        static void OnIpEvent(void* self, const char* base, int32_t id, void* data);

        bool Begin(const WifiCredentials& credentials);   // lance une connexion, sans l'attendre
        void Save(const WifiCredentials& credentials);
        bool Load(WifiCredentials& credentials) const;
    };

} // namespace rond::wifi

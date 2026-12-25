// ============================================================================
// WebServer.cpp — Le petit serveur web de la carte
// ============================================================================
// Le serveur d'ESP-IDF (esp_http_server) fonctionne par « adresses » : on lui
// donne un chemin, une méthode (GET pour lire, POST pour écrire) et une fonction ;
// il appelle la fonction quand une requête correspond. C'est l'équivalent, en
// bien plus dépouillé, des « minimal APIs » d'ASP.NET : app.MapGet("/api/wifi", …).
//
// Toutes ces fonctions s'exécutent dans la tâche du serveur.
// ============================================================================
#include "WebServer.h"
#include "WebText.h"     // écrire du JSON, lire un formulaire

#include <atomic>
#include <cstdlib>   // atoi

#include "esp_http_server.h"
#include "esp_log.h"

namespace rond::web {

    namespace {
        const char* TAG = "web";

        // true : toute adresse inconnue est renvoyée vers la page (voir SetCaptive).
        // Écrit par la tâche principale, lu par celle du serveur : d'où std::atomic.
        std::atomic<bool> captive{false};

        // La page, rangée dans le firmware par l'éditeur de liens (EMBED_TXTFILES dans
        // CMakeLists.txt). Ces deux noms marquent son premier octet et celui qui suit
        // le dernier (un zéro final est ajouté : on ne l'envoie pas).
        extern const char kWifiPageStart[] asm("_binary_wifi_html_start");
        extern const char kWifiPageEnd[] asm("_binary_wifi_html_end");
        extern const char kRadioPageStart[] asm("_binary_app_html_start");
        extern const char kRadioPageEnd[] asm("_binary_app_html_end");

        // Le navigateur ne doit rien garder en mémoire : l'état change sans cesse.
        void NoCache(httpd_req_t* request)
        {
            httpd_resp_set_hdr(request, "Cache-Control", "no-store");
        }

        esp_err_t SendJson(httpd_req_t* request, const std::string& json)
        {
            httpd_resp_set_type(request, "application/json");
            NoCache(request);
            return httpd_resp_send(request, json.c_str(), static_cast<ssize_t>(json.size()));
        }

        // Lit le corps d'une requête dans "body" et le termine par un zéro. false : le
        // corps ne tient pas (la réponse d'erreur est alors déjà partie) ou la
        // connexion s'est coupée.
        bool ReadBody(httpd_req_t* request, char* body, size_t size)
        {
            if (request->content_len >= size)
            {
                httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "requete trop longue");
                return false;
            }

            size_t received = 0;
            while (received < request->content_len)
            {
                const int count = httpd_req_recv(request, body + received, request->content_len - received);
                if (count <= 0)
                {
                    return false;
                }

                received += static_cast<size_t>(count);
            }

            body[received] = '\0';
            return true;
        }

        // Cherche "key" dans un corps « clé=valeur&clé=valeur » et rend sa valeur en
        // clair. Un navigateur y écrit une espace « + » et tout caractère spécial
        // « %XX » (son code en hexadécimal) : on défait les deux. false si la clé est
        // absente ou la valeur trop longue.
        //   capacity : la place accordée à la valeur telle qu'elle est écrite dans le
        //              corps (un caractère accentué y occupe six octets : « %C3%A9 »).
        bool FormValue(const char* body, const char* key, std::string& value, size_t capacity = 200)
        {
            std::string buffer(capacity, '\0');   // sur le tas : la pile de la tâche est petite
            char* raw = buffer.data();
            if (httpd_query_key_value(body, key, raw, capacity) != ESP_OK)
            {
                return false;
            }

            value = DecodeForm(raw);
            return true;
        }

        // Chaque fonction retrouve la source dans request->user_ctx : le « contexte »
        // donné à l'enregistrement de l'adresse (≈ un objet injecté).
        IWebSource* Source(httpd_req_t* request)
        {
            return static_cast<IWebSource*>(request->user_ctx);
        }

        // « / » et « /wifi » : la page.
        esp_err_t OnWifiPage(httpd_req_t* request)
        {
            httpd_resp_set_type(request, "text/html; charset=utf-8");
            NoCache(request);
            return httpd_resp_send(request, kWifiPageStart, kWifiPageEnd - kWifiPageStart - 1);
        }

        // La réponse de /api/wifi, lue ou écrite : l'état du Wi-Fi en JSON.
        esp_err_t SendWifi(httpd_req_t* request)
        {
            WebWifi wifi;
            Source(request)->Wifi(wifi);
            return SendJson(request, std::string("{\"carte\":") + JsonText(wifi.board) +
                                         ",\"point_acces\":" + (wifi.accessPoint ? "true" : "false") +
                                         ",\"connecte\":" + (wifi.connected ? "true" : "false") +
                                         ",\"reseau\":" + JsonText(wifi.network) +
                                         ",\"adresse\":" + JsonText(wifi.address) +
                                         ",\"essai\":" + JsonText(wifi.attempt) + "}");
        }

        // « /api/wifi », en lecture.
        esp_err_t OnWifiRead(httpd_req_t* request)
        {
            return SendWifi(request);
        }

        // « /api/reseaux » : les réseaux à portée de la carte. Seulement quand la carte
        // a créé son propre réseau : c'est le seul moment où la page en a besoin.
        esp_err_t OnNetworks(httpd_req_t* request)
        {
            WebWifi wifi;
            Source(request)->Wifi(wifi);
            std::vector<WebNetwork> networks;
            if (wifi.accessPoint)
            {
                Source(request)->Networks(networks);
            }

            std::string json = "{\"reseaux\":[";
            for (size_t i = 0; i < networks.size(); i++)
            {
                json += (i == 0 ? "{\"nom\":" : ",{\"nom\":") + JsonText(networks[i].name) +
                        ",\"signal\":" + std::to_string(networks[i].signal) +
                        ",\"ferme\":" + (networks[i].secured ? "true" : "false") + "}";
            }

            json += "]}";
            return SendJson(request, json);
        }

        // « /api/wifi », en écriture : la page donne le réseau à rejoindre. Rien de ce
        // corps ne va dans un log : il contient un mot de passe.
        esp_err_t OnWifiWrite(httpd_req_t* request)
        {
            char body[384];
            if (!ReadBody(request, body, sizeof(body)))
            {
                return ESP_FAIL;
            }

            // Changer de réseau n'est permis que depuis le réseau créé par la carte,
            // donc avec son mot de passe, affiché sur son écran. Une fois la carte sur
            // le réseau de la maison, cette porte est fermée.
            WebWifi wifi;
            Source(request)->Wifi(wifi);
            if (!wifi.accessPoint)
            {
                return httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, "seulement depuis le reseau de la carte");
            }

            // Un nom de réseau fait 1 à 32 octets ; un mot de passe 8 à 64, ou aucun
            // pour un réseau ouvert.
            std::string network;
            std::string password;
            FormValue(body, "motdepasse", password);
            if (!FormValue(body, "nom", network) || network.empty() || network.size() > 32 || password.size() > 64 ||
                (!password.empty() && password.size() < 8))
            {
                return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "reseau ou mot de passe refuse");
            }

            Source(request)->Connect(network, password);
            return SendWifi(request);
        }

        // « /api/wifi/vu » : la page vient d'afficher « La carte est connectée ».
        esp_err_t OnResultSeen(httpd_req_t* request)
        {
            Source(request)->ResultSeen();
            return SendJson(request, "{}");
        }

        // « /app » (et « /radio », l'ancienne adresse) : l'application.
        esp_err_t OnAppPage(httpd_req_t* request)
        {
            httpd_resp_set_type(request, "text/html; charset=utf-8");
            NoCache(request);
            return httpd_resp_send(request, kRadioPageStart, kRadioPageEnd - kRadioPageStart - 1);
        }

        // Répond par la liste des stations de la carte.
        esp_err_t SendStations(httpd_req_t* request)
        {
            std::vector<WebStation> stations;
            Source(request)->Stations(stations);

            std::string json = "{\"stations\":[";
            for (size_t i = 0; i < stations.size(); i++)
            {
                json += (i == 0 ? "{\"nom\":" : ",{\"nom\":") + JsonText(stations[i].name) +
                        ",\"adresse\":" + JsonText(stations[i].url) + "}";
            }

            json += "]}";
            return SendJson(request, json);
        }

        // GET /api/stations : la liste.
        esp_err_t OnStationsRead(httpd_req_t* request)
        {
            return SendStations(request);
        }

        // POST /api/stations : la nouvelle liste. Le corps est un texte : une station
        // par ligne, le nom et l'adresse séparés par une tabulation. La réponse est
        // la liste telle que la carte l'a retenue.
        esp_err_t OnStationsWrite(httpd_req_t* request)
        {
            std::string body(4096, '\0');   // sur le tas : la pile de la tâche est petite
            if (!ReadBody(request, body.data(), body.size()))
            {
                return ESP_FAIL;
            }

            body.resize(request->content_len);

            std::vector<WebStation> stations;
            size_t start = 0;
            while (start < body.size())
            {
                size_t end = body.find('\n', start);
                if (end == std::string::npos)
                {
                    end = body.size();
                }

                const std::string line = body.substr(start, end - start);
                const size_t tab = line.find('\t');
                if (tab != std::string::npos)
                {
                    stations.push_back({line.substr(0, tab), line.substr(tab + 1)});
                }

                start = end + 1;
            }

            Source(request)->SetStations(stations);
            return SendStations(request);
        }

        // « / » : l'application si la carte est connectée à un réseau, sinon la page
        // qui sert à lui en donner un.
        esp_err_t OnHomePage(httpd_req_t* request)
        {
            WebWifi wifi;
            Source(request)->Wifi(wifi);
            return wifi.connected && !wifi.accessPoint ? OnAppPage(request) : OnWifiPage(request);
        }

        // GET /api/etat : l'état de la carte.
        esp_err_t OnStatusRead(httpd_req_t* request)
        {
            WebStatus status;
            Source(request)->Status(status);
            const WebRadio& radio = status.radio;

            // Les réveils : un tableau JSON d'objets.
            std::string alarms = "[";
            for (int i = 0; i < kWebAlarmCount; i++)
            {
                const WebAlarm& alarm = status.alarms[i];
                alarms += std::string(i == 0 ? "" : ",") + "{\"actif\":" + (alarm.enabled ? "true" : "false") +
                          ",\"heure\":" + std::to_string(alarm.hour) + ",\"minute\":" + std::to_string(alarm.minute) +
                          ",\"jours\":" + std::to_string(alarm.days) + ",\"son\":" + std::to_string(alarm.sound) + "}";
            }
            alarms += "]";

            return SendJson(request, std::string("{\"carte\":") + JsonText(status.board) +
                                         ",\"ecran\":" + JsonText(status.screen) +
                                         ",\"cadran\":" + std::to_string(status.face) +
                                         ",\"luminosite\":" + std::to_string(status.brightness) +
                                         ",\"sons\":" + (status.bootSound ? "true" : "false") +
                                         ",\"veille\":" + std::to_string(status.sleepMinutes) +
                                         ",\"endormi\":" + (status.asleep ? "true" : "false") +
                                         ",\"reseau\":" + JsonText(status.network) +
                                         ",\"adresse\":" + JsonText(status.address) +
                                         ",\"version\":" + JsonText(status.version) +
                                         ",\"memoire\":" + std::to_string(status.freeMemoryKb) +
                                         ",\"duree\":" + std::to_string(status.uptimeSeconds) +
                                         ",\"sonne\":" + (status.ringing ? "true" : "false") +
                                         ",\"reveils\":" + alarms +
                                         ",\"radio\":{\"marche\":" + (radio.on ? "true" : "false") +
                                         ",\"etat\":" + JsonText(radio.status) +
                                         ",\"station\":" + std::to_string(radio.station) +
                                         ",\"volume\":" + std::to_string(radio.volume) +
                                         ",\"habillage\":" + std::to_string(radio.skin) + "}}");
        }

        // POST /api/commande : une touche de la télécommande. Corps « nom=...&valeur=... ».
        esp_err_t OnCommand(httpd_req_t* request)
        {
            char body[256];
            if (!ReadBody(request, body, sizeof(body)))
            {
                return ESP_FAIL;
            }

            std::string name;
            std::string value;
            if (!FormValue(body, "nom", name, 32) || name.empty())
            {
                return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "commande absente");
            }

            std::string text;
            FormValue(body, "valeur", value, 16);
            FormValue(body, "texte", text, 120);
            Source(request)->Command(name, atoi(value.c_str()), text);
            return SendJson(request, "{}");
        }

        // La réponse de /api/kiwibi, lue ou écrite. Le code n'est jamais rendu.
        esp_err_t SendKiwibi(httpd_req_t* request)
        {
            bool configured = false;
            bool connected = false;
            std::string lastError;   // un code fixe du SDK : pas de caractère à échapper
            unsigned errorCount = 0;
            Source(request)->Kiwibi(configured, connected, lastError, errorCount);
            return SendJson(request, std::string("{\"regle\":") + (configured ? "true" : "false") +
                                         ",\"relie\":" + (connected ? "true" : "false") +
                                         ",\"erreur\":\"" + lastError + "\",\"fois\":" + std::to_string(errorCount) + "}");
        }

        // GET /api/kiwibi : où en est la liaison.
        esp_err_t OnKiwibiRead(httpd_req_t* request)
        {
            return SendKiwibi(request);
        }

        // POST /api/kiwibi : « code=... », ou un code vide pour couper la liaison. Rien de
        // ce corps ne va dans un log : il contient une clé.
        esp_err_t OnKiwibiWrite(httpd_req_t* request)
        {
            std::string body(4400, '\0');   // le code contient un certificat
            if (!ReadBody(request, body.data(), body.size()))
            {
                return ESP_FAIL;
            }

            std::string code;
            FormValue(body.c_str(), "code", code, body.size());
            if (!Source(request)->ConnectKiwibi(code))
            {
                return httpd_resp_send_err(request, HTTPD_400_BAD_REQUEST, "code incorrect");
            }

            return SendKiwibi(request);
        }

        // Une adresse que le serveur ne connaît pas. En temps normal : l'erreur 404.
        // Quand la carte a créé son propre réseau, un téléphone qui le rejoint teste
        // l'accès à Internet en demandant une page connue de son fabricant ; grâce au
        // serveur de noms de la carte (CaptiveDns), cette demande arrive ici. On
        // répond « va voir à cette adresse » : le téléphone comprend que le réseau a
        // une page d'accueil, et l'ouvre.
        esp_err_t OnNotFound(httpd_req_t* request, httpd_err_code_t /*erreur*/)
        {
            if (!captive.load())
            {
                return httpd_resp_send_err(request, HTTPD_404_NOT_FOUND, "page inconnue");
            }

            httpd_resp_set_status(request, "302 Found");
            httpd_resp_set_hdr(request, "Location", "http://192.168.4.1/wifi");
            NoCache(request);
            // Certains téléphones veulent un contenu, même court, pour reconnaître le renvoi.
            return httpd_resp_send(request, "La page de la carte : http://192.168.4.1/wifi", HTTPD_RESP_USE_STRLEN);
        }
    }

    void WebServer::SetCaptive(bool on)
    {
        captive.store(on);
    }

    bool WebServer::Start(IWebSource& source)
    {
        if (server_ != nullptr)
        {
            return true;
        }

        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.stack_size = 8192;          // les réponses se construisent sur le tas, pas sur la pile
        config.max_uri_handlers = 16;      // le nombre d'adresses ci-dessous (8 par défaut : trop peu)
        config.lru_purge_enable = true;    // connexions toutes prises : la plus ancienne cède sa place

        httpd_handle_t server = nullptr;
        if (httpd_start(&server, &config) != ESP_OK)
        {
            ESP_LOGE(TAG, "Le serveur web n'a pas demarre");
            return false;
        }

        // Une ligne par adresse : le chemin, la méthode, la fonction.
        struct Route
        {
            const char* uri;
            httpd_method_t method;
            esp_err_t (*handler)(httpd_req_t*);
        };
        const Route routes[] = {
            {"/", HTTP_GET, OnHomePage},
            {"/wifi", HTTP_GET, OnWifiPage},
            {"/api/wifi", HTTP_GET, OnWifiRead},
            {"/api/wifi", HTTP_POST, OnWifiWrite},
            {"/api/wifi/vu", HTTP_POST, OnResultSeen},
            {"/api/reseaux", HTTP_GET, OnNetworks},
            {"/app", HTTP_GET, OnAppPage},
            {"/radio", HTTP_GET, OnAppPage},
            {"/api/stations", HTTP_GET, OnStationsRead},
            {"/api/stations", HTTP_POST, OnStationsWrite},
            {"/api/etat", HTTP_GET, OnStatusRead},
            {"/api/commande", HTTP_POST, OnCommand},
            {"/api/kiwibi", HTTP_GET, OnKiwibiRead},
            {"/api/kiwibi", HTTP_POST, OnKiwibiWrite},
        };
        for (const Route& route : routes)
        {
            httpd_uri_t address = {};   // tous les champs à zéro, puis ceux qui nous servent
            address.uri = route.uri;
            address.method = route.method;
            address.handler = route.handler;
            address.user_ctx = &source;
            httpd_register_uri_handler(server, &address);
        }

        // Toute autre adresse passe par OnNotFound.
        httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, OnNotFound);

        server_ = server;
        ESP_LOGI(TAG, "Serveur web demarre");
        return true;
    }

} // namespace rond::web

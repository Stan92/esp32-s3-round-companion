// ============================================================================
// KiwibiLink.cpp — La liaison de la carte avec Kiwibi (voir KiwibiLink.h)
// ============================================================================
// Deux tâches (≈ threads) passent par ici :
//   - la tâche principale : Start, Tick, Moved, Stop ;
//   - la tâche de la liaison, qui exécute les ordres reçus. Ils ne touchent à rien
//     directement : ils déposent une commande, comme la page web.
// ============================================================================
#include "KiwibiLink.h"

#include <cstdio>
#include <iterator>
#include <utility>
#include <vector>

#include "RemoteText.h"
#include "StationText.h"
#include "WebText.h"
#include "esp_log.h"
#include "nvs.h"

namespace rond::remote {

    namespace {

        const char* TAG = "kiwibi";

        constexpr int kAnnounceMs = 1000;         // l'état est relu chaque seconde
        constexpr int kCalmMs = 5 * 60 * 1000;    // un mouvement est annoncé après cinq minutes de calme

        constexpr int kBatteryMs = 5 * 60 * 1000; // le niveau de la batterie est envoyé toutes les cinq minutes

        constexpr const char* kNamespace = "rond";
        constexpr const char* kCodeKey = "kiwibi";

        // Les mots de Kiwibi, dans l'ordre des numéros de la carte (ui::Face, ui::MenuItem, ui::RadioSkin).
        constexpr const char* kFaces[] = {"aurora", "orbits", "atelier", "chrono", "moon", "lume"};
        constexpr const char* kPages[] = {"watch", "weather", "alarm", "radio", "settings", "game"};
        constexpr const char* kSkins[] = {"ring", "neon"};

        std::string AlarmName(int index)
        {
            return "alarm_" + std::to_string(index + 1);
        }

        // Une donnée d'un ordre ; vide si elle n'y est pas.
        std::string Field(const kiwibi::Fields& data, const char* name)
        {
            const auto field = data.find(name);
            return field == data.end() ? std::string() : field->second;
        }

        kiwibi::Result Wrong()
        {
            return kiwibi::Refused("valeur incorrecte");
        }

        std::string LoadCode()
        {
            std::string code;
            nvs_handle_t handle = 0;
            if (nvs_open(kNamespace, NVS_READONLY, &handle) == ESP_OK)
            {
                size_t size = 0;
                if (nvs_get_str(handle, kCodeKey, nullptr, &size) == ESP_OK && size > 1)
                {
                    code.resize(size);
                    nvs_get_str(handle, kCodeKey, code.data(), &size);
                    code.resize(size - 1);   // sans le zéro final
                }

                nvs_close(handle);
            }

            return code;
        }

        // Un code vide efface celui qui était gardé.
        void SaveCode(const std::string& code)
        {
            nvs_handle_t handle = 0;
            if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK)
            {
                return;
            }

            if (code.empty())
            {
                nvs_erase_key(handle, kCodeKey);
            }
            else if (nvs_set_str(handle, kCodeKey, code.c_str()) != ESP_OK)
            {
                ESP_LOGW(TAG, "Code non garde : il faudra le redonner apres un redemarrage");
            }

            nvs_commit(handle);
            nvs_close(handle);
        }
    }

    void KiwibiLink::Start(web::IWebSource& source, const std::string& version)
    {
        source_ = &source;
        version_ = version;
        DeclareOrders();
        DeclareBattery();
        DeclareEnglish();

        std::string code = LoadCode();
        std::lock_guard<std::mutex> lock(lock_);
        if (!code.empty())
        {
            configured_ = true;
            newCode_ = std::move(code);   // Tick l'appliquera quand le réseau sera là
        }
    }

    void KiwibiLink::Stop()
    {
        client_.Stop();
    }

    void KiwibiLink::State(bool& configured, bool& connected)
    {
        std::lock_guard<std::mutex> lock(lock_);
        configured = configured_;
        connected = client_.IsConnected();
    }

    bool KiwibiLink::SetCode(const std::string& code)
    {
        if (!code.empty() && !kiwibi::ReadConnection(code))
        {
            return false;
        }

        SaveCode(code);
        std::lock_guard<std::mutex> lock(lock_);
        newCode_ = code;
        configured_ = !code.empty();
        return true;
    }

    void KiwibiLink::Apply(const std::string& code)
    {
        if (code.empty())
        {
            client_.Stop();
            ESP_LOGI(TAG, "Liaison coupee");
        }
        else if (client_.Start(code, version_))
        {
            ESP_LOGI(TAG, "Liaison demandee");
        }
        else
        {
            ESP_LOGW(TAG, "Code de connexion incorrect");
        }
    }

    void KiwibiLink::Tick(int64_t nowMs, bool online)
    {
        if (nowMs - announcedAt_ < kAnnounceMs)
        {
            return;
        }

        announcedAt_ = nowMs;

        std::optional<std::string> code;
        bool configured = false;
        {
            std::lock_guard<std::mutex> lock(lock_);
            configured = configured_;
            if (newCode_ && (online || newCode_->empty()))
            {
                code = std::move(newCode_);
                newCode_.reset();
            }
        }

        if (configured)
        {
            Announce();
        }

        if (code)
        {
            Apply(*code);
        }
    }

    void KiwibiLink::Moved(int64_t nowMs)
    {
        const bool calm = movedAt_ == 0 || nowMs - movedAt_ >= kCalmMs;
        movedAt_ = nowMs;
        if (calm && Configured())
        {
            client_.Report("moved");
        }
    }

    bool KiwibiLink::Configured()
    {
        std::lock_guard<std::mutex> lock(lock_);
        return configured_;
    }

    // La carte décrit à Kiwibi ces deux mesures et ces deux événements : nom, unité, nombre
    // de décimales, et une phrase d'explication (120 caractères au plus, sinon ignorée).
    // Les codes « battery » et « battery_voltage » sont aussi au catalogue commun de Kiwibi,
    // qui l'emporte alors pour le nom et les décimales : ne pas changer ces codes.
    void KiwibiLink::DeclareBattery()
    {
        client_.DescribeMeasure({"battery", "Batterie", "%", 0,
                                 "Estimée d'après la tension : un peu trop haute pendant la charge."});
        client_.DescribeMeasure({"battery_voltage", "Tension de la batterie", "V", 2, "Environ 4,2 V pleine et 3,3 V vide."});
        client_.DescribeEvent({"computer_on", "Branchée à un ordinateur", false,
                               "Un ordinateur est branché sur le port USB de la montre. Cela ne dit pas si la batterie charge."});
        client_.DescribeEvent({"computer_off", "Débranchée de l'ordinateur", false,
                               "Plus d'ordinateur branché. Cela ne veut pas dire « sur batterie » : un chargeur mural n'est pas reconnu."});
    }

    // Les textes ci-dessus en anglais : Kiwibi montre à chacun ceux de sa langue (SDK 0.8.0).
    // Une clé désigne chaque texte (kiwibi::Key) ; ce qui n'est pas traduit reste en français.
    // Les codes « reboot » et « unlink » sont traduits par Kiwibi lui-même.
    void KiwibiLink::DeclareEnglish()
    {
        namespace Key = kiwibi::Key;
        kiwibi::Texts texts;
        // Un texte à la fois : une liste écrite d'un seul bloc ({…}) construit tous ses textes
        // en même temps sur la pile de la tâche, et la fait déborder.
        const auto add = [&texts](std::string key, std::string text) { texts.emplace_back(std::move(key), std::move(text)); };
        add(Key::Name(), "Round watch");
        add(Key::Group("Réglages"), "Settings");
        add(Key::Group("Radio"), "Radio");
        add(Key::Group("Réveils"), "Alarms");
        // Batterie
        add(Key::Signal("battery"), "Battery");
        add(Key::About("battery"), "Estimated from the voltage: a little too high while charging.");
        add(Key::Signal("battery_voltage"), "Battery voltage");
        add(Key::About("battery_voltage"), "About 4.2 V when full and 3.3 V when empty.");
        add(Key::Signal("computer_on"), "Plugged into a computer");
        add(Key::About("computer_on"), "A computer is plugged into the watch's USB port. This does not say whether the battery is charging.");
        add(Key::Signal("computer_off"), "Unplugged from the computer");
        add(Key::About("computer_off"), "No computer plugged in anymore. This does not mean \"on battery\": a wall charger is not detected.");
        // Cadran et pages
        add(Key::Order("watch_face"), "Watch face");
        add(Key::OrderAbout("watch_face"), "Changes the dial drawn on the Watch page.");
        add(Key::Parameter("watch_face", "value"), "Face");
        add(Key::Choice("watch_face", "value", "aurora"), "Aurora");
        add(Key::Choice("watch_face", "value", "orbits"), "Orbits");
        add(Key::Choice("watch_face", "value", "atelier"), "Atelier");
        add(Key::Choice("watch_face", "value", "chrono"), "Chronograph");
        add(Key::Choice("watch_face", "value", "moon"), "Moon");
        add(Key::Choice("watch_face", "value", "lume"), "Lume");
        add(Key::Order("show_page"), "Show a page");
        add(Key::OrderAbout("show_page"), "Opens a page of the watch on screen, like a tap in its menu.");
        add(Key::Parameter("show_page", "value"), "Page");
        add(Key::Choice("show_page", "value", "watch"), "Watch");
        add(Key::Choice("show_page", "value", "weather"), "Weather");
        add(Key::Choice("show_page", "value", "alarm"), "Alarm");
        add(Key::Choice("show_page", "value", "radio"), "Radio");
        add(Key::Choice("show_page", "value", "settings"), "Settings");
        add(Key::Choice("show_page", "value", "game"), "Game");
        add(Key::Choice("show_page", "value", "menu"), "Menu");
        // Radio
        add(Key::Order("radio"), "Radio");
        add(Key::OrderAbout("radio"), "Turns the watch's internet radio on or off.");
        add(Key::Parameter("radio", "value"), "Radio");
        add(Key::Order("radio_station"), "Radio station");
        add(Key::OrderAbout("radio_station"), "Picks a station among those saved on the watch.");
        add(Key::Parameter("radio_station", "value"), "Station");
        add(Key::Order("radio_skip"), "Change station");
        add(Key::OrderAbout("radio_skip"), "Moves to the previous or next station in the watch's list.");
        add(Key::Parameter("radio_skip", "value"), "Station");
        add(Key::Choice("radio_skip", "value", "previous"), "Previous");
        add(Key::Choice("radio_skip", "value", "next"), "Next");
        add(Key::Order("radio_volume"), "Radio volume");
        add(Key::OrderAbout("radio_volume"), "Volume of the watch's speaker, from 0 (muted) to 100%.");
        add(Key::Parameter("radio_volume", "value"), "Volume");
        add(Key::Order("radio_volume_step"), "Adjust the volume");
        add(Key::OrderAbout("radio_volume_step"), "Turns the volume up or down one step.");
        add(Key::Parameter("radio_volume_step", "value"), "Volume");
        add(Key::Choice("radio_volume_step", "value", "down"), "Quieter");
        add(Key::Choice("radio_volume_step", "value", "up"), "Louder");
        add(Key::Order("radio_skin"), "Radio look");
        add(Key::OrderAbout("radio_skin"), "Changes how the Radio page looks, without changing the sound.");
        add(Key::Parameter("radio_skin", "value"), "Look");
        add(Key::Choice("radio_skin", "value", "ring"), "Ring");
        add(Key::Choice("radio_skin", "value", "neon"), "Neon wave");
        add(Key::Order("radio_stations"), "Station list");
        add(Key::OrderAbout("radio_stations"), "Replaces the whole list of stations saved on the watch.");
        add(Key::Parameter("radio_stations", "value"), "Stations");
        // Réveils
        add(Key::Order("ringing"), "Ringing alarm");
        add(Key::OrderAbout("ringing"), "Acts on the alarm that is ringing: snooze it for 5 minutes or stop it.");
        add(Key::Parameter("ringing", "value"), "Action");
        add(Key::Choice("ringing", "value", "snooze"), "5 more min");
        add(Key::Choice("ringing", "value", "stop"), "Stop");
        // Réglages
        add(Key::Order("brightness"), "Screen brightness");
        add(Key::OrderAbout("brightness"), "Brightness of the round screen, from 10 to 100%.");
        add(Key::Parameter("brightness", "value"), "Brightness");
        add(Key::Order("standby"), "Screen standby");
        add(Key::OrderAbout("standby"), "Time without touching the screen before it turns off; \"Never\" keeps it on.");
        add(Key::Parameter("standby", "value"), "Delay");
        add(Key::Choice("standby", "value", "0"), "Never");
        add(Key::Order("startup_sound"), "Two notes at startup");
        add(Key::OrderAbout("startup_sound"), "Plays two notes when the watch starts.");
        add(Key::Parameter("startup_sound", "value"), "Two notes at startup");
        add(Key::Order("board_name"), "Device name on the network");
        add(Key::OrderAbout("board_name"), "Name of the watch on the local network, used in the address of its web page.");
        add(Key::Warning("board_name"), "The address of its web page on the local network will change too.");
        add(Key::Parameter("board_name", "value"), "Name");
        for (int i = 0; i < web::kWebAlarmCount; i++)
        {
            const std::string alarm = AlarmName(i);
            add(Key::Order(alarm), "Alarm " + std::to_string(i + 1));
            add(Key::OrderAbout(alarm), "Sets this alarm: time, days of the week, and sound (radio or melody).");
            add(Key::Parameter(alarm, "enabled"), "On");
            add(Key::Parameter(alarm, "time"), "Time");
            add(Key::Parameter(alarm, "days"), "Days (none: just once)");
            add(Key::Parameter(alarm, "sound"), "Sound");
            add(Key::Choice(alarm, "sound", "radio"), "Radio");
            add(Key::Choice(alarm, "sound", "melody"), "Melody");
        }
        client_.Translate("en", std::move(texts));
    }

    bool KiwibiLink::BatteryDue(int64_t nowMs)
    {
        if ((batteryAt_ != 0 && nowMs - batteryAt_ < kBatteryMs) || !Configured())
        {
            return false;
        }

        batteryAt_ = nowMs;
        return true;
    }

    void KiwibiLink::Battery(int percent, int millivolts)
    {
        client_.Measure({{"battery", percent}, {"battery_voltage", millivolts / 1000.0}});
    }

    void KiwibiLink::Computer(int64_t nowMs, bool connected)
    {
        if (computer_.Update(connected, nowMs) && Configured())
        {
            client_.Report(computer_.Value() ? "computer_on" : "computer_off");
        }
    }

    // Dépose une commande, comme la page web. Pendant une sonnerie, la carte n'écoute que
    // ce qui concerne les réveils : mieux vaut le dire que répondre « fait » à tort.
    kiwibi::Result KiwibiLink::Send(const char* command, int value, const std::string& text)
    {
        return source_->Command(command, value, text) ? kiwibi::Done()
                                                      : kiwibi::Refused("la carte est occupée (réveil ou réglage du Wi-Fi)");
    }

    // La carte décrit elle-même ses ordres : Kiwibi construit sa page d'après eux, sans rien
    // connaître d'avance. « reboot » et « unlink », eux, appartiennent à son vocabulaire commun.
    void KiwibiLink::DeclareOrders()
    {
        client_.Describe("round_watch", "Montre ronde");
        // Son rôle principal, pour son icône dans Kiwibi : la radio et les réveils restent dans sa page.
        client_.SetCategory(kiwibi::Category::Watch);

        // --- La montre et le menu ---
        client_.OnOrder("watch_face", {"Cadran de la montre", {kiwibi::Choose("value", {{"aurora", "Aurore"}, {"orbits", "Orbites"}, {"atelier", "Atelier"}, {"chrono", "Chronographe"}, {"moon", "Lune"}, {"lume", "Lume"}}).Named("Cadran")}, "Réglages", "", 0, true, "Change le dessin du cadran affiché sur la page Montre."},
                        [this](const kiwibi::Fields& data) {
            const int face = IndexOf(kFaces, Field(data, "value"));
            return face < 0 ? Wrong() : Send("cadran", face);
        });
        client_.OnOrder("show_page", {"Afficher une page", {kiwibi::Choose("value", {{"watch", "Montre"}, {"weather", "Météo"}, {"alarm", "Réveil"}, {"radio", "Radio"}, {"settings", "Réglages"}, {"game", "Jeu"}, {"menu", "Menu"}}).Named("Page")}, "Réglages", "", 0, false, "Ouvre une page de la montre à l'écran, comme un appui dans son menu."},
                        [this](const kiwibi::Fields& data) {
            const std::string page = Field(data, "value");
            if (page == "menu")
            {
                return Send("menu");
            }

            const int item = IndexOf(kPages, page);
            return item < 0 ? Wrong() : Send("ouvrir", item);
        });

        // --- La radio ---
        client_.OnOrder("radio", {"Radio", {kiwibi::Switch("value")}, "Radio", "", 0, true, "Allume ou éteint la radio par Internet de la montre."},
                        [this](const kiwibi::Fields& data) {
            web::WebStatus status;
            source_->Status(status);
            const bool wanted = Field(data, "value") == "on";
            return status.radio.on == wanted ? kiwibi::Done() : Send("lecture");   // « lecture » bascule
        });
        client_.OnOrder("radio_station", {"Station de radio", {kiwibi::ChooseFrom("value", "radio_stations").Named("Station")}, "Radio", "", 0, true, "Choisit une station parmi celles enregistrées sur la montre."},
                        [this](const kiwibi::Fields& data) {
            std::vector<web::WebStation> stations;
            source_->Stations(stations);
            std::string names;
            for (size_t i = 0; i < stations.size(); i++)
            {
                if (SameName(stations[i].name, Field(data, "value")))
                {
                    return Send("station", static_cast<int>(i));
                }

                names += (i == 0 ? "" : ", ") + stations[i].name;
            }

            return kiwibi::Refused("station inconnue ; la carte a : " + names);
        });
        client_.OnOrder("radio_skip", {"Changer de station", {kiwibi::Choose("value", {{"previous", "Précédente"}, {"next", "Suivante"}}).Named("Station")}, "Radio", "", 0, false, "Passe à la station précédente ou suivante de la liste de la montre."},
                        [this](const kiwibi::Fields& data) {
            return Send(Field(data, "value") == "previous" ? "precedente" : "suivante");
        });
        client_.OnOrder("radio_volume", {"Volume de la radio", {kiwibi::Number("value", 0, 100, "%").Named("Volume")}, "Radio", "", 0, true, "Volume du haut-parleur de la montre, de 0 (muet) à 100 %."},
                        [this](const kiwibi::Fields& data) {
            int volume = 0;
            return ReadNumber(Field(data, "value"), 0, 100, volume) ? Send("volume", volume) : Wrong();
        });
        // Un cran de plus ou de moins, comme les boutons de la page web.
        client_.OnOrder("radio_volume_step", {"Ajuster le volume", {kiwibi::Choose("value", {{"down", "Moins fort"}, {"up", "Plus fort"}}).Named("Volume")}, "Radio", "", 0, false, "Monte ou baisse le volume d'un cran."},
                        [this](const kiwibi::Fields& data) { return Send(Field(data, "value") == "down" ? "moins" : "plus"); });
        client_.OnOrder("radio_skin", {"Habillage de la radio", {kiwibi::Choose("value", {{"ring", "Anneau"}, {"neon", "Onde néon"}}).Named("Habillage")}, "Radio", "", 0, true, "Change l'apparence de la page Radio, sans changer le son."},
                        [this](const kiwibi::Fields& data) {
            const int skin = IndexOf(kSkins, Field(data, "value"));
            return skin < 0 ? Wrong() : Send("habillage", skin);
        });

        // Toute la liste, dans l'écriture que la carte utilise déjà. Vide : les stations d'origine.
        client_.OnOrder("radio_stations", {"Liste des stations", {kiwibi::Of("stations", "value").Named("Stations").Optional()}, "Radio", "", 0, true, "Remplace toute la liste des stations enregistrées sur la montre."},
                        [this](const kiwibi::Fields& data) {
            const std::string text = Field(data, "value");
            std::vector<web::WebStation> stations;
            for (const audio::Station& station : audio::FromText(text))
            {
                stations.push_back({station.name, station.url});
            }

            if (stations.empty() && !text.empty())
            {
                return Wrong();   // illisible : surtout ne pas effacer la liste en place
            }

            source_->SetStations(stations);
            return kiwibi::Done();
        });

        // --- Les réveils ---
        client_.OnOrder("ringing", {"Réveil qui sonne", {kiwibi::Choose("value", {{"snooze", "Encore 5 min"}, {"stop", "Arrêter"}}).Named("Action")}, "Réveils", "", 0, false, "Agit sur le réveil en train de sonner : le repousser de 5 minutes ou l'arrêter."},
                        [this](const kiwibi::Fields& data) {
            web::WebStatus status;
            source_->Status(status);
            if (!status.ringing)
            {
                return kiwibi::Refused("aucun réveil ne sonne");
            }

            return Send(Field(data, "value") == "snooze" ? "reveil_encore" : "reveil_arreter");
        });
        for (int i = 0; i < web::kWebAlarmCount; i++)
        {
            const kiwibi::OrderInfo alarm{"Réveil " + std::to_string(i + 1),
                                          {kiwibi::Switch("enabled").Named("Actif"), kiwibi::Time("time").Named("Heure").Confidential(),
                                           kiwibi::Days("days").Named("Jours (aucun : une seule fois)").Optional().Confidential(),
                                           kiwibi::Choose("sound", {{"radio", "Radio"}, {"melody", "Mélodie"}}).Named("Son")},
                                          "Réveils", "", 0, true,
                                          "Programme ce réveil : heure, jours de la semaine, et son (radio ou mélodie)."};
            client_.OnOrder(AlarmName(i), alarm, [this, i](const kiwibi::Fields& data) {
                int hour = 0;
                int minute = 0;
                if (!ReadTime(Field(data, "time"), hour, minute))
                {
                    return Wrong();
                }

                // « actif,heure,minute,jours,son » : l'écriture de la page web.
                char text[40];
                snprintf(text, sizeof(text), "%d,%d,%d,%d,%d", Field(data, "enabled") == "on" ? 1 : 0, hour, minute,
                         ReadDays(Field(data, "days")), Field(data, "sound") == "radio" ? 0 : 1);
                return Send("reveil", i, text);
            });
        }

        // --- La carte ---
        client_.OnOrder("brightness", {"Luminosité de l'écran", {kiwibi::Number("value", 10, 100, "%").Named("Luminosité")}, "Réglages", "", 0, true, "Luminosité de l'écran rond, de 10 à 100 %."},
                        [this](const kiwibi::Fields& data) {
            int brightness = 0;
            return ReadNumber(Field(data, "value"), 10, 100, brightness) ? Send("luminosite", brightness) : Wrong();
        });
        client_.OnOrder("standby", {"Mise en veille de l'écran", {kiwibi::Choose("value", {{"60", "1 min"}, {"120", "2 min"}, {"300", "5 min"}, {"600", "10 min"}, {"1800", "30 min"}, {"0", "Jamais"}}).Named("Délai")}, "Réglages", "", 0, true, "Délai sans toucher l'écran avant qu'il s'éteigne ; « Jamais » le garde allumé."},
                        [this](const kiwibi::Fields& data) {
            int seconds = 0;   // Kiwibi compte en secondes, la carte en minutes
            return ReadNumber(Field(data, "value"), 0, 3600, seconds) ? Send("veille", seconds / 60) : Wrong();
        });
        client_.OnOrder("startup_sound", {"Deux notes au démarrage", {kiwibi::Switch("value")}, "Réglages", "", 0, true, "Joue deux notes quand la montre démarre."},
                        [this](const kiwibi::Fields& data) {
            return Send("sons", Field(data, "value") == "on" ? 1 : 0);
        });
        client_.OnOrder("board_name", {"Nom de l'appareil sur le réseau", {kiwibi::Text("value", 24).Named("Nom")}, "Réglages", "L'adresse de sa page web sur le réseau local changera aussi.", 0, true, "Nom de la montre sur le réseau local, repris dans l'adresse de sa page web."},
                        [this](const kiwibi::Fields& data) {
            const std::string name = Field(data, "value");
            return web::IsValidBoardName(name)
                       ? Send("nom", 0, name)
                       : kiwibi::Refused("24 caractères au plus : lettres minuscules sans accent, chiffres et tirets");
        });
        client_.OnOrder("reboot", [this](const kiwibi::Fields&) { return Send("redemarrer"); });
        // Envoyé par Kiwibi quand on y délie la carte : elle oublie son code de connexion, comme
        // si on l'avait effacé dans la page web. La liaison est coupée par la boucle, juste
        // après cette réponse ; tout le reste continue de marcher.
        client_.OnOrder("unlink", [this](const kiwibi::Fields&) {
            SetCode("");
            return kiwibi::Done();
        });
    }

    // L'état en vigueur, tel que Kiwibi le montre : il voit donc aussi ce que l'on change sur
    // l'écran ou dans la page web. SetState n'envoie rien si rien n'a changé.
    void KiwibiLink::Announce()
    {
        web::WebStatus status;
        source_->Status(status);

        kiwibi::Fields state;
        if (status.face >= 0 && status.face < static_cast<int>(std::size(kFaces)))
        {
            state["watch_face"] = kFaces[status.face];
        }

        state["radio"] = WriteSwitch(status.radio.on);
        state["radio_volume"] = std::to_string(status.radio.volume);
        if (status.radio.skin >= 0 && status.radio.skin < static_cast<int>(std::size(kSkins)))
        {
            state["radio_skin"] = kSkins[status.radio.skin];
        }

        std::vector<web::WebStation> stations;
        source_->Stations(stations);
        std::vector<audio::Station> list;
        for (const web::WebStation& station : stations)
        {
            list.push_back({station.name, station.url});
        }

        state["radio_stations"] = audio::ToText(list);
        if (status.radio.station >= 0 && status.radio.station < static_cast<int>(stations.size()))
        {
            state["radio_station"] = stations[status.radio.station].name;
        }

        for (int i = 0; i < web::kWebAlarmCount; i++)
        {
            const web::WebAlarm& alarm = status.alarms[i];
            const std::string name = AlarmName(i);
            state[name + "_enabled"] = WriteSwitch(alarm.enabled);
            state[name + "_time"] = WriteTime(alarm.hour, alarm.minute);
            state[name + "_days"] = WriteDays(alarm.days);
            state[name + "_sound"] = alarm.sound == 0 ? "radio" : "melody";
        }

        state["brightness"] = std::to_string(status.brightness);
        state["standby"] = std::to_string(status.sleepMinutes * 60);
        state["startup_sound"] = WriteSwitch(status.bootSound);
        state["board_name"] = status.board;
        client_.SetState(state);
    }

} // namespace rond::remote

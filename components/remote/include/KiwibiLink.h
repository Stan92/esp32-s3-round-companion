// ============================================================================
// KiwibiLink.h — La liaison de la carte avec Kiwibi
// ============================================================================
// Kiwibi est un service qui permet de suivre et de commander la carte de partout.
// C'est FACULTATIF : sans code de connexion, la carte ne contacte pas ce service et
// fait tout le reste.
//
// Les messages chiffrés sont l'affaire du composant « kiwibi ». Ici, on relie ses
// ordres à ce que la carte sait déjà faire, par la même porte que la page web :
// l'interface IWebSource. Un ordre venu de Kiwibi et un appui sur la page web suivent
// donc exactement le même chemin.
//
// Le code de connexion est collé dans la page web, une seule fois. IL CONTIENT UNE
// CLÉ : il est gardé en mémoire permanente, et n'est ni relu ni écrit dans un log.
// ============================================================================
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "WebServer.h"
#include "kiwibi/Client.h"

namespace rond::remote {

    class KiwibiLink
    {
    public:
        // Relit le code retenu et déclare les ordres. "source" doit vivre aussi longtemps que la liaison.
        void Start(web::IWebSource& source, const std::string& version);

        // À chaque passage de la boucle principale.
        void Tick(int64_t nowMs, bool online);

        // Quelqu'un a pris ou bougé la carte.
        void Moved(int64_t nowMs);

        // Avant un redémarrage : Kiwibi voit la carte partir, au lieu de constater son silence.
        void Stop();

        // --- Pour la page web, appelées par la tâche du serveur ---
        void State(bool& configured, bool& connected);

        // Un nouveau code, ou vide pour couper la liaison. false : code incorrect.
        bool SetCode(const std::string& code);

    private:
        void DeclareOrders();
        void Announce();
        void Apply(const std::string& code);

        kiwibi::Result Send(const char* command, int value = 0, const std::string& text = {});

        web::IWebSource* source_ = nullptr;
        std::string version_;
        kiwibi::Client client_;

        std::mutex lock_;                      // protège les deux lignes suivantes
        std::optional<std::string> newCode_;   // un code à appliquer dès que le réseau est là
        bool configured_ = false;

        int64_t announcedAt_ = 0;
        int64_t movedAt_ = 0;   // le dernier mouvement (0 = aucun)
    };

} // namespace rond::remote

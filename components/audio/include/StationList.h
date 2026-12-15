// ============================================================================
// StationList.h — Les stations de radio retenues par la carte
// ============================================================================
// Une petite liste de stations : un nom, et l'adresse du flux. Elle est gardée
// dans la mémoire permanente (NVS), donc retrouvée après un redémarrage.
//
// Tant que rien n'a été choisi (ou si la liste est vidée), la carte propose
// cinq stations d'origine.
//
// Deux tâches s'en servent : la tâche principale la lit, le serveur web la
// remplace quand on enregistre ses choix depuis le téléphone. Un verrou protège
// donc la liste, et Get() en rend une COPIE.
//
// Comparaison C# : un service singleton avec un List<Station> sous « lock »,
// et un fichier de réglages derrière.
// ============================================================================
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace rond::audio {

    struct Station
    {
        std::string name;   // « France Inter »
        std::string url;    // l'adresse du flux, en http:// ou https://
    };

    inline constexpr size_t kMaxStations = 12;      // au-delà, on se perd sur un petit écran
    inline constexpr size_t kMaxStationName = 40;   // en octets
    inline constexpr size_t kMaxStationUrl = 240;

    class StationList
    {
    public:
        // Relit la liste enregistrée ; à défaut, prend les stations d'origine.
        void Load();

        // Une copie de la liste (jamais vide).
        std::vector<Station> Get();

        // Remplace la liste et l'enregistre. Les entrées incorrectes sont écartées ;
        // une liste vide ramène les stations d'origine. Renvoie le nombre retenu.
        size_t Set(const std::vector<Station>& stations);

        // Augmente à chaque changement : permet de savoir, sans tout comparer, si
        // la liste a changé depuis la dernière fois.
        int Version() const { return version_.load(); }

    private:
        std::mutex mutex_;
        std::vector<Station> stations_;
        std::atomic<int> version_{0};
    };

} // namespace rond::audio

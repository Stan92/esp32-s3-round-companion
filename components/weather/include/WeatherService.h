// ============================================================================
// WeatherService.h — La météo du lieu où se trouve la carte
// ============================================================================
// Deux services web gratuits, sans compte ni clé :
//   1. ipwho.is   : « où suis-je ? ». Il déduit une position approximative (à
//                   l'échelle d'une ville) de l'adresse IP publique de la box.
//                   Replis : un second service (geojs.io), puis la dernière
//                   position obtenue, gardée en mémoire permanente.
//   2. open-meteo : « quel temps fait-il à cette position ? ».
// Les deux répondent en JSON, par HTTPS.
//
// Limites à connaître :
//   - la position vient du fournisseur d'accès : elle peut désigner une ville
//     voisine, voire lointaine (connexion 4G, VPN) ;
//   - ces services voient l'adresse IP publique de la box, comme tout site web.
//
// Une requête HTTPS dure une à trois secondes : le service a donc SA PROPRE
// TÂCHE (≈ un thread d'arrière-plan). Elle redemande la météo tous les quarts
// d'heure ; le reste du programme lit la dernière reçue, sans jamais attendre.
// ============================================================================
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace rond::weather {

    // Le temps qu'il fait, en six familles.
    enum class Sky
    {
        Clear,    // ciel dégagé ou peu nuageux
        Clouds,
        Fog,
        Rain,
        Snow,
        Storm,
    };

    // Une journée de prévision.
    struct Day
    {
        Sky sky = Sky::Clouds;
        int low = 0;           // température minimale, degrés Celsius
        int high = 0;          // température maximale
        int rainPercent = 0;   // probabilité de pluie la plus forte de la journée, de 0 à 100
    };

    struct Weather
    {
        static constexpr int kDays = 3;

        Sky sky = Sky::Clouds;   // maintenant
        int temperature = 0;     // degrés Celsius, arrondis à l'entier
        bool isDay = true;       // fait-il jour à cet endroit ?
        int dayCount = 0;        // nombre de jours remplis (3 en temps normal)
        Day days[kDays];         // days[0] = aujourd'hui
        std::string city;        // le nom du lieu, vide s'il est inconnu
    };

    class WeatherService
    {
    public:
        // Crée la tâche du service. À appeler une fois, après le démarrage du Wi-Fi.
        void Start();

        // À tenir à jour : la carte a-t-elle Internet ? Sans cela, la tâche attend.
        void SetOnline(bool online) { online_.store(online); }

        // Copie la dernière météo reçue dans "weather". Renvoie false s'il n'y en a pas.
        bool Get(Weather& weather);

        // Un compteur qui change chaque fois que la météo change : pour savoir s'il
        // faut relire, sans comparer tous les champs.
        int Version() const { return version_.load(); }

        // Oublie la position et la météo (à appeler quand la carte change de réseau).
        void ForgetLocation();

    private:
        void Run();                 // la boucle de la tâche
        bool Locate();
        void SaveLocation() const;
        bool LoadLocation();
        bool Fetch();

        // Lus et écrits par plusieurs tâches : atomiques (≈ Interlocked / volatile).
        std::atomic<bool> online_{false};
        std::atomic<bool> forget_{false};
        std::atomic<int> version_{0};

        // La position : seule la tâche du service y touche.
        bool hasLocation_ = false;
        double latitude_ = 0;
        double longitude_ = 0;
        std::string city_;

        // La météo : écrite par la tâche du service, lue par les autres, sous verrou.
        std::mutex lock_;
        bool hasWeather_ = false;
        Weather weather_;
    };

} // namespace rond::weather

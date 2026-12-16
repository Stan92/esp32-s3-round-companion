// ============================================================================
// Clock.h — L'heure de la carte
// ============================================================================
// La carte a DEUX horloges :
//
//   - celle de la puce principale (ESP32-S3). Elle compte très bien le temps
//     tant que la carte est allumée, mais repart de zéro à chaque démarrage ;
//
//   - une petite puce d'horloge (PCF85063, adresse 0x51 sur le bus I2C). Elle
//     garde la date et l'heure tant qu'elle est alimentée (batterie).
//
// Le principe :
//   1. au démarrage, on lit la puce d'horloge et on met la puce principale à
//      l'heure : la montre fonctionne tout de suite, sans Internet ;
//   2. dès qu'Internet donne l'heure exacte (protocole SNTP), la puce principale
//      est corrigée, et on recopie cette heure dans la puce d'horloge.
//
// Partout dans le programme, l'heure se lit ensuite avec Clock::Now(), comme
// DateTime.Now en C#.
// La puce d'horloge est tenue en temps universel (UTC) : le passage à l'heure
// d'été ne la concerne pas.
// ============================================================================
#pragma once

#include <ctime>

namespace rond::timekeeping {

    class Clock
    {
    public:
        // Règle le fuseau horaire (France), ouvre la puce d'horloge et, si elle
        // contient une heure valable, met la carte à cette heure.
        // À appeler après Display::Init, qui ouvre le bus I2C.
        // false si la puce d'horloge ne répond pas (la carte fonctionne quand même).
        bool Init();

        // Demande l'heure à Internet, maintenant puis régulièrement (toutes les
        // heures). Sans connexion, il ne se passe rien : la demande aboutira quand
        // le Wi-Fi sera là. À appeler après le démarrage du Wi-Fi.
        void StartSync();

        // À appeler régulièrement par la tâche principale : si Internet vient de
        // donner l'heure, elle est recopiée dans la puce d'horloge.
        void Poll();

        // Met la carte à cette heure (en secondes depuis 1970, temps universel) et la
        // recopie dans la puce d'horloge. Sert quand il n'y a pas d'Internet : c'est
        // le téléphone qui donne l'heure. false si l'heure est invraisemblable.
        bool Set(std::time_t utc);

        // true si la carte connaît l'heure (par la puce d'horloge ou par Internet).
        bool HasTime() const;

        // L'heure locale du moment (≈ DateTime.Now). "tm" est la structure standard
        // du C : tm_hour, tm_min, tm_sec, tm_mday (jour du mois), tm_mon (mois, de 0
        // à 11), tm_wday (jour de la semaine, 0 = dimanche).
        static std::tm Now();

    private:
        bool ReadChip(std::time_t& utc);
        bool WriteChip(std::time_t utc);

        void* device_ = nullptr;   // la poignée de la puce sur le bus (i2c_master_dev_handle_t)
    };

} // namespace rond::timekeeping

// ============================================================================
// RadioPlayer.h — Écouter une radio d'Internet
// ============================================================================
// Une radio d'Internet est une réponse HTTP qui ne finit jamais : le serveur
// envoie le son compressé (MP3 ou AAC) au fil de l'eau. Il faut :
//   1. recevoir ces octets ;
//   2. les décompresser en échantillons (voir Speaker.h) ;
//   3. les envoyer au haut-parleur.
//
// Deux tâches se partagent le travail, avec une réserve entre elles :
//
//   Internet --> [ tâche de réception ] --> réserve --> [ tâche de décodage ] --> haut-parleur
//
// La réserve (quelques secondes de son compressé) absorbe les à-coups du
// Wi-Fi : si le réseau hoquette une seconde, la musique continue.
//
// Comparaison C# : deux Task reliées par un Pipe (System.IO.Pipelines) ou un
// BlockingCollection<byte[]> : un producteur, un consommateur.
//
// Les méthodes publiques ne font que noter une demande : elles ne bloquent
// pas et peuvent être appelées de la tâche principale.
// ============================================================================
#pragma once

#include <atomic>
#include <mutex>
#include <string>

#include "Speaker.h"

namespace rond::audio {

    // Où en est la lecture.
    enum class RadioState
    {
        Stopped,      // rien n'est demandé
        Connecting,   // connexion au serveur de la radio
        Buffering,    // la réserve se remplit
        Playing,      // on entend la radio
        Error,        // la radio ne répond pas, ou son format n'est pas connu ; un nouvel essai suivra
    };

    class RadioPlayer
    {
    public:
        // Crée les deux tâches. À appeler une fois, après Speaker::Start().
        bool Start(Speaker& speaker);

        // Demande une radio (adresse http:// ou https:// de son flux). Remplace celle en cours.
        void Play(const std::string& url);

        // Arrête la lecture.
        void Stop();

        RadioState State() const { return state_.load(); }

    private:
        // Les deux tâches. FreeRTOS veut une fonction simple, qui reçoit un pointeur :
        // les versions "static" reçoivent « this » et appellent les vraies méthodes.
        static void ReceiveEntry(void* self);
        static void DecodeEntry(void* self);
        void ReceiveLoop();
        void DecodeLoop();

        // Une écoute, du côté de la réception : se connecte, puis remplit la réserve
        // jusqu'à ce que la demande change ou que la connexion tombe.
        void ReceiveOnce(const std::string& url, int request);

        // Attend que la tâche de décodage ait pris en compte l'écoute numéro « session ».
        bool WaitDecoder(int session);

        Speaker* speaker_ = nullptr;
        void* buffer_ = nullptr;   // la réserve (StreamBufferHandle_t de FreeRTOS)

        // --- La demande, écrite par Play/Stop, lue par la tâche de réception ---
        std::mutex mutex_;              // protège url_ (≈ lock en C#)
        std::string url_;               // vide = arrêt
        std::atomic<int> request_{0};   // augmente à chaque Play ou Stop

        // --- Le passage de témoin entre les deux tâches -------------------------
        // À chaque nouvelle connexion (ou arrêt), la réception augmente session_ et
        // dit quel format arrive. Le décodage vide la réserve, prépare le bon
        // décodeur, puis recopie le numéro dans decoderSession_ : « je suis prêt ».
        std::atomic<int> session_{0};
        std::atomic<int> sessionCodec_{0};      // 0 = aucun (arrêt), sinon voir RadioPlayer.cpp
        std::atomic<int> decoderSession_{0};

        std::atomic<RadioState> state_{RadioState::Stopped};
    };

} // namespace rond::audio

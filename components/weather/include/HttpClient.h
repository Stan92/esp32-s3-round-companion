// ============================================================================
// HttpClient.h — Une requête HTTPS « GET », toute simple
// ============================================================================
// Demander une adresse, recevoir un texte court (du JSON) : ≈ HttpClient
// .GetStringAsync en C#, mais BLOQUANTE : la fonction ne rend la main qu'une
// fois la réponse reçue, ou le délai dépassé. On l'appelle donc depuis une tâche
// qui peut attendre, jamais depuis celle qui fait vivre l'écran.
//
// Le certificat du site est vérifié avec le lot d'autorités fourni par ESP-IDF.
// ============================================================================
#pragma once

#include <cstddef>
#include <string>

namespace rond::weather {

    // Requête GET. Rend true si le serveur a répondu « 200 OK » ; "body" reçoit
    // alors la réponse. "maxBody" borne la mémoire utilisée : ce qui dépasse est
    // ignoré, et la réponse, tronquée, sera sans doute illisible pour l'appelant.
    bool HttpGet(const char* url, std::string& body, size_t maxBody = 4096);

} // namespace rond::weather

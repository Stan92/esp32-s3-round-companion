# =============================================================================
# components/web/CMakeLists.txt — Le composant "web"
# =============================================================================
#   WebServer  : le serveur et ses adresses
#   CaptiveDns : le serveur de noms du réseau que la carte crée quand elle n'a pas
#                de Wi-Fi ; il fait s'ouvrir la page toute seule sur le téléphone
#   DnsAnswer.h : la fabrication d'une réponse de serveur de noms (calcul pur)
#   wifi.html  : la page « Wi-Fi » (styles et programme compris), rangée telle
#                quelle dans le firmware par EMBED_TXTFILES
#
# REQUIRES :
#   esp_http_server : le serveur web d'ESP-IDF
#   lwip            : les prises réseau (socket, recvfrom, sendto) du serveur de noms
# =============================================================================

idf_component_register(
    SRCS "WebServer.cpp" "CaptiveDns.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_http_server lwip
    EMBED_TXTFILES "wifi.html" "app.html"
)

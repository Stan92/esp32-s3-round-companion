# =============================================================================
# components/wifi/CMakeLists.txt — Le composant "wifi"
# =============================================================================
#   WifiService : connexion à un réseau, diagnostic des échecs, réseau gardé en
#                 mémoire permanente, et point d'accès (la carte crée son réseau)
#
# REQUIRES (≈ les références de projet d'un .csproj) :
#   esp_wifi  : les fonctions Wi-Fi
#   esp_netif : la pile réseau (adresses IP)
#   esp_event : la boucle d'événements (connexion, déconnexion, adresse obtenue)
#   nvs_flash : la mémoire permanente
# =============================================================================

idf_component_register(
    SRCS "WifiService.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_wifi esp_netif esp_event nvs_flash
)

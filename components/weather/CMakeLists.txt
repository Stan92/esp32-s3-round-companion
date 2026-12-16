# =============================================================================
# components/weather/CMakeLists.txt — Le composant "weather"
# =============================================================================
#   HttpClient     : une requête HTTPS GET
#   WeatherService : position par l'adresse IP, puis météo (Open-Meteo), dans
#                    une tâche à part
#
# PRIV_REQUIRES (≈ des références de projet que seul ce composant voit) :
#   esp_http_client, mbedtls : les requêtes HTTPS et la vérification des certificats
#   nvs_flash : la mémoire permanente (la dernière position connue)
#   esp_timer : l'horloge, pour l'âge de la météo
# =============================================================================

idf_component_register(
    SRCS "HttpClient.cpp" "WeatherService.cpp" "ForecastParser.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_http_client mbedtls nvs_flash esp_timer
)

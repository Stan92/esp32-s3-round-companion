# =============================================================================
# components/audio/CMakeLists.txt — Le composant "audio"
# =============================================================================
#   Speaker     : le haut-parleur (convertisseur PCM5101, liaison I2S)
#   RadioPlayer : une radio d'Internet, lue dans deux tâches à part
#   StationList : les stations retenues, gardées en mémoire permanente
#
# REQUIRES (≈ références de projet visibles de ceux qui nous utilisent) :
#   board : le câblage de la carte
#
# PRIV_REQUIRES (≈ références que seul ce composant voit) :
#   esp_driver_i2s : la liaison I2S, qui transporte le son vers le convertisseur
#   esp_http_client, mbedtls : la connexion au flux de la radio (HTTP ou HTTPS)
#   esp_timer : l'horloge, pour mesurer les attentes
#   nvs_flash : la mémoire permanente (la liste des stations)
#   espressif__esp_audio_codec : les décodeurs MP3 et AAC
# =============================================================================

idf_component_register(
    SRCS "Speaker.cpp" "RadioPlayer.cpp" "StationList.cpp" "StationText.cpp" "Melody.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES esp_driver_i2s esp_http_client mbedtls esp_timer nvs_flash espressif__esp_audio_codec
)

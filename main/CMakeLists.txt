# =============================================================================
# main/CMakeLists.txt — Le composant "main" (point d'entrée)
# =============================================================================
# Équivalent d'un .csproj :
#   SRCS          : les fichiers à compiler
#   INCLUDE_DIRS  : où chercher les .h
#   REQUIRES      : les composants dont on dépend (≈ références de projet)
# =============================================================================

idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES board ui wifi web remote timekeeping weather audio alarm esp_app_format espressif__mdns nvs_flash esp_timer esp_driver_gpio esp_hw_support
)

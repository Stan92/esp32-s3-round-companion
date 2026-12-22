# =============================================================================
# components/board/CMakeLists.txt — Le composant "board" : le matériel de la carte
# =============================================================================
#   Board.h            : le câblage (quelle broche est reliée à quoi)
#   IoExpander         : la puce qui ajoute huit broches (TCA9554)
#   Display            : l'écran rond, confié à la bibliothèque graphique LVGL
#   Touch              : la dalle tactile (CST816)
#   PanelInitTables.c  : les réglages d'usine de la dalle
#   Power              : l'alimentation, le bouton PWR et le sommeil profond
#   Battery            : la tension de la batterie (BatteryLevel.h : le pourcentage)
#
# REQUIRES (≈ les références de projet d'un .csproj) : visibles de ceux qui
# utilisent ce composant. PRIV_REQUIRES : pour notre usage interne seulement.
#   esp_driver_i2c / spi / ledc / gpio : les pilotes d'ESP-IDF
#   esp_lcd                            : le socle commun des écrans
#   esp_timer                          : l'horloge interne (le temps depuis le démarrage)
#   esp_adc                            : le convertisseur analogique-numérique (tension de la batterie)
#   esp_hw_support                     : le sommeil profond (esp_sleep.h)
#   esp_driver_usb_serial_jtag         : savoir si un ordinateur est au bout du câble USB
#   espressif__esp_lcd_st77916         : le pilote de la puce de l'écran (externe)
#   espressif__esp_lvgl_port, lvgl__lvgl : LVGL et son lien avec l'écran (externes)
# Les composants externes sont déclarés dans main/idf_component.yml ; leur nom
# s'écrit ici « auteur__composant ».
# =============================================================================

idf_component_register(
    SRCS "Display.cpp" "IoExpander.cpp" "Touch.cpp" "Motion.cpp" "Power.cpp" "Battery.cpp" "PanelInitTables.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_i2c esp_driver_spi esp_driver_ledc esp_driver_gpio esp_lcd esp_timer esp_adc esp_hw_support esp_driver_usb_serial_jtag
                  espressif__esp_lcd_st77916 espressif__esp_lvgl_port lvgl__lvgl
)

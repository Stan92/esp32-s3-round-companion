# =============================================================================
# components/ui/CMakeLists.txt — Le composant "ui" : ce que la carte affiche
# =============================================================================
#   Screen : les écrans (message, code QR), dessinés avec LVGL
#
# EMBED_FILES range un fichier tel quel dans le firmware (≈ une ressource
# incorporée en .NET). Ici : la police Inter, en deux graisses. Ce sont des
# sous-ensembles « latin » (67 Ko chacun) : ils contiennent les lettres
# accentuées du français, mais pas les autres alphabets.
#
# REQUIRES :
#   board      : Display, pour prendre le verrou de LVGL
#   lvgl__lvgl : la bibliothèque graphique (composant externe)
# =============================================================================

idf_component_register(
    SRCS "Screen.cpp" "FaceEngine.cpp" "MenuView.cpp" "WeatherScene.cpp" "RadioView.cpp" "AlarmView.cpp" "GameView.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board
    PRIV_REQUIRES lvgl__lvgl
    EMBED_FILES "fonts/Inter-500.ttf"
                "fonts/Inter-600.ttf"
                "faces/faces.bin"
)

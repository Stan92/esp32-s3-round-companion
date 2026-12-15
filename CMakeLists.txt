# =============================================================================
# CMakeLists.txt racine du projet ESP-IDF « rond »
# =============================================================================
# Équivalent du fichier .sln : il déclare le projet. ESP-IDF trouve tout seul
# le dossier "main" (le point d'entrée) et les dossiers de "components"
# (≈ les projets de la solution).
# Ces trois lignes sont toujours les mêmes pour un projet ESP-IDF.
# =============================================================================

cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(rond)

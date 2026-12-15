// ============================================================================
// PanelInitTables.h — Les réglages d'usine de la dalle de l'écran
// ============================================================================
// Deux listes de commandes, une par dalle montée par Waveshare (voir le .c).
//
// extern "C" : ces tableaux sont définis dans un fichier C. Sans cette mention,
// le C++ les chercherait sous un nom « décoré » et ne les trouverait pas.
// ============================================================================
#pragma once

#include <stddef.h>

#include "esp_lcd_st77916.h"   // st77916_lcd_init_cmd_t : le format d'une commande

#ifdef __cplusplus
extern "C" {
#endif

extern const st77916_lcd_init_cmd_t kPanelInitFirst[];
extern const size_t kPanelInitFirstCount;

extern const st77916_lcd_init_cmd_t kPanelInitRecent[];
extern const size_t kPanelInitRecentCount;

#ifdef __cplusplus
}
#endif

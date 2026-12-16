# =============================================================================
# components/alarm/CMakeLists.txt — Le composant "alarm" : les réveils
# =============================================================================
#   Alarm : trois réveils gardés en mémoire permanente
#
# PRIV_REQUIRES :
#   nvs_flash : la mémoire permanente
# =============================================================================

idf_component_register(
    SRCS "Alarm.cpp" "AlarmRules.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES nvs_flash
)

# =============================================================================
# components/remote/CMakeLists.txt — Le composant "remote"
# =============================================================================
#   KiwibiLink   : relie la carte au service Kiwibi (facultatif)
#   RemoteText.h : la traduction des valeurs échangées (calcul pur)
#   SteadySwitch.h : un oui / non qui ne change que s'il dure (calcul pur)
#
# REQUIRES :
#   web       : l'interface IWebSource, par laquelle passent les ordres
#   kiwibi    : les messages chiffrés (composant externe, voir main/idf_component.yml)
#   audio     : la liste des stations, écrite en texte
#   nvs_flash : la mémoire permanente, pour le code de connexion
# =============================================================================

idf_component_register(
    SRCS "KiwibiLink.cpp"
    INCLUDE_DIRS "include"
    REQUIRES web kiwibi
    PRIV_REQUIRES audio nvs_flash
)

// ============================================================================
// HoldButton.h — Reconnaître un appui long sur un bouton
// ============================================================================
// On lui dit à chaque passage de la boucle si le bouton est appuyé ; il répond
// « oui » une seule fois par appui, quand celui-ci a assez duré.
//
// Un appui déjà en cours au démarrage ne compte pas : sur batterie, on allume la
// carte en tenant PWR, et cet appui-là ne doit pas l'éteindre aussitôt.
//
// Rien ici ne touche à la carte : la classe s'essaie sur PC
// (host_test/HoldButtonTest.cpp).
// ============================================================================
#pragma once

#include <cstdint>

namespace rond::board {

    class HoldButton
    {
    public:
        // holdMs : la durée d'appui demandée, en millisecondes.
        // "explicit" interdit la conversion silencieuse d'un nombre en HoldButton.
        explicit HoldButton(int holdMs) : holdMs_(holdMs) {}

        // pressed : le bouton est-il appuyé ? now : l'instant présent, en millisecondes.
        // Renvoie true une seule fois, au moment où l'appui devient « long ».
        bool Update(bool pressed, int64_t now)
        {
            if (!pressed)
            {
                ready_ = true;    // relâché : le prochain appui comptera
                down_ = false;
                return false;
            }

            if (!ready_)
            {
                return false;     // appui du démarrage, ou appui qui a déjà servi
            }

            if (!down_)
            {
                down_ = true;
                since_ = now;
            }

            if (now - since_ < holdMs_)
            {
                return false;
            }

            ready_ = false;       // un seul effet par appui, même s'il dure
            return true;
        }

    private:
        int holdMs_;
        bool ready_ = false;      // le bouton a été vu relâché : un appui peut commencer
        bool down_ = false;       // un appui est en cours…
        int64_t since_ = 0;       // …depuis cet instant
    };

} // namespace rond::board

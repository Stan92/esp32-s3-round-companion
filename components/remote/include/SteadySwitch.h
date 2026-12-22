// ============================================================================
// SteadySwitch.h — Un oui / non qui ne change que s'il dure
// ============================================================================
// Un câble que l'on branche peut faire « oui, non, oui » en une seconde. Annoncer
// chaque sursaut à Kiwibi remplirait son journal pour rien : une nouvelle valeur ne
// compte donc que si elle a tenu un certain temps.
//
// Rien ici ne touche à la carte : la classe s'essaie sur PC
// (host_test/SteadySwitchTest.cpp).
// ============================================================================
#pragma once

#include <cstdint>

namespace rond::remote {

    class SteadySwitch
    {
    public:
        // holdMs : la durée pendant laquelle une nouvelle valeur doit tenir. Au départ : « non ».
        explicit SteadySwitch(int holdMs) : holdMs_(holdMs) {}

        // read : la valeur lue maintenant ; now : l'instant présent, en millisecondes.
        // Renvoie true une seule fois, au moment où la valeur retenue change.
        bool Update(bool read, int64_t now)
        {
            if (read == value_)
            {
                changing_ = false;    // rien de neuf, ou simple sursaut : on oublie
                return false;
            }

            if (!changing_)
            {
                changing_ = true;
                since_ = now;
            }

            if (now - since_ < holdMs_)
            {
                return false;
            }

            value_ = read;
            changing_ = false;
            return true;
        }

        // La valeur retenue.
        bool Value() const { return value_; }

    private:
        int holdMs_;
        bool value_ = false;
        bool changing_ = false;   // une autre valeur est lue…
        int64_t since_ = 0;       // …depuis cet instant
    };

} // namespace rond::remote

// ============================================================================
// RemoteText.h — Les valeurs échangées avec Kiwibi, en texte
// ============================================================================
// Kiwibi écrit « on » / « off », l'heure « 07:30 » et les jours « 135 » (lundi,
// mercredi, vendredi). La carte a ses propres écritures : ce fichier traduit, dans
// les deux sens. Rien ici ne touche à la carte : ces fonctions s'essaient sur PC
// (host_test/RemoteTextTest.cpp).
// ============================================================================
#pragma once

#include <cctype>
#include <cstddef>
#include <cstdio>
#include <string>

namespace rond::remote {

    inline std::string WriteSwitch(bool value)
    {
        return value ? "on" : "off";
    }

    inline std::string WriteTime(int hour, int minute)
    {
        char text[16];
        snprintf(text, sizeof(text), "%02d:%02d", hour, minute);
        return text;
    }

    // false, sans toucher au résultat, si le texte n'est pas une heure.
    inline bool ReadTime(const std::string& text, int& hour, int& minute)
    {
        int h = 0;
        int m = 0;
        char extra = 0;
        if (sscanf(text.c_str(), "%2d:%2d%c", &h, &m, &extra) != 2 || h < 0 || h > 23 || m < 0 || m > 59)
        {
            return false;
        }

        hour = h;
        minute = m;
        return true;
    }

    // Les jours : dans la carte, un bit par jour (bit 0 = lundi) ; dans Kiwibi, un
    // chiffre par jour (1 = lundi). Aucun jour : le réveil ne sonne qu'une fois.
    inline std::string WriteDays(int days)
    {
        std::string text;
        for (int i = 0; i < 7; i++)
        {
            if ((days & (1 << i)) != 0)
            {
                text += static_cast<char>('1' + i);
            }
        }

        return text;
    }

    inline int ReadDays(const std::string& text)
    {
        int days = 0;
        for (const char c : text)
        {
            if (c >= '1' && c <= '7')
            {
                days |= 1 << (c - '1');
            }
        }

        return days;
    }

    // Un nombre entier entre deux limites. false si le texte est autre chose.
    inline bool ReadNumber(const std::string& text, int min, int max, int& value)
    {
        int read = 0;
        char extra = 0;
        if (sscanf(text.c_str(), "%9d%c", &read, &extra) != 1 || read < min || read > max)
        {
            return false;
        }

        value = read;
        return true;
    }

    // Le rang d'un mot dans une liste, ou -1 (≈ Array.IndexOf).
    template <size_t N>
    int IndexOf(const char* const (&words)[N], const std::string& word)
    {
        for (size_t i = 0; i < N; i++)
        {
            if (word == words[i])
            {
                return static_cast<int>(i);
            }
        }

        return -1;
    }

    // Deux noms de station sont-ils le même, majuscules et minuscules confondues ?
    // (seulement pour les lettres sans accent)
    inline bool SameName(const std::string& a, const std::string& b)
    {
        if (a.size() != b.size())
        {
            return false;
        }

        for (size_t i = 0; i < a.size(); i++)
        {
            if (tolower(static_cast<unsigned char>(a[i])) != tolower(static_cast<unsigned char>(b[i])))
            {
                return false;
            }
        }

        return true;
    }

} // namespace rond::remote

// ============================================================================
// WebText.h — Les textes échangés avec les pages web
// ============================================================================
// Écrire du JSON, lire un formulaire, vérifier le nom de la carte. Rien ici ne
// touche à la carte : ces fonctions s'essaient sur PC (host_test/WebTextTest.cpp).
// ============================================================================
#pragma once

#include <cctype>    // isxdigit
#include <cstdlib>   // strtol
#include <string>

namespace rond::web {

    // Écrit un texte entre guillemets dans du JSON. Les guillemets, les barres
    // obliques inverses et les caractères de commande sont protégés ; le reste
    // (lettres accentuées en UTF-8 comprises) passe tel quel. Un nom de réseau
    // peut contenir n'importe quoi : sans cette précaution, il casserait la réponse.
    inline std::string JsonText(const std::string& text)
    {
        std::string out = "\"";
        for (const char c : text)
        {
            if (c == '"' || c == '\\')
            {
                out += '\\';
                out += c;
            }
            else if (static_cast<unsigned char>(c) < 0x20)
            {
                out += ' ';
            }
            else
            {
                out += c;
            }
        }

        out += '"';
        return out;
    }

    // Remet en clair une valeur de formulaire : « + » vaut une espace, « %XX » un
    // octet écrit en hexadécimal. Un « % » mal suivi est gardé tel quel.
    inline std::string DecodeForm(const char* raw)
    {
        std::string value;
        for (size_t i = 0; raw[i] != '\0'; i++)
        {
            const auto hex = [](char c) { return isxdigit(static_cast<unsigned char>(c)) != 0; };
            if (raw[i] == '+')
            {
                value += ' ';
            }
            else if (raw[i] == '%' && hex(raw[i + 1]) && hex(raw[i + 2]))
            {
                const char code[3] = {raw[i + 1], raw[i + 2], '\0'};
                value += static_cast<char>(strtol(code, nullptr, 16));
                i += 2;
            }
            else
            {
                value += raw[i];
            }
        }

        return value;
    }

    // Un nom de carte acceptable : 1 à 24 minuscules sans accent, chiffres ou tirets,
    // sans tiret au début ni à la fin. Ce sont les règles d'un nom de machine sur un
    // réseau, car le nom sert aussi d'adresse (« nom.local »).
    inline bool IsValidBoardName(const std::string& name)
    {
        if (name.empty() || name.size() > 24 || name.front() == '-' || name.back() == '-')
        {
            return false;
        }

        for (const char c : name)
        {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            {
                return false;
            }
        }

        return true;
    }

} // namespace rond::web

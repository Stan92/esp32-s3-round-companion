// ============================================================================
// ChipTime.h — L'heure telle que la puce PCF85063 la range
// ============================================================================
// Sept octets : secondes, minutes, heures, jour du mois, jour de la semaine, mois,
// année (deux chiffres), chacun en « BCD » (voir Clock.cpp). Rien ici ne touche à
// la carte : ces fonctions s'essaient sur PC (host_test/ChipTimeTest.cpp).
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

namespace rond::timekeeping {

    inline constexpr size_t kChipBytes = 7;
    inline constexpr uint8_t kStoppedFlag = 0x80;   // le témoin « j'ai perdu l'alimentation »

    // Conversions entre un nombre ordinaire et sa forme BCD.
    inline int FromBcd(uint8_t value) { return (value >> 4) * 10 + (value & 0x0F); }
    inline uint8_t ToBcd(int value) { return static_cast<uint8_t>(((value / 10) << 4) | (value % 10)); }

    // Lit les sept octets de la puce. false : elle a perdu son alimentation, son heure
    // ne vaut rien.
    inline bool DecodeChipTime(const uint8_t* data, std::tm& fields)
    {
        if ((data[0] & kStoppedFlag) != 0)
        {
            return false;
        }

        // "& 0x7F" et consorts : on ne garde que les bits utiles de chaque registre.
        fields = {};
        fields.tm_sec = FromBcd(data[0] & 0x7F);
        fields.tm_min = FromBcd(data[1] & 0x7F);
        fields.tm_hour = FromBcd(data[2] & 0x3F);
        fields.tm_mday = FromBcd(data[3] & 0x3F);
        fields.tm_mon = FromBcd(data[5] & 0x1F) - 1;   // tm compte les mois à partir de 0
        fields.tm_year = FromBcd(data[6]) + 100;       // tm compte les années à partir de 1900
        return true;
    }

    // Écrit les sept octets. Les secondes sont écrites sans le témoin (bit de gauche à
    // 0), ce qui le remet à zéro : l'heure est valable.
    inline void EncodeChipTime(const std::tm& fields, uint8_t* data)
    {
        data[0] = ToBcd(fields.tm_sec);
        data[1] = ToBcd(fields.tm_min);
        data[2] = ToBcd(fields.tm_hour);
        data[3] = ToBcd(fields.tm_mday);
        data[4] = static_cast<uint8_t>(fields.tm_wday);
        data[5] = ToBcd(fields.tm_mon + 1);
        data[6] = ToBcd(fields.tm_year % 100);
    }

} // namespace rond::timekeeping

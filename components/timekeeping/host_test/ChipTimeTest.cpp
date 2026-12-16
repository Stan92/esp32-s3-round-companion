// ============================================================================
// ChipTimeTest.cpp — Essai du format de la puce d'horloge sur PC
// ============================================================================
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include <cstring>

#include "Check.h"
#include "ChipTime.h"

using namespace rond::timekeeping;
using rond::test::Check;

int main()
{
    // Le BCD : 59 s'écrit 0x59.
    Check(ToBcd(59) == 0x59 && ToBcd(0) == 0 && ToBcd(7) == 0x07, "nombre vers BCD");
    for (int value = 0; value < 100; value++)
    {
        Check(FromBcd(ToBcd(value)) == value, "BCD : aller-retour de 0 a 99");
    }

    // Le jeudi 31 décembre 2026 à 23:59:58, octet par octet.
    std::tm fields = {};
    fields.tm_sec = 58;
    fields.tm_min = 59;
    fields.tm_hour = 23;
    fields.tm_mday = 31;
    fields.tm_wday = 4;
    fields.tm_mon = 11;     // décembre : tm compte à partir de 0
    fields.tm_year = 126;   // 2026 : tm compte à partir de 1900
    uint8_t data[kChipBytes] = {};
    EncodeChipTime(fields, data);
    const uint8_t expected[kChipBytes] = {0x58, 0x59, 0x23, 0x31, 0x04, 0x12, 0x26};
    Check(memcmp(data, expected, sizeof(data)) == 0, "les sept octets attendus");

    std::tm read = {};
    Check(DecodeChipTime(data, read), "heure relue");
    Check(read.tm_sec == 58 && read.tm_min == 59 && read.tm_hour == 23, "memes heure, minute et seconde");
    Check(read.tm_mday == 31 && read.tm_mon == 11 && read.tm_year == 126, "meme date");

    // Les bits sans signification que la puce laisse traîner sont ignorés.
    data[1] |= 0x80;
    data[2] |= 0xC0;
    data[3] |= 0xC0;
    data[5] |= 0xE0;
    Check(DecodeChipTime(data, read) && read.tm_min == 59 && read.tm_hour == 23 && read.tm_mday == 31 && read.tm_mon == 11,
          "bits inutiles ignores");

    // Le témoin « alimentation perdue » : l'heure ne vaut rien, et réécrire l'efface.
    data[0] |= kStoppedFlag;
    Check(!DecodeChipTime(data, read), "alimentation perdue : heure refusee");
    EncodeChipTime(fields, data);
    Check(DecodeChipTime(data, read), "heure reecrite : de nouveau valable");

    return rond::test::Finish("ChipTime");
}

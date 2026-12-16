// ============================================================================
// DnsAnswerTest.cpp — Essai de BuildDnsAnswer sur PC
// ============================================================================
// BuildDnsAnswer ne touche à aucun matériel : on l'essaie ici, sans la carte.
//
// Lancement de tous les tests : bash host_test/run.sh
// ============================================================================
#include <cstring>
#include <string>
#include <vector>

#include "Check.h"
#include "DnsAnswer.h"

using rond::web::BuildDnsAnswer;
using rond::web::kDnsAnswerSize;
using rond::test::Check;

// Fabrique une question pour "name" (« www.exemple.com »), du type donné.
static std::vector<uint8_t> Question(const std::string& name, int type)
{
    std::vector<uint8_t> packet = {0x12, 0x34,   // identifiant
                                   0x01, 0x00,   // question ordinaire, « cherche jusqu'au bout »
                                   0, 1, 0, 0, 0, 0, 0, 0};
    size_t start = 0;
    while (start <= name.size())
    {
        size_t end = name.find('.', start);
        if (end == std::string::npos)
        {
            end = name.size();
        }

        packet.push_back(static_cast<uint8_t>(end - start));
        packet.insert(packet.end(), name.begin() + static_cast<long>(start), name.begin() + static_cast<long>(end));
        start = end + 1;
    }

    packet.push_back(0);   // fin du nom
    packet.push_back(0);
    packet.push_back(static_cast<uint8_t>(type));
    packet.push_back(0);
    packet.push_back(1);   // classe Internet
    return packet;
}

int main()
{
    const uint8_t address[4] = {192, 168, 4, 1};

    // 1. Une question d'adresse IPv4 : la réponse porte notre adresse.
    {
        std::vector<uint8_t> packet = Question("captive.apple.com", 1);
        const size_t question = packet.size();
        packet.resize(512);
        const size_t length = BuildDnsAnswer(packet.data(), question, packet.size(), address);
        Check(length == question + kDnsAnswerSize, "question IPv4 : reponse de 16 octets de plus");
        Check(packet[0] == 0x12 && packet[1] == 0x34, "identifiant recopie");
        Check((packet[2] & 0x80) != 0 && (packet[3] & 0x0F) == 0, "marquee comme reponse, sans erreur");
        Check((packet[2] & 0x01) != 0, "bit de recherche garde");
        Check(packet[7] == 1, "une reponse annoncee");
        Check(memcmp(packet.data() + length - 4, address, 4) == 0, "notre adresse a la fin");
        Check(packet[question] == 0xC0 && packet[question + 1] == 0x0C, "le nom renvoie a la question");
    }

    // 2. Une question d'adresse IPv6 (type 28) : réponse vide, sans erreur.
    {
        std::vector<uint8_t> packet = Question("exemple.com", 28);
        const size_t question = packet.size();
        packet.resize(512);
        const size_t length = BuildDnsAnswer(packet.data(), question, packet.size(), address);
        Check(length == question, "question IPv6 : pas d'octet de plus");
        Check(packet[7] == 0 && (packet[2] & 0x80) != 0, "zero reponse, marquee comme reponse");
    }

    // 3. Des options après la question (ce que font les téléphones récents) : abandonnées.
    {
        std::vector<uint8_t> packet = Question("exemple.com", 1);
        const size_t question = packet.size();
        packet[11] = 1;   // un enregistrement « additionnel » annoncé
        const uint8_t options[11] = {0, 0, 41, 0x10, 0, 0, 0, 0, 0, 0, 0};
        packet.insert(packet.end(), options, options + sizeof(options));
        const size_t received = packet.size();
        packet.resize(512);
        const size_t length = BuildDnsAnswer(packet.data(), received, packet.size(), address);
        Check(length == question + kDnsAnswerSize, "options abandonnees : la reponse suit la question");
        Check(packet[11] == 0, "compteur d'options remis a zero");
    }

    // 4. Ce qui n'est pas une question ordinaire : rien à répondre.
    {
        std::vector<uint8_t> response = Question("exemple.com", 1);
        response[2] |= 0x80;
        response.resize(512);
        Check(BuildDnsAnswer(response.data(), 29, response.size(), address) == 0, "une reponse recue : ignoree");

        std::vector<uint8_t> tooShort = {1, 2, 3};
        tooShort.resize(512);
        Check(BuildDnsAnswer(tooShort.data(), 3, tooShort.size(), address) == 0, "paquet trop court : ignore");

        std::vector<uint8_t> two = Question("exemple.com", 1);
        two[5] = 2;
        const size_t size = two.size();
        two.resize(512);
        Check(BuildDnsAnswer(two.data(), size, two.size(), address) == 0, "deux questions : ignore");

        std::vector<uint8_t> cut = Question("exemple.com", 1);
        cut.resize(512);
        Check(BuildDnsAnswer(cut.data(), 20, cut.size(), address) == 0, "nom coupe : ignore");

        std::vector<uint8_t> pointer = Question("exemple.com", 1);
        pointer[12] = 0xC0;   // un renvoi à la place d'une longueur
        const size_t pointerSize = pointer.size();
        pointer.resize(512);
        Check(BuildDnsAnswer(pointer.data(), pointerSize, pointer.size(), address) == 0, "renvoi dans la question : ignore");
    }

    // Coupée à n'importe quel endroit, dans un tableau exactement de cette taille :
    // l'option -fsanitize du script arrêterait le programme à la moindre lecture
    // au-delà du paquet reçu.
    {
        const std::vector<uint8_t> whole = Question("www.exemple.com", 1);
        for (size_t length = 0; length < whole.size(); length++)
        {
            std::vector<uint8_t> packet(whole.begin(), whole.begin() + static_cast<long>(length));
            Check(BuildDnsAnswer(packet.data(), length, length, address) == 0, "paquet coupe : ignore");
        }
    }

    // 5. Pas la place d'écrire la réponse : rien, plutôt que de déborder.
    {
        std::vector<uint8_t> packet = Question("exemple.com", 1);
        const size_t question = packet.size();
        packet.resize(question + kDnsAnswerSize - 1);
        Check(BuildDnsAnswer(packet.data(), question, packet.size(), address) == 0, "tableau trop petit : ignore");
    }

    return rond::test::Finish("DnsAnswer");
}

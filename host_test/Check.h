// ============================================================================
// Check.h — Le petit outil commun aux tests
// ============================================================================
// Un test est un programme ordinaire, compilé et lancé sur PC : il appelle les
// fonctions de la carte qui ne touchent à aucun matériel et vérifie leurs
// réponses. Pas de bibliothèque à installer.
//
// Comparaison C# : Check(condition, "…") joue le rôle d'Assert.True de xUnit, à
// ceci près qu'un échec n'arrête pas le programme : on voit tous les échecs.
// ============================================================================
#pragma once

#include <cstdio>

namespace rond::test {

    inline int failures = 0;
    inline int checks = 0;

    // Vérifie une condition. Seuls les échecs sont affichés.
    inline void Check(bool condition, const char* what)
    {
        checks++;
        if (!condition)
        {
            failures++;
            printf("  ECHEC  %s\n", what);
        }
    }

    // À rendre par main() : 0 si tout est juste, 1 sinon (la convention des
    // programmes en ligne de commande, que le script run.sh regarde).
    inline int Finish(const char* name)
    {
        printf("%-20s %3d verification(s), %d echec(s)\n", name, checks, failures);
        return failures == 0 ? 0 : 1;
    }

} // namespace rond::test

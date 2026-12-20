// Hunt.h - pick fights the squad thinks it can win.
//
// Looks for hostile groups nearby. Attacks when the odds (our standing
// members against theirs) beat a bar set by the doctrine: aggressive squads
// take even fights, careful ones want a big edge, and nobody starts a fight
// while hurt.

#pragma once

#include <ogre/OgreVector3.h>

class ActivePlatoon;
class Character;

namespace Hunt
{
    // The odds the squad wants before it attacks (ours / theirs).
    float OddsNeeded(float aggression, float caution);
    // Pure decision: attack this group?
    bool  ShouldAttack(float aggression, float caution, int ours, float ourBlood01, int theirs);

    void Tick(ActivePlatoon* squad, bool busy);
    bool Busy();

    // Who the squad picks fights with. Cycled from the Activities window.
    enum Targets { T_ANY, T_BANDITS, T_PATROLS, T_BOUNTIES, T_FAIR, T_RIVAL, T_COUNT };
    Targets     Mode();
    void        SetMode(Targets t);
    void        CycleMode();
    const char* ModeName(Targets t);   // button text, e.g. "Bandits only"

    // For the self-test.
    int  UnitTests();                                  // returns failures
    Character* FindTarget(ActivePlatoon* squad, int* gang, float* dist);
    int  Attack(ActivePlatoon* squad, Character* target);   // members ordered
    // Standing members, their average blood (0..1) and where they are.
    int  Strength(ActivePlatoon* squad, float* blood01, Ogre::Vector3* centre);
}

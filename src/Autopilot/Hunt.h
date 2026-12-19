// Hunt.h - pick fights the squad thinks it can win.
//
// Looks for hostile groups nearby. Attacks when the odds (our standing
// members against theirs) beat a bar set by the doctrine: aggressive squads
// take even fights, careful ones want a big edge, and nobody starts a fight
// while hurt.

#pragma once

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

    // For the self-test.
    int  UnitTests();                                  // returns failures
    Character* FindTarget(ActivePlatoon* squad, int* gang, float* dist);
    int  Attack(ActivePlatoon* squad, Character* target);   // members ordered
}

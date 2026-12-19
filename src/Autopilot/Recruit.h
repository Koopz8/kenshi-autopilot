// Recruit.h - hire people the game itself marks as recruitable.
//
// Uses the game's own dialogue condition (DC_IS_RECRUITABLE), the same check
// that decides whether "join me" shows up when you talk to someone. Costs
// cats from the player's money; a greedy doctrine keeps more in reserve.

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Recruit
{
    void Tick(ActivePlatoon* squad, bool busy);

    // For the self-test.
    bool IsRecruitable(Character* c);
    int  Money(ActivePlatoon* squad);
    // Scans around the squad and logs what it finds; returns recruitables.
    int  Survey(ActivePlatoon* squad, Character** out, int max, std::string& report);
    bool Hire(ActivePlatoon* squad, Character* who, int fee);
    int  Fee(Character* who);
}

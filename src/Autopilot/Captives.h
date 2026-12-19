// Captives.h - knock enemies out, carry them off to sell or turn in.
//
// After a fight, a downed hostile (highest bounty first) gets hoisted onto a
// squadmate's shoulder. Selling them happens in town (Captives sale, next).

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Captives
{
    void Tick(ActivePlatoon* squad, bool busy);
    bool Busy();                       // a pickup is under way

    Character* Captive();              // who we're carrying, or NULL
    Character* Carrier();
    int  Bounty(Character* c);

    // For the self-test: send the nearest free member to pick c up.
    Character* Capture(ActivePlatoon* squad, Character* c);
}

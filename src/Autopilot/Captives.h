// Captives.h - knock enemies out, carry them off to sell or turn in.
//
// After a fight, a downed hostile (highest bounty first) gets hoisted onto a
// squadmate's shoulder. Selling them happens in town (Captives sale, next).

#pragma once

#include <string>
#include <ogre/OgreVector3.h>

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

    // Who in the area would take this captive, and for how much. A police
    // buyer pays the game's own bounty; a slaver pays SlavePrice().
    struct Offer { Character* buyer; int price; bool bounty; std::string where; };
    bool FindBuyer(Character* captive, const Ogre::Vector3& around, Offer& out, std::string* report);
    int  SlavePrice(Character* c);
    // Hand the carried captive over: pay, mark the bounty claimed, put them down.
    int  Sell(const Offer& o);
    std::string Report();                   // what the selling side is doing
}

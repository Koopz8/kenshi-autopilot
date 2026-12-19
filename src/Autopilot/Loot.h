// Loot.h - strip enemy bodies once a fight is over.
//
// Only dead bodies and knocked-out members of factions at war with the
// player, so looting never turns a town against the squad. One looter per
// body, whoever is standing and free.

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Loot
{
    void Tick(ActivePlatoon* squad, bool brainBusy);
    bool Busy();                 // looting in progress; travel waits

    // For the self-test: order looter to loot body, bypassing the filters.
    void TestLoot(Character* looter, Character* body);
    int  ItemCount(Character* c);
}

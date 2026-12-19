// Trade.h - sell loot in town.
//
// When the squad is resting in a town with a shop, whoever carries the most
// sellable loot walks to the shop and sells it: anything not worn or held
// that isn't food, medical kit, ammo or money. Stolen goods are kept (most
// shops won't take them). Money goes to the player faction.

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Trade
{
    void Tick(ActivePlatoon* squad, bool busy);
    bool Busy();

    // For the self-test.
    int  SellableValue(Character* c, int* count);
    int  SellAll(Character* seller, int* count, bool testAnyOne = false);   // sells on the spot; returns cats earned
    std::string Describe(Character* c);           // one line per item, for logs
}

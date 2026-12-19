// Conquest.h - take over hostile towns.
//
// Every so often the lead squad sizes up hostile towns, villages and outposts
// nearby. If the doctrine likes the odds against the defenders (the town's
// own faction, standing, near it), the squad marches there and fights them
// one by one. Once nobody of theirs is left standing for a while, the town is
// handed to the player's faction. Captives and looting carry on as usual.

#pragma once

#include <string>

class ActivePlatoon;

namespace Conquest
{
    void Tick(ActivePlatoon* squad, bool busy);
    bool Busy();                 // marching on or assaulting a town
    std::string Status();        // "" or e.g. "Assaulting Bad Teeth: 4 defenders left"
    int  Taken();

    // Self-test helpers.
    void* PickTarget(ActivePlatoon* squad, int* defenders, float* dist, std::string* why, bool ignoreOdds = false);
    void  Begin(void* town);
}

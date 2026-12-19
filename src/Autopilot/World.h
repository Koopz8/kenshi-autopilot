// World.h - queries about things outside the squad. Lives in Towns.cpp's
// translation unit for the same header-clash reason as Towns.h.

#pragma once

#include <ogre/OgreVector3.h>
#include <string>

class Character;
class RootObject;
class Faction;

namespace World
{
    // True if c's faction is at war with the player's.
    bool HostileToPlayer(Character* c);

    // Characters within radius of pos. Returns how many were written.
    int CharactersNear(const Ogre::Vector3& pos, float radius, Character** out, int max);

    // Faction facts, read by offset (Faction.h can't be included anywhere).
    std::string FactionName(Faction* f);
    bool        IsLawFaction(Faction* f);
    Faction*    LawOf(Faction* f);           // the faction that polices f's towns, or NULL
}

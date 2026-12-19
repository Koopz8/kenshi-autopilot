// Towns.h - a plain view of the world's towns for Journey.cpp.
//
// KenshiLib's Town.h can't be included next to Platoon.h (both define
// BuildingDesignation), so everything that touches Town lives in Towns.cpp
// and the rest of the plugin sees only this.

#pragma once

class ActivePlatoon;
class RootObject;
class Character;

#include <string>
#include <ogre/OgreVector3.h>

namespace Towns
{
    struct Info
    {
        void*         id;          // the TownBase*, opaque outside Towns.cpp
        Ogre::Vector3 pos;
        bool          discovered;
        bool          hostile;     // owned by a faction at war with the player
        int           kind;        // 0 town, 1 village, 2 outpost; others skipped
        std::string   name;
    };

    // Fills up to max towns/villages/outposts. Returns how many.
    int  List(Info* out, int max);
    bool Position(void* id, Ogre::Vector3& out);
    std::string Name(void* id);

    // A shop in that town (any kind). False if it has none.
    bool Shop(void* id, Ogre::Vector3& pos, std::string& name);
    // That shop's stock (NULL if none). Opaque Inventory*.
    void* ShopStock(void* id, std::string* diag = NULL);

    // Training dummies (any building whose name has "dummy") within radius.
    // Writes RootObject pointers. Names go to names[] if given.
    int   Dummies(const Ogre::Vector3& pos, float radius, RootObject** out, std::string* names, int max);
    void  OrderDummy(Character* c, RootObject* dummy);

    // --- conquest ---
    // Standing people of the town's own faction within radius of it.
    int   Defenders(void* id, float radius, Character** out, int max);
    std::string OwnerName(void* id);
    bool  IsMine(void* id);
    // Hand the town to the player's faction. True if it changed hands.
    bool  Claim(void* id, ActivePlatoon* squad);
}

// Base.h - building a camp/base (research stage: probe what the engine allows).
#pragma once
#include <string>
#include <ogre/OgreVector3.h>

class Character;

namespace Base
{
    // Building blueprints whose name contains filter (case-insensitive), as
    // "name [stringID]" lines. Up to max.
    std::string ListBlueprints(const char* filter, int max);
    // Place an unbuilt construction site of the first blueprint matching name.
    void* PlaceSite(const char* name, const Ogre::Vector3& pos, std::string& report, void* town = NULL);
    // The player's own nearest town/outpost (a base), or NULL.
    void* PlayerTown(const Ogre::Vector3& pos, float* dist, std::string* name);
    float Progress(void* site);               // 0..1, -1 if unknown
    bool  Complete(void* site);
    float Materials(void* site);
    Ogre::Vector3 Position(void* site);
    // Test-only: conjure n units of an item by name into c's inventory.
    int   GiveItem(Character* c, const char* name, int n);              // 0..1 of materials delivered
    // materials=true: carry building materials to the site; false: build it.
    void  OrderBuild(Character* c, void* site, bool materials = false, int variant = 0);
}

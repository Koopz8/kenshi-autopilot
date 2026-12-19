// Base.cpp - see Base.h. Must not include Platoon.h (BuildingDesignation clash).

#define BOOST_ALL_NO_LIB
#define BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_SYSTEM_NO_DEPRECATED

#include "Base.h"
#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/GameData.h>
#include <kenshi/GameDataManager.h>
#include <kenshi/RootObjectFactory.h>
#include <kenshi/Building/Building.h>
#include <kenshi/Town.h>
#include <kenshi/SharedKing.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Item.h>
#include <kenshi/Inventory.h>
#include <kenshi/util/hand.h>
#include <ogre/OgreQuaternion.h>
#include <cstdio>

namespace Base
{
namespace
{
    std::string Lower(std::string s) { for (size_t i = 0; i < s.size(); ++i) s[i] = (char)tolower((unsigned char)s[i]); return s; }

    GameData* Find(const char* name)
    {
        if (!ou) return NULL;
        lektor<GameData*> all;
        ou->gamedata.getDataOfType(all, BUILDING);
        const std::string want = Lower(name);
        GameData* contains = NULL;
        for (uint32_t i = 0; i < all.size(); ++i)
        {
            if (!all[i]) continue;
            const std::string n = Lower(all[i]->name);
            if (n == want) return all[i];
            if (!contains && n.find(want) != std::string::npos) contains = all[i];
        }
        return contains;
    }
}

std::string ListBlueprints(const char* filter, int max)
{
    std::string out;
    if (!ou) return out;
    lektor<GameData*> all;
    ou->gamedata.getDataOfType(all, BUILDING);
    const std::string f = Lower(filter ? filter : "");
    int shown = 0;
    for (uint32_t i = 0; i < all.size() && shown < max; ++i)
    {
        if (!all[i]) continue;
        if (!f.empty() && Lower(all[i]->name).find(f) == std::string::npos) continue;
        out += "  " + all[i]->name + " [" + all[i]->stringID + "]\n";
        ++shown;
    }
    char b[64]; sprintf_s(b, sizeof(b), "  (%d building blueprints in all)\n", (int)all.size());
    return out + b;
}

void* PlayerTown(const Ogre::Vector3& pos, float* dist, std::string* name)
{
    if (!shou || !shou->townList || !ou || !ou->player) return NULL;
    const TownType types[] = { TOWN_NULL, TOWN_OUTPOST, TOWN_TOWN, TOWN_VILLAGE };
    for (int i = 0; i < 4; ++i)
    {
        Town* t = shou->townList->getNearestTown(pos, ou->player->getFaction(), NULL, NULL, types[i]);
        if (!t) continue;
        if (dist) *dist = t->getPosition().distance(pos);
        if (name) *name = t->getName();
        return t;
    }
    return NULL;
}

void* PlaceSite(const char* name, const Ogre::Vector3& pos, std::string& report, void* town)
{
    GameData* gd = Find(name);
    if (!gd) { report = std::string("no blueprint named like '") + name + "'"; return NULL; }
    if (!ou || !ou->theFactory || !ou->player) { report = "no factory"; return NULL; }
    Building* b = ou->theFactory->createBuilding(gd, pos, static_cast<TownBase*>(town), ou->player->getFaction(), Ogre::Quaternion::IDENTITY,
                                                 ou->player /* registers it as a player building */, NULL, NULL, NULL, NULL, false, false, false, 0, false);
    report = std::string("createBuilding(") + gd->name + ") " + (b ? "made a site" : "returned NULL");
    return b;
}

float Progress(void* site)
{
    Building* b = static_cast<Building*>(site);
    Building::ConstructionState* st = b ? b->getBuildState() : NULL;
    return st ? st->constructionProgress : -1.0f;
}

bool Complete(void* site)
{
    Building* b = static_cast<Building*>(site);
    Building::ConstructionState* st = b ? b->getBuildState() : NULL;
    return st && st->isComplete;
}

int GiveItem(Character* c, const char* name, int n)
{
    if (!c || !ou || !ou->theFactory) return 0;
    GameData* gd = ou->gamedata.getDataByName(name, ITEM);
    if (!gd) return -1;
    int given = 0;
    for (int i = 0; i < n; ++i)
    {
        Item* it = ou->theFactory->createItem(gd, hand(), NULL, NULL, -1, NULL);
        if (!it) break;
        if (!c->giveItem(it, true, false)) break;
        ++given;
    }
    return given;
}

Ogre::Vector3 Position(void* site) { Building* b = static_cast<Building*>(site); return b ? b->getPosition() : Ogre::Vector3(0, 0, 0); }

float Materials(void* site)
{
    Building* b = static_cast<Building*>(site);
    Building::ConstructionState* st = b ? b->getBuildState() : NULL;
    return st ? st->getConstructionMaterialProgress() : -1.0f;
}

void OrderBuild(Character* c, void* site, bool materials, int variant)
{
    Building* b = static_cast<Building*>(site);
    if (!c || !b) return;
    const TaskType t = materials ? ADD_MATERIALS_TO_BUILDING : BUILD;
    // Which slot the engine wants the building in is still being probed.
    if (variant == 1)      c->addOrder(NULL, t, b, false, true, b->getPosition());
    else if (variant == 2) c->addOrder(b, t, NULL, false, true, b->getPosition());
    else                   c->addOrder(b, t, b, false, true, b->getPosition());
}
}

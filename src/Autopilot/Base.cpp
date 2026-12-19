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
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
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

void* PlaceSite(const char* name, const Ogre::Vector3& pos, std::string& report)
{
    GameData* gd = Find(name);
    if (!gd) { report = std::string("no blueprint named like '") + name + "'"; return NULL; }
    if (!ou || !ou->theFactory || !ou->player) { report = "no factory"; return NULL; }
    Building* b = ou->theFactory->createBuilding(gd, pos, NULL, ou->player->getFaction(), Ogre::Quaternion::IDENTITY,
                                                 NULL, NULL, NULL, NULL, NULL, false, false, false, 0, false);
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

float Materials(void* site)
{
    Building* b = static_cast<Building*>(site);
    Building::ConstructionState* st = b ? b->getBuildState() : NULL;
    return st ? st->getConstructionMaterialProgress() : -1.0f;
}

void OrderBuild(Character* c, void* site, bool materials)
{
    Building* b = static_cast<Building*>(site);
    if (!c || !b) return;
    c->addOrder(b, materials ? ADD_MATERIALS_TO_BUILDING : BUILD, b, false, true, b->getPosition());
}
}

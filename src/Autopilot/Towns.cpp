// Towns.cpp - see Towns.h. Must not include Platoon.h.

#include "Towns.h"

// Building.h (via Town.h) reaches boost::thread headers, whose auto-link asks
// for a boost .lib we don't ship. Nothing here calls into boost::thread, so
// switch auto-link off and make boost::system header-only.
#define BOOST_ALL_NO_LIB
#define BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_SYSTEM_NO_DEPRECATED

#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/SharedKing.h>
#include <kenshi/Town.h>
#include <kenshi/ZoneManager.h>
#include <kenshi/Building/Building.h>
#include <kenshi/FactionRelations.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include "World.h"

namespace
{
    bool FactionHostileToPlayer(Faction* theirs)
    {
        Faction* mine = (ou && ou->player) ? ou->player->getFaction() : NULL;
        if (!mine || !theirs || theirs == mine) return false;
        // Faction.h pulls in boost::thread, which we can't link, so read
        // Faction::relations by its offset from that header (0x78).
        FactionRelations* rel = *reinterpret_cast<FactionRelations**>(reinterpret_cast<char*>(theirs) + 0x78);
        return rel && rel->isEnemy(mine);
    }
}

namespace World
{
bool HostileToPlayer(Character* c) { return c && FactionHostileToPlayer(c->getFaction()); }

int CharactersNear(const Ogre::Vector3& pos, float radius, Character** out, int max)
{
    if (!ou) return 0;
    lektor<RootObject*> found;
    ou->getCharactersWithinSphere(found, pos, radius, radius, radius, max, max, NULL);
    int n = 0;
    for (uint32_t i = 0; i < found.size() && n < max; ++i)
    {
        RootObject* o = found[i];
        if (o && o->getDataType() == CHARACTER) out[n++] = static_cast<Character*>(o);
    }
    return n;
}
}

namespace Towns
{
namespace
{
    bool Hostile(TownBase* t) { return t && FactionHostileToPlayer(t->getFaction()); }

    std::string NameOf(TownBase* t)
    {
        if (!t) return "nowhere";
        std::string n = t->getKnownName();
        if (n.empty()) n = t->getName();
        return n.empty() ? std::string("an unnamed place") : n;
    }

    // Only trust a pointer that is still in the town list.
    TownBase* Find(void* id)
    {
        if (!id || !shou || !shou->townList) return NULL;
        lektor<RootObject*>& all = shou->townList->getAllTowns();
        for (uint32_t i = 0; i < all.size(); ++i)
            if ((void*)all[i] == id) return static_cast<TownBase*>(all[i]);
        return NULL;
    }
}

int List(Info* out, int max)
{
    if (!shou || !shou->townList) return 0;
    lektor<RootObject*>& all = shou->townList->getAllTowns();
    int n = 0;
    for (uint32_t i = 0; i < all.size() && n < max; ++i)
    {
        RootObject* o = all[i];
        if (!o || o->getDataType() != TOWN) continue;
        TownBase* t = static_cast<TownBase*>(o);
        int kind = -1;
        switch (t->townType)
        {
        case TOWN_TOWN:    kind = 0; break;
        case TOWN_VILLAGE: kind = 1; break;
        case TOWN_OUTPOST: kind = 2; break;
        default: break;
        }
        if (kind < 0) continue;
        Info& info = out[n++];
        info.id = t;
        info.pos = t->getPosition();
        info.discovered = t->isDiscovered();
        info.hostile = Hostile(t);
        info.kind = kind;
        info.name = NameOf(t);
    }
    return n;
}

bool Position(void* id, Ogre::Vector3& out)
{
    TownBase* t = Find(id);
    if (!t) return false;
    out = t->getPosition();
    return true;
}

std::string Name(void* id) { return NameOf(Find(id)); }

bool Shop(void* id, Ogre::Vector3& pos, std::string& name)
{
    TownBase* t = Find(id);
    if (!t || t->townType == TOWN_NEST || !ou || !ou->zoneMgr) return false;
    Building* b = ou->zoneMgr->findAnyShop(static_cast<Town*>(t));
    if (!b) return false;
    pos = b->getPosition();
    name = b->getName();
    return true;
}
}

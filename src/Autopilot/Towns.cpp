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
#include <kenshi/Inventory.h>
#include <cstdio>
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

// Offsets from KenshiLib's Faction.h (1.0.65): myLawEnforcementFaction 0x38,
// isALawEnforcementFaction 0x40, name 0x1A8 (an MSVC 2010 std::string, which
// is the compiler this plugin is built with, so the layout matches).
std::string FactionName(Faction* f)
{
    return f ? *reinterpret_cast<std::string*>(reinterpret_cast<char*>(f) + 0x1A8) : std::string();
}
bool IsLawFaction(Faction* f)
{
    return f && *reinterpret_cast<bool*>(reinterpret_cast<char*>(f) + 0x40);
}
Faction* LawOf(Faction* f)
{
    return f ? *reinterpret_cast<Faction**>(reinterpret_cast<char*>(f) + 0x38) : NULL;
}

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

int Dummies(const Ogre::Vector3& pos, float radius, RootObject** out, std::string* names, int max)
{
    if (!ou) return 0;
    lektor<RootObject*> found;
    ou->getObjectsWithinSphere(found, pos, radius, BUILDING, 400, NULL);
    int n = 0;
    for (uint32_t i = 0; i < found.size() && n < max; ++i)
    {
        RootObject* o = found[i];
        if (!o || o->getDataType() != BUILDING) continue;
        std::string nm = o->getName();
        std::string low = nm;
        for (size_t k = 0; k < low.size(); ++k) low[k] = (char)tolower((unsigned char)low[k]);
        if (low.find("dummy") == std::string::npos) continue;
        if (names) names[n] = nm;
        out[n++] = o;
    }
    return n;
}

void OrderDummy(Character* c, RootObject* dummy)
{
    if (!c || !dummy || dummy->getDataType() != BUILDING) return;
    Building* b = static_cast<Building*>(dummy);
    c->addOrder(b, USE_TRAINING_DUMMY, b, false, true, b->getPosition());
}

int Defenders(void* id, float radius, Character** out, int max)
{
    TownBase* t = Find(id);
    if (!t || !t->getFaction()) return 0;
    Character* nearby[256];
    const int k = World::CharactersNear(t->getPosition(), radius, nearby, 256);
    int n = 0;
    for (int i = 0; i < k && n < max; ++i)
    {
        Character* c = nearby[i];
        if (!c || c->isDead() || c->isDown() || c->isBeingCarried()) continue;
        if (c->getFaction() != t->getFaction()) continue;
        out[n++] = c;
    }
    return n;
}

std::string OwnerName(void* id)
{
    TownBase* t = Find(id);
    return t ? World::FactionName(t->getFaction()) : std::string();
}

bool IsMine(void* id)
{
    TownBase* t = Find(id);
    return t && ou && ou->player && t->getFaction() == ou->player->getFaction();
}

bool Claim(void* id, ActivePlatoon* squad)
{
    TownBase* t = Find(id);
    if (!t || !ou || !ou->player) return false;
    t->setFaction(ou->player->getFaction(), squad);
    return t->getFaction() == ou->player->getFaction();
}

bool Position(void* id, Ogre::Vector3& out)
{
    TownBase* t = Find(id);
    if (!t) return false;
    out = t->getPosition();
    return true;
}

std::string Name(void* id) { return NameOf(Find(id)); }

namespace
{
    // The best-stocked shop (or shop counter) near the town: findAnyShop()
    // returned nothing in Squin, so look at nearby buildings directly.
    Building* BestShop(TownBase* t, std::string* diag)
    {
        if (!t || !ou) return NULL;
        lektor<RootObject*> found;
        ou->getObjectsWithinSphere(found, t->getPosition(), 2500.0f, BUILDING, 400, NULL);
        Building* best = NULL; int bestN = 0, shops = 0;
        for (uint32_t i = 0; i < found.size(); ++i)
        {
            RootObject* o = found[i];
            if (!o || o->getDataType() != BUILDING) continue;
            Building* b = static_cast<Building*>(o);
            if (!b->isAShop()) continue;
            ++shops;
            Inventory* inv = b->getInventory();
            const int n = inv ? (int)inv->getAllItems().size() : 0;
            if (n > bestN) { bestN = n; best = b; }
        }
        if (diag)
        {
            char buf[96]; sprintf_s(buf, sizeof(buf), "%d buildings, %d shops, best has %d items", (int)found.size(), shops, bestN);
            *diag = buf;
        }
        return best;
    }
}

bool Shop(void* id, Ogre::Vector3& pos, std::string& name)
{
    Building* b = BestShop(Find(id), NULL);
    if (!b) return false;
    pos = b->getPosition();
    name = b->getName();
    return true;
}

void* ShopStock(void* id, std::string* diag)
{
    Building* b = BestShop(Find(id), diag);
    return b ? b->getInventory() : NULL;
}
}

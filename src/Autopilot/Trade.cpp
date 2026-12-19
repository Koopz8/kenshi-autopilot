// Trade.cpp - see Trade.h. VC++ 2010.

#include "Trade.h"
#include "Activities.h"
#include "Journey.h"
#include "Towns.h"
#include "Money.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/Inventory.h>
#include <kenshi/Item.h>
#include <ogre/OgreVector3.h>

#include <vector>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Trade
{
namespace
{
    void*       g_doneTown = NULL;      // sold here already this visit
    Character*  g_seller = NULL;
    Ogre::Vector3 g_shopPos;
    std::string g_shopName;
    DWORD       g_started = 0, g_lastOrder = 0;
    const DWORD JOB_MS = 90000;
    const float REACH = 250.0f;          // building centre; inside or at the door

    bool Sellable(Item* it)
    {
        if (!it || it->isEquipped || it->isStolen(false)) return false;
        switch (it->itemFunction)
        {
        case ITEM_FIRSTAID: case ITEM_MEDRIGGING: case ITEM_FOOD: case ITEM_FOOD_RESTRICTED:
        case ITEM_MONEY: case ITEM_AMMO: case ITEM_ROBOTREPAIR: case ITEM_CONTAINER:
            return false;
        default:
            return true;
        }
    }

    Character* MemberAt(ActivePlatoon* squad, int index)
    {
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        if (!things || index < 0 || index >= (int)things->size()) return NULL;
        RootObject* o = (*things)[index];
        if (!o || o->getDataType() != CHARACTER) return NULL;
        return static_cast<Character*>(o);
    }

    void WalkToShop()
    {
        g_seller->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, g_shopPos);
        g_lastOrder = GetTickCount();
    }
}

int SellableValue(Character* c, int* count)
{
    int v = 0, n = 0;
    Inventory* inv = c ? c->getInventory() : NULL;
    if (inv)
    {
        const lektor<Item*>& all = inv->getAllItems();
        for (uint32_t i = 0; i < all.size(); ++i)
            if (Sellable(all[i])) { v += all[i]->getValueAll(true); ++n; }
    }
    if (count) *count = n;
    return v;
}

int SellAll(Character* seller, int* count, bool testAnyOne)
{
    Inventory* inv = seller ? seller->getInventory() : NULL;
    if (count) *count = 0;
    if (!inv) return 0;
    std::vector<Item*> items;
    const lektor<Item*>& all = inv->getAllItems();
    for (uint32_t i = 0; i < all.size(); ++i)
        if (testAnyOne ? (all[i] && !all[i]->isEquipped && items.empty()) : Sellable(all[i])) items.push_back(all[i]);
    int earned = 0;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const int value = items[i]->getValueAll(true);
        const int qty = items[i]->quantity > 0 ? items[i]->quantity : 1;
        if (inv->removeItemAutoDestroy(items[i], qty)) { earned += value; if (count) ++*count; }
    }
    Money::Add(earned);
    return earned;
}

std::string Describe(Character* c)
{
    std::string s;
    Inventory* inv = c ? c->getInventory() : NULL;
    if (!inv) return "  (no inventory)\n";
    const lektor<Item*>& all = inv->getAllItems();
    for (uint32_t i = 0; i < all.size(); ++i)
    {
        Item* it = all[i];
        if (!it) continue;
        char b[160];
        sprintf_s(b, sizeof(b), "  %s fn=%d eq=%d stolen=%d qty=%d value=%d%s\n", it->getName().c_str(),
                  (int)it->itemFunction, (int)it->isEquipped, (int)it->isStolen(false), it->quantity,
                  it->getValueAll(true), Sellable(it) ? " SELLABLE" : "");
        s += b;
    }
    return s;
}

bool Busy() { return g_seller != NULL; }

void Tick(ActivePlatoon* squad, bool busy)
{
    const DWORD now = GetTickCount();

    // A sale in progress: walk, then sell.
    if (g_seller)
    {
        if (busy || g_seller->isDead() || g_seller->isDown() || now - g_started > JOB_MS)
        { g_seller = NULL; return; }
        Journey::ExtendRest(20000);
        if (g_seller->getPosition().distance(g_shopPos) <= REACH)
        {
            int n = 0;
            const int earned = SellAll(g_seller, &n);
            char b[96]; sprintf_s(b, sizeof(b), " sells %d item%s", n, n == 1 ? "" : "s");
            Brain::Narrate(g_seller->getName() + b + " at " + g_shopName + " for " + Money::Fmt(earned)
                           + " (" + Money::Fmt(Money::Get()) + " total)");
            g_seller = NULL;
        }
        else if (now - g_lastOrder > 8000) WalkToShop();
        return;
    }

    if (!Activities::On(Activities::TRADE) || !squad || busy) return;
    void* town = Journey::RestingIn();
    if (!town) { g_doneTown = NULL; return; }
    if (town == g_doneTown) return;
    g_doneTown = town;                    // one sale per visit

    // Who has the most to sell?
    Character* best = NULL; int bestV = 0;
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        Character* c = MemberAt(squad, i);
        if (!c || c->isDead() || c->isDown()) continue;
        const int v = SellableValue(c, NULL);
        if (v > bestV) { bestV = v; best = c; }
    }
    if (!best || bestV < 50) return;
    if (!Towns::Shop(town, g_shopPos, g_shopName)) { Brain::Narrate("No shop here to sell the loot"); return; }
    if (g_shopName.empty()) g_shopName = "the shop";
    g_seller = best; g_started = now;
    Brain::Narrate(best->getName() + " heads to " + g_shopName + " to sell about " + Money::Fmt(bestV) + " of loot");
    WalkToShop();
    Journey::ExtendRest(30000);
}
}

// Trade.cpp - see Trade.h. VC++ 2010.

#include "Chronicle.h"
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

namespace
{
    bool IsFood(Item* it) { return it && (it->itemFunction == ITEM_FOOD); }
    bool IsAid(Item* it)  { return it && (it->itemFunction == ITEM_FIRSTAID); }

    void CountSquad(ActivePlatoon* squad, int& members, int& food, int& aid)
    {
        members = food = aid = 0;
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || c->isDead()) continue;
            ++members;
            Inventory* inv = c->getInventory();
            if (!inv) continue;
            const lektor<Item*>& all = inv->getAllItems();
            for (uint32_t k = 0; k < all.size(); ++k)
            {
                const int q = all[k] && all[k]->quantity > 0 ? all[k]->quantity : 1;
                if (IsFood(all[k])) food += q; else if (IsAid(all[k])) aid += q;
            }
        }
    }
}

int StockCount(void* stock, int* food, int* aid)
{
    Inventory* inv = static_cast<Inventory*>(stock);
    int f = 0, a = 0, n = 0;
    if (inv)
    {
        const lektor<Item*>& all = inv->getAllItems();
        n = (int)all.size();
        for (uint32_t i = 0; i < all.size(); ++i) { if (IsFood(all[i])) ++f; else if (IsAid(all[i])) ++a; }
    }
    if (food) *food = f;
    if (aid) *aid = a;
    return n;
}

int Restock(ActivePlatoon* squad, Character* buyer, void* stock, int budget, int* bought, std::string& report)
{
    if (bought) *bought = 0;
    report.clear();
    Inventory* shop = static_cast<Inventory*>(stock);
    Inventory* bag = buyer ? buyer->getInventory() : NULL;
    if (!shop || !bag) return 0;
    int members, food, aid;
    CountSquad(squad, members, food, aid);
    int needFood = 2 * members - food, needAid = members - aid;
    int spent = 0, n = 0;
    const char* why = "needs met";
    char need[64]; sprintf_s(need, sizeof(need), " (need food %d, aid %d)", needFood, needAid);
    // Cheapest first, one unit at a time, so the budget goes furthest.
    for (int pass = 0; pass < 64 && (needFood > 0 || needAid > 0); ++pass)
    {
        Item* pick = NULL; int pickV = 0;
        const lektor<Item*>& all = shop->getAllItems();
        for (uint32_t i = 0; i < all.size(); ++i)
        {
            Item* it = all[i];
            if (!it || !((needFood > 0 && IsFood(it)) || (needAid > 0 && IsAid(it)))) continue;
            const int q = it->quantity > 0 ? it->quantity : 1;
            const int unit = it->getValueAll(true) / q;
            if (!pick || unit < pickV) { pick = it; pickV = unit; }
        }
        if (!pick) { why = "nothing suitable left"; break; }
        const int price = pickV > 0 ? pickV : 1;
        if (spent + price > budget) { why = "over budget"; break; }
        if (!Money::Take(price)) { why = "money take refused"; break; }
        const bool food1 = IsFood(pick);
        Item* got = shop->removeItemDontDestroy_returnsItem(pick, 1, true);  // copy when splitting a stack
        if (!got) { Money::Add(price); why = "shop refused to hand it over"; break; }
        bag->addItem(got, 1, true, false);
        spent += price; ++n;
        if (food1) --needFood; else --needAid;
    }
    char b[128];
    sprintf_s(b, sizeof(b), "%d item%s for %s", n, n == 1 ? "" : "s", Money::Fmt(spent));
    report = std::string(b) + need + ", stopped: " + why;
    if (bought) *bought = n;
    return spent;
}

int BuyNamed(Character* buyer, void* stock, const char* name, int count, int budget, int* spentOut)
{
    Inventory* shop = static_cast<Inventory*>(stock);
    Inventory* bag = buyer ? buyer->getInventory() : NULL;
    int n = 0, spent = 0;
    if (spentOut) *spentOut = 0;
    if (!shop || !bag || !name) return 0;
    std::string want = name;
    for (size_t i = 0; i < want.size(); ++i) want[i] = (char)tolower((unsigned char)want[i]);
    while (n < count)
    {
        Item* pick = NULL;
        const lektor<Item*>& all = shop->getAllItems();
        for (uint32_t i = 0; i < all.size() && !pick; ++i)
        {
            if (!all[i]) continue;
            std::string nm = all[i]->getName();
            for (size_t k = 0; k < nm.size(); ++k) nm[k] = (char)tolower((unsigned char)nm[k]);
            if (nm.find(want) != std::string::npos) pick = all[i];
        }
        if (!pick) break;
        const int q = pick->quantity > 0 ? pick->quantity : 1;
        const int price = pick->getValueAll(true) / q > 0 ? pick->getValueAll(true) / q : 1;
        if (spent + price > budget || !Money::Take(price)) break;
        Item* got = shop->removeItemDontDestroy_returnsItem(pick, 1, true);
        if (!got) { Money::Add(price); break; }
        bag->addItem(got, 1, true, false);
        spent += price; ++n;
    }
    if (spentOut) *spentOut = spent;
    return n;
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
            if (n) Brain::Narrate(g_seller->getName() + b + " at " + g_shopName + " for " + Money::Fmt(earned)
                           + " (" + Money::Fmt(Money::Get()) + " total)");
            if (n) Chronicle::Record(Chronicle::TRADE, g_seller->getName() + b + " at " + g_shopName + " for " + Money::Fmt(earned), earned);
            void* stock = Towns::ShopStock(Journey::RestingIn());
            int got = 0; std::string rep;
            const int budget = Money::Get() / 4;            // never spend more than a quarter
            Restock(squad, g_seller, stock, budget, &got, rep);
            if (got) Brain::Narrate(g_seller->getName() + " stocks up on food and first aid: " + rep);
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
    int members, food, aid;
    CountSquad(squad, members, food, aid);
    const bool needSupplies = food < 2 * members || aid < members;
    if ((!best || bestV < 50) && !needSupplies) return;
    if (!best)
    {
        for (int i = 0; things && i < (int)things->size() && !best; ++i)
        {
            Character* c = MemberAt(squad, i);
            if (c && !c->isDead() && !c->isDown()) best = c;
        }
        if (!best) return;
    }
    if (!Towns::Shop(town, g_shopPos, g_shopName)) { Brain::Narrate("No shop here to sell the loot"); return; }
    if (g_shopName.empty()) g_shopName = "the shop";
    g_seller = best; g_started = now;
    if (bestV >= 50) Brain::Narrate(best->getName() + " heads to " + g_shopName + " to sell about " + Money::Fmt(bestV) + " of loot");
    else Brain::Narrate(best->getName() + " heads to " + g_shopName + " for supplies");
    WalkToShop();
    Journey::ExtendRest(30000);
}
}

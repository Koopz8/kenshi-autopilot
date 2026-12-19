// Loot.cpp - see Loot.h. VC++ 2010.

#include "Chronicle.h"
#include "Loot.h"
#include "Activities.h"
#include "World.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/Inventory.h>
#include <kenshi/Item.h>
#include <ogre/OgreVector3.h>

#include <set>
#include <vector>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Loot
{
namespace
{
    std::set<Character*> g_done;          // bodies already handed out
    DWORD g_busyUntil = 0;
    DWORD g_lastScan = 0;
    const DWORD SCAN_MS   = 3000;
    const DWORD LOOT_MS   = 20000;        // how long a looting round holds travel
    const float RADIUS    = 1200.0f;
    const float REACH     = 30.0f;        // close enough to go through pockets
    const DWORD JOB_MS    = 40000;        // give up on a body after this

    // The engine's LOOT_TARGET task does nothing for player characters (seen
    // 2026-12-19), so looting is two steps: walk the looter over with a move
    // order, then move the items across ourselves once they're standing there.
    struct Job { Character* looter; Character* body; DWORD started; DWORD lastOrder; };
    std::vector<Job> g_jobs;

    void WalkTo(Job& j)
    {
        j.looter->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, j.body->getPosition());
        j.lastOrder = GetTickCount();
    }

    std::string Cats(int v)
    {
        char b[32];
        if (v >= 1000) sprintf_s(b, sizeof(b), "%d,%03dc", v / 1000, v % 1000);
        else sprintf_s(b, sizeof(b), "%dc", v);
        return b;
    }

    // Move everything from the body to the looter: loose items first, then
    // what they're wearing. Returns items moved; adds their value to worth.
    int Strip(Character* body, Character* looter, int& worth)
    {
        Inventory* from = body->getInventory();
        Inventory* to = looter->getInventory();
        if (!from || !to) return 0;
        // Copy the list: removing items changes it.
        std::vector<Item*> items;
        const lektor<Item*>& all = from->getAllItems();
        for (uint32_t i = 0; i < all.size(); ++i) if (all[i] && !all[i]->isEquipped) items.push_back(all[i]);
        for (uint32_t i = 0; i < all.size(); ++i) if (all[i] && all[i]->isEquipped) items.push_back(all[i]);
        int moved = 0;
        for (size_t i = 0; i < items.size(); ++i)
        {
            Item* it = items[i];
            const int qty = it->quantity > 0 ? it->quantity : 1;
            const int value = it->getValueAll(true);
            Item* taken = from->removeItemDontDestroy_returnsItem(it, qty, false);
            if (!taken) continue;
            // dropOnFail: if the looter's pack is full it lands at their feet.
            to->addItem(taken, qty, true, false);
            worth += value;
            ++moved;
        }
        return moved;
    }

    void StartJob(Character* looter, Character* body)
    {
        Job j = { looter, body, GetTickCount(), 0 };
        WalkTo(j);
        g_jobs.push_back(j);
    }

    void RunJobs()
    {
        const DWORD now = GetTickCount();
        for (size_t i = 0; i < g_jobs.size(); )
        {
            Job& j = g_jobs[i];
            bool finished = false;
            if (j.looter->isDead() || j.looter->isDown() || now - j.started > JOB_MS) finished = true;
            else if (j.looter->getPosition().distance(j.body->getPosition()) <= REACH)
            {
                int worth = 0;
                const int n = Strip(j.body, j.looter, worth);
                char b[64]; sprintf_s(b, sizeof(b), ": %d item%s", n, n == 1 ? "" : "s");
                Brain::Narrate(j.looter->getName() + " strips " + j.body->getName() + b
                               + (worth > 0 ? ", worth " + Cats(worth) : std::string()));
                if (n) Chronicle::Record(Chronicle::LOOT, j.looter->getName() + " looted " + j.body->getName() + b
                                         + (worth > 0 ? ", worth " + Cats(worth) : std::string()));
                finished = true;
            }
            else if (now - j.lastOrder > 5000) WalkTo(j);
            if (finished) g_jobs.erase(g_jobs.begin() + i); else ++i;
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

    bool InSquad(ActivePlatoon* squad, Character* c)
    {
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
            if ((*things)[i] == c) return true;
        return false;
    }
}

int ItemCount(Character* c)
{
    Inventory* inv = c ? c->getInventory() : NULL;
    return inv ? inv->getNumItems() : 0;
}

void TestLoot(Character* looter, Character* body)
{
    if (!looter || !body) return;
    StartJob(looter, body);
}

bool Busy() { return !g_jobs.empty() || (long)(g_busyUntil - GetTickCount()) > 0; }

void Tick(ActivePlatoon* squad, bool brainBusy)
{
    RunJobs();      // finish what's started, even mid-fight decisions aside
    if (!Activities::On(Activities::LOOT) || !squad || brainBusy) return;
    const DWORD now = GetTickCount();
    if (now - g_lastScan < SCAN_MS) return;
    g_lastScan = now;

    // Who is free to loot, and where is the squad.
    Character* free_[32]; int nFree = 0;
    Ogre::Vector3 centre(0, 0, 0);
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size() && nFree < 32; ++i)
    {
        Character* c = MemberAt(squad, i);
        if (!c || c->isDead() || c->isDown() || c->isInCombatMode(true, true)) continue;
        if (c->isCarryingSomething) continue;
        centre += c->getPosition();
        free_[nFree++] = c;
    }
    if (!nFree) return;
    centre /= (float)nFree;

    Character* nearby[64];
    const int n = World::CharactersNear(centre, RADIUS, nearby, 64);
    int handed = 0;
    std::string firstName;
    for (int i = 0; i < n && handed < nFree; ++i)
    {
        Character* body = nearby[i];
        if (!body || g_done.count(body) || InSquad(squad, body)) continue;
        const bool dead = body->isDead();
        if (!dead && !(body->isDown() && World::HostileToPlayer(body))) continue;
        if (ItemCount(body) == 0) { g_done.insert(body); continue; }

        // Nearest free looter.
        int best = -1; float bestD = 1e30f;
        for (int k = 0; k < nFree; ++k)
        {
            if (!free_[k]) continue;
            const float d = free_[k]->getPosition().squaredDistance(body->getPosition());
            if (d < bestD) { bestD = d; best = k; }
        }
        if (best < 0) break;
        StartJob(free_[best], body);
        if (!handed) firstName = free_[best]->getName() + " heads over to loot " + body->getName();
        free_[best] = NULL;
        g_done.insert(body);
        ++handed;
    }
    if (!handed) return;
    char extra[48] = "";
    if (handed > 1) sprintf_s(extra, sizeof(extra), " (%d bodies)", handed);
    Brain::Narrate(firstName + extra);
    g_busyUntil = now + LOOT_MS;

    // Don't let the remembered set grow without bound over a long run.
    if (g_done.size() > 512) g_done.clear();
}
}

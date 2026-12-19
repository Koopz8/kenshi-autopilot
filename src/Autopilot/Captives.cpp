// Captives.cpp - see Captives.h. VC++ 2010.

#include "Captives.h"
#include "Activities.h"
#include "World.h"
#include "Doctrine.h"
#include "Money.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/BountyManager.h>
#include <ogre/OgreVector3.h>

#include <set>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Captives
{
namespace
{
    Character* g_captive = NULL;
    Character* g_carrier = NULL;
    bool       g_lifted = false;
    DWORD      g_started = 0, g_lastOrder = 0, g_lastScan = 0;
    const DWORD PICKUP_MS = 30000;
    const float RADIUS = 900.0f;
    std::set<Character*> g_skip;           // couldn't pick up: don't retry

    bool Free(Character* c)
    {
        return c && !c->isDead() && !c->isDown() && !c->isBeingCarried() && !c->isCarryingSomething
            && !c->isInCombatMode(true, true);
    }

    void Lift()
    {
        g_carrier->addOrder(NULL, LIFT_PERSON_PLAYER_ORDER, g_captive, false, true, g_captive->getPosition());
        g_lastOrder = GetTickCount();
    }

    void Drop(const char* why)
    {
        if (why && g_captive) DebugLog(std::string("captives: dropped job on ") + g_captive->getName() + ": " + why);
        if (g_captive && !g_lifted) g_skip.insert(g_captive);
        g_captive = g_carrier = NULL; g_lifted = false;
    }
}

int Bounty(Character* c) { return c ? c->crimes.getTotalBounty() : 0; }
Character* Captive() { return g_lifted ? g_captive : NULL; }
Character* Carrier() { return g_lifted ? g_carrier : NULL; }
bool Busy() { return g_captive && !g_lifted; }

Character* Capture(ActivePlatoon* squad, Character* c)
{
    if (!squad || !c) return NULL;
    Character* best = NULL; float bestD = 1e9f;
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        RootObject* o = (*things)[i];
        if (!o || o->getDataType() != CHARACTER) continue;
        Character* m = static_cast<Character*>(o);
        if (!Free(m)) continue;
        const float d = m->getPosition().distance(c->getPosition());
        if (d < bestD) { bestD = d; best = m; }
    }
    if (!best) return NULL;
    g_captive = c; g_carrier = best; g_lifted = false; g_started = GetTickCount();
    Lift();
    const int b = Bounty(c);
    Brain::Narrate(best->getName() + " goes to tie up " + c->getName()
                   + (b > 0 ? std::string(" (") + Money::Fmt(b) + " bounty)" : std::string(" to sell")));
    return best;
}

void Tick(ActivePlatoon* squad, bool busy)
{
    const DWORD now = GetTickCount();

    if (g_captive)
    {
        if (g_captive->isDead()) { if (g_lifted) Brain::Narrate(g_captive->getName() + " didn't make it"); Drop("captive died"); return; }
        if (!g_lifted)
        {
            if (g_carrier->isCarryingSomething && g_captive->isBeingCarried())
            {
                g_lifted = true;
                Brain::Narrate(g_carrier->getName() + " hoists " + g_captive->getName() + " over a shoulder");
            }
            else if (!g_captive->isDown() && now - g_started > 3000) Drop("woke up");
            else if (g_carrier->isDead() || g_carrier->isDown() || now - g_started > PICKUP_MS) Drop("timed out");
            else if (now - g_lastOrder > 6000) Lift();
        }
        else if (!g_captive->isBeingCarried() || !g_carrier->isCarryingSomething)
        {
            // Put down (by the game, a fight, or the player). Pick back up if still out.
            if (g_captive->isDown() && Free(g_carrier)) { g_lifted = false; g_started = now; Lift(); }
            else Drop("no longer carried");
        }
        return;
    }

    if (!Activities::On(Activities::SLAVING) || !squad || busy) return;
    if (now - g_lastScan < 3000) return;
    g_lastScan = now;

    // Centre of the squad.
    Ogre::Vector3 centre(0, 0, 0); int n = 0;
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        RootObject* o = (*things)[i];
        if (o && o->getDataType() == CHARACTER) { centre += static_cast<Character*>(o)->getPosition(); ++n; }
    }
    if (!n) return;
    centre /= (float)n;

    Character* around[128];
    const int k = World::CharactersNear(centre, RADIUS, around, 128);
    Character* pick = NULL; int pickB = -1; float pickD = 1e9f;
    for (int i = 0; i < k; ++i)
    {
        Character* c = around[i];
        if (!c || c->isPlayerCharacter() || c->isDead() || !c->isDown() || c->isBeingCarried()) continue;
        if (g_skip.count(c) || !World::HostileToPlayer(c)) continue;
        const int b = Bounty(c);
        const float d = c->getPosition().distance(centre);
        if (b > pickB || (b == pickB && d < pickD)) { pick = c; pickB = b; pickD = d; }
    }
    if (!pick) return;
    // Slaving for profit needs some greed; a bounty is worth it to anyone.
    if (pickB <= 0 && Doctrine::Current().greed < 0.35f) return;
    Capture(squad, pick);
}
}

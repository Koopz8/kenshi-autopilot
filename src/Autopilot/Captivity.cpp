// Captivity.cpp - see Captivity.h. VC++ 2010. No Platoon.h here (Building.h clash).

#define BOOST_ALL_NO_LIB
#define BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_SYSTEM_NO_DEPRECATED
#include "Captivity.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/Character.h>
#include <kenshi/CharStats.h>
#include <kenshi/RootObject.h>
#include <kenshi/util/hand.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Item.h>
#include <kenshi/Gear.h>

#include "Activities.h"
#include "Brain.h"
#include "Chronicle.h"
#include "Doctrine.h"
#include "World.h"

#include <cstdio>
#include <map>
#include <set>
#include <Windows.h>

namespace Captivity
{
namespace
{
    Character* OwnerOf(Character* c)
    {
        if (!c) return NULL;
        hand h = c->getMySlaveOwner();
        return h.isNull() ? NULL : h.getCharacter();
    }
}

bool Captive(Character* c)
{
    if (!c || c->isDead()) return false;
    return c->isChainedMode() || c->inSomething == IN_PRISON || c->isSlave() == IS_SLAVE;
}

float EscapeChance(Character* c)
{
    Character* o = OwnerOf(c);
    if (!c || !o) return 0.0f;
    const float a = c->getKidnappingEscapeChance_skill(o);
    const float b = c->getKidnappingEscapeChance_strength(o);
    return a > b ? a : b;
}

std::string Describe(Character* c)
{
    if (!c) return "nobody";
    CharStats* s = c->getStats();
    Character* o = OwnerOf(c);
    const char* slave[] = { "not a slave", "slave", "escaping", "ex-slave" };
    const int st = (int)c->isSlave();
    const char* in[] = { "free", "in bed", "in a cage" };
    const int ins = (int)c->inSomething;
    char b[400];
    sprintf_s(b, sizeof(b), "%s: %s, %s%s, %s, owner %s, str %.1f lockpick %.0f labour %.0f, escape skill %.2f strength %.2f",
              c->getName().c_str(), (st >= 0 && st < 4) ? slave[st] : "?", c->isChainedMode() ? "shackled" : "unshackled",
              c->getChainedModeShackles() ? " (shackle item)" : " (no shackle item)",
              (ins >= 0 && ins < 3) ? in[ins] : "?", o ? o->getName().c_str() : "none",
              s ? s->strengthActual() : -1.0f, s ? s->lockpicking : -1.0f, s ? s->labouring : -1.0f,
              o ? c->getKidnappingEscapeChance_skill(o) : -1.0f, o ? c->getKidnappingEscapeChance_strength(o) : -1.0f);
    return b;
}

bool Chain(Character* c, Character* owner)
{
    if (!c || !owner) return false;
    c->setChainedMode(true, hand(owner));
    return c->isChainedMode();
}

const char* VariantName(int v)
{
    switch (v)
    {
    case 0: return "PICK_LOCK on shackles";
    case 1: return "BRUTE_FORCE_SHACKLES on shackles";
    case 2: return "BRUTE_FORCE_SHACKLES, no subject";
    default: return "?";
    }
}

void TryEscape(Character* c, int v)
{
    if (!c) return;
    switch (v)
    {
    case 0: c->addOrder(NULL, PICK_LOCK, static_cast<RootObject*>(static_cast<Item*>(c->getChainedModeShackles())), false, true, c->getPosition()); break;
    case 1: c->addOrder(NULL, BRUTE_FORCE_SHACKLES, static_cast<RootObject*>(static_cast<Item*>(c->getChainedModeShackles())), false, true, c->getPosition()); break;
    case 2: c->addOrder(NULL, BRUTE_FORCE_SHACKLES, NULL, false, true, c->getPosition()); break;
    default: break;
    }
}

// ---------------------------------------------------------------------------
// Captivity mode.
//
// Kenshi trains strength (and lockpicking) when a shackled character
// struggles with the shackles, and a strong one can break them. So a captive
// works at the shackles whenever no guard is close, which is both the
// training and the escape attempt. Once someone is out ("escaping" or
// unshackled), they run, and on the way they rally the other prisoners
// nearby: those join the squad and start working at their own shackles.
// ---------------------------------------------------------------------------
namespace
{
    struct Prisoner
    {
        double since;        // in-game hour captured
        DWORD  lastTry;
        int    tries;
        float  strength0;
        bool   escaping;
    };
    std::map<Character*, Prisoner> g_held;
    std::set<Character*> g_rallied;
    DWORD g_lastRally = 0;
    std::string g_status;

    const float GUARD_R  = 450.0f;   // a guard this close sees you struggle
    const DWORD TRY_MS   = 40000;
    const float RALLY_R  = 900.0f;
    const float RUN_DIST = 2500.0f;

    // Someone not of ours, awake and not a prisoner, close enough to notice.
    bool Watched(Character* c)
    {
        Character* nearby[64];
        const int k = World::CharactersNear(c->getPosition(), GUARD_R, nearby, 64);
        for (int i = 0; i < k; ++i)
        {
            Character* o = nearby[i];
            if (!o || o == c || o->isPlayerCharacter() || o->isDead() || o->isDown()) continue;
            if (Captive(o)) continue;
            if (o->isAnimal()) continue;
            return true;
        }
        return false;
    }

    void RunFrom(Character* c)
    {
        Character* owner = OwnerOf(c);
        Ogre::Vector3 away = owner ? c->getPosition() - owner->getPosition() : Ogre::Vector3(1, 0, 0);
        away.y = 0;
        if (away.squaredLength() < 1.0f) away = Ogre::Vector3(1, 0, 0);
        away.normalise();
        c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, c->getPosition() + away * RUN_DIST);
    }

    std::string Num(float v) { char b[16]; sprintf_s(b, sizeof(b), "%.1f", v); return b; }
}

bool Busy() { return !g_held.empty(); }
std::string Status() { return g_status; }

void Tick(Character** m, int n)
{
    if (!Activities::On(Activities::ESCAPE)) { g_status.clear(); return; }
    const DWORD now = GetTickCount();
    const double hours = Chronicle::GameHours();
    int captives = 0;
    Character* free = NULL;
    std::string busyName;

    for (int i = 0; i < n; ++i)
    {
        Character* c = m[i];
        if (!c || c->isDead()) continue;
        std::map<Character*, Prisoner>::iterator it = g_held.find(c);
        const bool captive = Captive(c);

        if (captive && it == g_held.end())
        {
            Prisoner p = { hours, 0, 0, c->getStats() ? c->getStats()->strengthActual() : 0.0f, false };
            g_held[c] = p;
            if (g_rallied.count(c)) continue;         // a prisoner we just rallied, already announced
            Character* o = OwnerOf(c);
            Brain::Narrate(c->getName() + " has been taken as a slave" + (o ? " by " + o->getName() : std::string()));
            Chronicle::Record(Chronicle::ENSLAVED, c->getName() + " was enslaved" + (o ? " by " + o->getName() : std::string()));
            continue;
        }
        if (it == g_held.end()) { if (!c->isDown()) free = c; continue; }
        Prisoner& p = it->second;

        // Out of the shackles (or slipped into the game's escaping state): run.
        const bool escaping = c->isSlave() == ESCAPING_SLAVE;
        if (!captive || escaping)
        {
            if (!p.escaping)
            {
                p.escaping = true;
                const float s1 = c->getStats() ? c->getStats()->strengthActual() : 0.0f;
                Brain::Narrate(c->getName() + (captive ? " is working free and making a run for it" : " is free and running")
                               + " (strength " + Num(p.strength0) + " -> " + Num(s1) + ")");
                Chronicle::Record(Chronicle::ESCAPED, c->getName() + " escaped after " + Num((float)(hours - p.since)) + " hours as a slave");
                RunFrom(c);
                p.lastTry = now;
            }
            else if (now - p.lastTry > 15000) { RunFrom(c); p.lastTry = now; }
            if (!captive && hours - p.since > 0 && now - p.lastTry > 14000)
            {
                // Clear of it: forget them once they're well away.
                Character* o = OwnerOf(c);
                if (!o || o->getPosition().distance(c->getPosition()) > RUN_DIST * 0.8f) { g_held.erase(it); continue; }
            }
            free = c;
            continue;
        }

        ++captives;
        if (c->isDown()) continue;
        if (now - p.lastTry < TRY_MS) continue;
        if (Watched(c)) continue;                     // wait for the guard to look away
        p.lastTry = now;
        ++p.tries;
        TryEscape(c, 1);                              // force the shackles: trains strength
        busyName = c->getName();
        if (p.tries == 1 || p.tries % 10 == 0)
            Brain::Narrate(c->getName() + " works at the shackles while nobody's looking (strength "
                           + Num(c->getStats() ? c->getStats()->strengthActual() : 0.0f) + ")");
    }

    // Rebellion: whoever is out rallies the other prisoners nearby. They
    // join the squad and start on their own shackles.
    if (free && !g_held.empty() && now - g_lastRally > 20000)
    {
        g_lastRally = now;
        Character* nearby[128];
        const int k = World::CharactersNear(free->getPosition(), RALLY_R, nearby, 128);
        std::string names; int joined = 0;
        for (int i = 0; i < k && joined < 6; ++i)
        {
            Character* o = nearby[i];
            if (!o || o->isPlayerCharacter() || o->isDead() || o->isAnimal() || !Captive(o) || g_rallied.count(o)) continue;
            g_rallied.insert(o);
            if (!ou || !ou->player || !ou->player->recruit(o, false)) continue;
            names += (joined ? ", " : "") + o->getName();
            ++joined;
        }
        if (joined)
        {
            Brain::Narrate(free->getName() + " rallies " + names + " to break out too");
            Chronicle::Record(Chronicle::RECRUIT, free->getName() + " rallied fellow prisoners: " + names);
        }
    }

    char b[160];
    if (captives) sprintf_s(b, sizeof(b), "%d enslaved%s%s", captives, busyName.empty() ? "" : "; ", busyName.empty() ? "" : (busyName + " is working at the shackles").c_str());
    else b[0] = 0;
    g_status = b;
}
}

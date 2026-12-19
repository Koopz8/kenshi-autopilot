// Hunt.cpp - see Hunt.h. VC++ 2010.

#include "Chronicle.h"
#include "Hunt.h"
#include "Activities.h"
#include "World.h"
#include "Doctrine.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/MedicalSystem.h>
#include <ogre/OgreVector3.h>

#include <set>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Hunt
{
namespace
{
    DWORD g_lastScan = 0, g_busyUntil = 0, g_cooldownUntil = 0;
    const DWORD SCAN_MS = 5000;
    const DWORD HOLD_MS = 15000;          // travel waits this long after an attack order
    const DWORD COOLDOWN_MS = 60000;      // between fights we start
    const float RADIUS = 1500.0f;
    const float GANG = 500.0f;            // hostiles this close to the target count as its group
    std::set<Character*> g_passed;        // groups we judged too strong (don't re-announce)

    float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

    int Standing(ActivePlatoon* squad, Character** out, int max, float& blood, Ogre::Vector3& centre)
    {
        int n = 0; blood = 0; centre = Ogre::Vector3(0, 0, 0);
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (!o || o->getDataType() != CHARACTER) continue;
            Character* c = static_cast<Character*>(o);
            if (c->isDead() || c->isDown() || c->isBeingCarried()) continue;
            MedicalSystem* m = c->getMedical();
            const float mb = m ? m->getMaxBlood() : 0;
            blood += (m && mb > 0) ? Clamp(m->blood / mb, 0, 1) : 1;
            centre += c->getPosition();
            if (n < max) out[n] = c;
            ++n;
        }
        if (n) { blood /= n; centre /= (float)n; }
        return n;
    }

    bool Fightable(Character* c)
    {
        return c && !c->isDead() && !c->isDown() && !c->isPlayerCharacter() && World::HostileToPlayer(c);
    }
}

float OddsNeeded(float aggression, float caution)
{
    return Clamp(1.6f - 1.2f * aggression + 0.9f * caution, 0.6f, 3.0f);
}

bool ShouldAttack(float aggression, float caution, int ours, float ourBlood01, int theirs)
{
    if (ours <= 0 || theirs <= 0) return false;
    if (ourBlood01 < 0.55f + 0.3f * caution) return false;     // patch up first
    return (float)ours / (float)theirs >= OddsNeeded(aggression, caution);
}

int UnitTests()
{
    struct Case { float a, c; int ours; float blood; int theirs; bool want; };
    const Case cases[] = {
        { 0.9f, 0.1f, 3, 1.0f, 3, true  },   // aggressive takes an even fight
        { 0.9f, 0.1f, 3, 1.0f, 6, false },   // ...but not 1 to 2
        { 0.2f, 0.9f, 5, 1.0f, 3, false },   // careful wants a big edge
        { 0.2f, 0.9f, 5, 1.0f, 1, true  },   // ...and gets it here
        { 0.9f, 0.1f, 5, 0.4f, 1, false },   // nobody fights hurt
        { 0.5f, 0.5f, 0, 1.0f, 1, false },   // no one standing
    };
    int wrong = 0;
    for (int i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); ++i)
    {
        const Case& k = cases[i];
        if (ShouldAttack(k.a, k.c, k.ours, k.blood, k.theirs) != k.want) ++wrong;
    }
    return wrong;
}

Character* FindTarget(ActivePlatoon* squad, int* gang, float* dist)
{
    Character* mine[32]; float blood; Ogre::Vector3 centre;
    if (!Standing(squad, mine, 32, blood, centre)) return NULL;
    Character* near_[128];
    const int n = World::CharactersNear(centre, RADIUS, near_, 128);
    Character* best = NULL; float bestD = 1e9f; int bestGang = 0;
    for (int i = 0; i < n; ++i)
    {
        if (!Fightable(near_[i])) continue;
        const float d = near_[i]->getPosition().distance(centre);
        if (d >= bestD) continue;
        int g = 0;
        for (int k = 0; k < n; ++k)
            if (Fightable(near_[k]) && near_[k]->getPosition().distance(near_[i]->getPosition()) <= GANG) ++g;
        best = near_[i]; bestD = d; bestGang = g;
    }
    if (gang) *gang = bestGang;
    if (dist) *dist = bestD;
    return best;
}

int Attack(ActivePlatoon* squad, Character* target)
{
    Character* mine[32]; float blood; Ogre::Vector3 centre;
    const int n = Standing(squad, mine, 32, blood, centre);
    int ordered = 0;
    for (int i = 0; i < n && i < 32; ++i)
    {
        mine[i]->addOrder(NULL, MELEE_ATTACK, target, false, true, target->getPosition());
        ++ordered;
    }
    g_busyUntil = GetTickCount() + HOLD_MS;
    return ordered;
}

int Strength(ActivePlatoon* squad, float* blood01, Ogre::Vector3* centre)
{
    Character* mine[32]; float blood = 0; Ogre::Vector3 c(0, 0, 0);
    const int n = squad ? Standing(squad, mine, 32, blood, c) : 0;
    if (blood01) *blood01 = blood;
    if (centre) *centre = c;
    return n;
}

bool Busy() { return (long)(g_busyUntil - GetTickCount()) > 0; }

void Tick(ActivePlatoon* squad, bool busy)
{
    if (!Activities::On(Activities::HUNT) || !squad || busy) return;
    const DWORD now = GetTickCount();
    if (now - g_lastScan < SCAN_MS || (long)(g_cooldownUntil - now) > 0) return;
    g_lastScan = now;

    int gang = 0; float dist = 0;
    Character* target = FindTarget(squad, &gang, &dist);
    if (!target) return;
    Character* mine[32]; float blood; Ogre::Vector3 centre;
    const int ours = Standing(squad, mine, 32, blood, centre);
    const Doctrine::Traits& t = Doctrine::Current();
    char b[160];
    if (!ShouldAttack(t.aggression, t.caution, ours, blood, gang))
    {
        if (!g_passed.count(target))
        {
            g_passed.insert(target);
            sprintf_s(b, sizeof(b), " and %d more", gang - 1);
            Brain::Narrate("Spotted " + target->getName() + (gang > 1 ? std::string(b) : std::string())
                           + ". Not worth the fight");
        }
        return;
    }
    Attack(squad, target);
    g_cooldownUntil = now + COOLDOWN_MS;
    sprintf_s(b, sizeof(b), "%d against %d", ours, gang);
    Brain::Narrate("Going after " + target->getName() + " (" + b + ")");
    Chronicle::Record(Chronicle::OTHER, "Picked a fight with " + target->getName() + " (" + b + ")");
}
}

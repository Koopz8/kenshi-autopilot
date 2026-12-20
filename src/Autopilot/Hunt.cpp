// Hunt.cpp - see Hunt.h. VC++ 2010.

#include "Chronicle.h"
#include "Hunt.h"
#include "Fate.h"
#include "Activities.h"
#include "World.h"
#include "Doctrine.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/MedicalSystem.h>
#include <kenshi/CharStats.h>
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

    Targets g_mode = T_ANY;
    int g_standing = 0;

    float Skill(Character* c)
    {
        CharStats* s = c ? c->getStats() : NULL;
        return s ? s->getOverallSkillLevel_0_100() : 10.0f;
    }

    // Big factions with towns and police: their troops are the "patrols".
    bool StateFaction(Faction* f) { return f && (World::IsLawFaction(f) || World::LawOf(f) != NULL); }

    bool Fightable(Character* c)
    {
        if (!c || c->isDead() || c->isDown() || c->isPlayerCharacter() || c->isBeingCarried()) return false;
        Faction* f = c->getFaction();
        if (g_mode == T_BOUNTIES)
            // Bounty hunting is fair game even on people who aren't at war with
            // us, but never the police themselves.
            return c->crimes.getTotalBounty() > 0 && !World::IsLawFaction(f) && !c->isAnimal();
        if (!World::HostileToPlayer(c)) return false;
        if (g_mode == T_BANDITS) return !StateFaction(f) && !c->isAnimal();
        if (g_mode == T_PATROLS) return StateFaction(f);
        if (g_mode == T_RIVAL) return Fate::IsRival(c);
        return true;
    }
}

Targets Mode() { return g_mode; }
void SetMode(Targets t) { if (t >= 0 && t < T_COUNT) g_mode = t; }
void CycleMode() { g_mode = (Targets)((g_mode + 1) % T_COUNT); }
const char* ModeName(Targets t)
{
    switch (t)
    {
    case T_ANY:      return "Fight: any enemy";
    case T_BANDITS:  return "Fight: bandits";
    case T_PATROLS:  return "Fight: patrols";
    case T_BOUNTIES: return "Fight: bounties";
    case T_FAIR:     return "Fight: fair (train)";
    case T_RIVAL:    return "Fight: our rivals";
    default:         return "?";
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
    g_standing = Standing(squad, mine, 32, blood, centre);
    if (!g_standing) return NULL;
    Character* near_[128];
    const int n = World::CharactersNear(centre, RADIUS, near_, 128);
    Character* best = NULL; float bestD = 1e9f; int bestGang = 0;
    for (int i = 0; i < n; ++i)
    {
        if (!Fightable(near_[i])) continue;
        const float d = near_[i]->getPosition().distance(centre);
        if (d >= bestD) continue;
        int g = 0; float their = 0;
        for (int k = 0; k < n; ++k)
            if (Fightable(near_[k]) && near_[k]->getPosition().distance(near_[i]->getPosition()) <= GANG)
            { ++g; their += Skill(near_[k]); }
        if (g_mode == T_FAIR)
        {
            // Fights you can just about win train fastest: their best fighter
            // between 0.8x and 2x our average, and not so many of them.
            float ours = 0;
            for (int k = 0; k < g_standing && k < 32; ++k) ours += Skill(mine[k]);
            ours = g_standing ? ours / g_standing : 10.0f;
            const float s = Skill(near_[i]);
            if (s < 0.8f * ours || s > 2.0f * ours) continue;
        }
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

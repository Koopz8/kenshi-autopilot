// Conquest.cpp - see Conquest.h. VC++ 2010.

#include "Conquest.h"
#include "Activities.h"
#include "Brain.h"
#include "Chronicle.h"
#include "Doctrine.h"
#include "Hunt.h"
#include "Towns.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>

#include <set>
#include <cstdio>
#include <Windows.h>

namespace Conquest
{
namespace
{
    enum Phase { IDLE, MARCH, ASSAULT };
    Phase g_phase = IDLE;
    void* g_town = NULL;
    std::string g_name;
    DWORD g_phaseAt = 0, g_lastScan = 0, g_lastOrder = 0, g_clearSince = 0;
    int g_left = 0, g_taken = 0; float g_dist = 0; int g_marchOrders = 0;
    std::set<void*> g_refused;        // towns we already said were too strong
    std::set<void*> g_failed;         // towns we gave up on

    const DWORD SCAN_MS     = 30000;
    const float SCAN_RADIUS = 9000.0f;
    const float DEFEND_R    = 1100.0f;  // defenders counted this close to the town
    const float ARRIVE_R    = 900.0f;
    const DWORD CLEAR_MS    = 15000;    // nobody standing this long -> it's ours
    const DWORD GIVE_UP_MS  = 8 * 60 * 1000;

    void Phase_(Phase p) { g_phase = p; g_phaseAt = GetTickCount(); }

    std::string Num(int n) { char b[16]; sprintf_s(b, sizeof(b), "%d", n); return b; }

    void MarchTo(ActivePlatoon* squad, const Ogre::Vector3& there)
    {
        lektor<RootObject*>* things = squad->getThings();
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (!o || o->getDataType() != CHARACTER) continue;
            Character* c = static_cast<Character*>(o);
            if (c->isDead() || c->isDown()) continue;
            const Ogre::Vector3 jitter((float)((i * 37) % 31 - 15), 0.0f, (float)((i * 53) % 31 - 15));
            c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, there + jitter);
        }
        g_lastOrder = GetTickCount();
    }
}

void* PickTarget(ActivePlatoon* squad, int* defenders, float* dist, std::string* why, bool ignoreOdds)
{
    float blood = 0; Ogre::Vector3 centre;
    const int ours = Hunt::Strength(squad, &blood, &centre);
    if (ours == 0) { if (why) *why = "nobody standing"; return NULL; }
    const Doctrine::Traits& t = Doctrine::Current();

    static Towns::Info towns[512];
    const int n = Towns::List(towns, 512);
    void* best = NULL; float bd = SCAN_RADIUS; int bdef = 0;
    std::string tooStrong;
    for (int i = 0; i < n; ++i)
    {
        if (!towns[i].hostile || Towns::IsMine(towns[i].id) || g_failed.count(towns[i].id)) continue;
        const float d = towns[i].pos.distance(centre);
        if (d >= bd) continue;
        Character* def[128];
        const int k = Towns::Defenders(towns[i].id, DEFEND_R, def, 128);
        if (!ignoreOdds && !Hunt::ShouldAttack(t.aggression, t.caution, ours, blood, k))
        {
            tooStrong = towns[i].name + " (" + Num(k) + " defenders)";
            continue;
        }
        best = towns[i].id; bd = d; bdef = k;
    }
    if (defenders) *defenders = bdef;
    if (dist) *dist = bd;
    if (why) *why = best ? "" : (tooStrong.empty() ? std::string("no hostile town nearby") : "too strong: " + tooStrong);
    return best;
}

void Begin(void* town)
{
    g_town = town;
    g_name = Towns::Name(town);
    g_clearSince = 0; g_marchOrders = 0;
    Phase_(MARCH);
    g_lastOrder = 0;
}

bool Busy() { return g_phase != IDLE; }
int  Taken() { return g_taken; }

std::string Status()
{
    if (g_phase == MARCH)   return "Marching on " + g_name + " (" + Num((int)g_dist) + " away)";
    if (g_phase == ASSAULT) return "Assaulting " + g_name + ": " + Num(g_left) + " defender" + (g_left == 1 ? "" : "s") + " left";
    return "";
}

void Tick(ActivePlatoon* squad, bool busy)
{
    if (!squad) return;
    if (!Activities::On(Activities::CONQUEST)) { if (g_phase != IDLE) Phase_(IDLE); return; }
    const DWORD now = GetTickCount();

    if (g_phase == IDLE)
    {
        if (busy || now - g_lastScan < SCAN_MS) return;
        g_lastScan = now;
        int def = 0; float dist = 0; std::string why;
        void* t = PickTarget(squad, &def, &dist, &why);
        if (!t) return;
        Begin(t);
        Brain::Narrate("Going to take " + g_name + " from " + Towns::OwnerName(t) + " (" + Num(def) + " defenders)");
        Chronicle::Record(Chronicle::OTHER, "Marched on " + g_name + ", held by " + Towns::OwnerName(t));
        return;
    }

    Ogre::Vector3 there;
    if (!Towns::Position(g_town, there) || Towns::IsMine(g_town)) { Phase_(IDLE); return; }
    float blood = 0; Ogre::Vector3 centre;
    const int ours = Hunt::Strength(squad, &blood, &centre);
    if (ours == 0 || now - g_phaseAt > GIVE_UP_MS)
    {
        Brain::Narrate(ours == 0 ? "The attack on " + g_name + " failed" : "Gave up on taking " + g_name);
        Chronicle::Record(Chronicle::FIGHT_LOST, "Failed to take " + g_name);
        g_failed.insert(g_town);
        Phase_(IDLE);
        return;
    }

    if (g_phase == MARCH)
    {
        g_dist = centre.distance(there);
        // Town centres can sit inside walls or rock, so being close, or
        // running into the defenders, counts as arriving.
        Character* def[128];
        const int k = Towns::Defenders(g_town, DEFEND_R, def, 128);
        bool contact = false;
        for (int i = 0; i < k && !contact; ++i) contact = def[i]->getPosition().distance(centre) < 700.0f;
        if (g_dist < ARRIVE_R || contact) { Phase_(ASSAULT); Brain::Narrate("Storming " + g_name); return; }
        // Only a retreat holds the march up; other errands can wait.
        if (!Brain::Retreating() && now - g_lastOrder > 8000)
        {
            MarchTo(squad, there);
            if (++g_marchOrders <= 3) DebugLog("conquest: march order, " + Num((int)g_dist) + " to go");
        }
        return;
    }

    // ASSAULT: fight whoever of theirs is nearest, until nobody is left standing.
    Character* def[128];
    g_left = Towns::Defenders(g_town, DEFEND_R, def, 128);
    if (g_left == 0)
    {
        if (!g_clearSince) g_clearSince = now;
        if (now - g_clearSince >= CLEAR_MS)
        {
            const std::string from = Towns::OwnerName(g_town);
            if (Towns::Claim(g_town, squad))
            {
                ++g_taken;
                Brain::Narrate("The squad takes " + g_name + "! It's yours now");
                Chronicle::Record(Chronicle::TOWN_TAKEN, "Took " + g_name + " from " + from);
            }
            else
            {
                Brain::Narrate(g_name + " is cleared, but it wouldn't change hands");
                g_failed.insert(g_town);
            }
            Phase_(IDLE);
        }
        return;
    }
    g_clearSince = 0;
    if (busy || Hunt::Busy() || now - g_lastOrder < 4000) return;
    Character* target = NULL; float bd = 1e9f;
    for (int i = 0; i < g_left; ++i)
    {
        const float d = def[i]->getPosition().distance(centre);
        if (d < bd) { bd = d; target = def[i]; }
    }
    if (target) { Hunt::Attack(squad, target); g_lastOrder = now; }
}
}

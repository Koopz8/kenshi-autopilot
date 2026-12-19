// Squads.cpp - see Squads.h. VC++ 2010.

#include "Chronicle.h"
#include "Squads.h"
#include "Activities.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <ogre/OgreVector3.h>

#include <set>
#include <map>
#include <vector>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Squads
{
namespace
{
    std::set<ActivePlatoon*> g_escorts;
    std::map<ActivePlatoon*, DWORD> g_lastFollow;
    std::map<ActivePlatoon*, Ogre::Vector3> g_lastGoal;
    std::map<ActivePlatoon*, int> g_followCalls;
    std::map<ActivePlatoon*, DWORD> g_orderedAt;
    DWORD g_lastSplit = 0;
    const DWORD SPLIT_COOLDOWN_MS = 30000;
    const float FOLLOW_GAP = 350.0f;          // escorts close in beyond this
    const float FIGHT_GAP = 120.0f;           // and much closer when the lead is fighting

    void Members(ActivePlatoon* p, std::vector<Character*>& out)
    {
        out.clear();
        lektor<RootObject*>* things = p ? p->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (o && o->getDataType() == CHARACTER) out.push_back(static_cast<Character*>(o));
        }
    }

    bool Centre(ActivePlatoon* p, Ogre::Vector3& c, bool& fighting)
    {
        std::vector<Character*> m; Members(p, m);
        c = Ogre::Vector3(0, 0, 0); int n = 0; fighting = false;
        for (size_t i = 0; i < m.size(); ++i)
        {
            if (m[i]->isDead() || m[i]->isDown()) continue;
            c += m[i]->getPosition(); ++n;
            if (m[i]->isInCombatMode(true, true)) fighting = true;
        }
        if (!n) return false;
        c /= (float)n;
        return true;
    }
}

ActivePlatoon* Lead()
{
    if (!ou || !ou->player) return NULL;
    RootObjectContainer* c = ou->player->getCurrentActivePlatoon();
    return c ? static_cast<ActivePlatoon*>(c) : NULL;
}

bool IsEscort(ActivePlatoon* p) { return p && g_escorts.count(p) > 0; }
int  MaxLead() { return 8; }

ActivePlatoon* Split(ActivePlatoon* lead, int count)
{
    if (!lead || !ou || !ou->player || count <= 0) return NULL;
    std::vector<Character*> m; Members(lead, m);
    if ((int)m.size() <= count) return NULL;
    ActivePlatoon* fresh = ou->player->createSquad();
    if (!fresh) return NULL;
    // recruit() files a character into the current squad, so make the new
    // squad current for the move, then hand selection back.
    ou->player->setCurrentPlatoon(fresh->me);
    std::string names;
    int moved = 0;
    for (int i = (int)m.size() - 1; i >= 0 && moved < count; --i)
    {
        if (m[i]->isDead()) continue;
        if (ou->player->recruit(m[i], false))
        {
            ++moved;
            names = m[i]->getName() + (names.empty() ? "" : ", ") + names;
        }
    }
    ou->player->setCurrentPlatoon(lead->me);
    if (!moved) return NULL;
    g_escorts.insert(fresh);
    Brain::Narrate("The squad is getting big. " + names + (moved == 1 ? " splits" : " split")
                   + " off as an escort and follows");
    Chronicle::Record(Chronicle::SPLIT, names + " split off as an escort squad");
    return fresh;
}

void Tick(ActivePlatoon* lead, bool busy)
{
    // Forget escorts that are gone (merged back by hand, wiped out).
    for (std::set<ActivePlatoon*>::iterator it = g_escorts.begin(); it != g_escorts.end(); )
    {
        std::vector<Character*> m; Members(*it, m);
        if (*it == lead || m.empty()) { g_lastFollow.erase(*it); g_escorts.erase(it++); }
        else ++it;
    }
    // Steer escorts from here too, in case an unselected squad's own update
    // doesn't run (Follow rate-limits itself per escort).
    for (std::set<ActivePlatoon*>::iterator it = g_escorts.begin(); it != g_escorts.end(); ++it)
        Follow(*it, lead);
    if (!Activities::On(Activities::SQUADS) || !lead || busy) return;
    const DWORD now = GetTickCount();
    if (now - g_lastSplit < SPLIT_COOLDOWN_MS) return;
    const int size = lead->getSquadSize();
    if (size <= MaxLead()) return;
    g_lastSplit = now;
    Split(lead, size - MaxLead());
}

void Follow(ActivePlatoon* escort, ActivePlatoon* lead)
{
    if (!Activities::On(Activities::SQUADS) || !escort || !lead) return;
    const DWORD now = GetTickCount();
    DWORD& last = g_lastFollow[escort];
    if (now - last < 4000) return;
    last = now;
    Ogre::Vector3 lc, ec; bool leadFighting, escFighting;
    if (!Centre(lead, lc, leadFighting) || !Centre(escort, ec, escFighting))
    {
        if (g_followCalls[escort]++ < 2) DebugLog("squads: escort has nobody standing");
        return;
    }
    const float gap = leadFighting ? FIGHT_GAP : FOLLOW_GAP;
    if (ec.distance(lc) <= gap) return;
    // Re-issuing the same move restarts the path, so only re-order when the
    // lead has moved on.
    std::map<ActivePlatoon*, Ogre::Vector3>::iterator g = g_lastGoal.find(escort);
    if (g != g_lastGoal.end() && g->second.distance(lc) < 150.0f && now - g_orderedAt[escort] < 20000) return;
    g_lastGoal[escort] = lc;
    g_orderedAt[escort] = now;
    std::vector<Character*> m; Members(escort, m);
    if (g_followCalls[escort]++ < 3)
    {
        char b[96]; sprintf_s(b, sizeof(b), "squads: escort of %d ordered to close %d units", (int)m.size(), (int)ec.distance(lc));
        DebugLog(b);
    }
    for (size_t i = 0; i < m.size(); ++i)
    {
        Character* c = m[i];
        if (c->isDead() || c->isDown()) continue;
        if (c->isInCombatMode(true, true) && !leadFighting) continue;   // let them finish their own fight
        const Ogre::Vector3 jitter((float)((i * 37) % 60) - 30.0f, 0, (float)((i * 53) % 60) - 30.0f);
        c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, lc + jitter);
    }
}
}

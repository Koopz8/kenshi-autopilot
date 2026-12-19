// Recruit.cpp - see Recruit.h. VC++ 2010.

#include "Chronicle.h"
#include "Recruit.h"
#include "Activities.h"
#include "World.h"
#include "Doctrine.h"
#include "Money.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/Dialogue.h>
#include <kenshi/CharStats.h>

#include <cstdio>
#include <set>

// Hired once means hired: seen 2026-12-19, a dog (Bonedog) kept reading as
// recruitable after joining and was paid for again and again.
static std::set<Character*> g_hired;

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Recruit
{
namespace
{
    DWORD g_lastScan = 0;
    const DWORD SCAN_MS = 10000;
    const float RADIUS = 2500.0f;
    const int   MAX_SQUAD = 20;
    std::set<Character*> g_declined;     // couldn't afford / skipped: don't re-announce

    Character* AnyMember(ActivePlatoon* squad)
    {
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (o && o->getDataType() == CHARACTER) return static_cast<Character*>(o);
        }
        return NULL;
    }

    bool Centre(ActivePlatoon* squad, Ogre::Vector3& out)
    {
        Ogre::Vector3 sum(0, 0, 0); int k = 0;
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (!o || o->getDataType() != CHARACTER) continue;
            sum += static_cast<Character*>(o)->getPosition(); ++k;
        }
        if (!k) return false;
        out = sum / (float)k;
        return true;
    }

    std::string Cats(int v)
    {
        char b[32];
        if (v >= 1000) sprintf_s(b, sizeof(b), "%d,%03dc", v / 1000, v % 1000);
        else sprintf_s(b, sizeof(b), "%dc", v);
        return b;
    }
}

namespace
{
    Character* g_asker = NULL;     // a squad member, as the conversation target

    bool Cond(Character* c, Character* target)
    {
        Dialogue* d = c ? c->dialogue : NULL;
        return d && d->_checkCondition(DC_IS_RECRUITABLE, CE_EQUALS, 1, target, target);
    }
}

bool IsRecruitable(Character* c)
{
    if (!c || c->isDead() || c->isDown() || c->isPlayerCharacter()) return false;
    if (World::HostileToPlayer(c)) return false;
    // Already ours (another of the player's squads)?
    Faction* mine = (ou && ou->player) ? ou->player->getFaction() : NULL;
    if (mine && c->getFaction() == mine) return false;
    // The condition reads a property of its target argument, so ask about c
    // itself. Surveyed across five saves 2026-12-19: true for named town
    // characters (bar recruits), false for guards, mercenaries and shopkeepers.
    return Cond(c, c);
}

int Money(ActivePlatoon*) { return ::Money::Get(); }

int Fee(Character*)
{
    // Flat for now; once stats are read this should scale with skill.
    return 1000;
}

int Survey(ActivePlatoon* squad, Character** out, int max, std::string& report)
{
    Ogre::Vector3 here;
    report.clear();
    if (!Centre(squad, here)) return 0;
    g_asker = AnyMember(squad);
    Character* nearby[128];
    const int n = World::CharactersNear(here, RADIUS, nearby, 128);
    // Diagnostics: how the condition reads both ways, for the first few.
    for (int i = 0, shown = 0; i < n && shown < 8; ++i)
    {
        Character* c = nearby[i];
        if (!c || c->isPlayerCharacter()) continue;
        ++shown;
        report += "  " + c->getName() + (World::HostileToPlayer(c) ? " [hostile]" : "")
               + " self=" + (Cond(c, c) ? "y" : "n") + " vsUs=" + (Cond(c, g_asker) ? "y" : "n") + "\n";
    }
    int found = 0, others = 0;
    for (int i = 0; i < n; ++i)
    {
        Character* c = nearby[i];
        if (!c || c->isPlayerCharacter() || g_hired.count(c)) continue;
        ++others;
        if (IsRecruitable(c))
        {
            if (found < max) out[found] = c;
            ++found;
            if (found <= 5) report += "  recruitable: " + c->getName() + "\n";
        }
    }
    char b[96];
    sprintf_s(b, sizeof(b), "  %d other characters within %d, %d recruitable\n", others, (int)RADIUS, found);
    report = b + report;
    return found < max ? found : max;
}

bool Hire(ActivePlatoon* squad, Character* who, int fee)
{
    if (!who || !ou || !ou->player || g_hired.count(who)) return false;
    if (fee > 0 && ::Money::Get() < fee) return false;
    const std::string name = who->getName();
    if (!ou->player->recruit(who, false)) return false;
    g_hired.insert(who);
    if (fee > 0) ::Money::Take(fee);
    Brain::Narrate(name + " joins the squad" + (fee > 0 ? " for " + Cats(fee) : std::string()));
    Chronicle::Record(Chronicle::RECRUIT, name + " joined the squad" + (fee > 0 ? " for " + Cats(fee) : std::string()));
    return true;
}

void Tick(ActivePlatoon* squad, bool busy)
{
    if (!Activities::On(Activities::RECRUIT) || !squad || busy) return;
    const DWORD now = GetTickCount();
    if (now - g_lastScan < SCAN_MS) return;
    g_lastScan = now;
    if (squad->getSquadSize() >= MAX_SQUAD) return;

    Character* cands[16];
    std::string report;
    const int n = Survey(squad, cands, 16, report);
    if (!n) return;

    // Greed keeps a bigger reserve: a greedy squad won't spend its last cats.
    const Doctrine::Traits& t = Doctrine::Current();
    const int money = Money(squad);
    for (int i = 0; i < n; ++i)
    {
        Character* c = cands[i];
        const int fee = Fee(c);
        const int reserve = (int)(fee * (0.5f + 3.0f * t.greed));
        if (money - fee < reserve)
        {
            if (!g_declined.count(c))
            {
                g_declined.insert(c);
                Brain::Narrate(c->getName() + " would join, but " + Cats(fee) + " is too much right now");
            }
            continue;
        }
        if (Hire(squad, c, fee)) return;     // one at a time
    }
}
}

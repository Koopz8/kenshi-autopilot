// Training.cpp - see Training.h. VC++ 2010.

#include "Training.h"
#include "Activities.h"
#include "Brain.h"
#include "Chronicle.h"
#include "Towns.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/Character.h>
#include <kenshi/CharStats.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>

#include <map>
#include <cstdio>
#include <Windows.h>

namespace Training
{
namespace
{
    enum { S_STR, S_DEX, S_TOUGH, S_ATK, S_DEF, S_ATH, S_DODGE, S_COUNT };
    const StatsEnumerated kStat[S_COUNT] = { STAT_STRENGTH, STAT_DEXTERITY, STAT_TOUGHNESS, STAT_MELEE_ATTACK,
                                             STAT_MELEE_DEFENCE, STAT_ATHLETICS, STAT_DODGE };
    const char* kName[S_COUNT] = { "strength", "dexterity", "toughness", "attack", "defence", "athletics", "dodge" };

    struct Snap { float v[S_COUNT]; };
    std::map<Character*, Snap> g_start;    // at first sight this session
    std::map<Character*, Snap> g_day;      // at the last daily report
    double g_lastReportHour = -1;
    DWORD g_lastDummy = 0;
    std::string g_status;
    float g_skill0 = -1;

    // Dummies stop teaching melee attack around here.
    const float DUMMY_CAP = 15.0f;
    const DWORD DUMMY_MS  = 60000;

    Snap Take(Character* c)
    {
        Snap s; CharStats* st = c->getStats();
        for (int i = 0; i < S_COUNT; ++i) s.v[i] = st ? st->getStat(kStat[i], true) : 0.0f;
        return s;
    }

    Character* MemberAt(ActivePlatoon* squad, int i)
    {
        lektor<RootObject*>* things = squad->getThings();
        if (!things || i >= (int)things->size()) return NULL;
        RootObject* o = (*things)[i];
        return (o && o->getDataType() == CHARACTER) ? static_cast<Character*>(o) : NULL;
    }

    int Count(ActivePlatoon* squad) { lektor<RootObject*>* t = squad ? squad->getThings() : NULL; return t ? (int)t->size() : 0; }

    std::string Diff(const std::map<Character*, Snap>& base, int maxNames)
    {
        std::string out; int names = 0;
        for (std::map<Character*, Snap>::const_iterator it = base.begin(); it != base.end() && names < maxNames; ++it)
        {
            Character* c = it->first;
            if (!c || c->isDead()) continue;
            const Snap now = Take(c);
            std::string part;
            for (int i = 0; i < S_COUNT; ++i)
            {
                const int d = (int)(now.v[i] - it->second.v[i]);
                if (d < 1) continue;
                char b[48]; sprintf_s(b, sizeof(b), "%s%s +%d", part.empty() ? "" : ", ", kName[i], d);
                part += b;
            }
            if (part.empty()) continue;
            out += (out.empty() ? "" : "; ") + c->getName() + " " + part;
            ++names;
        }
        return out;
    }
}

float SquadSkill(ActivePlatoon* squad)
{
    float sum = 0; int n = 0;
    for (int i = 0; i < Count(squad); ++i)
    {
        Character* c = MemberAt(squad, i);
        if (!c || c->isDead() || !c->getStats()) continue;
        sum += c->getStats()->getOverallSkillLevel_0_100(); ++n;
    }
    return n ? sum / n : 0.0f;
}

std::string Gains(int maxNames) { return Diff(g_start, maxNames); }
std::string Status() { return g_status; }

int TrainAtDummies(ActivePlatoon* squad, std::string* report)
{
    Character* first = NULL;
    for (int i = 0; i < Count(squad) && !first; ++i) { Character* c = MemberAt(squad, i); if (c && !c->isDead() && !c->isDown()) first = c; }
    if (!first) return 0;
    RootObject* dummies[16]; std::string names[16];
    const int k = Towns::Dummies(first->getPosition(), 2500.0f, dummies, names, 16);
    if (report) { char b[64]; sprintf_s(b, sizeof(b), "%d dumm%s nearby", k, k == 1 ? "y" : "ies"); *report = b; if (k) *report += " (" + names[0] + ")"; }
    if (!k) return 0;
    int sent = 0;
    for (int i = 0; i < Count(squad); ++i)
    {
        Character* c = MemberAt(squad, i);
        if (!c || c->isDead() || c->isDown() || !c->getStats()) continue;
        if (c->getStats()->getStat(STAT_MELEE_ATTACK, true) >= DUMMY_CAP) continue;
        RootObject* d = dummies[sent % k];
        Towns::OrderDummy(c, d);
        ++sent;
    }
    return sent;
}

void Tick(ActivePlatoon* squad, bool busy)
{
    if (!squad) return;
    for (int i = 0; i < Count(squad); ++i)
    {
        Character* c = MemberAt(squad, i);
        if (c && !c->isDead() && !g_start.count(c)) { g_start[c] = Take(c); g_day[c] = g_start[c]; }
    }
    const float skill = SquadSkill(squad);
    if (g_skill0 < 0) g_skill0 = skill;
    char b[96]; sprintf_s(b, sizeof(b), "Squad skill %.1f (%+.1f this session)", skill, skill - g_skill0);
    g_status = b;

    // Daily progress report.
    const double h = Chronicle::GameHours();
    if (g_lastReportHour < 0) g_lastReportHour = h;
    if (h - g_lastReportHour >= 24.0)
    {
        g_lastReportHour = h;
        const std::string d = Diff(g_day, 4);
        if (!d.empty()) Chronicle::Record(Chronicle::OTHER, "A day's training: " + d);
        for (std::map<Character*, Snap>::iterator it = g_day.begin(); it != g_day.end(); ++it)
            if (it->first && !it->first->isDead()) it->second = Take(it->first);
    }

    if (!Activities::On(Activities::TRAINING) || busy) return;
    const DWORD now = GetTickCount();
    if (now - g_lastDummy < DUMMY_MS) return;
    g_lastDummy = now;
    std::string rep;
    const int sent = TrainAtDummies(squad, &rep);
    if (sent) Brain::Narrate("Training: " + std::string(sent == 1 ? "1 member hits" : "") + (sent > 1 ? "the squad hits" : "") + " the dummies (" + rep + ")");
}
}

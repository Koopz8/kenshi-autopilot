// Brain.cpp - see Brain.h. VC++ 2010: no range-for, no std::to_string.

#include "Captivity.h"
#include "Chronicle.h"
#include "Brain.h"
#include "Fate.h"
#include "Activities.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/MedicalSystem.h>
#include <kenshi/util/hand.h>
#include <ogre/OgreVector3.h>

#include <deque>
#include <map>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain
{
namespace
{
    Decision            g_last;
    unsigned            g_issued = 0;
    std::deque<std::string> g_thoughts;      // newest first
    const size_t        MAX_THOUGHTS = 4;

    // Don't re-issue the same decision every tick: the engine needs time to
    // act on it, and a wall of repeated lines is unreadable.
    Action g_prevAct = ACT_NONE;
    int    g_prevActor = -2, g_prevSubject = -2;
    DWORD  g_prevAt = 0;
    const DWORD REPEAT_MS = 6000;

    std::map<Character*, DWORD> g_treatedAt;   // patient -> when help was sent
    const DWORD TREAT_COOLDOWN_MS = 30000;
    bool   g_retreating = false;   // for the "broke contact" line
    // After a retreat, keep running for a while before stopping to treat
    // anyone: combat can drop out for a moment while the enemy gives chase.
    DWORD  g_retreatUntil = 0;
    const DWORD RETREAT_COMMIT_MS = 12000;
    bool   g_wasInCombat = false;
    bool   g_busy = false;
    DWORD  g_lastIssueAt = 0;
    const DWORD BUSY_AFTER_ISSUE_MS = 8000;

    void Think(const std::string& line)
    {
        DebugLog("brain: " + line);
        g_thoughts.push_front(line);
        while (g_thoughts.size() > MAX_THOUGHTS) g_thoughts.pop_back();
    }

    float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // Index of the standing member best placed to help: not in a fight if
    // possible, and not the patient. -1 if nobody can.
    int PickHelper(const SquadView& v, int patient, bool allowFighting)
    {
        int best = -1; float bestBlood = -1.0f;
        for (int i = 0; i < v.n; ++i)
        {
            const MemberView& m = v.m[i];
            if (i == patient || m.down || m.dead) continue;
            if (m.inCombat && !allowFighting) continue;
            // Prefer whoever is in the best shape.
            const float score = m.blood01 + (m.inCombat ? 0.0f : 1.0f);
            if (score > bestBlood) { bestBlood = score; best = i; }
        }
        return best;
    }

    // The downed member who most needs help: lowest blood, not already carried.
    int WorstDowned(const SquadView& v, bool skipTreated = false)
    {
        int worst = -1; float low = 2.0f;
        for (int i = 0; i < v.n; ++i)
            if (v.m[i].down && !v.m[i].dead && !v.m[i].carried && v.m[i].blood01 < low
                && !(skipTreated && v.m[i].treatedRecently))
            { low = v.m[i].blood01; worst = i; }
        return worst;
    }

    // Worst-off member who is standing but hurt (bleeding or low on blood).
    int WorstWounded(const SquadView& v)
    {
        int worst = -1; float low = 2.0f;
        for (int i = 0; i < v.n; ++i)
        {
            const MemberView& m = v.m[i];
            if (m.dead || m.down || m.treatedRecently) continue;
            // First aid stops bleeding; it does nothing for blood already lost
            // (that needs rest), so only the bleeding count as wounded.
            if (m.bleeding && m.blood01 < low) { low = m.blood01; worst = i; }
        }
        return worst;
    }

    // ---- game side -------------------------------------------------------

    Character* MemberAt(ActivePlatoon* squad, int index)
    {
        if (!squad) return NULL;
        lektor<RootObject*>* things = squad->getThings();
        if (!things || index < 0 || index >= (int)things->size()) return NULL;
        RootObject* o = (*things)[index];
        if (!o || o->getDataType() != CHARACTER) return NULL;
        return static_cast<Character*>(o);
    }

    SquadView Sense(ActivePlatoon* squad)
    {
        SquadView v;
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        if (!things) return v;
        const int count = (int)things->size();
        for (int i = 0; i < count && v.n < MAX_MEMBERS; ++i)
        {
            Character* c = MemberAt(squad, i);
            MemberView& m = v.m[v.n++];
            if (!c) { m.dead = true; continue; }
            // A shackled or caged member is out of the squad's hands: Captivity
            // looks after them, and medic orders would stop their escape.
            m.dead     = c->isDead() || Captivity::Captive(c);
            m.down     = !m.dead && c->isDown();
            m.inCombat = !m.dead && !m.down && c->isInCombatMode(true, true);
            m.carried  = c->isBeingCarried();
            {
                std::map<Character*, DWORD>::const_iterator it = g_treatedAt.find(c);
                m.treatedRecently = it != g_treatedAt.end() && GetTickCount() - it->second < TREAT_COOLDOWN_MS;
            }
            MedicalSystem* med = c->getMedical();
            if (med)
            {
                const float maxB = med->getMaxBlood();
                m.blood01  = maxB > 0.0f ? Clamp01(med->blood / maxB) : 1.0f;
                m.bleeding = med->currentBleedRate > 0.01f;
            }
        }
        return v;
    }

    std::string Name(ActivePlatoon* squad, int i)
    {
        Character* c = MemberAt(squad, i);
        return c ? c->getName() : std::string("someone");
    }

    // Where the trouble is: the average position of everyone our squad is
    // fighting. Falls back to the squad's own centre.
    Faction* g_lastFoeFaction = NULL;   // factions outlive characters, so this is safe to keep

    bool EnemyCentre(ActivePlatoon* squad, const SquadView& v, Ogre::Vector3& out)
    {
        Ogre::Vector3 sum(0, 0, 0); int k = 0;
        for (int i = 0; i < v.n; ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || v.m[i].dead) continue;
            Character* foe = c->getAttackTarget().getCharacter();
            if (foe && foe != c) { sum += foe->getPosition(); ++k; if (foe->getFaction()) g_lastFoeFaction = foe->getFaction(); }
        }
        if (!k) return false;
        out = sum / (float)k;
        return true;
    }

    void IssueRetreat(ActivePlatoon* squad, const SquadView& v, const Doctrine::Traits& t)
    {
        Ogre::Vector3 squadCentre(0, 0, 0); int standing = 0;
        for (int i = 0; i < v.n; ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || v.m[i].dead || v.m[i].down) continue;
            squadCentre += c->getPosition(); ++standing;
        }
        if (!standing) return;
        squadCentre /= (float)standing;

        Ogre::Vector3 threat;
        Ogre::Vector3 away;
        if (EnemyCentre(squad, v, threat))
        {
            away = squadCentre - threat;
            away.y = 0.0f;
        }
        else away = Ogre::Vector3(1.0f, 0.0f, 0.0f);
        if (away.squaredLength() < 1.0f) away = Ogre::Vector3(1.0f, 0.0f, 0.0f);
        away.normalise();

        // How far to run: a careful squad keeps going.
        const float dist = 150.0f + 250.0f * t.caution;
        const Ogre::Vector3 rally = squadCentre + away * dist;

        // A loyal squad doesn't leave people behind: whoever is in the best
        // shape picks up the worst-off downed member first.
        int carrier = -1, carried = -1;
        if (t.loyalty >= 0.6f)
        {
            carried = WorstDowned(v);
            if (carried >= 0) carrier = PickHelper(v, carried, true);
        }

        for (int i = 0; i < v.n; ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || v.m[i].dead || v.m[i].down) continue;
            if (i == carrier)
            {
                Character* patient = MemberAt(squad, carried);
                if (patient)
                {
                    // Pick them up, then (queued with shift) carry them to the rally point.
                    c->addOrder(NULL, LIFT_PERSON_PLAYER_ORDER, patient, false, true, patient->getPosition());
                    c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, true, false, rally);
                    continue;
                }
            }
            // Spread out a little so they don't all path to one pixel.
            const Ogre::Vector3 jitter((float)((i * 37) % 21 - 10), 0.0f, (float)((i * 53) % 21 - 10));
            c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, rally + jitter);
        }

        if (carrier >= 0)
            Think(Name(squad, carrier) + " grabs " + Name(squad, carried) + ", everyone else falls back");
        else
            Think("The fight's lost. Falling back");
    }

    void IssueFirstAid(ActivePlatoon* squad, int actor, int subject, bool midFight)
    {
        Character* medic = MemberAt(squad, actor);
        Character* patient = MemberAt(squad, subject);
        if (!medic || !patient) return;
        medic->addOrder(NULL, FIRST_AID_ORDER, patient, false, true, patient->getPosition());
        g_treatedAt[patient] = GetTickCount();
        if (g_treatedAt.size() > 256) g_treatedAt.clear();
        if (midFight)
            Think(Name(squad, actor) + " breaks off to drag " + Name(squad, subject) + " back up");
        else if (actor == subject)
            Think(Name(squad, actor) + " patches themself up");
        else
            Think(Name(squad, actor) + " patches up " + Name(squad, subject));
    }
}

// ---------------------------------------------------------------------------

float RetreatThreshold(const Doctrine::Traits& t)
{
    // Careful (caution 1) pulls out once a fifth of the squad is down; a
    // reckless squad (caution 0) holds until two thirds are. High aggression
    // pushes it later still.
    float th = 0.60f - 0.45f * t.caution + 0.2f * (t.aggression - 0.5f);
    if (th < 0.15f) th = 0.15f;
    if (th > 0.9f)  th = 0.9f;
    return th;
}

Decision Decide(const SquadView& v, const Doctrine::Traits& t)
{
    Decision d;
    int alive = 0, down = 0, standing = 0;
    bool combat = false;
    for (int i = 0; i < v.n; ++i)
    {
        const MemberView& m = v.m[i];
        if (m.dead) continue;
        ++alive;
        if (m.down) ++down; else { ++standing; if (m.inCombat) combat = true; }
    }
    if (!alive || !standing) return d;     // nobody left to act

    if (combat)
    {
        // 1. Pull out when the fight has turned.
        const float downFrac = (float)down / (float)alive;
        if (down > 0 && downFrac >= RetreatThreshold(t))
        {
            d.act = ACT_RETREAT;
            return d;
        }
        // 2. A loyal squad goes back for its own mid-fight, if someone is free.
        if (t.loyalty >= 0.75f)
        {
            const int patient = WorstDowned(v, true);
            if (patient >= 0)
            {
                const int helper = PickHelper(v, patient, false);
                if (helper >= 0) { d.act = ACT_RESCUE; d.actor = helper; d.subject = patient; return d; }
            }
        }
        return d;                          // otherwise: keep fighting
    }

    // 3. Quiet: treat the downed first, then the wounded.
    int patient = WorstDowned(v, true);
    if (patient < 0) patient = WorstWounded(v);
    if (patient >= 0)
    {
        int helper = PickHelper(v, patient, true);
        if (helper < 0 && !v.m[patient].down) helper = patient;   // treat yourself
        if (helper >= 0) { d.act = ACT_PATCH_UP; d.actor = helper; d.subject = patient; }
    }
    return d;
}

void Tick(ActivePlatoon* squad)
{
    if (!squad) return;
    const SquadView v = Sense(squad);
    const Doctrine::Traits& t = Doctrine::Current();

    bool combat = false;
    for (int i = 0; i < v.n; ++i) if (v.m[i].inCombat) combat = true;
    if (combat) { Ogre::Vector3 ignored; EnemyCentre(squad, v, ignored); }   // notes who we're fighting
    if (g_wasInCombat && !combat)
    {
        Think(g_retreating ? "Broke contact. Regrouping" : "Fight's over");
        if (g_retreating) { Chronicle::Record(Chronicle::FIGHT_LOST, "Lost a fight and got away"); Fate::LostTo(g_lastFoeFaction); }
        else Chronicle::Record(Chronicle::FIGHT_WON, "Came out of a fight on top");
    }
    if (!combat) g_retreating = false;
    g_wasInCombat = combat;

    const DWORD now = GetTickCount();
    {
        bool anyDown = false;
        for (int i = 0; i < v.n; ++i) if (v.m[i].down && !v.m[i].dead) anyDown = true;
        g_busy = combat || anyDown
              || (long)(g_retreatUntil - now) > 0
              || (g_lastIssueAt && now - g_lastIssueAt < BUSY_AFTER_ISSUE_MS);
    }

    const Decision d = Decide(v, t);
    if (d.act == ACT_NONE) return;

    if (d.act == ACT_PATCH_UP && (long)(g_retreatUntil - now) > 0) return;   // still running
    if (d.act == g_prevAct && d.actor == g_prevActor && d.subject == g_prevSubject
        && now - g_prevAt < REPEAT_MS)
        return;
    g_prevAct = d.act; g_prevActor = d.actor; g_prevSubject = d.subject; g_prevAt = now;

    switch (d.act)
    {
    case ACT_RETREAT:  if (!Activities::On(Activities::RETREAT)) return;
                       IssueRetreat(squad, v, t); g_retreating = true; g_retreatUntil = now + RETREAT_COMMIT_MS; break;
    case ACT_RESCUE:   if (!Activities::On(Activities::MEDIC)) return;
                       IssueFirstAid(squad, d.actor, d.subject, true); break;
    case ACT_PATCH_UP: if (!Activities::On(Activities::MEDIC)) return;
                       IssueFirstAid(squad, d.actor, d.subject, false); break;
    default: return;
    }
    g_last = d;
    ++g_issued;
    g_lastIssueAt = now;
    g_busy = true;
}

std::string Thoughts()
{
    std::string s;
    for (size_t i = 0; i < g_thoughts.size(); ++i)
    {
        if (i) s += "\n";
        s += g_thoughts[i];
    }
    return s.empty() ? std::string("Watching...") : s;
}

const Decision& LastIssued()  { return g_last; }
bool Busy() { return g_busy; }
bool Retreating() { return g_retreating; }
void Narrate(const std::string& line) { Think(line); }
unsigned        IssuedCount() { return g_issued; }

void ForceRetreat(ActivePlatoon* squad)
{
    if (!squad) return;
    IssueRetreat(squad, Sense(squad), Doctrine::Current());
    g_retreating = true;
    g_busy = true;
    g_retreatUntil = GetTickCount() + RETREAT_COMMIT_MS;
}

// ---------------------------------------------------------------------------
// Unit tests: Decide() on made-up squads. Run by the self-test.
// ---------------------------------------------------------------------------

namespace
{
    SquadView MakeSquad(int n)
    {
        SquadView v; v.n = n;
        return v;
    }
    struct Case { const char* name; bool ok; };
}

int UnitTests(std::string& report)
{
    const Doctrine::Traits careful  = Doctrine::GetPreset(Doctrine::PRESET_CAREFUL);
    const Doctrine::Traits reckless = Doctrine::GetPreset(Doctrine::PRESET_RECKLESS);
    Doctrine::Traits loyal = Doctrine::GetPreset(Doctrine::PRESET_BALANCED);
    loyal.loyalty = 0.9f;
    Doctrine::Traits disloyal = loyal; disloyal.loyalty = 0.1f;

    Case cases[24]; int nc = 0;

    // Quiet, everyone fine: do nothing.
    { SquadView v = MakeSquad(5);
      cases[nc].name = "healthy squad, no fight -> nothing";
      cases[nc++].ok = Decide(v, careful).act == ACT_NONE; }

    // 1 of 5 down in a fight: careful retreats, reckless keeps fighting.
    { SquadView v = MakeSquad(5);
      v.m[0].down = true; v.m[1].inCombat = true; v.m[2].inCombat = true;
      cases[nc].name = "1/5 down in a fight: careful retreats";
      cases[nc++].ok = Decide(v, careful).act == ACT_RETREAT;
      Decision r = Decide(v, reckless);
      cases[nc].name = "1/5 down in a fight: reckless keeps fighting";
      cases[nc++].ok = r.act != ACT_RETREAT; }

    // 4 of 5 down: even reckless runs.
    { SquadView v = MakeSquad(5);
      for (int i = 0; i < 4; ++i) v.m[i].down = true;
      v.m[4].inCombat = true;
      cases[nc].name = "4/5 down: reckless retreats too";
      cases[nc++].ok = Decide(v, reckless).act == ACT_RETREAT; }

    // Loyal squad mid-fight with a free member rescues; disloyal doesn't.
    { SquadView v = MakeSquad(5);
      v.m[3].down = true; v.m[3].blood01 = 0.3f;
      v.m[0].inCombat = true; v.m[1].inCombat = true; // 2 and 4 are free
      Doctrine::Traits l = loyal; l.caution = 0.0f; l.aggression = 1.0f;  // don't retreat
      Decision d = Decide(v, l);
      cases[nc].name = "loyal squad mid-fight: a free member rescues the downed";
      cases[nc++].ok = d.act == ACT_RESCUE && d.subject == 3 && (d.actor == 2 || d.actor == 4);
      Doctrine::Traits dl = disloyal; dl.caution = 0.0f; dl.aggression = 1.0f;
      cases[nc].name = "disloyal squad mid-fight: no rescue";
      cases[nc++].ok = Decide(v, dl).act == ACT_NONE; }

    // After the fight: treat the downed before the merely wounded.
    { SquadView v = MakeSquad(4);
      v.m[1].bleeding = true; v.m[1].blood01 = 0.5f;
      v.m[2].down = true; v.m[2].blood01 = 0.7f;
      Decision d = Decide(v, careful);
      cases[nc].name = "after a fight: downed member treated first";
      cases[nc++].ok = d.act == ACT_PATCH_UP && d.subject == 2 && d.actor != 2; }

    // Alone and bleeding: treat yourself.
    { SquadView v = MakeSquad(1);
      v.m[0].bleeding = true; v.m[0].blood01 = 0.4f;
      Decision d = Decide(v, careful);
      cases[nc].name = "solo and bleeding: treats themself";
      cases[nc++].ok = d.act == ACT_PATCH_UP && d.actor == 0 && d.subject == 0; }

    // Someone was just treated: don't send help again.
    { SquadView v = MakeSquad(3);
      v.m[1].bleeding = true; v.m[1].blood01 = 0.5f; v.m[1].treatedRecently = true;
      cases[nc].name = "recently treated member isn't re-treated";
      cases[nc++].ok = Decide(v, careful).act == ACT_NONE;
      v.m[1].bleeding = false; v.m[1].treatedRecently = false; v.m[1].blood01 = 0.4f;
      cases[nc].name = "low blood but not bleeding: no first aid";
      cases[nc++].ok = Decide(v, careful).act == ACT_NONE; }

    // Everyone down: nothing to do (and no crash).
    { SquadView v = MakeSquad(3);
      for (int i = 0; i < 3; ++i) v.m[i].down = true;
      cases[nc].name = "whole squad down: no action";
      cases[nc++].ok = Decide(v, careful).act == ACT_NONE; }

    // Dead members don't count toward the retreat fraction or get treated.
    { SquadView v = MakeSquad(3);
      v.m[0].dead = true; v.m[1].inCombat = true;
      cases[nc].name = "dead member ignored: no retreat, no treatment";
      cases[nc++].ok = Decide(v, careful).act == ACT_NONE; }

    // Thresholds are ordered: careful < balanced < reckless.
    { const float a = RetreatThreshold(careful);
      const float b = RetreatThreshold(Doctrine::GetPreset(Doctrine::PRESET_BALANCED));
      const float c = RetreatThreshold(reckless);
      cases[nc].name = "retreat threshold: careful < balanced < reckless";
      cases[nc++].ok = a < b && b < c; }

    int fails = 0;
    report.clear();
    for (int i = 0; i < nc; ++i)
    {
        if (!cases[i].ok) ++fails;
        report += std::string(cases[i].ok ? "  ok   " : "  FAIL ") + cases[i].name + "\n";
    }
    return fails;
}

} // namespace Brain

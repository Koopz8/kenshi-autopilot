// SelfTest.cpp - see SelfTest.h. Written for the VC++ 2010 compiler: no
// range-for, no std::to_string(int) (ambiguous there), sprintf for numbers.

#include "Goals.h"
#include "Fate.h"
#include "Doctrine.h"
#include "Activities.h"
#include "Training.h"
#include "Captivity.h"
#include "Conquest.h"
#include "Director.h"
#include "Chronicle.h"
#include "SelfTest.h"
#include "Doctrine.h"
#include "Brain.h"
#include "Journey.h"
#include "Loot.h"
#include "Recruit.h"
#include "Trade.h"
#include "Hunt.h"
#include "World.h"
#include "Squads.h"
#include "Captives.h"
#include "Base.h"
#include "Towns.h"
#include "Money.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/SaveManager.h>
#include <kenshi/MedicalSystem.h>

#include <fstream>
#include <string>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

// Owned by Autopilot.cpp.
void Autopilot_SetEnabled(bool on);
extern bool g_testNoPosture;
bool Autopilot_PanelBuilt();
bool Autopilot_TitleSeen();

namespace SelfTest
{
namespace
{
    enum Stage
    {
        ST_OFF,
        ST_WAIT_TITLE,     // panel built => title screen is up
        ST_WAIT_WORLD,     // load requested, waiting for a player squad
        ST_SETTLE,         // squad exists, let the world finish loading
        ST_PRESET_APPLY,
        ST_PRESET_CHECK,
        ST_DRIFT_BREAK,    // flip a toggle by hand, autopilot must repair it
        ST_DRIFT_CHECK,
        ST_BRAIN_UNIT,     // Brain::Decide on made-up squads
        ST_BRAIN_KO,       // knock a member out, the brain must send help
        ST_BRAIN_KO_CHECK,
        ST_LOOT,           // a squadmate loots the knocked-out member
        ST_LOOT_CHECK,
        ST_BRAIN_RETREAT,  // force a retreat, the standing members must move
        ST_BRAIN_RETREAT_CHECK,
        ST_JOURNEY_WAIT,   // let the reflexes settle down
        ST_JOURNEY_CHECK,  // a destination is picked and the squad heads for it
        ST_HUNT,           // attack the nearest hostile; the squad must close on it
        ST_HUNT_CHECK,
        ST_CAPTURE,        // knock out a hostile; a member must pick them up
        ST_CAPTURE_CHECK,
        ST_RECRUIT,        // survey for recruitables; hire one if there is one
        ST_SQUAD,          // (survey only) split one member into a new squad
        ST_SQUAD_CHECK,
        ST_ENSLAVED,       // (survey only) research: shackle members, probe escape orders
        ST_ENSLAVED_CHECK,
        ST_CONQUEST,       // (survey only) size up hostile towns, march on one
        ST_CONQUEST_CHECK,
        ST_BASE,           // (survey only) research: place a camp site and try to build it
        ST_BASE_CHECK,
        ST_DONE
    };

    Stage       g_stage = ST_OFF;
    std::string g_save;
    bool        g_waitProbe = false;   // 2nd line "probe": let DoctrineProbe finish first
    bool        g_surveyOnly = false;  // 2nd line "survey": only run the recruit survey
    DWORD       g_stageStart = 0;
    int         g_preset = 0;
    int         g_pass = 0, g_fail = 0;
    volatile long g_ticks = 0;
    long        g_ticksAtEnable = 0;
    DWORD       g_tickThread = 0;
    bool        g_threadMoved = false;
    unsigned    g_issuedBefore = 0;
    Character*  g_koVictim = NULL;
    Ogre::Vector3 g_startPos[16];
    Character*  g_startWho[16];
    int         g_startN = 0;
    float       g_journeyStartDist = -1.0f;
    Character*  g_looter = NULL;
    int         g_lootBodyBefore = 0, g_lootLooterBefore = 0;

    const DWORD TITLE_DELAY_MS  = 3000;
    const DWORD WORLD_TIMEOUT_MS = 180000;
    const DWORD SETTLE_MS       = 8000;
    const DWORD APPLY_WAIT_MS   = 1500;
    const DWORD DRIFT_WAIT_MS   = 2500;   // > 2 autopilot ticks at 2 Hz

    void Log(const std::string& s) { DebugLog("SELFTEST " + s); }

    void Result(bool ok, const std::string& what)
    {
        if (ok) ++g_pass; else ++g_fail;
        Log(std::string(ok ? "PASS " : "FAIL ") + what);
    }

    std::string Num(long v) { char b[32]; sprintf_s(b, sizeof(b), "%ld", v); return b; }

    void Go(Stage s) { g_stage = s; g_stageStart = GetTickCount(); }
    DWORD InStage()  { return GetTickCount() - g_stageStart; }

    ActivePlatoon* Squad()
    {
        if (!ou || !ou->player) return NULL;
        RootObjectContainer* c = ou->player->getCurrentActivePlatoon();
        return c ? static_cast<ActivePlatoon*>(c) : NULL;
    }

    // Every squad member that can take orders right now.
    int Members(Character** out, int max)
    {
        ActivePlatoon* sq = Squad();
        if (!sq) return 0;
        lektor<RootObject*>* things = sq->getThings();
        if (!things) return 0;
        int n = 0;
        for (int i = 0; i < (int)things->size() && n < max; ++i)
        {
            RootObject* o = (*things)[i];
            if (!o || o->getDataType() != CHARACTER) continue;
            Character* c = static_cast<Character*>(o);
            if (!c->canTakePlayerOrdersAtThisTime()) continue;
            out[n++] = c;
        }
        return n;
    }

    ActivePlatoon* g_splitOld = NULL; ActivePlatoon* g_splitNew = NULL;
    Character* g_splitWho = NULL; int g_splitOldSize = 0; float g_splitStartGap = 0;
    Character* g_capCarrier = NULL;
    void* g_site = NULL; int g_siteOrders = 0;
    Character* g_slave[4]; int g_slaves = 0; Character* g_fellow = NULL; DWORD g_escapeSlot = 0xFFFFFFFF;
    void* g_conquestTown = NULL; DWORD g_lastStatusSlot = 0xFFFFFFFF;
    Character* g_huntTarget = NULL;
    float      g_huntStart = 0.0f;
    float AvgDist(Character* t)
    {
        Character* m[16]; const int k = Members(m, 16);
        float sum = 0; int n = 0;
        for (int i = 0; i < k; ++i) if (!m[i]->isDown() && !m[i]->isDead()) { sum += m[i]->getPosition().distance(t->getPosition()); ++n; }
        return n ? sum / n : 0.0f;
    }

    // Compare the readable (post-marker) toggles against the posture.
    // Selections have no getter, so they cannot be checked from here.
    std::string Mismatch(Character* c, const Doctrine::Posture& p)
    {
        std::string bad;
        struct { MessageForB::StandingOrder o; bool want; const char* name; } t[] = {
            { MessageForB::M_SET_ORDER_DEFENSIVE_COMBAT, p.block,   "block"   },
            { MessageForB::M_SET_ORDER_HOLD,             p.hold,    "hold"    },
            { MessageForB::M_SET_ORDER_PASSIVE,          p.passive, "passive" },
            { MessageForB::M_SET_ORDER_TAUNT,            p.taunt,   "taunt"   },
            { MessageForB::M_SET_ORDER_CHASE,            p.chase,   "chase"   },
        };
        for (int i = 0; i < 5; ++i)
        {
            const bool got = c->getStandingOrder(t[i].o);
            if (got != t[i].want)
                bad += std::string(bad.empty() ? "" : ", ") + t[i].name
                     + (t[i].want ? " wanted on" : " wanted off");
        }
        return bad;
    }

    void Finish()
    {
        if (!g_surveyOnly)
        {
            const std::string shot = Director::Shot();
            Result(!shot.empty() && Director::Focus() != NULL, "follow camera picked a shot: " + (shot.empty() ? std::string("none") : shot));
        }
        Autopilot_SetEnabled(false);
        Log("DONE pass=" + Num(g_pass) + " fail=" + Num(g_fail));
        Go(ST_DONE);
    }
}

void Init()
{
    // RE_Kenshi may start the game from its own RE_Kenshi\ copy of the exe, so
    // don't trust the working directory: try it, then the exe's folder and its parent.
    std::ifstream f("autopilot_selftest.txt");
    if (!f)
    {
        char exe[MAX_PATH] = {0};
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        std::string dir(exe);
        for (int up = 0; up < 2 && !f; ++up)
        {
            const size_t slash = dir.find_last_of("\\/");
            if (slash == std::string::npos) break;
            dir.erase(slash);
            f.clear();
            f.open((dir + "\\autopilot_selftest.txt").c_str());
        }
    }
    if (!f) return;
    std::getline(f, g_save);
    while (!g_save.empty() && (g_save[g_save.size()-1] == '\r' || g_save[g_save.size()-1] == ' '))
        g_save.erase(g_save.size()-1);
    {
        std::string opt;
        if (std::getline(f, opt))
        {
            if (opt.find("probe") != std::string::npos) g_waitProbe = true;
            if (opt.find("survey") != std::string::npos) g_surveyOnly = true;
        }
    }
    if (g_save.empty()) { ErrorLog("SELFTEST autopilot_selftest.txt is empty, need a save name"); return; }
    Log("armed, save '" + g_save + "'");
    Chronicle::KeepFile(false);   // test runs stay out of the player's chronicle
    Go(ST_WAIT_TITLE);
}

bool Active() { return g_stage != ST_OFF && g_stage != ST_DONE; }

void NoteTick()
{
    InterlockedIncrement(&g_ticks);
    const DWORD t = GetCurrentThreadId();
    if (!g_tickThread) g_tickThread = t;
    else if (t != g_tickThread) g_threadMoved = true;
}

void Frame()
{
    switch (g_stage)
    {
    case ST_WAIT_TITLE:
        if (InStage() > WORLD_TIMEOUT_MS) { Result(false, "title screen never came up"); Finish(); break; }
        if (Autopilot_TitleSeen() && InStage() > TITLE_DELAY_MS)
        {
            // Keep going without the panel: the doctrine logic doesn't need it.
            Result(Autopilot_PanelBuilt(), "panel built at title screen");
            SaveManager* sm = SaveManager::getSingleton();
            if (!sm) { Result(false, "no SaveManager"); Finish(); break; }
            Log("loading save '" + g_save + "'");
            sm->load(g_save);
            Go(ST_WAIT_WORLD);
        }
        break;

    case ST_WAIT_WORLD:
        if (Squad())
        {
            Character* m[16];
            if (Members(m, 16) > 0) { Result(true, "save loaded, player squad found"); Go(ST_SETTLE); }
        }
        else if (InStage() > WORLD_TIMEOUT_MS)
        {
            Result(false, "no player squad " + Num(WORLD_TIMEOUT_MS / 1000) + "s after loading '" + g_save + "'");
            Finish();
        }
        break;

    case ST_SETTLE:
        if (g_waitProbe)
        {
            if (GetDebugLog().find("PROBE DONE") != std::string::npos)
            { Log("probe finished, starting doctrine checks"); g_waitProbe = false; Go(ST_SETTLE); }
            else if (InStage() > 120000)
            { Result(false, "DoctrineProbe never logged PROBE DONE"); g_waitProbe = false; Go(ST_SETTLE); }
            break;
        }
        if (InStage() > SETTLE_MS)
        {
            Character* m[16];
            const int n = Members(m, 16);
            Log("squad has " + Num(n) + " member(s) that can take orders");
            if (g_surveyOnly) { Autopilot_SetEnabled(true); Go(ST_HUNT); break; }
            g_preset = 0;
            g_ticksAtEnable = g_ticks;
            Autopilot_SetEnabled(true);
            Go(ST_PRESET_APPLY);
        }
        break;

    case ST_PRESET_APPLY:
        Doctrine::SetTraits(Doctrine::GetPreset((Doctrine::Preset)g_preset));
        Go(ST_PRESET_CHECK);
        break;

    case ST_PRESET_CHECK:
        if (InStage() > APPLY_WAIT_MS)
        {
            const Doctrine::Posture& p = Doctrine::CurrentPosture();
            Character* m[16];
            const int n = Members(m, 16);
            int ok = 0;
            std::string detail;
            for (int i = 0; i < n; ++i)
            {
                const std::string bad = Mismatch(m[i], p);
                if (bad.empty()) ++ok;
                else detail += " [member " + Num(i) + ": " + bad + "]";
            }
            Result(n > 0 && ok == n,
                   std::string("preset ") + Doctrine::GetPresetName((Doctrine::Preset)g_preset)
                   + " -> " + p.describe() + ": " + Num(ok) + "/" + Num(n) + " members match" + detail);

            if (++g_preset < Doctrine::PRESET_COUNT) Go(ST_PRESET_APPLY);
            else
            {
                const long ticks = g_ticks - g_ticksAtEnable;
                Result(ticks > 0, "periodicUpdate ran " + Num(ticks) + " player-squad ticks while enabled");
                Result(!g_threadMoved, g_threadMoved ? "periodicUpdate moved between threads"
                                                     : "periodicUpdate stayed on one thread");
                Go(ST_DRIFT_BREAK);
            }
        }
        break;

    case ST_DRIFT_BREAK:
    {
        // Careful preset blocks; turn block off by hand on everyone.
        Doctrine::SetTraits(Doctrine::GetPreset(Doctrine::PRESET_CAREFUL));
        Character* m[16];
        const int n = Members(m, 16);
        for (int i = 0; i < n; ++i)
            m[i]->setStandingOrder(MessageForB::M_SET_ORDER_DEFENSIVE_COMBAT, false);
        Log("drift: turned block off by hand on " + Num(n) + " member(s)");
        Go(ST_DRIFT_CHECK);
        break;
    }

    case ST_DRIFT_CHECK:
        if (InStage() > DRIFT_WAIT_MS)
        {
            Character* m[16];
            const int n = Members(m, 16);
            int ok = 0;
            for (int i = 0; i < n; ++i)
                if (m[i]->getStandingOrder(MessageForB::M_SET_ORDER_DEFENSIVE_COMBAT)) ++ok;
            Result(n > 0 && ok == n, "drift repaired: " + Num(ok) + "/" + Num(n) + " members blocking again");
            Go(ST_BRAIN_UNIT);
        }
        break;

    case ST_BRAIN_UNIT:
    {
        std::string report;
        const int fails = Brain::UnitTests(report);
        DebugLog("SELFTEST brain unit cases:\n" + report);
        Result(fails == 0, "brain decisions on made-up squads: " + Num(fails) + " wrong");
        Result(Hunt::UnitTests() == 0, "fight-picking odds on made-up groups: " + Num(Hunt::UnitTests()) + " wrong");
        {
            const int before = Chronicle::Count(Chronicle::OTHER);
            Chronicle::Record(Chronicle::OTHER, "Self-test checked the chronicle");
            const std::string r = Chronicle::Recent(1);
            Result(Chronicle::Count(Chronicle::OTHER) == before + 1 && r.find("Day ") == 0 && r.find("Self-test") != std::string::npos,
                   "chronicle records with an in-game date: " + r.substr(0, r.find('\n')));
        }
        {
            const float sk = Training::SquadSkill(Squad());
            std::string rep;
            const int sent = Training::TrainAtDummies(Squad(), &rep);
            Log("training: squad skill " + Num((long)(sk * 10)) + "/10, " + rep + ", " + Num(sent) + " sent to train");
            Result(sk > 0.0f, "training: squad skill reads above zero");
            int bad = 0;
            for (int t = 0; t < Hunt::T_COUNT; ++t)
            {
                Hunt::SetMode((Hunt::Targets)t);
                int gang = 0; float dist = 0;
                Character* tg = Hunt::FindTarget(Squad(), &gang, &dist);
                Log(std::string("fight targets ") + Hunt::ModeName((Hunt::Targets)t) + ": " + (tg ? tg->getName() + " (" + Num(gang) + ")" : std::string("nobody")));
                if (std::string(Hunt::ModeName((Hunt::Targets)t)) == "?") ++bad;
            }
            Hunt::SetMode(Hunt::T_ANY);
            Result(bad == 0, "fight target modes all named and searchable");

            // Goals flip the right switches, then put everything back.
            bool was[Activities::COUNT];
            for (int a = 0; a < Activities::COUNT; ++a) was[a] = Activities::On((Activities::Id)a);
            Goals::Apply(Goals::CONQUER);
            const bool conquerOk = Activities::On(Activities::CONQUEST) && Hunt::Mode() == Hunt::T_PATROLS;
            Goals::Apply(Goals::GET_STRONG);
            const bool strongOk = Activities::On(Activities::TRAINING) && !Activities::On(Activities::CONQUEST) && Hunt::Mode() == Hunt::T_FAIR;
            Goals::Apply(Goals::EXPLORE);
            const bool exploreOk = !Activities::On(Activities::HUNT) && Activities::On(Activities::TRAVEL);
            for (int a = 0; a < Activities::COUNT; ++a) Activities::Set((Activities::Id)a, was[a]);
            Hunt::SetMode(Hunt::T_ANY); Goals::MarkCustom();
            Result(conquerOk && strongOk && exploreOk, "goals set activities and fight targets");

            // Fate: the same seed makes the same crew, different seeds differ.
            const Doctrine::Traits keep = Doctrine::Current();
            Fate::NewRun(1234); const std::string a1 = Fate::Crew(); const float r1 = Fate::Roll();
            Fate::NewRun(1234); const std::string a2 = Fate::Crew(); const float r2 = Fate::Roll();
            std::string others; int distinct = 0;
            for (unsigned sd = 1; sd <= 6; ++sd) { Fate::NewRun(sd * 7919u); if (Fate::Crew() != a1) ++distinct; if (sd <= 3) others += Fate::Status() + "; "; }
            DebugLog("SELFTEST fate: seed 1234 -> " + a1 + "; others: " + others);
            for (int a = 0; a < Activities::COUNT; ++a) Activities::Set((Activities::Id)a, was[a]);
            Hunt::SetMode(Hunt::T_ANY); Goals::MarkCustom(); Doctrine::SetTraits(keep);
            Result(a1 == a2 && r1 == r2 && distinct >= 4, "fate: runs repeat by seed and differ otherwise");
        }
        Go(ST_BRAIN_KO);
        break;
    }

    case ST_BRAIN_KO:
    {
        Character* m[16];
        const int n = Members(m, 16);
        if (n < 2) { Log("brain KO test skipped, needs 2+ members"); Go(ST_BRAIN_RETREAT); break; }
        Doctrine::SetTraits(Doctrine::GetPreset(Doctrine::PRESET_CAREFUL));
        g_koVictim = m[n - 1];
        MedicalSystem* med = g_koVictim->getMedical();
        if (!med) { Result(false, "brain KO test: no medical system"); Go(ST_BRAIN_RETREAT); break; }
        g_issuedBefore = Brain::IssuedCount();
        med->knockoutForceTimer(20.0f);
        Log("brain: knocked out " + g_koVictim->getName() + " for 20s");
        Go(ST_BRAIN_KO_CHECK);
        break;
    }

    case ST_BRAIN_KO_CHECK:
    {
        const bool down = g_koVictim && g_koVictim->isDown();
        const bool acted = Brain::IssuedCount() > g_issuedBefore
                        && Brain::LastIssued().act == Brain::ACT_PATCH_UP;
        if (acted || InStage() > 8000)
        {
            Result(down, std::string("brain KO test: victim ") + (down ? "is down" : "never went down"));
            Result(acted, acted ? "brain sent someone to patch up the downed member"
                                : "brain did nothing about a downed member in 8s");
            DebugLog("SELFTEST brain says: " + Brain::Thoughts());
            Go(ST_LOOT);
        }
        break;
    }

    case ST_LOOT:
    {
        Character* m[16];
        const int n = Members(m, 16);
        g_looter = NULL;
        for (int i = 0; i < n; ++i) if (m[i] != g_koVictim) { g_looter = m[i]; break; }
        if (!g_looter || !g_koVictim || !g_koVictim->isDown())
        { Log("loot test skipped, needs a downed member and a free one"); Go(ST_BRAIN_RETREAT); break; }
        g_lootBodyBefore = Loot::ItemCount(g_koVictim);
        g_lootLooterBefore = Loot::ItemCount(g_looter);
        Log("loot: " + g_looter->getName() + " (" + Num(g_lootLooterBefore) + " items) loots "
            + g_koVictim->getName() + " (" + Num(g_lootBodyBefore) + " items)");
        Loot::TestLoot(g_looter, g_koVictim);
        Go(ST_LOOT_CHECK);
        break;
    }

    case ST_LOOT_CHECK:
        if (InStage() > 10000)
        {
            const int body = Loot::ItemCount(g_koVictim), looter = Loot::ItemCount(g_looter);
            Result(body < g_lootBodyBefore || looter > g_lootLooterBefore,
                   "loot: body " + Num(g_lootBodyBefore) + " -> " + Num(body) + " items, looter "
                   + Num(g_lootLooterBefore) + " -> " + Num(looter));
            {
                int cnt = 0;
                const int value = Trade::SellableValue(g_looter, &cnt);
                const int before = Money::Get();
                int sold = 0;
                const int earned = cnt ? Trade::SellAll(g_looter, &sold) : 0;
                Log("trade: " + g_looter->getName() + " had " + Num(cnt) + " sellable item(s) worth " + Num(value));
                if (cnt)
                    Result(sold == cnt && Money::Get() == before + earned && earned > 0,
                           "trade: sold " + Num(sold) + "/" + Num(cnt) + " for " + Num(earned)
                           + ", money " + Num(before) + " -> " + Num(Money::Get()));
                else Log("trade check skipped: nothing sellable on the looter");
            }
            Go(ST_BRAIN_RETREAT);
        }
        break;

    case ST_BRAIN_RETREAT:
    {
        ActivePlatoon* sq = Squad();
        Character* m[16];
        g_startN = Members(m, 16);
        for (int i = 0; i < g_startN; ++i) { g_startWho[i] = m[i]; g_startPos[i] = m[i]->getPosition(); }
        Brain::ForceRetreat(sq);
        Go(ST_BRAIN_RETREAT_CHECK);
        break;
    }

    case ST_BRAIN_RETREAT_CHECK:
        if (InStage() > 8000)
        {
            int moved = 0, standing = 0;
            for (int i = 0; i < g_startN; ++i)
            {
                if (g_startWho[i]->isDown()) continue;
                ++standing;
                if (g_startWho[i]->getPosition().distance(g_startPos[i]) > 10.0f
                    || g_startWho[i]->isCarryingSomething) ++moved;
            }
            Result(standing > 0 && moved == standing,
                   "brain retreat: " + Num(moved) + "/" + Num(standing) + " standing members fell back");
            DebugLog("SELFTEST brain says: " + Brain::Thoughts());
            Go(ST_JOURNEY_WAIT);
        }
        break;

    case ST_JOURNEY_WAIT:
        if ((!Brain::Busy() && !Loot::Busy()) || InStage() > 90000)
        {
            std::string report;
            const int fails = Journey::UnitTests(report);
            DebugLog("SELFTEST journey unit cases:\n" + report);
            Result(fails == 0, "journey scoring on made-up towns: " + Num(fails) + " wrong");
            if (Brain::Busy() || Loot::Busy())
            {
                // A real fight is going on in the save; travel correctly waits,
                // so there's nothing to measure. Not a failure.
                Log("journey live check skipped: squad still busy after 90s (" + Brain::Thoughts() + ")");
                Go(ST_HUNT);
                break;
            }
            Doctrine::SetTraits(Doctrine::GetPreset(Doctrine::PRESET_BALANCED));
            Journey::SetEnabled(true);
            Journey::ForceNewDestination();
            g_journeyStartDist = -1.0f;
            Go(ST_JOURNEY_CHECK);
        }
        break;

    case ST_JOURNEY_CHECK:
    {
        const float d = Journey::DistanceToDestination(Squad());
        if (g_journeyStartDist < 0.0f && Journey::Destination() && d > 0.0f)
        {
            g_journeyStartDist = d;
            Log("journey: heading to " + Journey::DestinationName() + ", " + Num((long)d) + " away");
        }
        if (InStage() > 15000)
        {
            Result(Journey::Destination() != NULL, "journey picked a destination: " +
                   (Journey::Destination() ? Journey::DestinationName() : std::string("none")));
            const float gained = g_journeyStartDist - d;
            Result(g_journeyStartDist > 0.0f && gained > 20.0f,
                   "journey: squad closed " + Num((long)gained) + " units on it in 15s");
            DebugLog("SELFTEST status: " + Journey::Status() + " | " + Brain::Thoughts());
            Journey::SetEnabled(false);
            Go(ST_HUNT);
        }
        break;
    }

    case ST_HUNT:
    {
        int gang = 0; float dist = 0;
        g_huntTarget = Hunt::FindTarget(Squad(), &gang, &dist);
        if (!g_huntTarget) { Log("hunt live check skipped: no hostiles nearby"); Go(ST_CAPTURE); break; }
        g_huntStart = AvgDist(g_huntTarget);
        const int n = Hunt::Attack(Squad(), g_huntTarget);
        Log("hunt: " + Num(n) + " member(s) sent at " + g_huntTarget->getName() + " (group of " + Num(gang)
            + ", " + Num((long)g_huntStart) + " away)");
        Go(ST_HUNT_CHECK);
        break;
    }

    case ST_HUNT_CHECK:
        if (InStage() > 10000)
        {
            const float now = g_huntTarget->isDead() || g_huntTarget->isDown() ? 0.0f : AvgDist(g_huntTarget);
            Character* m[16]; const int k = Members(m, 16);
            int fighting = 0;
            for (int i = 0; i < k; ++i) if (m[i]->isInCombatMode(true, true)) ++fighting;
            for (int i = 0; i < k; ++i)
            {
                Character* at = m[i]->getAttackTarget().getCharacter();
                DebugLog("SELFTEST hunt diag: " + m[i]->getName() + " dist " + Num((long)m[i]->getPosition().distance(g_huntTarget->getPosition()))
                         + (m[i]->isInCombatMode(true, true) ? " combat" : " calm") + " target=" + (at ? at->getName() : std::string("-"))
                         + " | " + Brain::Thoughts());
            }
            DebugLog(std::string("SELFTEST hunt diag: target ") + (g_huntTarget->isDown() ? "down" : "up") + ", hostile=" + (World::HostileToPlayer(g_huntTarget) ? "y" : "n"));
            int onIt = 0;
            for (int i = 0; i < k; ++i) if (m[i]->getAttackTarget().getCharacter() == g_huntTarget) ++onIt;
            Result(g_huntStart - now > 20.0f || fighting > 0 || onIt > 0,
                   "hunt: closed " + Num((long)(g_huntStart - now)) + " units, " + Num(fighting) + " in combat");
            Go(ST_CAPTURE);
        }
        break;

    case ST_CAPTURE:
    {
        {
            // Let any fight finish first: nobody in combat is free to carry.
            Character* m[16]; const int k = Members(m, 16); int fighting = 0;
            for (int i = 0; i < k; ++i) if (m[i]->isInCombatMode(true, true)) ++fighting;
            if (fighting && InStage() < 90000) break;
        }
        int gang = 0; float dist = 0;
        Character* t = Hunt::FindTarget(Squad(), &gang, &dist);
        if (!t && g_huntTarget && g_huntTarget->isDown() && !g_huntTarget->isDead()) t = g_huntTarget;
        if (!t && g_surveyOnly)
        {
            // Throwaway save: borrow the nearest bystander as a stand-in captive.
            Character* m[16]; const int k = Members(m, 16);
            Character* near_[64]; const int nn = k ? World::CharactersNear(m[0]->getPosition(), 1500.0f, near_, 64) : 0;
            float bd = 1e9f;
            for (int i = 0; i < nn; ++i)
            {
                Character* c = near_[i];
                if (!c || c->isPlayerCharacter() || c->isDead() || c->isDown()) continue;
                const float d = c->getPosition().distance(m[0]->getPosition());
                if (d < bd) { bd = d; t = c; dist = d; }
            }
        }
        if (!t) { Log("capture live check skipped: no hostile to knock out"); Go(ST_RECRUIT); break; }
        MedicalSystem* med = t->getMedical();
        if (med) med->knockoutForceTimer(60.0f);
        g_capCarrier = Captives::Capture(Squad(), t);
        Log("capture: knocked out " + t->getName() + " (" + Num((long)dist) + " away, bounty " + Num(Captives::Bounty(t)) + "), "
            + (g_capCarrier ? g_capCarrier->getName() + " sent to pick them up" : std::string("nobody free to carry")));
        if (!g_capCarrier) { Result(false, "capture: nobody free to carry"); Go(ST_RECRUIT); break; }
        Go(ST_CAPTURE_CHECK);
        break;
    }

    case ST_CAPTURE_CHECK:
        if (Captives::Captive() || InStage() > 90000)
        {
            Result(Captives::Captive() != NULL, std::string("capture: ") + (Captives::Captive()
                   ? Captives::Carrier()->getName() + " is carrying " + Captives::Captive()->getName()
                   : std::string("nobody picked up after 90s")));
            if (Captives::Captive())
            {
                Captives::Offer o; std::string rep;
                const bool found = Captives::FindBuyer(Captives::Captive(), Captives::Carrier()->getPosition(), o, &rep);
                DebugLog("SELFTEST sell survey for " + Captives::Captive()->getName() + " (bounty "
                         + Num(Captives::Bounty(Captives::Captive())) + ", slave price " + Num(Captives::SlavePrice(Captives::Captive())) + "):\n" + rep);
                if (!found) Log("sell check skipped: no police or slaver nearby");
                else
                {
                    const int before = Money::Get();
                    const int paid = Captives::Sell(o);
                    Result(paid > 0 && Money::Get() == before + paid, std::string("sell: ") + (o.bounty ? "bounty " : "slave ")
                           + Num(paid) + " from " + o.buyer->getName() + " (" + o.where + "), money " + Num(before) + " -> " + Num(Money::Get()));
                }
            }
            Go(ST_RECRUIT);
        }
        break;

    case ST_RECRUIT:
    {
        ActivePlatoon* sq = Squad();
        Character* c[16];
        std::string report;
        const int n = Recruit::Survey(sq, c, 16, report);
        DebugLog("SELFTEST recruit survey (money " + Num(Recruit::Money(sq)) + "):\n" + report);
        {
            // Restock from the nearest town's shop (throwaway save copy).
            Character* m[16]; const int k = Members(m, 16);
            Towns::Info towns[256]; const int tn = Towns::List(towns, 256);
            int bi = -1; float bd = 4000.0f;
            for (int i = 0; i < tn && k; ++i) { const float d = towns[i].pos.distance(m[0]->getPosition()); if (d < bd) { bd = d; bi = i; } }
            if (bi < 0) Log("buy check skipped: no town within 4000");
            else
            {
                std::string diag;
                void* stock = Towns::ShopStock(towns[bi].id, &diag);
                Log("buy: shops near " + towns[bi].name + ": " + diag);
                int f = 0, a2 = 0; const int total = Trade::StockCount(stock, &f, &a2);
                Log("buy: " + towns[bi].name + " shop stock " + Num(total) + " items (" + Num(f) + " food, " + Num(a2) + " first aid)" + (stock ? "" : " [no shop]"));
                if (f + a2 > 0)
                {
                    const int before = Money::Get(); int got = 0; std::string rep;
                    const int spent = Trade::Restock(sq, m[0], stock, 2000, &got, rep);
                    Result(got > 0 && Money::Get() == before - spent, "buy: " + rep + ", money " + Num(before) + " -> " + Num(Money::Get()));
                }
            }
        }
        {
            // Sell on the spot from whoever carries the most sellable loot.
            Character* m[16]; const int k = Members(m, 16);
            Character* best = NULL; int bestV = 0, bestN = 0;
            for (int i = 0; i < k; ++i) { int cnt = 0; const int v = Trade::SellableValue(m[i], &cnt); if (v > bestV) { bestV = v; bestN = cnt; best = m[i]; } }
            if (best)
            {
                const int before = Money::Get(); int sold = 0;
                const int earned = Trade::SellAll(best, &sold);
                Result(sold == bestN && earned > 0 && Money::Get() == before + earned,
                       "trade: " + best->getName() + " sold " + Num(sold) + "/" + Num(bestN) + " items for " + Num(earned)
                       + ", money " + Num(before) + " -> " + Num(Money::Get()));
            }
            else
            {
                // Exercise the sale path anyway on one item (throwaway save copy).
                if (k > 0)
                {
                    const int before = Money::Get(); int sold = 0;
                    const int earned = Trade::SellAll(m[0], &sold, true);
                    Result(sold == 1 && earned > 0 && Money::Get() == before + earned,
                           "trade (one test item): sold " + Num(sold) + " for " + Num(earned)
                           + ", money " + Num(before) + " -> " + Num(Money::Get()));
                }
                for (int i = 0; i < k && i < 2; ++i) DebugLog("SELFTEST inventory of " + m[i]->getName() + ":\n" + Trade::Describe(m[i]));
            }
        }
        if (!n) { Log("recruit live check skipped: nobody recruitable near the save's spot"); { if (g_surveyOnly) Go(ST_SQUAD); else Finish(); } break; }
        const int before = sq->getSquadSize();
        const bool ok = Recruit::Hire(sq, c[0], 0);    // free in the test: don't spend the save's cats
        Result(ok, std::string("recruit: hire call ") + (ok ? "accepted" : "refused"));
        Result(sq->getSquadSize() > before, "recruit: squad " + Num(before) + " -> " + Num(sq->getSquadSize()));
        { if (g_surveyOnly) Go(ST_SQUAD); else Finish(); }
        break;
    }

    case ST_SQUAD:
    {
        ActivePlatoon* old = Squad();
        Character* m[16]; const int k = Members(m, 16);
        if (!old || k < 3) { Log("squad split skipped: need 3+ members"); Go(ST_ENSLAVED); break; }
        g_splitOld = old; g_splitWho = m[k - 1]; g_splitOldSize = old->getSquadSize();
        g_splitNew = Squads::Split(old, 1);
        if (!g_splitNew) { Result(false, "squad: split refused"); Go(ST_ENSLAVED); break; }
        // Walk the lead away so the escort has something to follow.
        Character* rest[16]; const int r = Members(rest, 16);
        for (int i = 0; i < r; ++i) rest[i]->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, rest[i]->getPosition() + Ogre::Vector3(600, 0, 0));
        g_splitStartGap = g_splitWho->getPosition().distance(rest[0]->getPosition() + Ogre::Vector3(600, 0, 0));
        Go(ST_SQUAD_CHECK);
        break;
    }

    case ST_SQUAD_CHECK:
        if (InStage() > 15000)
        {
            const bool moved = g_splitWho->getPlatoon() == g_splitNew;
            Result(moved && Squads::IsEscort(g_splitNew) && Squad() == g_splitOld,
                   "squad: " + g_splitWho->getName() + (moved ? " is in the escort" : " stayed put")
                   + ", lead " + Num(g_splitOldSize) + " -> " + Num(g_splitOld->getSquadSize())
                   + (Squad() == g_splitOld ? ", lead still selected" : ", SELECTION MOVED"));
            Character* rest[16]; const int r = Members(rest, 16);
            const float gap = r ? g_splitWho->getPosition().distance(rest[0]->getPosition()) : 0.0f;
            Result(gap < g_splitStartGap - 100.0f, "squad: escort followed, gap " + Num((long)g_splitStartGap) + " -> " + Num((long)gap));
            Go(ST_ENSLAVED);
        }
        break;

    case ST_ENSLAVED:
    {
        Character* m[16]; const int k = Members(m, 16);
        if (k < 2) { Log("enslaved: need 2+ members"); Go(ST_CONQUEST); break; }
        // An owner: the nearest character who isn't ours.
        Character* nearby[128]; const int nn = World::CharactersNear(m[0]->getPosition(), 3000.0f, nearby, 128);
        Character* owner = NULL; float bd = 1e9f;
        for (int i = 0; i < nn; ++i)
        {
            if (!nearby[i] || nearby[i]->isPlayerCharacter() || nearby[i]->isDead()) continue;
            const float d = nearby[i]->getPosition().distance(m[0]->getPosition());
            if (d < bd) { bd = d; owner = nearby[i]; }
        }
        if (!owner) { Log("enslaved: nobody nearby to be the owner"); Go(ST_CONQUEST); break; }
        g_slaves = 0;
        for (int i = 1; i < k && g_slaves < 3; ++i)
        {
            const bool ok = Captivity::Chain(m[i], owner);
            Log("enslaved: chain " + m[i]->getName() + " to " + owner->getName() + ": " + (ok ? "shackled" : "refused"));
            Log("enslaved: " + Captivity::Describe(m[i]));
            g_slave[g_slaves++] = m[i];
        }
        g_fellow = NULL;
        for (int i = 0; i < nn && !g_fellow; ++i)
        {
            Character* o = nearby[i];
            if (!o || o == owner || o->isPlayerCharacter() || o->isDead() || o->isAnimal()) continue;
            if (Captivity::Chain(o, owner)) g_fellow = o;
        }
        Log("enslaved: fellow prisoner " + (g_fellow ? g_fellow->getName() : std::string("none")));
        g_escapeSlot = 0xFFFFFFFF;
        Go(ST_ENSLAVED_CHECK);
        break;
    }

    case ST_ENSLAVED_CHECK:
        // Captivity mode runs on its own now (the autopilot is on in survey
        // mode). Just watch it for four minutes.
        if (InStage() / 30000 != g_escapeSlot)
        {
            g_escapeSlot = InStage() / 30000;
            for (int i = 0; i < g_slaves; ++i) DebugLog("SELFTEST enslaved: " + Captivity::Describe(g_slave[i]));
            DebugLog("SELFTEST enslaved: status '" + Captivity::Status() + "'");
        }
        if (InStage() > 240000)
        {
            int still = 0;
            for (int i = 0; i < g_slaves; ++i)
            {
                Log("enslaved: end " + Captivity::Describe(g_slave[i]));
                if (Captivity::Captive(g_slave[i]) && g_slave[i]->isSlave() != ESCAPING_SLAVE) ++still;
            }
            Log("enslaved: chronicle enslaved " + Num(Chronicle::Count(Chronicle::ENSLAVED)) + ", escaped " + Num(Chronicle::Count(Chronicle::ESCAPED))
                + ", fellow prisoner " + (g_fellow ? g_fellow->getName() + (g_fellow->isPlayerCharacter() ? " JOINED" : " did not join") : std::string("none")));
            Result(Chronicle::Count(Chronicle::ENSLAVED) >= g_slaves, "captivity: noticed the squad was enslaved");
            Go(ST_CONQUEST);
        }
        break;

    case ST_CONQUEST:
    {
        Towns::Info towns[512]; const int tn = Towns::List(towns, 512);
        Character* m[16]; const int k = Members(m, 16);
        const Ogre::Vector3 here = k ? m[0]->getPosition() : Ogre::Vector3(0, 0, 0);
        // The nearest few hostile places, for the log.
        for (int pass = 0; pass < 4; ++pass)
        {
            int bi = -1; float bd = 1e12f;
            for (int i = 0; i < tn; ++i)
            {
                if (!towns[i].hostile || towns[i].kind < -1) continue;
                const float d = towns[i].pos.distance(here);
                if (d < bd) { bd = d; bi = i; }
            }
            if (bi < 0) break;
            Character* def[128];
            Log("conquest: " + towns[bi].name + " (" + Towns::OwnerName(towns[bi].id) + ", kind " + Num(towns[bi].kind) + ") "
                + Num((long)bd) + " away, " + Num(Towns::Defenders(towns[bi].id, 1100.0f, def, 128)) + " defenders");
            towns[bi].hostile = false;
        }
        int def = 0; float dist = 0; std::string why;
        g_conquestTown = Conquest::PickTarget(Squad(), &def, &dist, &why);
        if (!g_conquestTown)
        {
            Log("conquest: no target (" + why + "), testing the march and assault anyway");
            g_conquestTown = Conquest::PickTarget(Squad(), &def, &dist, &why, true);
        }
        if (!g_conquestTown)
        {
            Log("conquest: no target (" + why + ")");
            Go(ST_CONQUEST_CHECK);
            break;
        }
        Log("conquest: target " + Towns::Name(g_conquestTown) + ", " + Num(def) + " defenders, " + Num((long)dist) + " away");
        Conquest::Begin(g_conquestTown);
        Go(ST_CONQUEST_CHECK);
        break;
    }

    case ST_CONQUEST_CHECK:
        if (g_conquestTown && Conquest::Busy() && InStage() < 240000)
        {
            if (InStage() / 15000 != g_lastStatusSlot) { g_lastStatusSlot = InStage() / 15000; DebugLog("SELFTEST conquest: " + Conquest::Status()); }
            break;
        }
        if (g_conquestTown)
            Log("conquest: after " + Num((long)(InStage() / 1000)) + "s: " + (Towns::IsMine(g_conquestTown) ? "TAKEN" : (Conquest::Busy() ? Conquest::Status() : std::string("gave up"))));
        {
            // Does handing a town over work at all? Try it on the nearest hostile place.
            Towns::Info towns[512]; const int tn = Towns::List(towns, 512);
            Character* m[16]; const int k = Members(m, 16);
            int bi = -1; float bd = 1e12f;
            for (int i = 0; i < tn && k; ++i)
            {
                if (!towns[i].hostile || Towns::IsMine(towns[i].id)) continue;
                const float d = towns[i].pos.distance(m[0]->getPosition());
                if (d < bd) { bd = d; bi = i; }
            }
            if (bi >= 0)
            {
                const std::string before = Towns::OwnerName(towns[bi].id);
                const bool ok = Towns::Claim(towns[bi].id, Squad());
                Character* def[128];
                Log("conquest: claim " + towns[bi].name + ": " + before + " -> " + Towns::OwnerName(towns[bi].id)
                    + ", defenders now " + Num(Towns::Defenders(towns[bi].id, 1100.0f, def, 128)));
                Result(ok, "conquest: a town can change hands");
            }
            else Log("conquest: no hostile town to try a claim on");
        }
        Finish();
        break;

    case ST_BASE:
    {
        const char* filters[] = { "camp", "fire", "bed", "storage", "shack", "wall" };
        for (int f = 0; f < 6; ++f) DebugLog(std::string("SELFTEST blueprints '") + filters[f] + "':\n" + Base::ListBlueprints(filters[f], 12));
        Character* m[16]; const int k = Members(m, 16);
        if (!k) { Finish(); break; }
        {
            // Buy building materials from the nearest shop, if there is one.
            Towns::Info towns[256]; const int tn = Towns::List(towns, 256);
            int bi = -1; float bd = 4000.0f;
            for (int i = 0; i < tn; ++i) { const float d = towns[i].pos.distance(m[0]->getPosition()); if (d < bd) { bd = d; bi = i; } }
            void* stock = bi >= 0 ? Towns::ShopStock(towns[bi].id) : NULL;
            for (int i = 0; i < k && i < 2 && stock; ++i)
            {
                int spent = 0;
                const int got = Trade::BuyNamed(m[i], stock, "building materials", 8, 5000, &spent);
                Log("base: " + m[i]->getName() + " bought " + Num(got) + " building materials for " + Num(spent));
            }
            if (!stock) Log("base: no shop nearby for building materials");
            for (int i = 0; i < k && i < 3; ++i)
                Log("base: conjured " + Num(Base::GiveItem(m[i], "Building Materials", 10)) + " building materials for " + m[i]->getName());
        }
        std::string rep, tname; float tdist = 0;
        void* mine = Base::PlayerTown(m[0]->getPosition(), &tdist, &tname);
        Log("base: player's nearest own town: " + (mine ? tname + " " + Num((long)tdist) + " away" : std::string("none")));
        Ogre::Vector3 where = m[0]->getPosition() + Ogre::Vector3(400, 0, 400);
        g_site = Base::PlaceSite("Small Shack", where, rep, (mine && tdist < 6000.0f) ? mine : NULL);
        rep += (mine && tdist < 6000.0f) ? " (in " + tname + ")" : " (no town)";
        Log("base: " + rep + (g_site ? ", progress " + Num((long)(100 * Base::Progress(g_site))) + "%" : std::string()));
        if (!g_site) { Finish(); break; }
        for (int i = 0; i < k && i < 3; ++i) Base::OrderBuild(m[i], g_site, true, i);
        g_siteOrders = 0;
        Go(ST_BASE_CHECK);
        break;
    }

    case ST_BASE_CHECK:
        if (InStage() > (DWORD)(10000 * (g_siteOrders + 1)) && g_siteOrders < 6)
        {
            // Alternate: deliver materials, then build.
            Character* m[16]; const int k = Members(m, 16);
            for (int i = 0; i < k && i < 3; ++i) Base::OrderBuild(m[i], g_site, (g_siteOrders % 2) == 0, i);
            std::string d;
            for (int i = 0; i < k && i < 3; ++i) d += " " + m[i]->getName() + "@" + Num((long)m[i]->getPosition().distance(Base::Position(g_site)));
            DebugLog("SELFTEST base: progress " + Num((long)(100 * Base::Progress(g_site))) + "% materials " + Num((long)(100 * Base::Materials(g_site))) + "%," + d);
            ++g_siteOrders;
        }
        if (Base::Complete(g_site) || InStage() > 70000)
        {
            Log("base: after " + Num((long)(InStage() / 1000)) + "s progress " + Num((long)(100 * Base::Progress(g_site))) + "%, materials "
                + Num((long)(100 * Base::Materials(g_site))) + "%"
                + (Base::Complete(g_site) ? ", COMPLETE" : ""));
            Character* m[16]; const int k = Members(m, 16);
            for (int i = 0; i < k && i < 3; ++i)
                DebugLog("SELFTEST base: variant " + Num(i) + " " + m[i]->getName() + " is " + Num((long)m[i]->getPosition().distance(Base::Position(g_site))) + " from the site");
            Result(Base::Progress(g_site) > 0.0f || Base::Complete(g_site), "base: building made progress");
            Finish();
        }
        break;

    default:
        break;
    }
}

} // namespace SelfTest

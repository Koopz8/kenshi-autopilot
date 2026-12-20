// Fate.cpp - see Fate.h. VC++ 2010.

#define BOOST_ALL_NO_LIB
#define BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_SYSTEM_NO_DEPRECATED
#include "Fate.h"
#include "Activities.h"
#include "Chronicle.h"
#include "Doctrine.h"
#include "Goals.h"
#include "Hunt.h"
#include "Money.h"
#include "World.h"

#include <Debug.h>
#include <kenshi/Character.h>

#include <cstdio>
#include <map>
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Fate
{
namespace
{
    unsigned g_seed = 0, g_state = 1;
    std::string g_crew, g_mood, g_rival;
    Faction* g_rivalFaction = NULL;
    std::map<Faction*, int> g_beatings;
    DWORD g_nextWhim = 0, g_moodUntil = 0;
    Doctrine::Traits g_base;             // the run's personality, moods pull away from it
    bool g_running = false;
    int g_lastLosses = 0, g_lastDeaths = 0;

    unsigned Next() { g_state = g_state * 1103515245u + 12345u; return (g_state >> 8) & 0xFFFFFF; }
    float R() { return (float)Next() / (float)0xFFFFFF; }
    int Pick(int n) { return (int)(R() * n) % n; }
    float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

    const char* kAdj[] = { "Rusty", "Hungry", "Grim", "Lucky", "Dusty", "Broken", "Howling", "Bloody", "Silent", "Mad",
                           "Iron", "Starving", "Wandering", "Crooked", "Ashen", "Wild", "Desperate", "Laughing" };
    const char* kNoun[] = { "Vultures", "Dogs", "Saints", "Scavengers", "Blades", "Bonedogs", "Drifters", "Jackals",
                            "Outcasts", "Crabs", "Ronin", "Leeches", "Wolves", "Fools", "Raiders", "Pilgrims", "Rats" };

    struct Archetype { const char* name; float a, c, g, cu, l, im; Goals::Goal goal; };
    const Archetype kArch[] =
    {
        { "bloodthirsty brawlers", 0.85f, 0.15f, 0.40f, 0.40f, 0.50f, 0.60f, Goals::CONQUER },
        { "penny-pinching traders", 0.25f, 0.60f, 0.90f, 0.40f, 0.50f, 0.40f, Goals::GET_RICH },
        { "restless wanderers",    0.40f, 0.40f, 0.40f, 0.95f, 0.50f, 0.70f, Goals::EXPLORE },
        { "hard-training zealots", 0.60f, 0.40f, 0.20f, 0.30f, 0.80f, 0.40f, Goals::GET_STRONG },
        { "cowardly opportunists", 0.20f, 0.90f, 0.70f, 0.50f, 0.20f, 0.50f, Goals::GET_RICH },
        { "loyal mercenaries",     0.55f, 0.45f, 0.60f, 0.40f, 0.95f, 0.30f, Goals::GET_STRONG },
        { "unhinged madmen",       0.90f, 0.05f, 0.50f, 0.80f, 0.30f, 1.00f, Goals::CONQUER },
    };
    const int ARCH_N = sizeof(kArch) / sizeof(kArch[0]);
    int g_arch = 0;

    std::string Num(int n) { char b[16]; sprintf_s(b, sizeof(b), "%d", n); return b; }

    void WriteRunFile()
    {
        FILE* f = NULL;
        if (fopen_s(&f, "autopilot_run.txt", "w") != 0 || !f) return;
        fprintf(f, "seed=%u\ncrew=%s\npersonality=%s\ngoal=%s\nmood=%s\nrival=%s\ncats=%d\n",
                g_seed, g_crew.c_str(), kArch[g_arch].name, Goals::Name(Goals::Current()) + 6,
                g_mood.c_str(), g_rival.c_str(), Money::Get());
        fclose(f);
    }

    void SetMood(const std::string& mood, const Doctrine::Traits& t, DWORD ms, const std::string& why)
    {
        g_mood = mood;
        g_moodUntil = GetTickCount() + ms;
        Doctrine::SetTraits(t);
        Brain::Narrate(why);
        Chronicle::Record(Chronicle::OTHER, why);
        WriteRunFile();
    }

    void SwitchGoal(Goals::Goal g, const std::string& why)
    {
        if (g == Goals::Current()) return;
        Goals::Apply(g);
        Brain::Narrate(why);
        WriteRunFile();
    }

    // One whim, weighted by the run's personality.
    void Whim()
    {
        const Doctrine::Traits& b = g_base;
        Doctrine::Traits t = b;
        const float pick = R();
        if (pick < 0.20f)
        {
            t.aggression = Clamp01(b.aggression + 0.35f); t.caution = Clamp01(b.caution - 0.25f);
            SetMood("Bloodthirsty", t, 4 * 60000, g_crew + " are spoiling for a fight");
        }
        else if (pick < 0.35f)
        {
            t.caution = Clamp01(b.caution + 0.35f); t.aggression = Clamp01(b.aggression - 0.25f);
            SetMood("Jumpy", t, 4 * 60000, "Bad feeling. " + g_crew + " keep their heads down");
        }
        else if (pick < 0.50f)
        {
            t.greed = Clamp01(b.greed + 0.4f);
            SetMood("Greedy", t, 5 * 60000, "Gold fever: " + g_crew + " want money, now");
        }
        else if (pick < 0.65f)
        {
            t.curiosity = Clamp01(b.curiosity + 0.4f);
            Activities::Set(Activities::TRAVEL, true);
            SetMood("Restless", t, 6 * 60000, "Itchy feet. " + g_crew + " set off somewhere new");
        }
        else if (pick < 0.80f && g_rivalFaction)
        {
            Hunt::SetMode(Hunt::T_RIVAL);
            t.aggression = Clamp01(b.aggression + 0.25f);
            SetMood("Vengeful", t, 6 * 60000, g_crew + " haven't forgotten " + g_rival + ". Time for payback");
        }
        else
        {
            // A change of plan altogether.
            Goals::Goal g = (Goals::Goal)(1 + Pick(Goals::COUNT - 1));
            SwitchGoal(g, "Change of plan: " + g_crew + " decide to " + std::string(Goals::Name(g) + 6));
        }
    }
}

unsigned Seed() { return g_seed; }
std::string Crew() { return g_crew; }
std::string Mood() { return g_mood; }
std::string Rival() { return g_rival; }
float Roll() { return R(); }

std::string Status()
{
    if (!g_running) return "";
    std::string s = g_crew + " (" + kArch[g_arch].name + ")";
    if (!g_mood.empty()) s += ", " + g_mood;
    if (!g_rival.empty()) s += ", rival " + g_rival;
    return s;
}

void NewRun(unsigned seed)
{
    g_seed = seed ? seed : (GetTickCount() ^ (unsigned)(size_t)&g_seed) * 2654435761u;
    if (!g_seed) g_seed = 1;
    g_state = g_seed;
    for (int i = 0; i < 4; ++i) Next();
    g_crew = std::string("The ") + kAdj[Pick(sizeof(kAdj) / sizeof(kAdj[0]))] + " " + kNoun[Pick(sizeof(kNoun) / sizeof(kNoun[0]))];
    g_arch = Pick(ARCH_N);
    const Archetype& a = kArch[g_arch];
    // The archetype, shaken: no two crews of the same kind are the same.
    Doctrine::Traits t;
    t.aggression    = Clamp01(a.a  + (R() - 0.5f) * 0.3f);
    t.caution       = Clamp01(a.c  + (R() - 0.5f) * 0.3f);
    t.greed         = Clamp01(a.g  + (R() - 0.5f) * 0.3f);
    t.curiosity     = Clamp01(a.cu + (R() - 0.5f) * 0.3f);
    t.loyalty       = Clamp01(a.l  + (R() - 0.5f) * 0.3f);
    t.improvisation = Clamp01(a.im + (R() - 0.5f) * 0.3f);
    g_base = t;
    Doctrine::SetTraits(t);
    g_mood.clear(); g_rival.clear(); g_rivalFaction = NULL; g_beatings.clear();
    g_lastLosses = Chronicle::Count(Chronicle::FIGHT_LOST);
    g_lastDeaths = Chronicle::Count(Chronicle::DEATH);
    g_running = true;
    // Most crews start on their archetype's goal; some surprise you.
    Goals::Apply(R() < 0.75f ? a.goal : (Goals::Goal)(1 + Pick(Goals::COUNT - 1)));
    g_nextWhim = GetTickCount() + 3 * 60000;
    char b[64]; sprintf_s(b, sizeof(b), "run %u", g_seed);
    Brain::Narrate("Meet " + g_crew + ", " + a.name + " (" + b + ")");
    Chronicle::Record(Chronicle::OTHER, "A new run: " + g_crew + ", " + a.name + ", out to " + (Goals::Name(Goals::Current()) + 6) + " (" + b + ")");
    WriteRunFile();
}

void LostTo(Faction* f)
{
    if (!f || !g_running) return;
    const int n = ++g_beatings[f];
    if (f != g_rivalFaction && n >= 2)
    {
        g_rivalFaction = f;
        g_rival = World::FactionName(f);
        Brain::Narrate(g_rival + " have beaten " + g_crew + " " + Num(n) + " times. This is personal now");
        Chronicle::Record(Chronicle::OTHER, g_rival + " became " + g_crew + "' sworn rivals");
        WriteRunFile();
    }
}

bool IsRival(Character* c) { return c && g_rivalFaction && c->getFaction() == g_rivalFaction; }

void Tick()
{
    if (!g_running || !Activities::On(Activities::FATE)) return;
    const DWORD now = GetTickCount();

    if (!g_mood.empty() && (long)(now - g_moodUntil) > 0)
    {
        g_mood.clear();
        Doctrine::SetTraits(g_base);
        if (Hunt::Mode() == Hunt::T_RIVAL) Hunt::SetMode(Hunt::T_ANY);
        WriteRunFile();
    }

    // Reactions to how things are going, checked as they happen.
    const int losses = Chronicle::Count(Chronicle::FIGHT_LOST), deaths = Chronicle::Count(Chronicle::DEATH);
    if (deaths > g_lastDeaths || losses >= g_lastLosses + 3)
    {
        g_lastDeaths = deaths; g_lastLosses = losses;
        if (R() < 0.6f) SwitchGoal(Goals::GET_STRONG, g_crew + " took a beating. They need to get stronger");
    }
    if ((long)(now - g_nextWhim) < 0) return;

    // Whims come every 3-10 minutes, more often for an improvising crew.
    const float im = Doctrine::Current().improvisation;
    g_nextWhim = now + (DWORD)((10.0f - 7.0f * im) * 60000.0f * (0.7f + 0.6f * R()));
    const int cats = Money::Get();
    if (cats < 500 && R() < 0.5f) { SwitchGoal(Goals::GET_RICH, g_crew + " are broke. Time to make money"); return; }
    if (cats > 50000 && R() < 0.3f) { SwitchGoal(Goals::CONQUER, g_crew + " are rich enough to start a war"); return; }
    if (R() < 0.35f + 0.5f * im) Whim();
}
}

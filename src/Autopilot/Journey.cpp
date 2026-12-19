// Journey.cpp - see Journey.h. VC++ 2010: no range-for, no std::to_string.

#include "Chronicle.h"
#include "Journey.h"

#include <Debug.h>
#include "Towns.h"
#include "Activities.h"
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <ogre/OgreVector3.h>

#include <cstdio>
#include <cstdlib>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

// Brain.cpp's narration box, so journey lines show up alongside reflexes.
namespace Brain { void Narrate(const std::string& line); }

namespace Journey
{
namespace
{
    bool        g_wasOn = false;
    void*   g_dest = NULL;
    std::string g_destName;
    void*   g_lastVisited = NULL;
    enum Phase { PH_CHOOSE, PH_TRAVEL, PH_REST } g_phase = PH_CHOOSE;
    DWORD       g_phaseAt = 0;
    DWORD       g_lastOrderAt = 0;
    float       g_lastDist = -1.0f;
    DWORD       g_lastProgressAt = 0;
    bool        g_wasBusy = false;

    const float ARRIVE_DIST   = 1500.0f;    // inside or at the edge of town
    const float MIN_TRIP      = 1500.0f;    // don't "travel" to where we stand
    const DWORD REORDER_MS    = 15000;      // refresh the move order this often
    const DWORD STUCK_MS      = 45000;      // no progress this long -> pick elsewhere
    const DWORD REST_MS       = 45000;      // linger in town before moving on

    Character* MemberAt(ActivePlatoon* squad, int index)
    {
        if (!squad) return NULL;
        lektor<RootObject*>* things = squad->getThings();
        if (!things || index < 0 || index >= (int)things->size()) return NULL;
        RootObject* o = (*things)[index];
        if (!o || o->getDataType() != CHARACTER) return NULL;
        return static_cast<Character*>(o);
    }

    bool Centre(ActivePlatoon* squad, Ogre::Vector3& out)
    {
        Ogre::Vector3 sum(0, 0, 0); int k = 0;
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || c->isDead() || c->isDown()) continue;
            sum += c->getPosition(); ++k;
        }
        if (!k) return false;
        out = sum / (float)k;
        return true;
    }

    std::string Dist(float d)
    {
        char b[32];
        if (d >= 1000.0f) sprintf_s(b, sizeof(b), "%.1fk", d / 1000.0f);
        else sprintf_s(b, sizeof(b), "%d", (int)d);
        return b;
    }

    // Undiscovered towns report their name as "Unknown"; say it like a person would.
    std::string TownName(void* t)
    {
        const std::string n = Towns::Name(t);
        if (n.empty() || n == "Unknown" || n == "unknown") return "somewhere unexplored";
        return n;
    }

    // The destination's position; drops the destination if the town is gone.
    bool DestPos(Ogre::Vector3& out)
    {
        if (g_dest && Towns::Position(g_dest, out)) return true;
        g_dest = NULL;
        return false;
    }

    float Rand01() { return (float)(rand() % 10000) / 10000.0f; }

    void* Choose(ActivePlatoon* squad, const Doctrine::Traits& t)
    {
        Ogre::Vector3 here;
        if (!Centre(squad, here)) return NULL;
        static Towns::Info all[512];
        const int count = Towns::List(all, 512);

        // Score every eligible town, then pick: the best one, or (with
        // improvisation) a weighted roll among the top few.
        const int MAXC = 64;
        void* pick[MAXC]; float score[MAXC]; int n = 0;
        for (int i = 0; i < count; ++i)
        {
            void* town = all[i].id;
            if (town == g_lastVisited || all[i].hostile) continue;
            const float d = here.distance(all[i].pos);
            if (d < MIN_TRIP) continue;

            Candidate c; c.distance = d; c.discovered = all[i].discovered; c.isTown = all[i].kind == 0;
            const float s = Score(c, t);
            // keep the top MAXC by score
            if (n < MAXC) { pick[n] = town; score[n] = s; ++n; }
            else
            {
                int lo = 0; for (int k = 1; k < n; ++k) if (score[k] < score[lo]) lo = k;
                if (s > score[lo]) { pick[lo] = town; score[lo] = s; }
            }
        }
        if (!n) return NULL;

        // Sort descending (n is small).
        for (int a = 0; a < n; ++a)
            for (int b = a + 1; b < n; ++b)
                if (score[b] > score[a]) { float ts = score[a]; score[a] = score[b]; score[b] = ts;
                                           void* tt = pick[a]; pick[a] = pick[b]; pick[b] = tt; }

        // Improvisation 0 -> always the top pick; 1 -> roll among the top 5,
        // weighted by score.
        const int pool = 1 + (int)(t.improvisation * 4.0f + 0.5f);
        const int k = pool < n ? pool : n;
        float total = 0.0f;
        for (int i = 0; i < k; ++i) total += score[i] > 0.01f ? score[i] : 0.01f;
        float r = Rand01() * total;
        for (int i = 0; i < k; ++i)
        {
            const float w = score[i] > 0.01f ? score[i] : 0.01f;
            if (r <= w) return pick[i];
            r -= w;
        }
        return pick[0];
    }

    void OrderTravel(ActivePlatoon* squad)
    {
        Ogre::Vector3 there;
        if (!DestPos(there)) return;
        lektor<RootObject*>* things = squad->getThings();
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            Character* c = MemberAt(squad, i);
            if (!c || c->isDead() || c->isDown()) continue;
            const Ogre::Vector3 jitter((float)((i * 37) % 31 - 15), 0.0f, (float)((i * 53) % 31 - 15));
            c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, there + jitter);
        }
        g_lastOrderAt = GetTickCount();
    }

    void Phase_(Phase p) { g_phase = p; g_phaseAt = GetTickCount(); }
}

namespace { float Doctrine_Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
            std::string Join(const std::string& a, const std::string& b) { return a + b; } }

float Score(const Candidate& c, const Doctrine::Traits& t)
{
    // Squads walk ~40 units/s, so 1k is ~25 s and 60k is ~25 min.
    // A comfortable leg for this doctrine: careful ~10k, curious ~50k.
    const float want = 8000.0f + 45000.0f * Doctrine_Clamp01(0.5f + 0.5f * (t.curiosity - t.caution));
    const float ratio = c.distance / want;
    // Peak at the preferred leg length, falling off either side (log-ish).
    float s = ratio < 1.0f ? 0.4f + 0.6f * ratio : 1.0f / (1.0f + 0.8f * (ratio - 1.0f) * (ratio - 1.0f));
    if (s < 0.02f) s = 0.02f;

    // Unexplored places: a lure for the curious, a worry for the careful.
    if (!c.discovered) s *= 0.6f + 1.2f * t.curiosity - 0.3f * t.caution;
    // Proper towns have shops, bars and beds: greed and caution like them.
    if (c.isTown) s *= 1.0f + 0.5f * t.greed + 0.3f * t.caution;
    return s > 0.01f ? s : 0.01f;
}

void SetEnabled(bool on) { Activities::Set(Activities::TRAVEL, on); }
bool Enabled() { return Activities::On(Activities::TRAVEL); }

void Tick(ActivePlatoon* squad, bool brainBusy)
{
    const bool on = Enabled();
    if (on && !g_wasOn) Phase_(PH_CHOOSE);     // just switched on: pick fresh
    g_wasOn = on;
    if (!on || !squad) return;
    const Doctrine::Traits& t = Doctrine::Current();
    const DWORD now = GetTickCount();

    if (brainBusy) { g_wasBusy = true; return; }
    if (g_wasBusy)
    {
        g_wasBusy = false;
        if (g_phase == PH_TRAVEL && g_dest)
        {
            Brain::Narrate("Back on the road to " + g_destName);
            OrderTravel(squad);
            g_lastProgressAt = now;
        }
    }

    Ogre::Vector3 here;
    if (!Centre(squad, here)) return;

    switch (g_phase)
    {
    case PH_CHOOSE:
    {
        g_dest = Choose(squad, t);
        if (!g_dest) { Phase_(PH_REST); break; }     // nothing eligible, try again later
        g_destName = TownName(g_dest);
        Ogre::Vector3 there; DestPos(there);
        g_lastDist = here.distance(there);
        g_lastProgressAt = now;
        Brain::Narrate(Join("Setting out for ", g_destName) + " (" + Dist(g_lastDist) + " away)");
        OrderTravel(squad);
        Phase_(PH_TRAVEL);
        break;
    }

    case PH_TRAVEL:
    {
        Ogre::Vector3 there;
        if (!DestPos(there)) { Phase_(PH_CHOOSE); break; }
        const float d = here.distance(there);
        if (d < ARRIVE_DIST)
        {
            const std::string was = g_destName;
            g_destName = TownName(g_dest);        // discovered now, so it may have a name
            Brain::Narrate(was != g_destName ? "Found " + g_destName + "!" : "Made it to " + g_destName);
            if (was != g_destName) Chronicle::Record(Chronicle::TOWN_FOUND, "Discovered " + g_destName);
            else Chronicle::Record(Chronicle::ARRIVED, "Reached " + g_destName);
            g_lastVisited = g_dest;
            Phase_(PH_REST);
            break;
        }
        if (d < g_lastDist - 50.0f) { g_lastDist = d; g_lastProgressAt = now; }
        if (now - g_lastProgressAt > STUCK_MS)
        {
            Brain::Narrate("Can't find a way to " + g_destName + ". Going somewhere else");
            g_lastVisited = g_dest;      // don't immediately retry it
            Phase_(PH_CHOOSE);
            break;
        }
        if (now - g_lastOrderAt > REORDER_MS) OrderTravel(squad);
        break;
    }

    case PH_REST:
        if (now - g_phaseAt > REST_MS) Phase_(PH_CHOOSE);
        break;
    }
}

std::string Status()
{
    if (!Enabled()) return "Travel: off";
    switch (g_phase)
    {
    case PH_TRAVEL: return "Heading to " + g_destName;
    case PH_REST:   return g_dest ? "Resting in " + g_destName : std::string("Looking for somewhere to go");
    default:        return "Choosing where to go";
    }
}

bool Travelling() { return Enabled() && g_phase == PH_TRAVEL; }
void* RestingIn() { return (g_phase == PH_REST && Enabled()) ? g_lastVisited : NULL; }
void  ExtendRest(unsigned ms)
{
    // Push the end of the rest out to at least ms from now.
    if (g_phase != PH_REST) return;
    const DWORD wantEnd = GetTickCount() + ms;
    if ((long)(wantEnd - (g_phaseAt + REST_MS)) > 0) g_phaseAt = wantEnd - REST_MS;
}
void*   Destination()     { return g_phase == PH_TRAVEL ? g_dest : NULL; }
std::string DestinationName() { return g_destName; }
float DistanceToDestination(ActivePlatoon* squad)
{
    Ogre::Vector3 here;
    Ogre::Vector3 there;
    if (!Centre(squad, here) || !DestPos(there)) return -1.0f;
    return here.distance(there);
}
void ForceNewDestination() { g_lastVisited = NULL; Phase_(PH_CHOOSE); }

int UnitTests(std::string& report)
{
    Doctrine::Traits curious = Doctrine::GetPreset(Doctrine::PRESET_BALANCED);
    curious.curiosity = 0.95f; curious.caution = 0.1f;
    Doctrine::Traits careful = Doctrine::GetPreset(Doctrine::PRESET_CAREFUL);

    Candidate nearKnown;  nearKnown.distance = 3000.0f;  nearKnown.discovered = true;  nearKnown.isTown = true;
    Candidate farUnknown; farUnknown.distance = 18000.0f; farUnknown.discovered = false; farUnknown.isTown = false;

    struct { const char* name; bool ok; } cases[8]; int nc = 0;
    cases[nc].name = "curious squad prefers the far, unexplored place";
    cases[nc++].ok = Score(farUnknown, curious) > Score(nearKnown, curious);
    cases[nc].name = "careful squad prefers the near, known town";
    cases[nc++].ok = Score(nearKnown, careful) > Score(farUnknown, careful);
    Candidate trek; trek.distance = 120000.0f; trek.discovered = true; trek.isTown = true;
    Candidate leg;  leg.distance = 25000.0f;   leg.discovered = true;  leg.isTown = true;
    cases[nc].name = "balanced squad prefers a 25k leg over a 120k trek";
    cases[nc++].ok = Score(leg, Doctrine::GetPreset(Doctrine::PRESET_BALANCED)) > Score(trek, Doctrine::GetPreset(Doctrine::PRESET_BALANCED));
    cases[nc].name = "scores stay positive";
    cases[nc++].ok = Score(farUnknown, careful) > 0.0f && Score(nearKnown, curious) > 0.0f;

    int fails = 0; report.clear();
    for (int i = 0; i < nc; ++i)
    {
        if (!cases[i].ok) ++fails;
        report += std::string(cases[i].ok ? "  ok   " : "  FAIL ") + cases[i].name + "\n";
    }
    return fails;
}

} // namespace Journey

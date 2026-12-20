// Chronicle.cpp - see Chronicle.h. VC++ 2010.

#include "Chronicle.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/util/TimeOfDay.h>

#include <deque>
#include <set>
#include <cstdio>
#include <cmath>
#include <Windows.h>

namespace Chronicle
{
namespace
{
    std::deque<std::string> g_lines;
    int g_count[KIND_COUNT] = { 0 };
    int g_cats = 0;
    std::set<Character*> g_alive;          // members seen alive
    std::set<Character*> g_mourned;
    std::string g_lastText; DWORD g_lastAt = 0; int g_repeat = 1;

    double Hours()
    {
        if (!ou) return 0;
        return ou->getTimeStamp_inGameHours().getTotalHours();
    }

    std::string Stamp()
    {
        const double h = Hours();
        const int day = (int)(h / 24.0) + 1;
        const int hour = (int)fmod(h, 24.0);
        char b[32]; sprintf_s(b, sizeof(b), "Day %d, %02d:00", day, hour);
        return b;
    }

    bool g_keepFile = true;

    void Append(const std::string& line)
    {
        if (!g_keepFile) return;
        FILE* f = NULL;
        if (fopen_s(&f, "autopilot_chronicle.txt", "a") == 0 && f)
        {
            fprintf(f, "%s\n", line.c_str());
            fclose(f);
        }
    }
}

void KeepFile(bool on) { g_keepFile = on; }
static Listener g_listener = NULL;
void SetListener(Listener f) { g_listener = f; }

void StartSession(const std::string& label)
{
    Append("");
    Append("=== " + label + " ===");
}

void Record(Kind k, const std::string& text, int cats)
{
    if (g_listener) g_listener((int)k, text);
    if (k >= 0 && k < KIND_COUNT) ++g_count[k];
    if (cats > 0) g_cats += cats;
    // The same thing again within a couple of minutes folds into one line.
    const DWORD now = GetTickCount();
    if (text == g_lastText && now - g_lastAt < 120000 && !g_lines.empty())
    {
        g_lastAt = now;
        char b[16]; sprintf_s(b, sizeof(b), " (x%d)", ++g_repeat);
        g_lines[0] = Stamp() + " - " + text + b;
        return;
    }
    g_lastText = text; g_lastAt = now; g_repeat = 1;
    const std::string line = Stamp() + " - " + text;
    g_lines.push_front(line);
    while (g_lines.size() > 60) g_lines.pop_back();
    Append(line);
    DebugLog("chronicle: " + line);
}

void Tick(ActivePlatoon* squad)
{
    lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        RootObject* o = (*things)[i];
        if (!o || o->getDataType() != CHARACTER) continue;
        Character* c = static_cast<Character*>(o);
        if (!c->isDead()) { g_alive.insert(c); continue; }
        if (g_alive.count(c) && !g_mourned.count(c))
        {
            g_mourned.insert(c);
            Record(DEATH, c->getName() + " died");
        }
    }
}

std::string Recent(int lines)
{
    std::string s;
    for (int i = 0; i < lines && i < (int)g_lines.size(); ++i) s += g_lines[i] + "\n";
    return s.empty() ? std::string("Nothing worth writing down yet.") : s;
}

double GameHours() { return Hours(); }

int Count(Kind k) { return (k >= 0 && k < KIND_COUNT) ? g_count[k] : 0; }
int Cats() { return g_cats; }

std::string Tally()
{
    const int day = (int)(Hours() / 24.0) + 1;
    char b[256];
    sprintf_s(b, sizeof(b), "Day %d\nFights won %d, lost %d\nRecruits %d, deaths %d\nCaptives %d, bounties %d, sold %d\nTowns found %d, taken %d\nEnslaved %d, escaped %d\ncats earned %d",
              day, g_count[FIGHT_WON], g_count[FIGHT_LOST], g_count[RECRUIT], g_count[DEATH], g_count[CAPTURE],
              g_count[BOUNTY], g_count[SLAVE_SOLD], g_count[TOWN_FOUND], g_count[TOWN_TAKEN], g_count[ENSLAVED], g_count[ESCAPED], g_cats);
    return b;
}
}

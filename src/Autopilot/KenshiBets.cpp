// KenshiBets.cpp - see KenshiBets.h. VC++ 2010: no range-for, no
// std::to_string(int), sprintf for numbers.

#include "KenshiBets.h"
#include "Chronicle.h"
#include "Captivity.h"
#include "Conquest.h"
#include "Journey.h"
#include "Training.h"
#include "Brain.h"
#include "Goals.h"
#include "Doctrine.h"
#include "Hunt.h"
#include "Activities.h"
#include "Money.h"
#include "Towns.h"
#include "World.h"
#include "Fate.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/SaveManager.h>
#include <kenshi/util/TimeOfDay.h>
#include <kenshi/gui/CharacterEditWindow.h>
#include <kenshi/GameData.h>
#include <kenshi/GameDataManager.h>

#include <core/Functions.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_Widget.h>
#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Window.h>

#include <deque>
#include <vector>
#include <map>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cmath>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

// Owned by Autopilot.cpp.
void Autopilot_SetEnabled(bool on);
void Autopilot_SetStreamMode(bool on);
bool Autopilot_TitleSeen();

namespace KenshiBets
{
namespace
{
    // ---------------------------------------------------------------- spec
    struct Spec
    {
        int runId;
        std::string startId, gameStartId, startName, save, goal, targets, squadName;
        bool newGame, dumpOnly;
        unsigned seed;
        Doctrine::Traits doctrine;
        bool hasDoctrine;
        float gameSpeed;
        int maxRealMinutes, maxGameDays;
        Spec() : runId(0), newGame(false), dumpOnly(false), seed(0), hasDoctrine(false), gameSpeed(3.0f),
                 maxRealMinutes(35), maxGameDays(15) {}
    };

    enum Phase { P_OFF, P_LOADING, P_READY, P_LIVE, P_ENDED };
    const char* PhaseName(Phase p)
    {
        switch (p) { case P_LOADING: return "loading"; case P_READY: return "ready";
                     case P_LIVE: return "live"; case P_ENDED: return "ended"; default: return "off"; }
    }

    enum Stage { S_TITLE, S_NEWGAME_EDITOR, S_WAIT_WORLD, S_SETTLE, S_GATE, S_LIVE, S_DONE };

    Spec        g_spec;
    bool        g_active = false;
    Phase       g_phase = P_OFF;
    Stage       g_stage = S_TITLE;
    DWORD       g_stageAt = 0;
    std::string g_dir;           // <Kenshi>\kenshibets
    CRITICAL_SECTION g_cs;

    void Go(Stage s) { g_stage = s; g_stageAt = GetTickCount(); }

    DWORD InStage() { return GetTickCount() - g_stageAt; }
    void Log(const std::string& s) { DebugLog("KB " + s); }
    std::string Num(long v) { char b[32]; sprintf_s(b, sizeof(b), "%ld", v); return b; }
    std::string UNum(unsigned v) { char b[32]; sprintf_s(b, sizeof(b), "%u", v); return b; }

    // ------------------------------------------------------- tiny json read
    // run.json is written by our own server, keys are unique, so a key
    // search is enough.
    size_t ValueAt(const std::string& j, const char* key)
    {
        const std::string k = std::string("\"") + key + "\"";
        size_t p = j.find(k);
        if (p == std::string::npos) return p;
        p = j.find(':', p + k.size());
        if (p == std::string::npos) return p;
        ++p;
        while (p < j.size() && (j[p] == ' ' || j[p] == '\t' || j[p] == '\r' || j[p] == '\n')) ++p;
        return p;
    }
    bool Str(const std::string& j, const char* key, std::string& out)
    {
        size_t p = ValueAt(j, key);
        if (p == std::string::npos || p >= j.size() || j[p] != '"') return false;
        std::string s;
        for (++p; p < j.size() && j[p] != '"'; ++p)
        {
            if (j[p] == '\\' && p + 1 < j.size()) { ++p; s += (j[p] == 'n') ? '\n' : j[p]; }
            else s += j[p];
        }
        out = s;
        return true;
    }
    bool Number(const std::string& j, const char* key, double& out)
    {
        size_t p = ValueAt(j, key);
        if (p == std::string::npos || p >= j.size()) return false;
        if (j.compare(p, 4, "true") == 0) { out = 1; return true; }
        if (j.compare(p, 5, "false") == 0) { out = 0; return true; }
        char* end = NULL;
        out = strtod(j.c_str() + p, &end);
        return end != j.c_str() + p;
    }

    std::string Esc(const std::string& s)
    {
        std::string o;
        for (size_t i = 0; i < s.size(); ++i)
        {
            const unsigned char c = (unsigned char)s[i];
            if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
            else if (c == '\n') o += "\\n";
            else if (c == '\r' || c == '\t') o += ' ';
            else if (c < 0x20) continue;
            else o += (char)c;
        }
        return o;
    }

    std::string KenshiDir()
    {
        char exe[MAX_PATH] = {0};
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        std::string dir(exe);
        size_t s = dir.find_last_of("\\/");
        if (s != std::string::npos) dir.erase(s);
        // RE_Kenshi runs its own copy of the exe from Kenshi\RE_Kenshi.
        s = dir.find_last_of("\\/");
        if (s != std::string::npos && _stricmp(dir.c_str() + s + 1, "RE_Kenshi") == 0) dir.erase(s);
        return dir;
    }

    bool ReadFile(const std::string& path, std::string& out)
    {
        FILE* f = NULL;
        if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return false;
        char buf[4096]; size_t n;
        out.clear();
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
        fclose(f);
        return true;
    }

    // ------------------------------------------------------------ telemetry
    struct Member
    {
        std::string name;
        bool alive, down, enslaved;
        int  limbs;
        float hp01;
        bool present;
        Member() : alive(true), down(false), enslaved(false), limbs(0), hp01(1.0f), present(true) {}
    };
    struct Event { long seq; int day; int fight; std::string kind, text; };

    std::map<Character*, Member> g_members;     // everyone who was ever in the squad this run
    std::vector<Character*>      g_order;       // join order, for a stable members list
    std::deque<Event> g_events;
    long g_seq = 0;
    int  g_maxSize = 0;
    int  g_cats = 0, g_catsStart = 0;
    int  g_deaths = 0, g_limbsLost = 0, g_knockouts = 0;
    double g_hours = 0, g_hoursStart = -1;
    std::string g_location = "Wilderness", g_activity = "Getting ready", g_goal;
    bool g_combat = false; int g_combatId = 0; std::string g_enemyFaction; int g_enemies = 0;
    DWORD g_combatEndedAt = 0;
    // The fight being judged: opened on FIGHT_START, settled 20 s after the
    // shooting stops (the game's own win/lose call fired while we were losing).
    bool g_fightOpen = false; int g_fightFell = 0, g_fightSize = 0, g_fightEnemies = 0;
    std::string g_fightVs;
    long g_voteSeen = -1;
    int g_fightsWon = 0, g_fightsLost = 0;   // our own calls, not Chronicle's
    DWORD g_liveAt = 0, g_lastTickAt = 0, g_lastWrite = 0, g_lastProgress = 0, g_noneAbleSince = 0;
    DWORD g_lastLocation = 0;
    Ogre::Vector3 g_lastCentre; bool g_haveCentre = false;
    std::string g_endJson = "null";

    int GameDay() { return g_hoursStart < 0 ? 1 : (int)((g_hours - g_hoursStart) / 24.0) + 1; }

    // Stream mode keeps Kenshi out of the way on the desktop (12/20: a 1920x1080
    // borderless Kenshi covered Mason's only screen). The window goes to the
    // back without taking focus; OBS game capture still sees it there.
    BOOL CALLBACK FindGameWindow(HWND h, LPARAM out)
    {
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
        char cls[64] = { 0 }; GetClassNameA(h, cls, sizeof(cls));
        if (strstr(cls, "Ogre")) { *(HWND*)out = h; return FALSE; }
        return TRUE;
    }
    void SendGameWindowBack(const char* why)
    {
        HWND h = NULL;
        EnumWindows(FindGameWindow, (LPARAM)&h);
        if (!h) return;
        const LONG_PTR ex = GetWindowLongPtrA(h, GWL_EXSTYLE);
        if (ex & WS_EX_TOPMOST) SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (GetForegroundWindow() == h)
        {
            HWND shell = GetShellWindow();
            if (shell) SetForegroundWindow(shell);
        }
        Log(std::string("game window sent to the back (") + why + ")");
    }

    void Emit(const char* kind, const std::string& text, int fight = 0)
    {
        EnterCriticalSection(&g_cs);
        Event e; e.seq = ++g_seq; e.day = GameDay(); e.fight = fight; e.kind = kind; e.text = text;
        if (g_fightOpen && (!strcmp(kind, "DEATH") || !strcmp(kind, "KNOCKOUT"))) ++g_fightFell;
        g_events.push_back(e);
        while (g_events.size() > 50) g_events.pop_front();
        g_lastProgress = GetTickCount();
        LeaveCriticalSection(&g_cs);
        Log(std::string("event ") + kind + ": " + text);
    }

    void End(const char* reason, const std::string& text)
    {
        if (g_phase == P_ENDED) return;
        char b[64]; sprintf_s(b, sizeof(b), "%d", GameDay());
        EnterCriticalSection(&g_cs);
        g_endJson = std::string("{\"reason\":\"") + reason + "\",\"day\":" + b + ",\"text\":\"" + Esc(text) + "\"}";
        g_phase = P_ENDED;
        LeaveCriticalSection(&g_cs);
        Emit("OTHER", text);
        Log(std::string("run ended: ") + reason + " - " + text);
        Go(S_DONE);
        if (ou) ou->userPause(true);
        Autopilot_SetEnabled(false);
        g_lastWrite = 0;   // write now
    }

    std::string StatusLine()
    {
        std::string s = Captivity::Status();
        if (s.empty()) s = Conquest::Status();
        if (s.empty()) s = Training::Status();
        if (s.empty()) s = Journey::Status();
        const size_t nl = s.find('\n');
        if (nl != std::string::npos) s.erase(nl);
        return s;
    }

    void WriteState()
    {
        std::string j;
        char b[512];
        EnterCriticalSection(&g_cs);
        int size = 0, alive = 0, down = 0, dead = 0, enslaved = 0;
        std::string members;
        for (size_t i = 0; i < g_order.size(); ++i)
        {
            const Member& m = g_members[g_order[i]];
            ++size;
            if (!m.alive) ++dead;
            else { ++alive; if (m.down) ++down; if (m.enslaved) ++enslaved; }
            sprintf_s(b, sizeof(b), "%s{\"name\":\"%s\",\"alive\":%s,\"down\":%s,\"enslaved\":%s,\"limbsMissing\":%d,\"hp01\":%.2f}",
                      members.empty() ? "" : ",", Esc(m.name).c_str(), m.alive ? "true" : "false",
                      m.down ? "true" : "false", m.enslaved ? "true" : "false", m.limbs, m.hp01);
            members += b;
        }
        const bool allEnslaved = alive > 0 && enslaved == alive;
        const double hours = g_hoursStart < 0 ? 0 : g_hours - g_hoursStart;
        const long realSec = g_liveAt ? (long)((GetTickCount() - g_liveAt) / 1000) : 0;
        sprintf_s(b, sizeof(b), "{\"runId\":%d,\"phase\":\"%s\",\"updated\":%ld,\"realSeconds\":%ld,\"gameDay\":%d,\"gameHours\":%.1f,",
                  g_spec.runId, PhaseName(g_phase), (long)time(NULL), realSec, GameDay(), hours);
        j += b;
        sprintf_s(b, sizeof(b), "\"squad\":{\"size\":%d,\"alive\":%d,\"down\":%d,\"dead\":%d,\"enslaved\":%d,\"maxSize\":%d,\"members\":[",
                  size, alive, down, dead, enslaved, g_maxSize);
        j += b + members + "]},";
        sprintf_s(b, sizeof(b), "\"cats\":%d,\"catsStart\":%d,\"enslaved\":%s,", g_cats, g_catsStart, allEnslaved ? "true" : "false");
        j += b;
        using namespace Chronicle;
        sprintf_s(b, sizeof(b), "\"stats\":{\"fightsWon\":%d,\"fightsLost\":%d,\"deaths\":%d,\"recruits\":%d,\"captures\":%d,\"bounties\":%d,"
                  "\"slavesSold\":%d,\"townsTaken\":%d,\"enslavedCount\":%d,\"escapes\":%d,\"limbsLost\":%d,\"knockouts\":%d},",
                  g_fightsWon, g_fightsLost, g_deaths, Count(RECRUIT), Count(CAPTURE), Count(BOUNTY),
                  Count(SLAVE_SOLD), Count(TOWN_TAKEN), Count(ENSLAVED), Count(ESCAPED), g_limbsLost, g_knockouts);
        j += b;
        j += "\"location\":\"" + Esc(g_location) + "\",\"activity\":\"" + Esc(g_activity) + "\",\"goal\":\"" + Esc(g_goal) + "\",";
        sprintf_s(b, sizeof(b), "\"combat\":{\"active\":%s,\"id\":%d,\"enemyFaction\":\"%s\",\"enemies\":%d},",
                  g_combat ? "true" : "false", g_combatId, Esc(g_enemyFaction).c_str(), g_enemies);
        j += b;
        j += "\"events\":[";
        for (size_t i = 0; i < g_events.size(); ++i)
        {
            const Event& e = g_events[i];
            sprintf_s(b, sizeof(b), "%s{\"seq\":%ld,\"day\":%d,\"kind\":\"%s\",\"text\":\"", i ? "," : "", e.seq, e.day, e.kind.c_str());
            j += b + Esc(e.text) + "\"";
            if (e.fight > 0) { sprintf_s(b, sizeof(b), ",\"fight\":%d", e.fight); j += b; }
            j += "}";
        }
        j += "],\"end\":" + g_endJson;
        j += ",\"fate\":{\"seed\":" + UNum(Fate::Seed()) + ",\"crew\":\"" + Esc(Fate::Crew()) + "\",\"mood\":\"" + Esc(Fate::Mood())
             + "\",\"rival\":\"" + Esc(Fate::Rival()) + "\",\"status\":\"" + Esc(Fate::Status()) + "\"}";
        sprintf_s(b, sizeof(b), ",\"start\":{\"id\":\"%s\",\"name\":\"%s\"},\"squadName\":\"%s\"}",
                  Esc(g_spec.startId).c_str(), Esc(g_spec.startName).c_str(), Esc(g_spec.squadName).c_str());
        j += b;
        LeaveCriticalSection(&g_cs);

        const std::string tmp = g_dir + "\\state.json.tmp", fin = g_dir + "\\state.json";
        FILE* f = NULL;
        if (fopen_s(&f, tmp.c_str(), "wb") != 0 || !f) return;
        fwrite(j.data(), 1, j.size(), f);
        fclose(f);
        MoveFileExA(tmp.c_str(), fin.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    // Reads the squad. Game thread only (Tick), or while the game is paused.
    void Snapshot(ActivePlatoon* lead)
    {
        if (!ou || !ou->player) return;
        const lektor<Character*>& all = ou->player->getAllPlayerCharacters();
        const DWORD now = GetTickCount();
        g_hours = ou->getTimeStamp_inGameHours().getTotalHours();
        g_cats = Money::Get();

        EnterCriticalSection(&g_cs);
        for (size_t i = 0; i < g_order.size(); ++i) g_members[g_order[i]].present = false;
        int able = 0, size = 0;
        Ogre::Vector3 centre(0, 0, 0); int cn = 0;
        bool combat = false;
        std::vector<std::string> events[2];   // [0] kinds, [1] texts
        for (uint32_t i = 0; i < all.size(); ++i)
        {
            Character* c = all[i];
            if (!c) continue;
            std::map<Character*, Member>::iterator it = g_members.find(c);
            const bool fresh = it == g_members.end();
            Member& m = g_members[c];
            if (fresh) { g_order.push_back(c); m.name = c->getName(); }
            m.present = true;
            ++size;
            const bool wasAlive = m.alive, wasDown = m.down;
            const int wasLimbs = m.limbs;
            m.alive = !c->isDead();
            m.down = m.alive && c->isDown();
            m.enslaved = m.alive && Captivity::Captive(c);
            int limbs = 0;
            for (int l = 0; l < 4; ++l)
                if (c->medical.getLimbState((RobotLimbs::Limb)l) == LIMB_STUMP) ++limbs;
            if (m.alive || !wasAlive) m.limbs = limbs; else m.limbs = wasLimbs;
            const float mb = c->medical.getMaxBlood();
            m.hp01 = mb > 0 ? c->medical.blood / mb : 0.0f;
            if (m.hp01 < 0) m.hp01 = 0; if (m.hp01 > 1) m.hp01 = 1;
            if (!m.alive) m.hp01 = 0;
            if (!fresh)
            {
                if (wasAlive && !m.alive) { ++g_deaths; events[0].push_back("DEATH"); events[1].push_back(m.name + " died"); }
                else if (m.alive && m.down && !wasDown) { ++g_knockouts; events[0].push_back("KNOCKOUT"); events[1].push_back(m.name + " was knocked out"); }
                if (limbs > wasLimbs && m.alive && wasAlive)   // not a corpse being cut up
                {
                    g_limbsLost += limbs - wasLimbs;
                    events[0].push_back("LIMB_LOST");
                    events[1].push_back(m.name + (limbs - wasLimbs > 1 ? " lost limbs" : " lost a limb"));
                }
            }
            if (m.alive && !m.down && !m.enslaved) ++able;
            if (m.alive && !m.down)
            {
                const Ogre::Vector3 p = c->getPosition();
                centre += p; ++cn;
                if (c->isInCombatMode(true, true)) combat = true;
            }
        }
        // Gone from the faction without a death we saw (eaten, sold, left behind dead).
        for (size_t i = 0; i < g_order.size(); ++i)
        {
            Member& m = g_members[g_order[i]];
            if (!m.present && m.alive)
            {
                m.alive = false; m.hp01 = 0;
                ++g_deaths; events[0].push_back("DEATH"); events[1].push_back(m.name + " is gone");
            }
        }
        if (size > g_maxSize) g_maxSize = size;
        LeaveCriticalSection(&g_cs);

        if (cn) centre /= (float)cn;
        // Combat: who are we fighting?
        if (combat && cn)
        {
            Character* near_[64];
            const int n = World::CharactersNear(centre, 1500.0f, near_, 64);
            std::map<std::string, int> fac; int enemies = 0;
            for (int i = 0; i < n; ++i)
            {
                Character* e = near_[i];
                if (!e || e->isDead() || e->isDown() || e->isPlayerCharacter() || !World::HostileToPlayer(e)) continue;
                ++enemies; ++fac[World::FactionName(e->getFaction())];
            }
            std::string best; int bn = 0;
            for (std::map<std::string, int>::iterator f = fac.begin(); f != fac.end(); ++f)
                if (f->second > bn) { bn = f->second; best = f->first; }
            const bool fresh = !g_combat && !g_fightOpen;
            if (!g_combat && now - g_combatEndedAt > 20000) ++g_combatId;
            if (!g_combat) { g_enemyFaction = best; }
            if (!best.empty()) g_enemyFaction = best;
            g_enemies = enemies;
            g_combat = true;
            if (fresh && g_phase == P_LIVE)
            {
                g_fightOpen = true; g_fightFell = 0; g_fightSize = able; g_fightEnemies = enemies;
                g_fightVs = best.empty() ? std::string("unknown attackers") : best;
                char t[160]; sprintf_s(t, sizeof(t), "Fight #%d: %d vs %d %s", g_combatId, able, enemies, g_fightVs.c_str());
                Emit("FIGHT_START", t, g_combatId);
            }
            if (g_fightOpen && enemies > g_fightEnemies) g_fightEnemies = enemies;
        }
        else if (g_combat) { g_combat = false; g_enemies = 0; g_combatEndedAt = now; }

        for (size_t i = 0; i < events[0].size(); ++i) Emit(events[0][i].c_str(), events[1][i]);

        // Settle the fight once it has been quiet for 20 s. Lost: nobody is left
        // standing, or more than half of those who started it went down.
        if (g_fightOpen && !g_combat && now - g_combatEndedAt > 20000)
        {
            g_fightOpen = false;
            const bool lost = able == 0 || g_fightFell * 2 > g_fightSize;
            std::string t = std::string(lost ? "Lost the fight vs " : "Won the fight vs ") + g_fightVs;
            if (g_fightFell) t += " (" + Num(g_fightFell) + " of ours went down)";
            if (lost) ++g_fightsLost; else ++g_fightsWon;
            Emit(lost ? "FIGHT_LOST" : "FIGHT_WON", t, g_combatId);
        }

        if (cn && (now - g_lastLocation > 10000 || g_lastLocation == 0))
        {
            g_lastLocation = now;
            Towns::Info t[256];
            const int n = Towns::List(t, 256);
            float bd = 1e30f; std::string bname;
            for (int i = 0; i < n; ++i)
            {
                const float d = t[i].pos.distance(centre);
                if (d < bd) { bd = d; bname = t[i].name; }
            }
            g_location = (bd < 4000.0f && !bname.empty()) ? bname : "Wilderness";
            if (g_haveCentre && g_lastCentre.distance(centre) > 150.0f) g_lastProgress = now;
            g_lastCentre = centre; g_haveCentre = true;
        }
        g_activity = StatusLine();
        if (g_activity.empty()) g_activity = Brain::Thoughts().substr(0, Brain::Thoughts().find('\n'));
        g_goal = Goals::Name(Goals::Current()) + 6;   // skip "Goal: "

        if (g_phase != P_LIVE) return;
        // ---- end conditions
        int alive = 0;
        for (size_t i = 0; i < g_order.size(); ++i) if (g_members[g_order[i]].alive) ++alive;
        if (g_order.size() && alive == 0) { End("wipe", "Everyone is dead. The run is over."); return; }
        if (g_spec.maxGameDays > 0 && g_hours - g_hoursStart >= g_spec.maxGameDays * 24.0)
        { End("timeout", "Survived " + Num(g_spec.maxGameDays) + " days. Time's up!"); return; }
        if (able > 0) g_noneAbleSince = 0;
        else if (!g_noneAbleSince) g_noneAbleSince = now;
        if (g_noneAbleSince && now - g_noneAbleSince > 8 * 60000 && now - g_lastProgress > 8 * 60000)
        { End("stalled", "Nobody left who can act. The run is over."); return; }
        if (now - g_lastProgress > 20 * 60000)
        { End("stalled", "The squad stopped moving. The run is over."); return; }
    }

    // ------------------------------------------------------ char editor hook
    CharacterEditWindow* g_editor = NULL;
    int g_editorChars = 0;
    DWORD g_editorAt = 0;
    int g_confirms = 0;
    int g_editorStep = 0;

    // Press a button the way a click does: fire its own click event.
    bool Press(MyGUI::Widget* w)
    {
        if (!w || !w->getVisible() || !w->getEnabled()) return false;
        w->eventMouseButtonClick(w);
        return true;
    }
    // The editor's confirm button has no member: find it by caption/name.
    MyGUI::Widget* FindButton(MyGUI::Widget* w, const char** wants, int nwants, std::string& seen, int depth)
    {
        if (!w || depth > 12) return NULL;
        MyGUI::Button* b = w->castType<MyGUI::Button>(false);
        if (b && b->getVisible())
        {
            std::string cap = b->getCaption().asUTF8();
            std::string name = b->getName();
            if (seen.size() < 900) seen += "[" + name + "|" + cap + "] ";
            std::string lc = cap + " " + name;
            for (size_t i = 0; i < lc.size(); ++i) lc[i] = (char)tolower((unsigned char)lc[i]);
            for (int i = 0; i < nwants; ++i) if (lc.find(wants[i]) != std::string::npos) return b;
        }
        for (size_t i = 0; i < w->getChildCount(); ++i)
        {
            MyGUI::Widget* r = FindButton(w->getChildAt(i), wants, nwants, seen, depth + 1);
            if (r) return r;
        }
        return NULL;
    }
    // Lower-case caption + name of a widget.
    std::string Label(MyGUI::Widget* w)
    {
        std::string lc;
        MyGUI::TextBox* t = w->castType<MyGUI::TextBox>(false);
        if (t) lc = t->getCaption().asUTF8();
        lc += "|" + w->getName();
        for (size_t i = 0; i < lc.size(); ++i) lc[i] = (char)tolower((unsigned char)lc[i]);
        return lc;
    }
    // Visible buttons anywhere whose caption is exactly one of `caps`
    // (case-insensitive), deepest first. Message boxes that would sit on top
    // of the stream are closed with these.
    void CollectButtons(MyGUI::Widget* w, const char** caps, int n, std::vector<MyGUI::Widget*>& out, int depth)
    {
        if (!w || depth > 14 || !w->getVisible()) return;
        for (size_t i = 0; i < w->getChildCount(); ++i) CollectButtons(w->getChildAt(i), caps, n, out, depth + 1);
        MyGUI::Button* b = w->castType<MyGUI::Button>(false);
        if (!b || !b->getEnabled()) return;
        std::string cap = b->getCaption().asUTF8();
        for (size_t i = 0; i < cap.size(); ++i) cap[i] = (char)tolower((unsigned char)cap[i]);
        for (int i = 0; i < n; ++i) if (cap == caps[i]) { out.push_back(b); return; }
    }
    int DismissPopups(const char* why)
    {
        MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
        if (!gui) return 0;
        const char* caps[] = { "ok", "okay", "continue", "close" };
        std::vector<MyGUI::Widget*> found;
        MyGUI::EnumeratorWidgetPtr e = gui->getEnumerator();
        while (e.next()) CollectButtons(e.current(), caps, 4, found, 0);
        for (size_t i = 0; i < found.size(); ++i)
        {
            Log(std::string("dismissing popup button '") + found[i]->castType<MyGUI::Button>()->getCaption().asUTF8() + "' (" + why + ")");
            Press(found[i]);
        }
        return (int)found.size();
    }
    MyGUI::Widget* FindNamed(CharacterEditWindow* e, const char* part)
    {
        std::string seen;
        const char* wants[] = { part };
        for (size_t i = 0; i < e->mListWindowRoot.size(); ++i)
        {
            MyGUI::Widget* r = FindButton(e->mListWindowRoot[i], wants, 1, seen, 0);
            if (r) return r;
        }
        return NULL;
    }
    MyGUI::Widget* FindConfirm(CharacterEditWindow* e, std::string& seen)
    {
        const char* wants[] = { "confirm", "done", "accept", "start game", "begin" };
        for (size_t i = 0; i < e->mListWindowRoot.size(); ++i)
        {
            MyGUI::Widget* r = FindButton(e->mListWindowRoot[i], wants, 5, seen, 0);
            if (r) return r;
        }
        return NULL;
    }
    CharacterEditWindow* (*Editor_orig)(CharacterEditWindow*, const lektor<Character*>&, CharacterEditMode, const Ogre::vector<GameDataReference>::type*) = NULL;
    CharacterEditWindow* Editor_hook(CharacterEditWindow* self, const lektor<Character*>& chars, CharacterEditMode mode, const Ogre::vector<GameDataReference>::type* races)
    {
        CharacterEditWindow* r = Editor_orig(self, chars, mode, races);
        if (mode == EDIT_NEWGAME) { g_editor = self; g_editorChars = (int)chars.size(); g_editorAt = GetTickCount(); g_editorStep = 0; Log("character editor opened, " + Num(g_editorChars) + " character(s)"); }
        return r;
    }
    void (*EditorDtor_orig)(CharacterEditWindow*) = NULL;
    void EditorDtor_hook(CharacterEditWindow* self)
    {
        if (self == g_editor) { g_editor = NULL; Log("character editor closed"); }
        EditorDtor_orig(self);
    }

    // Every game start the game knows (vanilla + mods) -> kenshibets\starts_dump.json,
    // so starts.json can name real start records.
    void DumpStarts()
    {
        if (!ou) return;
        lektor<GameData*> list;
        ou->gamedata.getDataOfType(list, NEW_GAME_STARTOFF);
        std::string j = "[";
        for (uint32_t i = 0; i < list.size(); ++i)
        {
            GameData* g = list[i];
            if (!g) continue;
            j += std::string(j.size() > 1 ? ",\n" : "\n") + "{\"stringID\":\"" + Esc(g->stringID) + "\",\"name\":\"" + Esc(g->name) + "\"}";
        }
        j += "\n]\n";
        FILE* f = NULL;
        if (fopen_s(&f, (g_dir + "\\starts_dump.json").c_str(), "wb") == 0 && f) { fwrite(j.data(), 1, j.size(), f); fclose(f); }
        Log("dumped " + Num((long)list.size()) + " game starts");
    }

    bool WorldUp()
    {
        if (!ou || !ou->player) return false;
        return ou->player->getAllPlayerCharacters().size() > 0 && ou->player->getCurrentActivePlatoon() != NULL;
    }

    Hunt::Targets TargetsOf(const std::string& s)
    {
        if (s == "bandits") return Hunt::T_BANDITS;
        if (s == "patrols") return Hunt::T_PATROLS;
        if (s == "bounties") return Hunt::T_BOUNTIES;
        if (s == "fair") return Hunt::T_FAIR;
        return Hunt::T_ANY;
    }
    Goals::Goal GoalOf(const std::string& s)
    {
        if (s == "GET_STRONG") return Goals::GET_STRONG;
        if (s == "GET_RICH") return Goals::GET_RICH;
        if (s == "CONQUER") return Goals::CONQUER;
        if (s == "EXPLORE") return Goals::EXPLORE;
        return Goals::GET_STRONG;
    }

    // Chat votes: <Kenshi>\kenshibets\vote.json {"voteId":n,"goal":"...","by":"Chat"},
    // applied once per voteId while live.
    void PollVote(bool live)
    {
        std::string j;
        if (!ReadFile(g_dir + "\\vote.json", j)) return;
        double id = -1; Number(j, "voteId", id);
        if ((long)id == g_voteSeen) return;
        g_voteSeen = (long)id;
        if (!live) return;        // one left from before this run went live
        std::string goal, by; Str(j, "goal", goal); Str(j, "by", by);
        if (by.empty()) by = "Chat";
        Goals::Goal g;
        std::string said = goal;
        if (goal == "FATE")
        {
            const Goals::Goal pick[4] = { Goals::GET_STRONG, Goals::GET_RICH, Goals::CONQUER, Goals::EXPLORE };
            g = pick[rand() % 4];
            said = std::string("FATE -> ") + (Goals::Name(g) + 6);
        }
        else if (goal == "BUILD_AN_ARMY") g = Goals::GET_STRONG;   // no recruiting goal in this autopilot
        else g = GoalOf(goal);
        Goals::Apply(g);
        g_spec.goal = goal;
        Emit("VOTE", by + " chose: " + said);
        Log("vote " + Num((int)id) + ": " + goal + " -> " + (Goals::Name(g) + 6));
    }

    // Speed: setGameSpeed alone left the HUD at 1x (2026-12-19), so set it,
    // check the multiplier, and fall back to setting the multiplier itself.
    void SetSpeed(bool log)
    {
        if (!ou) return;
        const float before = ou->getFrameSpeedMultiplier();
        ou->setGameSpeed(g_spec.gameSpeed, true);
        const float mid = ou->getFrameSpeedMultiplier();
        if (fabs(mid - g_spec.gameSpeed) > 0.05f) ou->setFrameSpeedMultiplier(g_spec.gameSpeed);
        if (log)
        {
            char b[160]; sprintf_s(b, sizeof(b), "speed: wanted %.1f, was %.2f, after setGameSpeed %.2f, now %.2f",
                                   g_spec.gameSpeed, before, mid, ou->getFrameSpeedMultiplier());
            Log(b);
        }
    }

    void ApplySpec()
    {
        srand(g_spec.seed);
        // Fate rolls the crew, personality and goal from the seed; whatever
        // run.json names explicitly wins over it.
        Fate::NewRun(g_spec.seed);
        if (!g_spec.goal.empty()) Goals::Apply(GoalOf(g_spec.goal));
        if (g_spec.hasDoctrine) Doctrine::SetTraits(g_spec.doctrine);
        if (!g_spec.targets.empty()) Hunt::SetMode(TargetsOf(g_spec.targets));
        if (g_spec.squadName.empty()) g_spec.squadName = Fate::Crew();
        Activities::Set(Activities::CAMERA, true);
        ActivePlatoon* sq = static_cast<ActivePlatoon*>(ou->player->getCurrentActivePlatoon());
        if (sq && !g_spec.squadName.empty())
        {
            sq->setName(g_spec.squadName);
            if (sq->me) sq->me->setName(g_spec.squadName);
        }
        SetSpeed(true);
        Autopilot_SetStreamMode(true);
        Log("spec applied: goal " + g_spec.goal + ", targets " + g_spec.targets + ", squad '" + g_spec.squadName + "'");
    }
}

void OnChronicle(int kind, const std::string& text)
{
    if (!g_active || g_phase != P_LIVE) return;
    using namespace Chronicle;
    const char* k = "OTHER";
    switch (kind)
    {
    case FIGHT_WON: case FIGHT_LOST: return;  // judged from the squad itself (Snapshot)
    case DEATH: return;                       // counted from the squad itself
    case RECRUIT: k = "RECRUIT"; break;       case CAPTURE: k = "CAPTURE"; break;
    case BOUNTY: k = "BOUNTY"; break;         case SLAVE_SOLD: k = "SLAVE_SOLD"; break;
    case LOOT: k = "LOOT"; break;             case TRADE: k = "TRADE"; break;
    case ARRIVED: k = "ARRIVED"; break;       case TOWN_TAKEN: k = "TOWN_TAKEN"; break;
    case ENSLAVED: k = "ENSLAVED"; break;     case ESCAPED: k = "ESCAPED"; break;
    default: break;
    }
    Emit(k, text);
}

void Init()
{
    InitializeCriticalSection(&g_cs);
    g_dir = KenshiDir() + "\\kenshibets";
    const std::string path = g_dir + "\\run.json";
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fa)) return;
    // A run.json left behind must never take over a normal game: only one
    // written in the last 10 minutes counts (kb-launch writes it just before).
    FILETIME nowFt; GetSystemTimeAsFileTime(&nowFt);
    ULARGE_INTEGER a, b; a.LowPart = fa.ftLastWriteTime.dwLowDateTime; a.HighPart = fa.ftLastWriteTime.dwHighDateTime;
    b.LowPart = nowFt.dwLowDateTime; b.HighPart = nowFt.dwHighDateTime;
    if (b.QuadPart > a.QuadPart && (b.QuadPart - a.QuadPart) / 10000000ULL > 600)
    { DebugLog("KB run.json is older than 10 minutes, ignoring it"); return; }

    std::string j;
    if (!ReadFile(path, j)) return;
    double d;
    if (Number(j, "runId", d)) g_spec.runId = (int)d;
    std::string startObj;
    Str(j, "id", g_spec.startId);
    Str(j, "name", g_spec.startName);
    Str(j, "gameStartId", g_spec.gameStartId);
    if (g_spec.gameStartId.empty()) g_spec.gameStartId = g_spec.startId;
    Str(j, "save", g_spec.save);
    Str(j, "goal", g_spec.goal);
    Str(j, "fightTargets", g_spec.targets);
    Str(j, "squadName", g_spec.squadName);
    if (Number(j, "newGame", d)) g_spec.newGame = d != 0;
    if (Number(j, "seed", d)) g_spec.seed = (unsigned)(long long)d;
    if (Number(j, "gameSpeed", d)) g_spec.gameSpeed = (float)d;
    if (Number(j, "maxRealMinutes", d)) g_spec.maxRealMinutes = (int)d;
    if (Number(j, "maxGameDays", d)) g_spec.maxGameDays = (int)d;
    if (j.find("\"doctrine\"") != std::string::npos)
    {
        Doctrine::Traits t;
        if (Number(j, "aggression", d)) t.aggression = (float)d;
        if (Number(j, "caution", d)) t.caution = (float)d;
        if (Number(j, "greed", d)) t.greed = (float)d;
        if (Number(j, "curiosity", d)) t.curiosity = (float)d;
        if (Number(j, "loyalty", d)) t.loyalty = (float)d;
        if (Number(j, "improvisation", d)) t.improvisation = (float)d;
        g_spec.doctrine = t; g_spec.hasDoctrine = true;
    }
    if (Number(j, "dumpStarts", d) && d != 0) g_spec.dumpOnly = true;
    if (g_spec.save.empty() && g_spec.startId.empty() && !g_spec.dumpOnly) { ErrorLog("KB run.json names neither a save nor a start"); return; }
    if (g_spec.save.empty()) g_spec.newGame = true;

    g_active = true;
    g_phase = P_LOADING;
    Go(S_TITLE);
    Chronicle::KeepFile(false);
    DeleteFileA((g_dir + "\\go.txt").c_str());
    Log("run " + Num(g_spec.runId) + " armed: " + (g_spec.newGame ? "new game '" + g_spec.startId + "'" : "save '" + g_spec.save + "'"));

    if (g_spec.newGame)
    {
        if (KenshiLib::SUCCESS != KenshiLib::AddHook(KenshiLib::GetRealAddress(&CharacterEditWindow::_CONSTRUCTOR), Editor_hook, &Editor_orig))
            ErrorLog("KB could not hook CharacterEditWindow");
        if (KenshiLib::SUCCESS != KenshiLib::AddHook(KenshiLib::GetRealAddress(&CharacterEditWindow::_DESTRUCTOR), EditorDtor_hook, &EditorDtor_orig))
            ErrorLog("KB could not hook ~CharacterEditWindow");
    }
    WriteState();
}

bool Active() { return g_active; }

void Tick(ActivePlatoon* lead)
{
    if (!g_active || g_phase != P_LIVE) return;
    g_lastTickAt = GetTickCount();
    Snapshot(lead);
}

void Frame()
{
    if (!g_active) return;
    const DWORD now = GetTickCount();
    // Back off the screen when the window first shows, and again on each stage
    // change (loading a world grabs focus) until the run goes live.
    {
        static Stage backedAt = (Stage)-1;
        static DWORD firstSeen = 0;
        if (!firstSeen) firstSeen = now;
        if (g_stage != backedAt && now - firstSeen > 1500 && g_stage <= S_LIVE)
        { backedAt = g_stage; SendGameWindowBack("stage change"); }
    }
    switch (g_stage)
    {
    case S_TITLE:
        if (Autopilot_TitleSeen() && InStage() > 3000)
        {
            DumpStarts();
            if (g_spec.dumpOnly) { Log("dump only, staying on the title screen"); Go(S_DONE); break; }
            SaveManager* sm = SaveManager::getSingleton();
            if (!sm) { ErrorLog("KB no SaveManager"); g_active = false; break; }
            if (g_spec.newGame)
            {
                Log("starting a new game: " + g_spec.gameStartId);
                sm->newGame(g_spec.gameStartId);
                Go(S_NEWGAME_EDITOR);
            }
            else
            {
                Log("loading save " + g_spec.save);
                sm->load(g_spec.save);
                Go(S_WAIT_WORLD);
            }
        }
        break;

    case S_NEWGAME_EDITOR:
        if (g_editor && now - g_editorAt > 5000 + 1200 * (DWORD)g_editorStep)
        {
            // One button press per step, with time between, like a person.
            const int n = g_editorChars < 1 ? 1 : g_editorChars;
            if (g_editorStep < 2 * n)
            {
                if (g_editorStep % 2 == 0)
                {
                    // The editor's widgets show a moment after it opens, and
                    // pressing the character arrows before that crashed the
                    // game (soak run 9102): wait for the button first.
                    MyGUI::Widget* r = FindNamed(g_editor, "randomiseallbutton");
                    if ((!r || !r->getEnabled() || !r->getInheritedVisible()) && now - g_editorAt < 30000) break;
                    if (g_editorStep == 0) g_editorAt = now - 5000;   // space the rest from here
                    const bool ok = Press(r);
                    Log(std::string("randomise character ") + Num(g_editorStep / 2 + 1) + (ok ? "" : " (button not there)"));
                }
                else if (n > 1)
                {
                    MyGUI::Widget* a = FindNamed(g_editor, "charrightarrow");
                    if ((!a || !a->getEnabled() || !a->getInheritedVisible()) && now - g_editorAt < 60000) break;   // not ready yet
                    Press(a);
                }
                ++g_editorStep;
            }
            else
            {
                std::string seen;
                MyGUI::Widget* c = FindConfirm(g_editor, seen);
                Log(std::string("editor buttons: ") + seen);
                if (c) { Log("pressing " + c->getName()); Press(c); }
                else { Log("no confirm button found, calling confirmButton"); g_editor->confirmButton(NULL); }
                Go(S_WAIT_WORLD);
                g_confirms = 1;
            }
        }
        else if (WorldUp() && InStage() > 4000) Go(S_WAIT_WORLD);   // no editor for this start
        else if (InStage() > 180000) { End("stalled", "The new game never started."); }
        break;

    case S_WAIT_WORLD:
        if (WorldUp() && !g_editor) Go(S_SETTLE);
        else if (g_editor && InStage() > 5000)
        {
            // Confirm didn't take: close whatever it said, wait, try again.
            DismissPopups("editor");
            if (g_confirms >= 4) { End("stalled", "The new character was never accepted."); break; }
            ++g_confirms;
            g_editorStep = 0; g_editorAt = now;     // randomise again, then confirm again
            Go(S_NEWGAME_EDITOR);
        }
        else if (InStage() > 240000) End("stalled", "The world never loaded.");
        break;

    case S_SETTLE:
        if (InStage() > 6000)
        {
            ApplySpec();
            ou->userPause(true);
            Snapshot(NULL);          // paused, so safe from this thread
            g_catsStart = g_cats;
            g_hoursStart = g_hours;
            g_phase = P_READY;
            Log("ready, waiting for go.txt with runId " + Num(g_spec.runId));
            g_lastWrite = 0;
            Go(S_GATE);
        }
        break;

    case S_GATE:
    {
        if (ou && !ou->isPaused()) ou->userPause(true);
        static DWORD lastPoll = 0;
        if (now - lastPoll < 500) break;
        lastPoll = now;
        std::string go;
        if (ReadFile(g_dir + "\\go.txt", go) && atoi(go.c_str()) == g_spec.runId && g_spec.runId != 0)
        {
            g_phase = P_LIVE;
            g_liveAt = g_lastProgress = g_lastTickAt = now;
            Autopilot_SetEnabled(true);
            ou->userPause(false);
            SetSpeed(true);
            Emit("OTHER", (g_spec.squadName.empty() ? std::string("The squad") : g_spec.squadName) + " set out: " + g_spec.startName);
            Log("go! run " + Num(g_spec.runId) + " is live");
            PollVote(false);   // remember any vote.json from before
            g_lastWrite = 0;
            Go(S_LIVE);
        }
        break;
    }

    case S_LIVE:
    {
        static DWORD lastWatch = 0;
        if (now - lastWatch > 1000 && ou)
        {
            lastWatch = now;
            PollVote(true);
            static DWORD lastPopup = 0;
            if (now - lastPopup > 3000) { lastPopup = now; DismissPopups("live"); }
            // Anything that paused the game (a popup, a hotkey) is undone.
            if (ou->isPaused())
            {
                static DWORD lastSaid = 0;
                if (now - lastSaid > 30000) { lastSaid = now; Log("game was paused, unpausing"); }
                ou->userPause(false);
                SetSpeed(false);
            }
            else if (fabs(ou->getFrameSpeedMultiplier() - g_spec.gameSpeed) > 0.05f)
            {
                static DWORD lastSpeedLog = 0;
                const bool say = now - lastSpeedLog > 60000;
                if (say) lastSpeedLog = now;
                SetSpeed(say);
            }
        }
        if (g_spec.maxRealMinutes > 0 && now - g_liveAt > (DWORD)g_spec.maxRealMinutes * 60000)
            End("timeout", "Time's up! The squad made it to day " + Num(GameDay()) + ".");
        else if (now - g_lastTickAt > 60000 && now - g_lastProgress > 8 * 60000)
        {
            // The autopilot stopped ticking (no squad left to drive).
            const bool none = !ou || !ou->player || ou->player->getAllPlayerCharacters().size() == 0;
            End(none ? "wipe" : "stalled", none ? "Everyone is gone. The run is over." : "The squad stopped responding. The run is over.");
        }
        break;
    }
    default: break;
    }

    if (now - g_lastWrite >= 2000 || g_lastWrite == 0)
    {
        g_lastWrite = now;
        WriteState();
    }
}
}

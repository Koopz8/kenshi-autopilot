// DoctrineProbe.cpp â€” a throwaway KenshiLib plugin that settles the open questions
// blocking v1 of the autopilot. Shaped after KillButton; build with the VC++ 2010
// x64 toolchain, drop the DLL in a .mod folder alongside:
//     RE_Kenshi.json  ->  { "Plugins": [ "DoctrineProbe.dll" ] }
//
// Select a squad of 3+ in game, open the probe window, press each button in order,
// then read RE_Kenshi's debug log.
//
// Answers:
//   Q8  Does writing Tasker::weight / priority survive the AI's next scoring pass?
//   Q9  Which entry point (addGoal / addJob / addOrder) yields which taskPriority?
//   Q5  Can we order a character the player has not selected?
//   Q1  Is ActivePlatoon::periodicUpdate a viable tactical hook?

#include <Debug.h>

#include <kenshi/gui/TitleScreen.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/Tasker.h>
#include <deque>

// KenshiLib's AITaskSystem.h redefines taskPriority (already in Tasker.h), so
// it can't be included next to it. Read the two OrdersReceiver fields we need
// by their offsets from that header instead: ActionDeque orders @0x38 (vptr,
// then std::deque<Tasker*> @+0x8) and lektor<Tasker*> jobs @0x70.
static std::deque<Tasker*>* OrdersOf(OrdersReceiver* r)
{ return r ? reinterpret_cast<std::deque<Tasker*>*>(reinterpret_cast<char*>(r) + 0x38 + 0x8) : NULL; }
static lektor<Tasker*>* JobsOf(OrdersReceiver* r)
{ return r ? reinterpret_cast<lektor<Tasker*>*>(reinterpret_cast<char*>(r) + 0x70) : NULL; }
#include <kenshi/Enums.h>

#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Window.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_Delegate.h>

#include <core/Functions.h>
#include <sstream>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

// VC++ 2010's std::to_string only has long long / unsigned long long / long
// double overloads, so an int or float argument is ambiguous. Use this instead.
template<typename T> static std::string Str(T v) { std::ostringstream o; o << v; return o.str(); }

static const char* PRIORITY_NAMES[] = {
    "TP_JUST_ACTION", "TP_FLUFF", "TP_NON_URGENT", "TP_URGENT", "TP_OBEDIENCE"
};

static std::string PriorityName(taskPriority p)
{
    int i = (int)p;
    return (i >= 0 && i < TP_MAX_SIZE) ? PRIORITY_NAMES[i] : "??";
}

static ActivePlatoon* PlayerSquad()
{
    if (!ou || !ou->player) return NULL;
    return (ActivePlatoon*)ou->player->getCurrentActivePlatoon();
}

static Character* SquadMember(int index)
{
    ActivePlatoon* squad = PlayerSquad();
    if (!squad) return NULL;
    lektor<RootObject*>* things = squad->getThings();
    if (!things || index < 0 || index >= (int)things->size()) return NULL;
    RootObject* o = (*things)[index];
    if (!o || o->getDataType() != CHARACTER) return NULL;   // engine type tag, not RTTI
    return static_cast<Character*>(o);
}

// Dump every permajob slot on a character: slot, TaskType, priority tier, weight.
static void DumpJobs(Character* c, const std::string& tag)
{
    if (!c) { ErrorLog("probe: no character for " + tag); return; }

    std::ostringstream out;
    OrdersReceiver* r = c->getOrdersReciever();
    if (r)
    {
        std::deque<Tasker*>& orders = *OrdersOf(r);
        lektor<Tasker*>& jobs = *JobsOf(r);
        out << "[" << tag << "] orders=" << orders.size() << " jobs=" << jobs.size();
        for (size_t i = 0; i < orders.size(); ++i)
        {
            const Tasker* t = orders[i];
            if (!t) continue;
            out << "\n   order " << i << "  task=" << (int)t->key()
                << "  priority=" << PriorityName(t->priority) << "  weight=" << t->weight;
        }
        for (uint32_t i = 0; i < jobs.size(); ++i)
        {
            const Tasker* t = jobs[i];
            if (!t) continue;
            out << "\n   job " << i << "  task=" << (int)t->key()
                << "  priority=" << PriorityName(t->priority) << "  weight=" << t->weight;
        }
        out << "\n  ";
    }
    out << "[" << tag << "] permajobs=" << c->getPermajobCount();
    for (int slot = 0; slot < c->getPermajobCount(); ++slot)
    {
        const Tasker* t = c->getPermajobData(slot);
        if (!t) continue;
        out << "\n   slot " << slot
            << "  task=" << (int)t->key()
            << "  priority=" << PriorityName(t->priority)
            << "  weight=" << t->weight
            << "  desc=" << t->getDescription();
    }
    DebugLog(out.str());
}

// ---------------------------------------------------------------------------
// Q8 + Q9 â€” does a written weight/priority survive, and what do the three
// entry points actually produce?
// ---------------------------------------------------------------------------

static Tasker* g_watched = NULL;
static float   g_writtenWeight = 0.0f;
static taskPriority g_writtenPriority = TP_JUST_ACTION;

void Probe_IssueThree(MyGUI::WidgetPtr)
{
    Character* c = SquadMember(0);
    if (!c) { ErrorLog("probe: select a squad first"); return; }

    DebugLog("=== Q9: three entry points, same TaskType ===");

    c->clearPermajobs();
    DumpJobs(c, "baseline after clearPermajobs");

    // MOVE_CUS_ORDERED to a spot nearby, not REST: REST with no subject (no
    // bed) crashes the engine inside OrdersReceiver::addOrder (null read at
    // +0x4, seen 2026-12-19). A move needs only a location.
    const Ogre::Vector3 spot = c->getPosition() + Ogre::Vector3(10.0f, 0.0f, 10.0f);

    // addGoal - AI-level goal, no location
    c->addGoal(MOVE_CUS_ORDERED, NULL);
    DumpJobs(c, "after addGoal(MOVE_CUS_ORDERED)");

    c->clearPermajobs();
    c->addJob(MOVE_CUS_ORDERED, NULL, false, false, spot);
    DumpJobs(c, "after addJob(MOVE_CUS_ORDERED)");

    c->clearPermajobs();
    c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, spot);
    DumpJobs(c, "after addOrder(MOVE_CUS_ORDERED)");

    DebugLog("Compare the three priority values above. If addOrder yields "
             "TP_OBEDIENCE and the others do not, Q9 is answered: the tier is "
             "chosen by entry point, not by writing the field.");
}

void Probe_WriteWeight(MyGUI::WidgetPtr)
{
    Character* c = SquadMember(0);
    OrdersReceiver* r = c ? c->getOrdersReciever() : NULL;
    // addOrder lands in the orders deque, not the permajob list, so poke that
    // first; fall back to a permajob slot.
    // A short move finishes within a second, so queue a long one to poke.
    if (c && r && OrdersOf(r)->empty())
        c->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true,
                    c->getPosition() + Ogre::Vector3(300.0f, 0.0f, 300.0f));
    Tasker* t = NULL;
    if (r && !OrdersOf(r)->empty()) t = OrdersOf(r)->front();
    else if (c && c->getPermajobCount() > 0) t = const_cast<Tasker*>(c->getPermajobData(0));
    if (!t)
    {
        ErrorLog("probe: run 'Issue three' first so there is a job to poke");
        return;
    }

    DebugLog("=== Q8: writing weight/priority directly ===");
    DebugLog("before: weight=" + Str(t->weight)
             + " priority=" + PriorityName(t->priority));

    t->weight   = 999.0f;
    t->priority = TP_OBEDIENCE;

    g_watched         = t;
    g_writtenWeight   = t->weight;
    g_writtenPriority = t->priority;

    DebugLog("wrote: weight=999 priority=TP_OBEDIENCE â€” now let the sim run a "
             "few seconds and press 'Recheck'.");
}

void Probe_Recheck(MyGUI::WidgetPtr)
{
    if (!g_watched) { ErrorLog("probe: nothing written yet"); return; }
    {
        // The Tasker may have been finished and freed; only read it if it is
        // still queued on the character we wrote to.
        Character* c = SquadMember(0);
        OrdersReceiver* r = c ? c->getOrdersReciever() : NULL;
        bool queued = false;
        if (r) for (size_t i = 0; i < OrdersOf(r)->size(); ++i) if ((*OrdersOf(r))[i] == g_watched) queued = true;
        if (r) for (uint32_t i = 0; i < JobsOf(r)->size(); ++i) if ((*JobsOf(r))[i] == g_watched) queued = true;
        for (int i = 0; c && i < c->getPermajobCount(); ++i) if (c->getPermajobData(i) == g_watched) queued = true;
        if (!queued) { DebugLog("=== Q8 RESULT === the order finished before the recheck, no answer"); g_watched = NULL; return; }
    }

    const bool weightHeld   = (g_watched->weight   == g_writtenWeight);
    const bool priorityHeld = (g_watched->priority == g_writtenPriority);

    DebugLog(std::string("=== Q8 RESULT ===")
        + "\n  weight   now " + Str(g_watched->weight)
        + (weightHeld   ? "  HELD"      : "  CLOBBERED -> weight is an output, not an input")
        + "\n  priority now " + PriorityName(g_watched->priority)
        + (priorityHeld ? "  HELD"      : "  CLOBBERED -> set it via entry point instead"));

    if (!weightHeld)
        DebugLog("Doctrine's tactical column must work by CHOOSING WHAT TO ISSUE "
                 "and by movePermajob() ordering, not by editing queued tasks.");
}

// ---------------------------------------------------------------------------
// Q5 â€” order a character the player has not selected
// ---------------------------------------------------------------------------

void Probe_OrderUnselected(MyGUI::WidgetPtr)
{
    ActivePlatoon* squad = PlayerSquad();
    if (!squad) { ErrorLog("probe: no active platoon"); return; }

    DebugLog("=== Q5: ordering an unselected character ===");
    DebugLog("squad size = " + Str(squad->getSquadSize()));

    // Roster WITHOUT the selection filter â€” the flag the engine itself exposes.
    lektor<RootObject*> all, selectedOnly;
    squad->getSelectedObjects(all,          (itemType)0, false);
    squad->getSelectedObjects(selectedOnly, (itemType)0, true);
    DebugLog("getSelectedObjects(selectedOnly=false) -> " + Str(all.size())
           + " ; (selectedOnly=true) -> " + Str(selectedOnly.size()));

    // Pick the LAST member, make sure it is NOT selected, then order it.
    Character* victim = SquadMember(squad->getSquadSize() - 1);
    if (!victim) { ErrorLog("probe: could not resolve last member"); return; }
    if (ou->player->isObjectSelected(victim)) ou->player->unselectPlayerCharacter(victim);

    DebugLog("target = " + victim->getName()
           + "  isPlayerCharacter=" + (victim->isPlayerCharacter() ? "yes" : "no")
           + "  selected=" + (ou->player->isObjectSelected(victim) ? "yes" : "no")
           + "  canTakePlayerOrders=" + (victim->canTakePlayerOrdersAtThisTime() ? "yes" : "no"));

    Ogre::Vector3 there = victim->getPosition() + Ogre::Vector3(40, 0, 40);
    const bool problems = victim->checkPlayerOrderForProblems(MOVE_CUS_ORDERED, NULL);
    DebugLog("checkPlayerOrderForProblems -> " + std::string(problems ? "PROBLEMS" : "ok"));

    victim->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, there);
    DumpJobs(victim, "unselected target after addOrder");

    DebugLog("Watch the game: if that character walks and the selection is "
             "unchanged, Q5 is answered â€” selection is a UI filter, not a gate.");
}

// ---------------------------------------------------------------------------
// Q1 â€” is ActivePlatoon::periodicUpdate a usable tactical clock?
// ---------------------------------------------------------------------------

static int   g_tickCount = 0;
static DWORD g_firstTickMs = 0;
static DWORD g_probeThread = 0;

bool (*periodicUpdate_orig)(ActivePlatoon*) = NULL;
bool periodicUpdate_hook(ActivePlatoon* thisptr)
{
    if (thisptr && thisptr->isPlayer)
    {
        if (g_tickCount == 0)
        {
            g_firstTickMs = GetTickCount();
            g_probeThread = GetCurrentThreadId();
        }
        ++g_tickCount;

        // Report once a second's worth of ticks so the log stays readable.
        if ((g_tickCount % 60) == 0)
        {
            DWORD elapsed = GetTickCount() - g_firstTickMs;
            float hz = elapsed ? (1000.0f * g_tickCount / elapsed) : 0.0f;
            DebugLog("periodicUpdate: " + Str(g_tickCount) + " ticks, "
                   + Str(hz) + " Hz, thread " + Str(g_probeThread)
                   + (g_probeThread == GetCurrentThreadId() ? "" : " *** THREAD CHANGED ***")
                   + ", squadDown=" + (thisptr->isWholeSquadDown(0) ? "y" : "n")
                   + ", anyCaptured=" + (thisptr->isAnyoneCaptured() ? "y" : "n")
                   + ", intact=" + (thisptr->isIntact() ? "y" : "n")
                   + ", currentGoal=" + (thisptr->currentGoal ? "set" : "null"));
        }
    }
    return periodicUpdate_orig(thisptr);
}

// ---------------------------------------------------------------------------
// Autorun - presses the four buttons in order with no one at the keyboard.
// On when <Kenshi>/doctrineprobe_autorun.txt exists (tools/dev.ps1 -Probe).
// Starts once a player squad is loaded; ends with "PROBE DONE".
// ---------------------------------------------------------------------------

static bool  g_autorun = false;
static int   g_autoStep = 0;
static DWORD g_autoAt = 0;
static Character*    g_q5Victim = NULL;
static Ogre::Vector3 g_q5Start;

static bool FileNextToExe(const char* name)
{
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    std::string dir(exe);
    for (int up = 0; up < 2; ++up)
    {
        const size_t slash = dir.find_last_of("\\/");
        if (slash == std::string::npos) break;
        dir.erase(slash);
        if (GetFileAttributesA((dir + "\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return GetFileAttributesA(name) != INVALID_FILE_ATTRIBUTES;
}

static void AutoFrame(float)
{
    if (!g_autorun || g_autoStep < 0) return;
    const DWORD now = GetTickCount();
    if (now < g_autoAt) return;

    switch (g_autoStep)
    {
    case 0:   // wait for a loaded squad, then let the world settle
        if (SquadMember(0)) { DebugLog("probe autorun: squad found, settling"); g_autoAt = now + 10000; g_autoStep = 1; }
        break;
    case 1: Probe_IssueThree(NULL);  g_autoAt = now + 1000; g_autoStep = 2; break;
    case 2: Probe_WriteWeight(NULL); g_autoAt = now + 5000; g_autoStep = 3; break;
    case 3: Probe_Recheck(NULL);     g_autoAt = now + 500;  g_autoStep = 4; break;
    case 4:
    {
        ActivePlatoon* squad = PlayerSquad();
        g_q5Victim = squad ? SquadMember(squad->getSquadSize() - 1) : NULL;
        if (g_q5Victim) g_q5Start = g_q5Victim->getPosition();
        Probe_OrderUnselected(NULL);
        g_autoAt = now + 8000; g_autoStep = 5;
        break;
    }
    case 5:
        if (g_q5Victim)
        {
            const float moved = g_q5Victim->getPosition().distance(g_q5Start);
            DebugLog("=== Q5 RESULT === unselected character moved " + Str(moved)
                   + (moved > 5.0f ? " units -> it took the order: selection is a UI filter, not a gate"
                                   : " units -> it did NOT move"));
        }
        DebugLog("PROBE DONE");
        g_autoStep = -1;
        break;
    }
}

// ---------------------------------------------------------------------------

TitleScreen* (*TitleScreen_orig)(TitleScreen*) = NULL;
TitleScreen* TitleScreen_hook(TitleScreen* thisptr)
{
    TitleScreen* ts = TitleScreen_orig(thisptr);

    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();
    MyGUI::Window* w = gui->createWidgetReal<MyGUI::Window>(
        "Kenshi_WindowCX", 0.02, 0.25, 0.22, 0.34,
        MyGUI::Align::Default, "Window", "DoctrineProbeWindow");
    w->setCaption("Doctrine Probe");

    struct { const char* label; void (*cb)(MyGUI::WidgetPtr); float y; } buttons[] = {
        { "Q9  Issue three ways",     Probe_IssueThree,      0.02f },
        { "Q8  Write weight",         Probe_WriteWeight,     0.26f },
        { "Q8  Recheck",              Probe_Recheck,         0.50f },
        { "Q5  Order unselected",     Probe_OrderUnselected, 0.74f },
    };

    for (int i = 0; i < 4; ++i)
    {
        MyGUI::Button* b = w->getClientWidget()->createWidgetReal<MyGUI::Button>(
            "Kenshi_Button1", 0.05, buttons[i].y, 0.90, 0.20,
            MyGUI::Align::Default);
        b->setCaption(buttons[i].label);
        b->eventMouseButtonClick += MyGUI::newDelegate(buttons[i].cb);
    }

    static bool subscribed = false;
    if (g_autorun && !subscribed)
    {
        subscribed = true;
        gui->eventFrameStart += MyGUI::newDelegate(AutoFrame);
    }

    return ts;
}

__declspec(dllexport) void startPlugin()
{
    if (KenshiLib::SUCCESS != KenshiLib::AddHook(
            KenshiLib::GetRealAddress(&TitleScreen::_CONSTRUCTOR),
            TitleScreen_hook, &TitleScreen_orig))
        ErrorLog("DoctrineProbe: could not hook TitleScreen");

    if (KenshiLib::SUCCESS != KenshiLib::AddHook(
            KenshiLib::GetRealAddress(&ActivePlatoon::_NV_periodicUpdate),
            periodicUpdate_hook, &periodicUpdate_orig))
        ErrorLog("DoctrineProbe: could not hook ActivePlatoon::periodicUpdate");

    g_autorun = FileNextToExe("doctrineprobe_autorun.txt");
    DebugLog(g_autorun ? "DoctrineProbe loaded (autorun on)." : "DoctrineProbe loaded.");
}

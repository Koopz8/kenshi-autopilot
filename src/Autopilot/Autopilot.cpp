// Autopilot.cpp — plugin entry, tactical clock, and the doctrine panel.
//
// This is v2a from the design doc's build order: doctrine's posture half only.
// No planner, no campaigns, no interrupts yet. The gate it has to pass is
// simple and behavioural — move the Caution slider, and the next fight looks
// different. If that doesn't feel real, nothing built on top of it will.

#include "Chronicle.h"
#include "KenshiBets.h"
#include "Director.h"
#include "Conquest.h"
#include "Captivity.h"
#include "Training.h"
#include "Goals.h"
#include "Fate.h"
#include "Doctrine.h"
#include "SelfTest.h"
#include "Brain.h"
#include "Journey.h"
#include "Loot.h"
#include "Recruit.h"
#include "Trade.h"
#include "Hunt.h"
#include "Squads.h"
#include "Captives.h"
#include "Activities.h"

#include <Debug.h>

#include <kenshi/gui/TitleScreen.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>

#include <mygui/MyGUI_Gui.h>
#include <mygui/MyGUI_Window.h>
#include <mygui/MyGUI_Button.h>
#include <mygui/MyGUI_TextBox.h>
#include <mygui/MyGUI_ScrollBar.h>
#include <mygui/MyGUI_Delegate.h>

#include <core/Functions.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace
{
    // Kenshi skin names, all checked against data/gui/templates/kenshi_templates.xml.
    // (Kenshi_TextBox does not exist there; Kenshi_TextboxStandardText is the plain
    // dark-text label the game uses.)
    // MyGUI falls back loudly (a missing skin throws) rather than silently, so a
    // wrong name here shows up immediately at startup rather than as a blank panel.
    const char* SKIN_WINDOW = "Kenshi_WindowCX";
    const char* SKIN_BUTTON = "Kenshi_Button1";
    const char* SKIN_SCROLL = "Kenshi_ScrollBarH";
    const char* SKIN_TEXT   = "Kenshi_TextboxStandardText";
    const char* SKIN_SMALL  = "Kenshi_TextboxStandardText_Small";
    const char* FONT_SMALL  = "Kenshi_StandardFont_Small";

    // Buttons default to a big painted font; the panel uses the small one.
    void Small(MyGUI::Button* b) { if (b) b->setFontName(FONT_SMALL); }

    // NOTE: Kenshi's own MyGUI::Slider wrapper (kenshi/gui/MyGUI_Slider.h) is
    // reconstructed for LAYOUT ONLY — every one of its methods is no_addr, so a
    // plugin cannot call setScrollRange / getScrollValue on it. Build sliders
    // from plain MyGUI::ScrollBar, which is fully available in the bundled
    // MyGUI headers.

    bool  g_enabled   = false;
    float g_accum     = 0.0f;
    const float TICK_INTERVAL = 0.5f;      // 2 Hz
    DWORD g_lastTickMs = 0;

    MyGUI::TextBox* g_postureLabel = NULL;
    MyGUI::TextBox* g_thoughtLabel = NULL;
    MyGUI::TextBox* g_chronicleLabel = NULL;
    std::string g_shownChronicle;
    std::string     g_shownThoughts;
    MyGUI::Button*  g_enableButton = NULL;
    MyGUI::Button*  g_travelButton = NULL;
    MyGUI::Button*  g_openButton = NULL;
    MyGUI::Window*  g_window = NULL;
    std::string     g_shownStatus;
    bool            g_fatePending = false;   // roll a new run on the next tick

    std::string StatusText()
    {
        const std::string shot = Director::Shot();
        const std::string chains = Captivity::Status();
        const std::string war = !chains.empty() ? chains : Conquest::Status();
        const std::string tr = Training::Status();
        const std::string fate = Fate::Status();
        return (fate.empty() ? std::string() : fate + "\n") + Doctrine::CurrentPosture().describe() + "\n" + (war.empty() ? Journey::Status() : war) + (shot.empty() ? std::string() : "\n" + shot)
               + (tr.empty() ? std::string() : "\n" + tr);
    }

    struct SliderBinding
    {
        MyGUI::ScrollBar* bar;
        float Doctrine::Traits::* field;
        const char* label;
        MyGUI::TextBox* value;
    };
    SliderBinding g_sliders[6];
    int g_sliderCount = 0;

    void RefreshReadout()
    {
        if (g_postureLabel)
        {
            g_shownStatus = StatusText();
            g_postureLabel->setCaption(g_shownStatus);
        }
        if (g_travelButton)
            g_travelButton->setCaption(Journey::Enabled() ? "Travel: ON" : "Travel: OFF");

        for (int i = 0; i < g_sliderCount; ++i)
        {
            if (!g_sliders[i].value) continue;
            const float v = Doctrine::Current().*(g_sliders[i].field);
            char buf[32];
            sprintf_s(buf, sizeof(buf), "%d%%", (int)(v * 100.0f + 0.5f));
            g_sliders[i].value->setCaption(buf);
        }
        if (g_enableButton)
            g_enableButton->setCaption(g_enabled ? "Engaged" : "Engage");
        if (g_openButton)
            g_openButton->setCaption(g_enabled ? "Autopilot *" : "Autopilot");
    }

    void OnSliderMoved(MyGUI::ScrollBar* sender, size_t pos)
    {
        Doctrine::Traits t = Doctrine::Current();
        for (int i = 0; i < g_sliderCount; ++i)
        {
            if (g_sliders[i].bar == sender)
            {
                t.*(g_sliders[i].field) = (float)pos / 100.0f;
                break;
            }
        }
        Doctrine::SetTraits(t);          // recomputes posture, clears the apply cache
        RefreshReadout();
    }

    void ApplyPresetToUI(const Doctrine::Traits& t)
    {
        Doctrine::SetTraits(t);
        for (int i = 0; i < g_sliderCount; ++i)
            if (g_sliders[i].bar)
                g_sliders[i].bar->setScrollPosition(
                    (size_t)(t.*(g_sliders[i].field) * 100.0f + 0.5f));
        RefreshReadout();
    }

    void OnPreset(MyGUI::WidgetPtr sender)
    {
        // Preset index rides in the widget's user string, set at creation.
        const std::string& s = sender->getUserString("preset");
        if (s.empty()) return;
        ApplyPresetToUI(Doctrine::GetPreset((Doctrine::Preset)atoi(s.c_str())));
    }

    MyGUI::Button* g_activityButtons[Activities::COUNT] = { 0 };

    void RefreshActivities()
    {
        for (int i = 0; i < Activities::COUNT; ++i)
            if (g_activityButtons[i])
            {
                const bool on = Activities::On((Activities::Id)i);
                g_activityButtons[i]->setCaption(std::string(on ? "[x] " : "[  ] ") + Activities::Name((Activities::Id)i));
                g_activityButtons[i]->setStateSelected(on);
            }
    }

    MyGUI::Button* g_targetsButton = NULL;
    MyGUI::Button* g_goalButton = NULL;
    enum { TAB_STATUS, TAB_JOBS, TAB_DOCTRINE, TAB_STORY, TAB_COUNT };
    MyGUI::Button* g_tabButtons[TAB_COUNT] = { 0 };
    MyGUI::Widget* g_pages[TAB_COUNT] = { 0 };

    void ShowTab(int t)
    {
        for (int i = 0; i < TAB_COUNT; ++i)
        {
            if (g_pages[i]) g_pages[i]->setVisible(i == t);
            if (g_tabButtons[i]) g_tabButtons[i]->setStateSelected(i == t);
        }
    }
    void OnTab(MyGUI::WidgetPtr sender)
    {
        const std::string& s = sender->getUserString("tab");
        if (!s.empty()) ShowTab(atoi(s.c_str()));
    }
    void OnToggleWindow(MyGUI::WidgetPtr)
    {
        if (g_window) g_window->setVisible(!g_window->getVisible());
    }
    void OnWindowButton(MyGUI::Window* w, const std::string& name)
    {
        if (name == "close" && w) w->setVisible(false);
    }
    void RefreshGoal()
    {
        if (g_goalButton) g_goalButton->setCaption(Goals::Name(Goals::Current()));
        if (g_targetsButton) g_targetsButton->setCaption(Hunt::ModeName(Hunt::Mode()));
    }
    void OnCycleGoal(MyGUI::WidgetPtr)
    {
        Goals::Cycle();
        const int preset = Goals::DoctrineOf(Goals::Current());
        if (preset >= 0) ApplyPresetToUI(Doctrine::GetPreset((Doctrine::Preset)preset));
        RefreshActivities();
        RefreshGoal();
        RefreshReadout();
    }
    void OnCycleTargets(MyGUI::WidgetPtr)
    {
        Hunt::CycleMode();
        Goals::MarkCustom();
        RefreshGoal();
        DebugLog(std::string("hunt: targets now ") + Hunt::ModeName(Hunt::Mode()));
    }

    void OnToggleActivity(MyGUI::WidgetPtr sender)
    {
        const std::string& s = sender->getUserString("activity");
        if (s.empty()) return;
        Activities::Toggle((Activities::Id)atoi(s.c_str()));
        Goals::MarkCustom();
        RefreshGoal();
        RefreshActivities();
        RefreshReadout();
    }

    void OnToggleTravel(MyGUI::WidgetPtr)
    {
        Journey::SetEnabled(!Journey::Enabled());
        Goals::MarkCustom();
        RefreshGoal();
        RefreshActivities();
        RefreshReadout();
    }

    void OnToggleEnabled(MyGUI::WidgetPtr)
    {
        g_enabled = !g_enabled;
        if (g_enabled) { Chronicle::StartSession("Autopilot engaged"); g_fatePending = true; }
        else Director::Stop();
        DebugLog(g_enabled ? "autopilot: engaged" : "autopilot: disengaged");
        RefreshReadout();
    }
}

// ---------------------------------------------------------------------------
// Tactical clock — ActivePlatoon::periodicUpdate, filtered to player squads.
// Design doc §4: this fires once per SQUAD, not once per character per frame.
// ---------------------------------------------------------------------------

bool g_testNoPosture = false;   // self-test bisect switch
bool (*periodicUpdate_orig)(ActivePlatoon*) = NULL;
bool periodicUpdate_hook(ActivePlatoon* thisptr)
{
    if (g_enabled && thisptr && thisptr->isPlayer && thisptr != Squads::Lead())
    {
        // Not the squad being driven: escorts we made follow it.
        static int s_seen = 0;
        if (Squads::IsEscort(thisptr) && s_seen < 2) { ++s_seen; DebugLog("squads: escort squad is ticking"); }
        if (Squads::IsEscort(thisptr)) Squads::Follow(thisptr, Squads::Lead());
    }
    else if (g_enabled && thisptr && thisptr->isPlayer)
    {
        SelfTest::NoteTick();

        // periodicUpdate's own cadence is not contractually 2 Hz, so gate on
        // wall time rather than trusting the call rate. The probe will tell us
        // the real rate; until then this is the safe assumption.
        const DWORD now = GetTickCount();
        if (now - g_lastTickMs >= (DWORD)(TICK_INTERVAL * 1000.0f))
        {
            g_lastTickMs = now;
            // Re-sending posture toggles cancels a fresh attack order (seen
            // 2026-12-19: a picked fight never started until posture was held
            // off), so leave the squad alone while one of our orders is live.
            if (!g_testNoPosture && !Hunt::Busy() && !Brain::Busy() && !Captives::Busy())
                Doctrine::ApplyPostureToSquad(thisptr, Doctrine::CurrentPosture());
            // While a fight we picked is starting, the medic would pull fighters
            // off to patch each other up; the reflexes resume once it's on.
            if (!Hunt::Busy() && !Captives::Busy()) Brain::Tick(thisptr);
            // A fight we just picked hasn't flagged anyone as in combat yet.
            Loot::Tick(thisptr, Brain::Busy() || Hunt::Busy());
            Captives::Tick(thisptr, Brain::Busy() || Hunt::Busy() || Loot::Busy());
            Recruit::Tick(thisptr, Brain::Busy() || Loot::Busy() || Hunt::Busy() || Captives::Busy() || Captivity::Busy());
            Trade::Tick(thisptr, Brain::Busy() || Loot::Busy() || Captivity::Busy());
            Hunt::Tick(thisptr, Brain::Busy() || Loot::Busy() || Trade::Busy() || Captivity::Busy());
            Conquest::Tick(thisptr, Brain::Busy() || Loot::Busy() || Trade::Busy() || Captives::Busy() || Captivity::Busy());
            Journey::Tick(thisptr, Brain::Busy() || Loot::Busy() || Trade::Busy() || Hunt::Busy() || Captives::Busy() || Conquest::Busy() || Captivity::Busy());
            // Training only fills idle time: not while walking somewhere either.
            Training::Tick(thisptr, Brain::Busy() || Loot::Busy() || Trade::Busy() || Hunt::Busy() || Captives::Busy()
                                    || Conquest::Busy() || Captivity::Busy() || Journey::Travelling());
            Squads::Tick(thisptr, Brain::Busy() || Loot::Busy() || Trade::Busy());
            Chronicle::Tick(thisptr);
            KenshiBets::Tick(thisptr);
            {
                const lektor<Character*>& all = ou->player->getAllPlayerCharacters();
                Character* pcs[64]; int pn = 0;
                for (uint32_t i = 0; i < all.size() && pn < 64; ++i) if (all[i]) pcs[pn++] = all[i];
                Captivity::Tick(pcs, pn);
            }
            Director::Tick(thisptr);

            // Fate: a fresh crew each time the autopilot is engaged (not in
            // the self-test, which needs its switches left alone).
            static int shownGoal = -1; static std::string shownMood;
            if (g_fatePending) { g_fatePending = false; if (!SelfTest::Active() && !KenshiBets::Active()) Fate::NewRun(); }
            Fate::Tick();
            if ((int)Goals::Current() != shownGoal || Fate::Mood() != shownMood)
            {
                shownGoal = (int)Goals::Current(); shownMood = Fate::Mood();
                ApplyPresetToUI(Doctrine::Current());
                RefreshActivities();
                RefreshGoal();
            }
            if (g_chronicleLabel)
            {
                const std::string ch = Chronicle::Tally() + "\n\n" + Chronicle::Recent(9);
                if (ch != g_shownChronicle) { g_shownChronicle = ch; g_chronicleLabel->setCaption(ch); }
            }
            const std::string st = StatusText();
            if (g_postureLabel && st != g_shownStatus) { g_shownStatus = st; g_postureLabel->setCaption(st); }
            const std::string th = Brain::Thoughts();
            if (g_thoughtLabel && th != g_shownThoughts) { g_shownThoughts = th; g_thoughtLabel->setCaption(th); }
        }
    }
    return periodicUpdate_orig(thisptr);
}

// Hooks for SelfTest.cpp.
void Autopilot_SetEnabled(bool on)
{
    if (on == g_enabled) return;
    g_enabled = on;
    DebugLog(g_enabled ? "autopilot: engaged" : "autopilot: disengaged");
    if (g_enabled) { Chronicle::StartSession("Autopilot engaged"); g_fatePending = true; }
    else Director::Stop();
    RefreshReadout();
}
bool Autopilot_PanelBuilt() { return g_enableButton != NULL; }
// Kenshi Bets stream mode: no panel, no toggle button on screen.
static bool g_streamMode = false;
void Autopilot_SetStreamMode(bool on)
{
    g_streamMode = on;
    if (g_window) g_window->setVisible(!on);
    if (g_openButton) g_openButton->setVisible(!on);
}
static bool g_titleSeen = false;
bool Autopilot_TitleSeen()   { return g_titleSeen; }

// ---------------------------------------------------------------------------
// Frame clock - only used to drive the self-test. MyGUI's frame event fires on
// every frame from the title screen on (GameWorld's main loop doesn't run at
// the title screen, so it can't be used to start a load).
// ---------------------------------------------------------------------------

static void OnGuiFrame(float)
{
    static bool logged = false;
    if (!logged) { logged = true; DebugLog("frame clock running"); }
    if (SelfTest::Active()) SelfTest::Frame();
    if (KenshiBets::Active()) KenshiBets::Frame();
}

// ---------------------------------------------------------------------------
// Panel
// ---------------------------------------------------------------------------

static MyGUI::ScrollBar* MakeSlider(MyGUI::Widget* parent, const char* label,
                                    float Doctrine::Traits::* field, float y)
{
    MyGUI::TextBox* name = parent->createWidgetReal<MyGUI::TextBox>(
        SKIN_SMALL, 0.0f, y, 0.40f, 0.085f, MyGUI::Align::Default);
    name->setCaption(label);

    MyGUI::TextBox* val = parent->createWidgetReal<MyGUI::TextBox>(
        SKIN_SMALL, 0.88f, y, 0.12f, 0.085f, MyGUI::Align::Default);

    MyGUI::ScrollBar* bar = parent->createWidgetReal<MyGUI::ScrollBar>(
        SKIN_SCROLL, 0.40f, y + 0.01f, 0.46f, 0.065f, MyGUI::Align::Default);
    bar->setScrollRange(101);                       // 0..100 inclusive
    bar->setScrollPosition((size_t)(Doctrine::Current().*field * 100.0f + 0.5f));
    bar->eventScrollChangePosition += MyGUI::newDelegate(OnSliderMoved);

    SliderBinding b = { bar, field, label, val };
    g_sliders[g_sliderCount++] = b;
    return bar;
}

TitleScreen* (*TitleScreen_orig)(TitleScreen*) = NULL;
TitleScreen* TitleScreen_hook(TitleScreen* thisptr)
{
    TitleScreen* ts = TitleScreen_orig(thisptr);
    g_titleSeen = true;
    DebugLog("title screen up, building panel");
    {
        static bool subscribed = false;
        if ((SelfTest::Active() || KenshiBets::Active()) && !subscribed && MyGUI::Gui::getInstancePtr())
        {
            subscribed = true;
            MyGUI::Gui::getInstancePtr()->eventFrameStart += MyGUI::newDelegate(OnGuiFrame);
        }
    }

    // A MyGUI exception escaping this hook unwinds into the game's own
    // TitleScreen construction, so catch everything and say which step broke.
    const char* step = "window";
    try
    {
    MyGUI::Gui* gui = MyGUI::Gui::getInstancePtr();

    // One compact window with tabs, plus a small button that opens and
    // closes it. The window's own X hides it too.
    step = "toggle button";
    g_openButton = gui->createWidgetReal<MyGUI::Button>(
        SKIN_BUTTON, 0.004f, 0.30f, 0.075f, 0.032f, MyGUI::Align::Default, "Main", "AutopilotOpenButton");
    Small(g_openButton);
    g_openButton->eventMouseButtonClick += MyGUI::newDelegate(OnToggleWindow);

    step = "window";
    g_window = gui->createWidgetReal<MyGUI::Window>(
        SKIN_WINDOW, 0.004f, 0.335f, 0.21f, 0.46f,
        MyGUI::Align::Default, "Window", "AutopilotWindow");
    g_window->setCaption("Autopilot");
    g_window->eventWindowButtonPressed += MyGUI::newDelegate(OnWindowButton);
    MyGUI::Widget* client = g_window->getClientWidget();

    step = "top row";
    g_enableButton = client->createWidgetReal<MyGUI::Button>(
        SKIN_BUTTON, 0.02f, 0.01f, 0.47f, 0.075f, MyGUI::Align::Default);
    Small(g_enableButton);
    g_enableButton->eventMouseButtonClick += MyGUI::newDelegate(OnToggleEnabled);
    g_goalButton = client->createWidgetReal<MyGUI::Button>(
        SKIN_BUTTON, 0.51f, 0.01f, 0.47f, 0.075f, MyGUI::Align::Default);
    Small(g_goalButton);
    g_goalButton->eventMouseButtonClick += MyGUI::newDelegate(OnCycleGoal);

    step = "tabs";
    const char* tabNames[TAB_COUNT] = { "Status", "Jobs", "Doctrine", "Story" };
    for (int i = 0; i < TAB_COUNT; ++i)
    {
        MyGUI::Button* b = client->createWidgetReal<MyGUI::Button>(
            SKIN_BUTTON, 0.02f + 0.24f * i, 0.095f, 0.235f, 0.065f, MyGUI::Align::Default);
        Small(b);
        b->setCaption(tabNames[i]);
        char idx[8]; sprintf_s(idx, sizeof(idx), "%d", i);
        b->setUserString("tab", idx);
        b->eventMouseButtonClick += MyGUI::newDelegate(OnTab);
        g_tabButtons[i] = b;
        g_pages[i] = client->createWidgetReal<MyGUI::Widget>(
            "PanelEmpty", 0.02f, 0.17f, 0.96f, 0.82f, MyGUI::Align::Default);
    }

    step = "status page";
    {
        MyGUI::Widget* pg = g_pages[TAB_STATUS];
        g_postureLabel = pg->createWidgetReal<MyGUI::TextBox>(SKIN_SMALL, 0.0f, 0.0f, 1.0f, 0.40f, MyGUI::Align::Default);
        g_thoughtLabel = pg->createWidgetReal<MyGUI::TextBox>(SKIN_SMALL, 0.0f, 0.42f, 1.0f, 0.58f, MyGUI::Align::Default);
        g_thoughtLabel->setCaption(Brain::Thoughts());
    }

    step = "jobs page";
    {
        MyGUI::Widget* pg = g_pages[TAB_JOBS];
        const int n = Activities::COUNT;
        const int rows = (n + 1) / 2;
        const float rowH = 0.86f / rows;
        for (int i = 0; i < n; ++i)
        {
            MyGUI::Button* b = pg->createWidgetReal<MyGUI::Button>(
                SKIN_BUTTON, (i % 2) ? 0.505f : 0.0f, rowH * (i / 2), 0.495f, rowH * 0.92f, MyGUI::Align::Default);
            Small(b);
            char idx[8]; sprintf_s(idx, sizeof(idx), "%d", i);
            b->setUserString("activity", idx);
            b->eventMouseButtonClick += MyGUI::newDelegate(OnToggleActivity);
            g_activityButtons[i] = b;
        }
        g_targetsButton = pg->createWidgetReal<MyGUI::Button>(
            SKIN_BUTTON, 0.0f, 0.88f, 1.0f, 0.11f, MyGUI::Align::Default);
        Small(g_targetsButton);
        g_targetsButton->eventMouseButtonClick += MyGUI::newDelegate(OnCycleTargets);
        RefreshActivities();
    }

    step = "doctrine page";
    {
        MyGUI::Widget* pg = g_pages[TAB_DOCTRINE];
        g_sliderCount = 0;
        MakeSlider(pg, "Aggression",    &Doctrine::Traits::aggression,    0.00f);
        MakeSlider(pg, "Caution",       &Doctrine::Traits::caution,       0.10f);
        MakeSlider(pg, "Greed",         &Doctrine::Traits::greed,         0.20f);
        MakeSlider(pg, "Curiosity",     &Doctrine::Traits::curiosity,     0.30f);
        MakeSlider(pg, "Loyalty",       &Doctrine::Traits::loyalty,       0.40f);
        MakeSlider(pg, "Improvisation", &Doctrine::Traits::improvisation, 0.50f);
        for (int i = 0; i < Doctrine::PRESET_COUNT; ++i)
        {
            MyGUI::Button* b = pg->createWidgetReal<MyGUI::Button>(
                SKIN_BUTTON, 0.333f * (i % 3), 0.64f + 0.13f * (i / 3), 0.325f, 0.115f, MyGUI::Align::Default);
            Small(b);
            b->setCaption(Doctrine::GetPresetName((Doctrine::Preset)i));
            char idx[8]; sprintf_s(idx, sizeof(idx), "%d", i);
            b->setUserString("preset", idx);
            b->eventMouseButtonClick += MyGUI::newDelegate(OnPreset);
        }
    }

    step = "story page";
    g_chronicleLabel = g_pages[TAB_STORY]->createWidgetReal<MyGUI::TextBox>(
        SKIN_SMALL, 0.0f, 0.0f, 1.0f, 1.0f, MyGUI::Align::Default);
    // No in-game clock exists on the title screen (reading it crashed), so
    // the tally waits for the first tick.
    g_chronicleLabel->setCaption("The squad's story starts when a game is loaded.");

    step = "readout";
    ShowTab(TAB_STATUS);
    Doctrine::SetTraits(Doctrine::GetPreset(Doctrine::PRESET_BALANCED));
    RefreshGoal();
    RefreshReadout();
    if (g_streamMode || KenshiBets::Active()) { g_window->setVisible(false); g_openButton->setVisible(false); }
    DebugLog("panel built");
    }
    catch (const std::exception& e)
    {
        g_enableButton = NULL; g_travelButton = NULL; g_postureLabel = NULL; g_thoughtLabel = NULL; g_sliderCount = 0;
        ErrorLog(std::string("panel failed at ") + step + ": " + e.what());
    }
    catch (...)
    {
        g_enableButton = NULL; g_travelButton = NULL; g_postureLabel = NULL; g_thoughtLabel = NULL; g_sliderCount = 0;
        ErrorLog(std::string("panel failed at ") + step + " (unknown exception)");
    }

    return ts;
}

__declspec(dllexport) void startPlugin()
{
    if (KenshiLib::SUCCESS != KenshiLib::AddHook(
            KenshiLib::GetRealAddress(&TitleScreen::_CONSTRUCTOR),
            TitleScreen_hook, &TitleScreen_orig))
        ErrorLog("could not hook TitleScreen");

    if (KenshiLib::SUCCESS != KenshiLib::AddHook(
            KenshiLib::GetRealAddress(&ActivePlatoon::_NV_periodicUpdate),
            periodicUpdate_hook, &periodicUpdate_orig))
        ErrorLog("could not hook ActivePlatoon::periodicUpdate");

    SelfTest::Init();
    KenshiBets::Init();
    Chronicle::SetListener(KenshiBets::OnChronicle);

    DebugLog("Autopilot v2c (posture, reflexes, travel) loaded.");
}

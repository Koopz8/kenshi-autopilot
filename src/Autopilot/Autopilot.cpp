// Autopilot.cpp — plugin entry, tactical clock, and the doctrine panel.
//
// This is v2a from the design doc's build order: doctrine's posture half only.
// No planner, no campaigns, no interrupts yet. The gate it has to pass is
// simple and behavioural — move the Caution slider, and the next fight looks
// different. If that doesn't feel real, nothing built on top of it will.

#include "Chronicle.h"
#include "Director.h"
#include "Conquest.h"
#include "Captivity.h"
#include "Training.h"
#include "Goals.h"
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
    std::string     g_shownStatus;

    std::string StatusText()
    {
        const std::string shot = Director::Shot();
        const std::string chains = Captivity::Status();
        const std::string war = !chains.empty() ? chains : Conquest::Status();
        const std::string tr = Training::Status();
        return Doctrine::CurrentPosture().describe() + "\n" + (war.empty() ? Journey::Status() : war) + (shot.empty() ? std::string() : "\n" + shot)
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
            g_enableButton->setCaption(g_enabled ? "Autopilot: ON" : "Autopilot: OFF");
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
                g_activityButtons[i]->setCaption(std::string(Activities::Name((Activities::Id)i))
                    + (Activities::On((Activities::Id)i) ? ": ON" : ": off"));
    }

    MyGUI::Button* g_targetsButton = NULL;
    MyGUI::Button* g_goalButton = NULL;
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
        if (g_enabled) Chronicle::StartSession("Autopilot engaged");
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
            {
                const lektor<Character*>& all = ou->player->getAllPlayerCharacters();
                Character* pcs[64]; int pn = 0;
                for (uint32_t i = 0; i < all.size() && pn < 64; ++i) if (all[i]) pcs[pn++] = all[i];
                Captivity::Tick(pcs, pn);
            }
            Director::Tick(thisptr);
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
    if (g_enabled) Chronicle::StartSession("Autopilot engaged");
    else Director::Stop();
    RefreshReadout();
}
bool Autopilot_PanelBuilt() { return g_enableButton != NULL; }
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
}

// ---------------------------------------------------------------------------
// Panel
// ---------------------------------------------------------------------------

static MyGUI::ScrollBar* MakeSlider(MyGUI::Widget* parent, const char* label,
                                    float Doctrine::Traits::* field, float y)
{
    MyGUI::TextBox* name = parent->createWidgetReal<MyGUI::TextBox>(
        SKIN_TEXT, 0.04f, y, 0.44f, 0.045f, MyGUI::Align::Default);
    name->setCaption(label);

    MyGUI::TextBox* val = parent->createWidgetReal<MyGUI::TextBox>(
        SKIN_TEXT, 0.84f, y, 0.14f, 0.045f, MyGUI::Align::Default);

    MyGUI::ScrollBar* bar = parent->createWidgetReal<MyGUI::ScrollBar>(
        SKIN_SCROLL, 0.48f, y, 0.34f, 0.045f, MyGUI::Align::Default);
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
        if (SelfTest::Active() && !subscribed && MyGUI::Gui::getInstancePtr())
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
    MyGUI::Window* w = gui->createWidgetReal<MyGUI::Window>(
        SKIN_WINDOW, 0.02f, 0.14f, 0.26f, 0.66f,
        MyGUI::Align::Default, "Window", "AutopilotDoctrineWindow");
    w->setCaption("Autopilot — Doctrine");
    MyGUI::Widget* client = w->getClientWidget();

    step = "sliders";
    g_sliderCount = 0;
    MakeSlider(client, "Aggression",    &Doctrine::Traits::aggression,    0.025f);
    MakeSlider(client, "Caution",       &Doctrine::Traits::caution,       0.08f);
    MakeSlider(client, "Greed",         &Doctrine::Traits::greed,         0.135f);
    MakeSlider(client, "Curiosity",     &Doctrine::Traits::curiosity,     0.19f);
    MakeSlider(client, "Loyalty",       &Doctrine::Traits::loyalty,       0.245f);
    MakeSlider(client, "Improvisation", &Doctrine::Traits::improvisation, 0.30f);

    step = "preset buttons";
    // Presets, two rows of three.
    for (int i = 0; i < Doctrine::PRESET_COUNT; ++i)
    {
        const float x = 0.04f + 0.31f * (i % 3);
        const float y = 0.37f + 0.06f * (i / 3);
        MyGUI::Button* b = client->createWidgetReal<MyGUI::Button>(
            SKIN_BUTTON, x, y, 0.29f, 0.052f, MyGUI::Align::Default);
        b->setCaption(Doctrine::GetPresetName((Doctrine::Preset)i));
        char idx[8]; sprintf_s(idx, sizeof(idx), "%d", i);
        b->setUserString("preset", idx);
        b->eventMouseButtonClick += MyGUI::newDelegate(OnPreset);
    }

    // Legibility line — design doc §7.5. Right now it only reports posture;
    // once the planner exists this is where the FitnessSelector scores go.
    step = "posture label";
    g_postureLabel = client->createWidgetReal<MyGUI::TextBox>(
        SKIN_TEXT, 0.04f, 0.50f, 0.92f, 0.10f, MyGUI::Align::Default);

    // What the squad's reflexes are doing, newest line first.
    step = "thought label";
    g_thoughtLabel = client->createWidgetReal<MyGUI::TextBox>(
        SKIN_TEXT, 0.04f, 0.61f, 0.92f, 0.24f, MyGUI::Align::Default);
    g_thoughtLabel->setCaption(Brain::Thoughts());

    g_enableButton = client->createWidgetReal<MyGUI::Button>(
        SKIN_BUTTON, 0.04f, 0.87f, 0.55f, 0.08f, MyGUI::Align::Default);
    g_enableButton->eventMouseButtonClick += MyGUI::newDelegate(OnToggleEnabled);

    step = "travel button";
    g_travelButton = client->createWidgetReal<MyGUI::Button>(
        SKIN_BUTTON, 0.61f, 0.87f, 0.35f, 0.08f, MyGUI::Align::Default);
    g_travelButton->eventMouseButtonClick += MyGUI::newDelegate(OnToggleTravel);

    step = "activities window";
    {
        const int n = Activities::COUNT + 2;      // last rows: the goal, who to pick fights with
        MyGUI::Window* aw = gui->createWidgetReal<MyGUI::Window>(
            SKIN_WINDOW, 0.29f, 0.14f, 0.13f, 0.06f + 0.045f * n,
            MyGUI::Align::Default, "Window", "AutopilotActivitiesWindow");
        aw->setCaption("Activities");
        MyGUI::Widget* ac = aw->getClientWidget();
        for (int i = 0; i < n; ++i)
        {
            if (i == Activities::COUNT)
            {
                g_goalButton = ac->createWidgetReal<MyGUI::Button>(
                    SKIN_BUTTON, 0.05f, 0.02f + 0.96f * i / n, 0.90f, 0.90f / n, MyGUI::Align::Default);
                g_goalButton->setCaption(Goals::Name(Goals::Current()));
                g_goalButton->eventMouseButtonClick += MyGUI::newDelegate(OnCycleGoal);
                continue;
            }
            if (i == Activities::COUNT + 1)
            {
                g_targetsButton = ac->createWidgetReal<MyGUI::Button>(
                    SKIN_BUTTON, 0.05f, 0.02f + 0.96f * i / n, 0.90f, 0.90f / n, MyGUI::Align::Default);
                g_targetsButton->setCaption(Hunt::ModeName(Hunt::Mode()));
                g_targetsButton->eventMouseButtonClick += MyGUI::newDelegate(OnCycleTargets);
                continue;
            }
            MyGUI::Button* b = ac->createWidgetReal<MyGUI::Button>(
                SKIN_BUTTON, 0.05f, 0.02f + 0.96f * i / n, 0.90f, 0.90f / n, MyGUI::Align::Default);
            char idx[8]; sprintf_s(idx, sizeof(idx), "%d", i);
            b->setUserString("activity", idx);
            b->eventMouseButtonClick += MyGUI::newDelegate(OnToggleActivity);
            g_activityButtons[i] = b;
        }
        RefreshActivities();
    }

    step = "chronicle window";
    {
        MyGUI::Window* cw = gui->createWidgetReal<MyGUI::Window>(
            SKIN_WINDOW, 0.43f, 0.14f, 0.30f, 0.40f,
            MyGUI::Align::Default, "Window", "AutopilotChronicleWindow");
        cw->setCaption("Chronicle");
        g_chronicleLabel = cw->getClientWidget()->createWidgetReal<MyGUI::TextBox>(
            SKIN_TEXT, 0.03f, 0.02f, 0.94f, 0.96f, MyGUI::Align::Stretch);
        // No in-game clock exists on the title screen (reading it crashed), so
        // the tally waits for the first tick.
        g_chronicleLabel->setCaption("The squad's story starts when a game is loaded.");
    }

    step = "readout";
    Doctrine::SetTraits(Doctrine::GetPreset(Doctrine::PRESET_BALANCED));
    RefreshReadout();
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

    DebugLog("Autopilot v2c (posture, reflexes, travel) loaded.");
}

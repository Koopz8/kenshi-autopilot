# Kenshi Autopilot - notes

The long version of the README. Probe details, how doctrine maps to standing orders, roadmap, extending it.

A mod that plays Kenshi. You pick a start, spawn in, set a doctrine, toggle it on — and the game takes over your squad and pursues a long-arc campaign, reacting live to whatever the world does to it.

The design goal is **watchability, not optimality**. A bot that plays perfectly is boring. The target is a run that produces a story: it gets ambushed, loses an arm, gets enslaved, escapes, and comes back for the people who did it.

Built on [RE_Kenshi](https://github.com/BFrizzleFoShizzle/RE_Kenshi) + [KenshiLib](https://github.com/BFrizzleFoShizzle/KenshiLib) as a native C++ plugin.

---

## Status

**Pre-alpha.** Two buildable pieces, neither of which is the finished autopilot.

| | What it is | State |
|---|---|---|
| **SmokeTest** | Five lines that prove the toolchain works. Build and run this first — it turns "something is broken somewhere" into "the setup is fine, the bug is in our code" | Ready to build |
| **DoctrineProbe** | A throwaway diagnostic plugin that answers four open engine questions blocking the planner | Ready to build |
| **Autopilot (v2a)** | Doctrine's *posture* layer — trait sliders wired to Kenshi's standing orders. No planner, no campaigns, no interrupts yet | Ready to build |

v2a shipped ahead of v1 on purpose: it's the only substantial piece that depends on **zero** probe results, and it's the fastest way to find out whether the control surface feels real. If moving a slider doesn't visibly change how a fight looks, nothing built on top of it will help.

---

## What's in the box

```
DO-EVERYTHING.bat         runs all three steps below, in order
1-setup.bat               dependencies, Boost, environment variables
2-build.bat               compiles all three plugins (no Visual Studio GUI)
3-install.bat             finds Kenshi, copies the mods in

scripts/                  the PowerShell the .bat files call
    common.ps1            shared helpers + Steam/Kenshi detection
    setup.ps1  build.ps1  install.ps1

src/
    SmokeTest/            5-line plugin that proves the toolchain works
    DoctrineProbe/        the diagnostic plugin
    Autopilot/            Autopilot.cpp, Doctrine.cpp, Doctrine.h
    */*.vcxproj           pre-configured — v100, Unicode, DLL, correct libs

mods/                     ready-to-install mod folders (.mod + RE_Kenshi.json)
    SmokeTest/  DoctrineProbe/  Autopilot/
    (2-build.bat drops the built DLLs in here)

START-HERE.md             read this first
README.md                 this file
BUILDING.md               compiler install + error reference
```

The `.vcxproj` files are already written and configured, so **you never open Visual Studio**. The scripts build everything from the command line.

---

## Quick start

See [`START-HERE.md`](START-HERE.md). Short version:

1. Install [RE_Kenshi](https://www.nexusmods.com/kenshi/mods/847) and confirm it works on its own.
2. Install **Visual Studio 2022 Community** ("Desktop development with C++") and **Visual Studio 2010** (custom install, only *Visual C++* and *X64 Compilers and Tools*). This is the only part that isn't scripted.
3. Run **`DO-EVERYTHING.bat`**.
4. Tick `SmokeTest`, `DoctrineProbe` and `Autopilot` in the Kenshi launcher's mod list.
5. Start Kenshi, confirm `SmokeTest: toolchain OK` appears in `RE_Kenshi_log.txt`.

Steps 2 and 4 are where this goes wrong, and step 4 fails silently.

---

## Prerequisites

| | |
|---|---|
| **Kenshi** | any recent version; RE_Kenshi handles version differences |
| **RE_Kenshi 0.3.1+** | https://www.nexusmods.com/kenshi/mods/847 — install and verify *first*, before adding anything here |
| **Git + Git LFS** | https://git-lfs.com/ — **install LFS before running setup.** The libraries are LFS-backed and clone as 132-byte placeholders without it. `1-setup.bat` checks and refuses to continue if it's missing |
| **Visual Studio 2022** | free Community edition, "Desktop development with C++" workload — used as the build engine |
| **VC++ 2010 x64 compiler** | **mandatory**, installed separately, used as the actual compiler. Kenshi's `std::string`/`std::map` layouts are 2010-era; a plugin built with a newer toolset hands the game garbage and crashes it |

`1-setup.bat` fetches the dependencies for you ([KenshiLib_Examples_deps](https://github.com/BFrizzleFoShizzle/KenshiLib_Examples_deps), which bundles KenshiLib's headers, its prebuilt libraries and Boost 1.60). You don't need to clone [KenshiLib](https://github.com/BFrizzleFoShizzle/KenshiLib) or the examples repo yourself — do that only if you want to read the headers.

**[`BUILDING.md`](BUILDING.md) walks all of this end to end**, including where to get the 2010 compiler, how to verify each step, and an error table. It assumes no prior C++ build experience.

---

## Building

`2-build.bat` does this. It locates MSBuild via `vswhere`, verifies the 2010 compiler and the dependency paths, builds each `.vcxproj` in Release/x64, and copies the DLLs into `mods\`.

The project files were generated from `KillButton.vcxproj` — the one example project verified to work — so they carry the same settings: platform toolset `v100`, Unicode character set, `DynamicLibrary`, linking `kenshilib.lib` and `MyGUIEngine_x64.lib`, with include and library paths driven off the environment variables `1-setup.bat` sets. Each has its own GUID and `TargetName`.

To build by hand instead:

```
msbuild src\Autopilot\Autopilot.vcxproj /p:Configuration=Release /p:Platform=x64
```

**See [`BUILDING.md`](BUILDING.md)** for compiler installation and the full error reference.

### Two things that will waste your afternoon

**DEBUG builds are broken upstream.** This is a known KenshiLib issue, not something you've done wrong. Build RELEASE only.

**The compiler is not negotiable.** Plugins must be built with the Visual C++ 2010 x64 compiler (platform toolset `v100`), driven from a modern Visual Studio. Kenshi's `std::string` and `std::map` layouts are 2010-era; a plugin built with a newer toolset hands the game malformed objects and crashes it in ways that look exactly like bugs in your own code.

**Install Git LFS before cloning.** The `.lib` files are LFS-backed. Without it they clone as 132-byte text placeholders and the linker fails with `LNK1107: invalid or corrupt file`, which tells you nothing. Never download these repos as a GitHub ZIP either — that doesn't resolve LFS.

---

## Installing

Plugins do **not** go loose into the game directory. A KenshiLib plugin ships inside a normal Kenshi mod folder:

```
<Kenshi install>/mods/DoctrineProbe/
    DoctrineProbe.mod
    RE_Kenshi.json
    DoctrineProbe.dll

<Kenshi install>/mods/Autopilot/
    Autopilot.mod
    RE_Kenshi.json
    Autopilot.dll
```

### Two silent failure modes

**The mod must be enabled in the launcher.** RE_Kenshi discovers plugins by walking the *active* mod list — `Plugins::Postload()` iterates `ou->activeMods` and reads `RE_Kenshi.json` out of each active mod's folder. A mod that isn't ticked on is invisible to it. Nothing warns you.

**The folder name must match the `.mod` basename.** `mods/DoctrineProbe/DoctrineProbe.mod`, not `mods/probe/DoctrineProbe.mod`. Community tooling disagrees on whether the shipped launcher strictly enforces this; assume it does.

### About the `.mod` files

You don't need the FCS. The included `.mod` files are already valid — generated directly to the format spec and verified byte-identical to the ones shipped with the KenshiLib examples.

Each is 46 bytes: file type `17`, a 30-byte header with empty author/description/dependencies/references, `saveCount = 1`, no merge or delete entries, then `lastId = 9` and `recordCount = 0`.

They contain no game records at all. They exist purely so the launcher has something to list and enable, which is what makes the plugin discoverable. The DLL does all the work.

---

## Running the probe

Load any save with **3 or more characters in one squad**, and select that squad. The **Doctrine Probe** window appears on the left.

Press the buttons **in order** — they have dependencies:

| Button | Needs | What it does |
|---|---|---|
| **Q9 Issue three ways** | a selected squad | Issues the same `TaskType` via `addGoal`, `addJob` and `addOrder`, dumping the resulting `taskPriority` for each |
| **Q8 Write weight** | *Issue three ways* to have run | `const_cast`s a live `Tasker` and writes `weight = 999`, `priority = TP_OBEDIENCE` |
| **Q8 Recheck** | *Write weight*, plus a few seconds of sim | Re-reads both fields — reports HELD or CLOBBERED |
| **Q5 Order unselected** | a squad of 3+ | Orders the *last* squad member while only the first is selected |

`tools\dev.ps1 -Probe` presses all four buttons by itself on the test save and logs `PROBE DONE`.

### Results (2026-12-19, 5-member save, Kenshi 1.0.65)

- **Q9:** `addJob` puts the task in the character's `jobs` list and `addOrder` puts it in the `orders` queue. Both come out `TP_URGENT`, weight 1, so the entry point picks the queue, not the tier. `addGoal` with no subject adds nothing visible. Neither call touches the permajob list.
- **Q8:** writing `weight = 999` and `priority = TP_OBEDIENCE` on a queued order **held** for 5 s of sim. The engine treats those fields as inputs, so editing a queued task is a usable lever.
- **Q5:** the last squad member, explicitly unselected, walked about 55 units on `addOrder`. Selection is a UI filter, not a gate.
- `REST` with no subject (no bed) **crashes** the game inside `OrdersReceiver::addOrder` (null read). Never issue it without a target.

The `ActivePlatoon::periodicUpdate` hook runs on its own the whole time. You don't press anything for that one.

Everything lands in **`RE_Kenshi_log.txt`**, in the Kenshi install directory.

### Reading the results

| Log line | What it decides |
|---|---|
| the three `priority=` values | which entry point reaches `TP_OBEDIENCE`. Several doctrine tenets need a non-preemptable tier, so this determines how "never leave a man behind" is implemented |
| `weight ... HELD` / `CLOBBERED` | whether `Tasker::weight` is an input or engine scratch space. The design assumes CLOBBERED; if it HELDs, doctrine's tactical layer gets simpler |
| `getSelectedObjects(selectedOnly=false) -> N` vs `(true) -> 1` | confirms selection is a UI filter, not a gate on issuing orders |
| the unselected character actually walking | the real confirmation of the above. The log can be misread; the game can't |
| `periodicUpdate: ... Hz, thread N` | the tactical clock's true rate, and whether the thread id ever changes |

**The thread id is the most important line in the whole run.** If it stays constant, the tactical layer can touch game structures directly from the tick. If it moves, everything built on that tick needs a marshalling queue first — and that's a decision you want before writing the planner, not after.

---

## Running the autopilot (v2a)

Enable the `Autopilot` mod the same way. The **Autopilot — Doctrine** panel appears on the left with six sliders, six presets, and an on/off button.

Right now it only does **posture**: it maps your traits onto Kenshi's own standing orders and applies them to every member of your squad, twice a second. There is no planner yet — it will not go anywhere or decide anything. It changes *how your squad fights and moves* when you drive them.

### Its acceptance gate is behavioural, not textual

Drag **Caution** to the top and walk into a fight. The squad should visibly block, hold at range, and disengage early. Drag it to the bottom and they should stand and trade hits. Drag **Aggression** up and they should chase and taunt; drop it near zero and they should go passive.

If that reads as a real difference, the control surface works and the planner is worth building on top of it. If it doesn't, the problem is here, and it's much cheaper to find out now.

### The traits

| Trait | Effect today (posture) | Effect once the planner lands |
|---|---|---|
| **Aggression** | stance, chase, taunt, passive; holds a losing fight longer | favours raid / bounty / faction-war milestones |
| **Caution** | block, evade, keep distance, hold, stealth; how early the squad retreats and how far it runs | favours consolidation and safe routes; sets the retreat threshold |
| **Greed** | prefers proper towns (shops, bars) as destinations | favours trade, loot and prospecting milestones |
| **Curiosity** | movement speed; longer trips, and a pull toward places you haven't found yet | favours travel into unexplored zones |
| **Loyalty** | 60%+: carries the fallen out of a retreat. 75%+: breaks off mid-fight to revive a downed friend | how far it goes for a downed member |
| **Improvisation** | 0: always takes the top-scoring destination. 1: rolls among the top five | greedy vs weighted-random milestone choice — the run-uniqueness dial |

Every trait does something now. That's expected; they're wired to the planner, which doesn't exist yet.

---

### Squad reflexes (v2b)

On top of posture, a small "brain" runs at the same 2 Hz and narrates what it does in the panel's bottom box:

- **Retreat.** In a fight, once enough of the squad is down, everyone standing falls back away from the enemy. The trigger is about a sixth of the squad down at Careful, about a third at Balanced, and about three fifths at Reckless. A loyal squad carries its worst-off downed member out.
- **Rescue.** A very loyal squad sends whoever isn't fighting to first-aid a downed friend mid-fight.
- **Patch up.** Once it's quiet, the brain treats the downed first, then the bleeding. Someone alone treats themself. After a retreat it keeps running for 12 s before stopping to treat anyone.

Its decisions come from `Brain::Decide()`, which is a pure function. The self-test feeds it ten made-up squads and then checks it live: it knocks a member out and expects a squadmate to go to them, then forces a retreat and expects everyone standing to move.

### Travel (v1)

The **Travel** button next to the on/off button lets the squad pick a town and walk there on its own. It only picks towns, villages and outposts, never hostile ones, and never the place it just left.

- **Where:** each town is scored on trip length against a comfortable leg for the doctrine (about 18k for Careful, 30k for Balanced, 50k for very curious; squads walk about 40 units a second). Unexplored places get a bonus from Curiosity and a penalty from Caution. Proper towns get a bonus from Greed and Caution. Improvisation decides how much it gambles on a lower-ranked choice.
- **How:** it re-issues the move every 15 s. If there's been no progress for 45 s it gives up and picks somewhere else. Within 1.5k of the town it counts as arrived, rests 45 s, then moves on.
- **Reflexes win:** while the brain is busy (a fight, someone down, a retreat, a fresh order) travel waits, then says "Back on the road to ..." and carries on.

---

## Troubleshooting

**Nothing in `RE_Kenshi_log.txt`, or the file doesn't exist**
RE_Kenshi itself isn't installed or isn't loading. Fix that in isolation before adding plugins.

**`LNK1107: invalid or corrupt file` when building**
A `.lib` is a Git LFS placeholder. Check `KenshiLib\Libraries\KenshiLib.lib` — it should be ~3.8 MB, not 132 bytes. Run `git lfs install` then `git lfs pull`.

**Log shows no "loaded" line for the plugin**
The mod isn't enabled in the launcher, the folder name doesn't match the `.mod` basename, or `RE_Kenshi.json` names a DLL that isn't there. Check the JSON's filename against the actual DLL, exactly, including case.

**`could not hook TitleScreen` / `could not hook ActivePlatoon::periodicUpdate`**
KenshiLib couldn't resolve the address. Usually a KenshiLib version that predates your Kenshi version. Update KenshiLib.

**Game crashes on startup with the plugin installed**
Almost always the wrong compiler. Rebuild with the VC++ 2010 x64 toolset in RELEASE.

**The panel doesn't appear, but the plugin logs that it loaded**
A MyGUI skin name is wrong. All four skins in `Autopilot.cpp` (`Kenshi_WindowCX`, `Kenshi_Button1`, `Kenshi_ScrollBarH`, `Kenshi_TextboxStandardText`) exist in `data/gui/templates/kenshi_templates.xml`. If one is renamed by a game update, check that file and correct the constants at the top of `Autopilot.cpp`.

**Probe buttons log an error about selecting a squad**
No player squad is active, or it has fewer than 3 members. `Q5 Order unselected` specifically needs 3+.

**`Recheck` says nothing was written**
`Write weight` hasn't run, or `Issue three ways` didn't leave a job to poke. Press them in order.

**Autopilot sliders move but nothing changes in game**
Check the on/off button actually reads `Autopilot: ON`. If it does, check the log for a `doctrine: posture -> ...` line when you move a slider — if that line appears and behaviour still doesn't change, that's a real finding worth recording, not a bug on your end.

---

## How it works

The short version.

The core insight is that **KenshiLib exposes Kenshi's own order and task system**, so the autopilot doesn't implement an AI — it drives the one already running. The engine does target-finding, pathing, combat and requirement checking; the plugin only chooses which task goes on the queue, with what target, and when to tear the queue down.

- **Action vocabulary** — `enum TaskType`, 291 entries: the same verbs the engine's own AI uses, including `TOTAL_ESCAPE`, `HEAL_MY_LEGS` and `FIND_AND_RESCUE_LEADER`.
- **Perception** — `enum StateType`, 170 predicates the engine already evaluates every tick. No world-state estimator needed; query the running one.
- **Two clocks** — strategic on `GameWorld::dailyUpdates()`, tactical on `ActivePlatoon::periodicUpdate()` filtered to player squads. The tactical hook is per *squad*, not per character.
- **Doctrine** — traits (soft, continuous, biasing) and tenets (hard, boolean, filtering). Priority is expressed by **what gets issued and where it sits in the job list**, never by writing score fields.

### A detail worth knowing before you edit `Doctrine.cpp`

`MessageForB::StandingOrder` is split by a marker value, `M__TOGGLEORDERS__AFTER__THIS_`:

- **Before it** — `RUN`/`JOG`/`WALK`, `STEALTH_ON`/`STEALTH_OFF`, `AGG`/`DEF`, `FAR`/`NEAR` — are mutually-exclusive *selections*. You assert the one you want, and there is **no getter**, so the plugin caches what it last applied.
- **After it** — `DEFENSIVE_COMBAT`, `HOLD`, `PASSIVE`, `TAUNT`, `CHASE`, `RANGED`, `GROUP_SPEED` — are independent booleans, readable back via `Character::getStandingOrder()`.

`ApplyPosture()` diffs toggles against the game (which also repairs drift if you flip something by hand) and selections against a local cache. That's what makes re-applying at 2 Hz nearly free.

---

## Roadmap

| | Deliverable | Gate |
|---|---|---|
| v0 | FCS-only autopilot — AI packages on the player squad, no code | Does watching it feel like anything? |
| **v2a** | **Doctrine posture layer** ← *you are here* | Caution slider visibly changes the next fight |
| v1 | Plugin skeleton: sense → issue on one hardcoded goal ("walk to Squin, don't die") | Survives an overland leg unattended |
| v2 | Interrupt layer + disengagement tuning | Survives an ambush; escapes captivity once |
| v3 | Campaign chains, milestone planner, tenets, `FitnessSelector` weighting | Three campaigns complete; same start + different doctrine → different run |
| v4 | Persistence, run log, legibility panel | Save, quit, resume, read the chronicle |

v2a is out of numerical order deliberately — see **Status**.

---

## Extending it

**Adding a trait**: add the field to `Doctrine::Traits`, extend `DerivePosture()`, add a `MakeSlider` call in `Autopilot.cpp`. `DerivePosture` is a pure function — traits in, posture out — so the mapping is testable without launching the game.

**Adding a preset**: extend the `Preset` enum, add a case in `GetPreset()`, add the name to the array in `GetPresetName()`. The panel lays presets out automatically in rows of three.

**Changing the tick rate**: `TICK_INTERVAL` in `Autopilot.cpp`. It gates on wall time rather than trusting `periodicUpdate`'s cadence, because that cadence isn't contractual — which is exactly what the probe measures.

---

## Licensing

KenshiLib is released under the **GPLv3**, and its authors state that KenshiLib plugins must be GPLv3 as well. If you publish this mod — Nexus, Workshop, anywhere — it needs to carry a GPLv3 licence and offer source. Worth settling before release rather than after.

The generated `.mod` files contain no game data and are not derived from any Kenshi asset. The `.vcxproj` files are derived from `KillButton.vcxproj` in KenshiLib_Examples, which is GPLv3.

---

## Sources

**Framework**
- [RE_Kenshi](https://github.com/BFrizzleFoShizzle/RE_Kenshi) — code injection, plugin loading
- [KenshiLib](https://github.com/BFrizzleFoShizzle/KenshiLib) — reconstructed game structures and version-independent hooking (the `KenshiReclaimer` repo is the old location and now redirects here)
- [KenshiLib_Examples_deps](https://github.com/BFrizzleFoShizzle/KenshiLib_Examples_deps) — bundled headers, prebuilt libs and Boost 1.60
- [KenshiLib_Examples](https://github.com/BFrizzleFoShizzle/KenshiLib_Examples) — `KillButton` and `WorldStates` are the two worth reading first
- [Setup walkthrough](https://github.com/weisspure/re_kenshi-working-solution) — when the toolchain fights you

**Prior art**
- [Sentient Sands](https://harvicus.itch.io/sentientsands) — C++ plugin + local Python server + LLM; proof the architecture ships
- [Players AI](https://steamcommunity.com/sharedfiles/filedetails/?id=1573720404) — what's achievable with FCS alone, i.e. the v0 ceiling

**Reference**
- [Kenshi Wiki — AI Goals](https://kenshi.wiki/w/AI_Goals) · [AI Packages](https://kenshi.wiki/w/AI_Packages)
- [FCS: AI Packages](https://kenshi-modding.fandom.com/wiki/FCS:_AI_Packages) · [FCS: Squads](https://kenshi-modding.fandom.com/wiki/FCS:_Squads)

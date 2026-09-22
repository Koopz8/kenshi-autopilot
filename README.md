# Kenshi Autopilot - notes

The long version of the README. Probe details, how doctrine maps to standing orders, roadmap, extending it.

A mod that plays Kenshi for you. Pick a start, set a doctrine (a few sliders - how aggressive, how careful, how greedy), flip it on and the squad goes off and does its thing while you watch.

The goal isn't a bot that plays *well*, that'd be boring. The goal is a run that turns into a story. Gets ambushed, loses a limb, gets enslaved, escapes, comes back for revenge. That kind of thing.

Native C++ plugin on top of [RE_Kenshi](https://github.com/BFrizzleFoShizzle/RE_Kenshi) + [KenshiLib](https://github.com/BFrizzleFoShizzle/KenshiLib).

## Where it's at

Pre-alpha. Don't expect it to play the game yet.

What builds right now:

- **SmokeTest** - 5 line plugin that proves your compiler setup works. Build this first.
- **DoctrineProbe** - throwaway diagnostic that answers some engine questions I need before writing the planner (which order entry point gets a non-preemptable priority, whether the tick runs on one thread, etc).
- **Autopilot** - the doctrine panel. Six sliders that map onto Kenshi's own standing orders (block, hold, chase, taunt, stealth, speed...) and re-apply them to your squad twice a second. No planner yet, so it won't go anywhere on its own - it just changes how your squad behaves when you drive them.

I did the sliders before the planner on purpose. If dragging Caution to max doesn't visibly change how the next fight looks, there's no point building on top of it.

## Building

Honestly the annoying part. Kenshi is a 2010 game and its `std::string`/`std::map` layouts are 2010-era, so plugins **have** to be built with the VC++ 2010 x64 compiler or the game crashes in ways that look like your bug. VS2022 drives the build, VS2010 supplies the compiler.

1. Install RE_Kenshi and make sure it works on its own.
2. Install Git LFS *before* cloning. The .lib files are LFS and without it you get 132 byte placeholders and a useless `LNK1107` from the linker. Don't download as a zip either.
3. Install VS2022 Community with "Desktop development with C++". Then run `0-get-compiler.bat` for the 2010 compiler - this is the one step that isn't scripted, see [START-HERE.md](START-HERE.md).
4. `DO-EVERYTHING.bat` - runs setup, build, install.
5. Tick the mods in the Kenshi launcher. **They have to be enabled in the launcher or RE_Kenshi won't see them, and nothing warns you.**
6. Start Kenshi, check `RE_Kenshi_log.txt` for `SmokeTest: toolchain OK`.

Release builds only - debug is broken upstream in KenshiLib, not your fault.

[BUILDING.md](BUILDING.md) has the full walkthrough and an error table.

## Using the probe / autopilot

Load a save with a squad of 3+ and select it. Probe window shows up on the left, press the buttons in order (they depend on each other), results go to `RE_Kenshi_log.txt`. The autopilot panel has the sliders, some presets and an on/off button.

More in [docs/NOTES.md](docs/NOTES.md) - what each probe button tests, how doctrine maps to orders, roadmap, troubleshooting.

## License

GPLv3, because KenshiLib is and its authors say plugins have to be too.

The .mod files in `mods/` contain no game data, they're empty 46 byte stubs so the launcher has something to list. The .vcxproj files came from KenshiLib_Examples' KillButton project.

## Prior art

- [Sentient Sands](https://harvicus.itch.io/sentientsands) - C++ plugin + LLM, proved the architecture works
- Players AI - what you can do with FCS alone

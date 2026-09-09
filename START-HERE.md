# Start here

Three double-clicks and one install you have to do yourself.

---

## The one thing I can't automate

**The Visual C++ 2010 compiler.** It's a GUI installer with admin prompts, and it's not on Microsoft's site any more.

Kenshi was built in 2010. Types like `std::string` have a different memory layout in every MSVC version, so a plugin built with a modern compiler hands the game malformed objects and crashes it — in ways that look exactly like bugs in the plugin. There's no way around it.

You need **two** things installed:

**1. Visual Studio 2022 Community** (free) — https://visualstudio.microsoft.com/
Tick the **"Desktop development with C++"** workload. Nothing else. This is just the build engine.

**2. Visual Studio 2010** — https://archive.org/search?query=visual+studio+2010
Run a **custom** install and tick **only**:
- Visual C++
- X64 Compilers and Tools

Deselecting everything else makes it far faster and much less likely to fail on Windows 11. If the installer errors out, installing VS2010 SP1 afterwards fixes most cases. This is the single most likely step to give you trouble — everything after it is automatic.

---

## Then run these

```
DO-EVERYTHING.bat
```

That's it. It runs all three steps below in order and stops with a plain-English message if anything's missing.

If you'd rather go one at a time:

| | What it does |
|---|---|
| `1-setup.bat` | Installs Git LFS hooks, clones the dependencies, extracts Boost, sets the four environment variables, verifies the libraries actually downloaded |
| `2-build.bat` | Finds MSBuild and the 2010 compiler, builds all three plugins, drops the DLLs into `mods\` |
| `3-install.bat` | Finds your Kenshi install through the Steam registry, copies the mods in, tells you what to tick |

You never open Visual Studio. The project files are already written and configured.

> If you run `1-setup.bat` on its own, **open a new window before `2-build.bat`** — environment variables don't reach shells that were already open. `DO-EVERYTHING.bat` handles this for you.

---

## The last manual step

Open the **Kenshi launcher** and tick these in the mod list:

- [x] SmokeTest
- [x] DoctrineProbe
- [x] Autopilot

RE_Kenshi only loads plugins from mods that are **enabled**. Nothing warns you if you forget — it just silently does nothing, which is a miserable thing to debug.

Then start Kenshi and open `RE_Kenshi_log.txt` in your Kenshi folder. Look for:

```
SmokeTest: toolchain OK
```

**If that line is there, everything works** — compiler, libraries, LFS, mod layout, launcher registration, plugin loading, all of it. Untick SmokeTest afterwards; it's done its job.

---

## What you're actually running

**DoctrineProbe** — a diagnostic. Select a squad of 3+, press its four buttons in order, read the log. It answers four open engineering questions about how Kenshi's order system behaves, which decide how the real planner gets built. The most important line it prints is the thread id on the `periodicUpdate` ticks.

**Autopilot** — the real mod, at a very early stage. Six doctrine sliders wired to Kenshi's own standing orders. It doesn't decide anything yet; it changes *how your squad fights and moves*. Drag Caution to the top and they should block, keep distance and disengage early. Drag it to the bottom and they should stand and trade hits.

Full detail in `README.md`. Compiler troubleshooting in `BUILDING.md`.

---

## If something breaks

Every script stops at the first problem and prints what to do about it. The three you're most likely to hit:

| Message | Fix |
|---|---|
| `git-lfs is not installed` | https://git-lfs.com/ then re-run |
| `Visual C++ 2010 x64 compiler isn't installed` | see the top of this page |
| `KENSHILIB_DIR isn't set` | close the window, open a new one, re-run |

# Building — compiler setup and error reference

**Most of this is now automated.** `1-setup.bat` and `2-build.bat` handle Git LFS, the dependencies, Boost, the environment variables, MSBuild discovery and the build itself, and they stop with a plain-English message if something's wrong.

**Part 1 below is the only section you have to do by hand** — installing the compilers, because they're GUI installers with admin prompts. Everything from Part 2 onward is here as reference for when a script reports a problem, or if you want to understand what it's doing.

---

## Why this is annoying (worth 30 seconds)

Kenshi was built in 2013 with the Visual C++ 2010 compiler. A plugin injects code directly into the running game and passes objects like `std::string` and `std::map` back and forth with it. Those types have **different memory layouts in different MSVC versions** — a `std::string` built by the 2022 compiler is not the same shape as one built by the 2010 compiler.

So this isn't a preference or a "supported configuration" thing. A plugin built with a modern compiler will hand Kenshi garbage and crash it, in ways that look exactly like bugs in your own code. You need the 2010 compiler specifically.

You use a **modern Visual Studio as the editor**, and point it at the **2010 compiler** to do the actual building. That's what "platform toolset v100" means in the steps below.

---

## Part 1 — Install the compilers

### 1.1 Modern Visual Studio

Install **Visual Studio 2022 Community** (free) from https://visualstudio.microsoft.com/

In the installer, tick the **"Desktop development with C++"** workload. Nothing else is required.

### 1.2 Visual Studio 2010 (the actual compiler)

VS2010 is discontinued, so it isn't on Microsoft's site. Archived copies are on the Wayback Machine — the KenshiLib README links the search directly:
https://archive.org/search?query=visual+studio+2010

Any edition that includes the C++ compilers works. When you run the installer, **do a custom install and select only:**

- Visual C++
- X64 Compilers and Tools

You do not need the IDE, the .NET tooling, SQL Server, or anything else it offers. Deselecting them makes the install dramatically faster and less likely to fail on a modern Windows version.

> **If the VS2010 installer errors out on Windows 10/11**, installing VS2010 SP1 afterwards resolves most of it. This step is the single most likely thing to go wrong in the whole process, and it's a 2010-era installer on a 2026 OS — that's just the reality of it.

### 1.3 Verify — do not skip this

1. Open Visual Studio 2022.
2. Open any C++ project (or make a throwaway one: **File → New → Project → Console App**).
3. Right-click the project in Solution Explorer → **Properties**.
4. Go to **Configuration Properties → General**.
5. Open the **Platform Toolset** dropdown.

**You need to see `Visual Studio 2010 (v100)` in that list.** If it's there, Part 1 is done and the hard part is over. If it isn't, VS2010 didn't install its compilers — go back to 1.2.

---

---

# Reference — what the scripts do for you

Everything below this line is handled by `1-setup.bat` and `2-build.bat`. Read it when a script reports an error, or if you want to do it manually.

## Part 2 — Git LFS, before you clone anything

The dependencies are stored using **Git LFS** (Large File Storage). Its `.gitattributes` covers `*.zip`, `*.lib` and `*.dll` — which is everything that matters.

If you clone without LFS installed, Git silently gives you **132-byte text placeholder files** where the libraries should be. Everything looks fine until the linker fails with a corrupt-file error that tells you nothing useful.

1. Install Git for Windows if you don't have it: https://git-scm.com/download/win
2. Install Git LFS: https://git-lfs.com/
3. Open a terminal and run once:

```
git lfs install
```

**Also: do not download these repos as a ZIP from the GitHub web UI.** GitHub's ZIP export doesn't resolve LFS files — you'll get the placeholders again. Their own README warns about this. Clone them.

---

## Part 3 — Dependencies

The deps repo is self-contained: it bundles KenshiLib's headers *and* its prebuilt libraries *and* Boost. **You do not need to clone KenshiLib separately.**

```
mkdir C:\Git
cd C:\Git
git clone https://github.com/BFrizzleFoShizzle/KenshiLib_Examples_deps.git
cd KenshiLib_Examples_deps
git lfs pull
```

### 3.1 Verify LFS actually worked

```
dir KenshiLib\Libraries
```

You should see roughly:

| File | Correct size |
|---|---|
| `KenshiLib.lib` | ~4,030,178 bytes (~3.8 MB) |
| `OgreMain_x64.lib` | ~4.3 MB |
| `MyGUIEngine_x64.lib` | ~1.4 MB |

**If any of them is 132 bytes, LFS didn't run.** Open one in Notepad — if it reads `version https://git-lfs.github.com/spec/v1`, that's a placeholder. Go back and run `git lfs install`, then `git lfs pull` again.

This is the most common single failure in the whole process. It's worth the ten seconds to check.

### 3.2 Run the setup script

In `C:\Git\KenshiLib_Examples_deps`, double-click **`Setup.bat`**. It will ask for administrator rights — accept.

It does two things: extracts `boost_1_60_0/boost.zip`, and sets four environment variables.

### 3.3 Verify the environment variables

Open a **new** terminal (environment variables don't reach already-open windows) and run:

```
echo %KENSHILIB_DIR%
echo %KENSHILIB_DEPS_DIR%
echo %BOOST_INCLUDE_PATH%
echo %BOOST_ROOT%
```

Expected, for the paths above:

```
C:\Git\KenshiLib_Examples_deps\kenshilib
C:\Git\KenshiLib_Examples_deps
C:\Git\KenshiLib_Examples_deps\boost_1_60_0
C:\Git\KenshiLib_Examples_deps\boost_1_60_0
```

If any print back as the literal `%NAME%`, the script didn't take — re-run `Setup.bat` as administrator.

**Close Visual Studio completely if it's open.** It reads environment variables at startup, so it won't see these until you restart it.

---

## Part 4 — The validation gate

`src/SmokeTest/` exists for exactly one reason: to test the whole toolchain against a file so small it cannot be wrong.

```cpp
__declspec(dllexport) void startPlugin()
{
    DebugLog("SmokeTest: toolchain OK");
}
```

`2-build.bat` builds it first, `3-install.bat` installs it, and once you enable it in the launcher and start the game, `RE_Kenshi_log.txt` should contain:

```
SmokeTest: toolchain OK
```

**When that line appears, everything is working** — compiler, libraries, Git LFS, mod folder layout, launcher registration, RE_Kenshi's plugin loader. Any problem after that is in our code, not in your setup, and that's a very different debugging session.

Untick SmokeTest once you've seen it.

---

## Part 5 — The project files

Already written. `src/*/[Name].vcxproj` were generated from `KillButton.vcxproj` — the example project verified to build — with a fresh `ProjectGuid`, a `TargetName` matching the plugin, and the right source files. They carry:

| Setting | Value |
|---|---|
| Platform Toolset | `v100` |
| Character Set | Unicode |
| Configuration Type | DynamicLibrary |
| Additional Dependencies | `kenshilib.lib;MyGUIEngine_x64.lib` |
| Include Path | `$(KENSHILIB_DEPS_DIR);$(KENSHILIB_DIR)/Include;$(BOOST_INCLUDE_PATH)` |
| Library Path | `$(KENSHILIB_DIR)/Libraries` |

Because the paths come from environment variables that `1-setup.bat` sets, nothing is hardcoded to your machine.

To build one by hand:

```
msbuild src\Autopilot\Autopilot.vcxproj /p:Configuration=Release /p:Platform=x64
```

To add a new plugin, copy an existing `.vcxproj`, change `RootNamespace`, `TargetName`, `ProjectGuid` (any fresh GUID) and the `ClCompile` entries, then add it to the `$projects` list in `scripts/build.ps1`.

---

## Error reference

| What you see | What it means | Fix |
|---|---|---|
| `v100` missing from Platform Toolset | VS2010's C++ compilers aren't installed | Redo Part 1.2, selecting Visual C++ and X64 Compilers and Tools |
| `MSB8020: The build tools for Visual Studio 2010 (v100) cannot be found` | same as above | same |
| `LNK1107: invalid or corrupt file` | a `.lib` is a 132-byte Git LFS placeholder | `git lfs install` then `git lfs pull` in the deps repo; verify sizes per 3.1 |
| `Cannot open include file: 'boost/unordered_map.hpp'` | Boost isn't extracted, or `BOOST_INCLUDE_PATH` is wrong | Re-run `Setup.bat`. The variable must point at `boost_1_60_0`, **not** the `boost` folder inside it |
| `LNK1104: cannot open file 'libboost_thread-vc100-mt-1_60.lib'` | `kenshilib.lib` needs Boost's thread lib transitively | Confirm `boost_1_60_0\stage\lib\` exists after `Setup.bat`. If not, the zip didn't extract |
| `LNK1104: cannot open file 'kenshilib.lib'` | `KENSHILIB_DIR` unset, or VS was open when Setup.bat ran | Verify per 3.3, then fully restart Visual Studio |
| Builds fine, but the game crashes at startup | built with the wrong toolset | Check Platform Toolset really is `v100`, and that you built **Release**, not Debug |
| Debug build misbehaves in odd ways | DEBUG is broken upstream in KenshiLib | Build Release. This is not your fault and not fixable on your end |
| VS prompts to "retarget" or "upgrade" the projects | it wants to move you to v143 | Decline. You need v100. The scripts never trigger this — it only happens if you open the projects in the IDE |
| `KENSHILIB_DIR isn't set` from `2-build.bat` | the shell predates `1-setup.bat` | Close the window, open a new one. Environment variables don't reach already-open shells |
| `MSBuild not found` | VS2022 isn't installed | Install Community edition with the "Desktop development with C++" workload |
| Nothing at all in `RE_Kenshi_log.txt` | RE_Kenshi itself isn't loading | Fix RE_Kenshi standalone before adding plugins |
| Plugin builds and installs but never logs | mod not enabled in launcher, folder name ≠ `.mod` basename, or the DLL name doesn't match `RE_Kenshi.json` | See **Installing** in `README.md` |

---

## What to do if you get stuck

The community walkthrough this guide is built on has more screenshots and a few extra Windows-specific workarounds:
https://github.com/weisspure/re_kenshi-working-solution

Getting `SmokeTest: toolchain OK` into the log is the checkpoint that matters. Until that works, don't debug our plugins — the problem is upstream of them. After it works, our plugins are the same operation with a different `.cpp`.

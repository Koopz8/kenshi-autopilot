# Kenshi Bets: the PC side

The stream server (in `stream/`) runs the loop. This file covers what runs on
the gaming PC: the plugin's stream mode, the reset scripts and OBS.

## One run

1. The server writes a run file and calls
   `stream\scripts\kb-launch.ps1 -RunFile <path>`. The script copies it to
   `<Kenshi>\kenshibets\run.json`, writes the stream's `mods.cfg` and a
   borderless 1920x1080 window into `kenshi.cfg`, starts Kenshi and presses
   the launcher's Play button. It prints the PID on its last line and exits 0.
2. The plugin sees a run.json written in the last 10 minutes. (An older one
   is ignored, so a leftover file never takes over a normal game.) It then
   either:
   - loads the save from a template, or
   - presses New Game for the start's record (`gameStartId` in `starts.json`)
     and randomises every character in the editor.

   It hides the panel, applies the seed (`Fate::NewRun`) and then any goal,
   doctrine, fight targets and squad name from run.json. It sets the game
   speed and pauses in phase `ready`.
3. When the bets lock, the server writes the runId into `kenshibets\go.txt`.
   The plugin unpauses, engages the autopilot and goes `live`. Anything that
   pauses the game while it is live gets undone within a second.
4. The run ends with `end` set in state.json and the game paused:
   - `wipe`: everyone is dead or gone.
   - `timeout`: maxRealMinutes or maxGameDays ran out.
   - `stalled`: nobody can act for 8 minutes, or there are 20 minutes with no
     events and no movement.
5. The server calls `kb-kill.ps1`. It closes only the Kenshi that kb-launch
   started (PID and start time must match). It deletes run.json and go.txt,
   and puts `mods.cfg` and `kenshi.cfg` back.

`kb-soak.ps1` runs this loop without the server. It writes logs and a summary
to `stream\scripts\soak\`.

## state.json

state.json is written every 2 s with a write to `.tmp` and then a rename.

- The shape is the one in the server's spec, plus `fate`
  (`seed`, `crew`, `mood`, `rival`, `status`), `start` (`id`, `name`) and
  `squadName`.
- `gameDay` and `gameHours` count from the moment the run went live. Day 1
  is the first day.
- `events[].seq` keeps increasing for the whole run.
- `DEATH`, `KNOCKOUT` and `LIMB_LOST` come from watching the squad itself.
  The other event kinds come from the Chronicle.

## Shared machine rules

- The game lock is `C:\Users\mason\dev\kenshi.lock`. kb-launch takes it and
  exits 5 if another session holds a lock that is less than 2 hours old.
  kb-kill releases it.
- kb-launch never closes a Kenshi it didn't start. In that case it exits 4.
- Template saves are only ever written as `kb_*`.

## OBS

- Install the scene and profile with
  `powershell -ExecutionPolicy Bypass -File stream\scripts\kb-obs.ps1 -InstallOnly`.
- Start OBS on them with `kb-obs.ps1`. Add `-Stream` to go live straight away.
- The scene is `Kenshi Bets`. It holds:
  - a game capture of `Kenshi_x64.exe`, with game audio only;
  - a browser source at `http://localhost:7777/overlay`, 1920x1080 with a
    transparent background.
- Output is NVENC H.264 at 6000 kbps CBR and 1080p60 (the RTX 3090 has
  NVENC).
- The multi-RTMP plugin (obs-multi-rtmp 0.7.4.5) is installed under
  `C:\ProgramData\obs-studio\plugins`.

Stream keys are left for you to paste in:

- **Twitch:** Settings > Stream > Service Twitch > Stream Key.
- **YouTube and Kick:** open the Multiple Output dock (Docks > Multiple
  output). Add a target for each one with its server URL and key:
  - YouTube: `rtmp://a.rtmp.youtube.com/live2`.
  - Kick: the RTMPS URL and key from Kick's dashboard, under Settings >
    Stream URL & Key.

## Betting lines in starts.json

At game speed 3 a 20-minute run covers about 33 in-game hours (day 2), so a
"survives N days" bet past day 2 can never be settled. Each start has:

- `lines.hours`: over/under line for "the squad is still alive after N game hours".
  Set from the soak runs so each side has a real chance.
- `lines.days`: 2, i.e. "reaches day 2" (survives the full run).
- `soak`: what happened in the test runs (`+` = still alive when time ran out).

Soak results, 12/20/2026, 3x speed: early wipes for Guy with a dog (4 h), Cannibal Hunters (6 h),
Holy Sword (11 h), Hive Exile (16 h) and Nobodies (19 h); full-length survival for Empire Citizen (x2),
Son of a Captain, Wandering Trader and The Slaves (30/31 escaped). Raise `maxRealMinutes` in run.json
for longer runs and longer day lines.

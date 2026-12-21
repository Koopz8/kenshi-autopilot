# Kenshi Bets with the Meitou autopilot

The Meitou build of the autopilot talks to the Kenshi Bets stream server through
the same folder as the RE_Kenshi plugin: `<Kenshi>\kenshibets` (or
`AUTOPILOT_STREAM_DIR` for tests). Code: `meitou/KenshiAutopilot/StreamLink.cs`.

| File | Who writes it | What it does |
|---|---|---|
| `run.json` | server, before the run | Arms stream mode if under 10 minutes old. Reads `runId`, `goal`, `fightTargets`, `maxRealMinutes`, `maxGameDays`. |
| `go.txt` | server, when bets lock | Holds the runId. The autopilot does nothing until it appears. |
| `vote.json` | server, whenever chat votes | `{"voteId": 7, "goal": "CONQUER", "fightTargets": "grudges", "by": "Chat"}`. Each voteId is applied once; either field can be left out. |
| `state.json` | autopilot, every 2 s | The plugin's shape, plus `client: "meitou"`, `vote` (`lastId`, `applied`) and `combat.us`. |

Goal names: `GET_RICH`, `BUILD_AN_ARMY`, `GET_STRONG`, `CONQUER`, `FATE` (plain words
like `rich` or `army` work too). Fight targets: `bandits`, `any` (or `patrols`),
`beasts`, `grudges`.

## Betting on fights

Each fight raises `combat.id` by one and fills `combat.enemyFaction`,
`combat.enemies` and `combat.us`, with a `FIGHT_START` event. The fight ends
with `FIGHT_WON` or `FIGHT_LOST`, whose event carries `"fight": <id>`. So the
server can open a "does the crew win fight #N?" bet on `FIGHT_START` and settle
it on the matching end event.

Other events: `KNOCKOUT`, `DEATH`, `RECRUIT`, `BOUNTY`, `CAPTURE`, `TOWN_TAKEN`,
`ENSLAVED`, `ESCAPED`, `BASE_FOUNDED`, `BASE_BUILT`, `GOAL`, `VOTE`, `GRUDGE`,
`SIEGE`, `TRADE`, `LOOT`, `ARRIVED`, `TRAINED`, `OTHER`.

The run ends (`end.reason`) with `wipe` when everyone is dead, or `timeout`
when `maxRealMinutes` or `maxGameDays` runs out. Meitou has no pause a mod can
set, so the run waits for go.txt with the autopilot held instead of the game
paused.

`stalled` also ends a run: nobody able to act for 8 minutes, or 20 minutes with
no events and no movement. The game is paused at the end of every run; the
launcher kills it and starts the next one.

## Launching runs

    powershell -ExecutionPolicy Bypass -File tools\kb-meitou-launch.ps1 -RunFile <run.json> [-Test] [-ShowHud]
    powershell -ExecutionPolicy Bypass -File tools\kb-meitou-kill.ps1 [-KeepState] [-KeepLock]

Same contract as the plugin's kb-launch/kb-kill: the PID is the last line, exit 4
if a game it didn't start is running (checked before the lock or any file is
touched), 5 if someone else holds C:\Users\mason\dev\kenshi.lock. `-Test` takes
the lock as "meitou-test" instead of "kenshi-bets stream (meitou)".

The game starts as `MeitouClient --control-dir <kenshibets>\meitou-ctl --mods-cfg
<kenshibets>\mods-meitou.cfg --new-game <gameStartId> --seed <seed> --ui meitou
--size 1920x1080`, through WMI so it inherits none of the caller's handles.
data\mods.cfg and kenshi.cfg are never changed; extra mods go in tools\kb-mods.txt.

The mod pauses the game in "ready" through Meitou's control channel (so the note
above about holding instead of pausing no longer applies) and hides the
interface (run.json `"stream": false` keeps it). On go.txt it sets the run's
speed. Meitou's speeds are 1, 2 and 5: gameSpeed snaps to the nearest (3 becomes
2). run.json's seed, goal, fightTargets, squadName and doctrine (aggression,
caution, curiosity) apply.

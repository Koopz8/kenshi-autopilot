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

# Kenshi Bets: stream server

A Salty Bet style show for Kenshi. The autopilot plays a fresh run on a random
start, viewers bet free points on how it goes, then the game resets and the
next run begins. Points are free: nobody can buy or cash them out.

```
node server.js           # the real show: launches Kenshi through scripts\kb-launch.ps1
node server.js --sim     # no Kenshi: a fake game writes the same files (add --fast for 1-minute runs)
```
Needs Node 22+. No npm install.

- Overlay for OBS: `http://localhost:7777/overlay` (1920x1080 browser source, transparent)
- Host controls: `http://localhost:7777/admin` (skip a run with refunds, pause after this run, test chat lines)

## Setup
Copy `config.example.json` to `config.json` and fill in:
- `kenshiDir`: the Kenshi install folder.
- `twitch.channel` (reads chat). To reply in chat, also `botUsername` + `oauthToken` (chat:read, chat:edit).
- `kick.channel` or `kick.chatroomId` (reads chat). To reply: `accessToken` (chat:write) + `broadcasterUserId`.
- `youtube.apiKey` + `channelId` (or the live `videoId`). Read-only; the overlay shows YouTube viewers their results.

Keep config.json private: it holds tokens.

## The loop
1. **Betting** (`betWindowSeconds`): the next run is shown (start, squad name, personality, goal, doctrine) with 6 bets. Kenshi starts a new game underneath and waits paused.
2. **Locked**: the server writes `kenshibets\go.txt`; the game unpauses.
3. **Live**: bets settle the moment they're decided. Flash bets open on each fight ("win this fight?") and when the squad is enslaved ("do they break free?"). Every few minutes chat votes the squad's next goal (`vote.json`).
4. **Results**: payouts and the leaderboard, Kenshi is closed, next run.
A crash, hang or a run that breaks in its first minute is cancelled and every bet refunded.

## Bets
Always: *Still alive after N game hours?* (line per start from `scripts\starts.json`, then the median of real runs) and *How does it end?* (survives / wiped out / broken). Plus a rotating mix: enslaved?, breaks free?, what happens first?, anyone dies?, loses a limb?, recruits?, richer at the end?, wins N+ fights?, takes a town?, cashes a bounty?

Odds are pari-mutuel: winners split the pot. The house seeds each side by how often it really happens, so odds are fair even with one bettor.

## Chat commands
`!bet <#> <choice> <points>` (also `all`, `50%`, `2k`), `!vote <goal>`, `!points`, `!mybets`, `!markets`, `!top`, `!next`, `!records`, `!help`.
Mods: `!kbskip`, `!kbpause`, `!kbresume`.

## Files
`data\ledger.json` points (back it up), `data\history.json` runs (drives odds and lines), `data\runs.jsonl` full run log, `data\server.log`.
Game side protocol and OBS: `docs\KENSHI_BETS.md`.

// Kenshi Bets link: the stream server drives and watches the Meitou autopilot
// through the same folder the RE_Kenshi plugin uses, <Kenshi>\kenshibets:
//
//   run.json   written by the server before a run (only a fresh one, under 10
//              minutes old, counts, so a leftover never takes over a normal game).
//              goal, fightTargets, maxRealMinutes, maxGameDays, runId are read.
//   go.txt     the runId, once bets lock. Until then the autopilot holds still.
//   vote.json  chat's latest vote, any time during the run:
//              {"voteId": 7, "goal": "CONQUER", "fightTargets": "grudges", "by": "chat"}
//              Each voteId is applied once. Either field may be left out.
//   state.json written every 2 s, the plugin's shape (docs/KENSHI_BETS.md on the
//              kenshi-bets branch) plus "client": "meitou" and "vote".
//
// Fight bets: combat.id goes up by one with each fight, with the enemy faction
// and head count, and the fight ends with a FIGHT_WON or FIGHT_LOST event that
// carries the same id in "fight", so the server can open and settle a bet per fight.

using System.Text.Json;
using System.Text.Json.Nodes;
using Meitou.Modding;
using Meitou.Simulation;

namespace KenshiAutopilot;

sealed class StreamLink
{
    readonly ModContext _c;
    readonly string _dir;
    public readonly bool Active;
    public int RunId { get; private set; }
    public bool Live { get; private set; }
    public string? EndReason { get; private set; }
    int _maxRealMinutes, _maxGameDays;
    string _startGoal = "", _startTargets = "";
    int _lastVote = -1;
    string _vote = "";
    DateTime _liveAt, _nextWrite, _nextPoll;
    double _hoursStart = -1, _hoursNow;
    long _catsStart = -1;
    int _maxSize;
    long _seq;
    readonly List<JsonObject> _events = new();
    readonly object _lock = new();
    public int FightId, Knockouts;
    List<Member> _crew = new();
    bool _enslaved;
    JsonObject? _lastState;
    public string? SquadName;
    public float? Aggression, Caution, Curiosity;
    double _speed = 1;
    string _startId = "", _startName = "";
    string? _control;
    readonly Queue<string> _agent = new();
    bool _heldReady, _hideHud = true;
    volatile bool _goSeen;
    // The player faction's purse: read directly, since the squad view is missing when everyone is down.
    static long Money(World world) => world.Players.Factions.Count > 0 ? world.Players.Factions[0].Money : 0;
    System.Numerics.Vector3 _lastCentre;

    // The game's own control channel (--control-dir): one command file at a time.
    void Agent(string cmd) { lock (_agent) _agent.Enqueue(cmd); }

    // Every frame, paused or not: sends queued commands and watches for go.txt,
    // since the world doesn't tick while it's paused waiting for the bets.
    public void Frame()
    {
        if (_control is not null)
            lock (_agent)
                if (_agent.Count > 0 && !File.Exists(Path.Combine(_control, "cmd")))
                    try
                    {
                        string tmp = Path.Combine(_control, "cmd.kb.tmp");
                        File.WriteAllText(tmp, $"{DateTime.UtcNow.Ticks} {_agent.Peek()}");
                        File.Move(tmp, Path.Combine(_control, "cmd"));
                        _c.Log($"kenshibets: {_agent.Dequeue()}");
                    }
                    catch (IOException) { }
        if (EndReason is not null || !Live) Refresh();
        if (_goSeen || !_heldReady) return;
        var now = DateTime.UtcNow;
        if (now < _nextPoll) return;
        _nextPoll = now.AddSeconds(1);
        try
        {
            var go = Path.Combine(_dir, "go.txt");
            if (File.Exists(go) && int.TryParse(File.ReadAllText(go).Trim(), out int id) && id == RunId)
            {
                _goSeen = true;
                double[] speeds = [1, 2, 5];
                Agent($"speed {speeds.OrderBy(s => Math.Abs(s - _speed)).ThenByDescending(s => s).First()}");
            }
        }
        catch (IOException) { }
    }
    readonly Dictionary<Meitou.Simulation.CharacterId, (bool Down, bool Dead)> _was = new();

    // Deaths go in the chronicle; knockouts are counted and sent to the stream.
    public void Watch(SquadView v, Chronicle log)
    {
        foreach (var m in v.Members)
        {
            bool had = _was.TryGetValue(m.Id, out var w);
            if (had && m.Dead && !w.Dead) log.Record("death", $"{m.Name} is dead");
            else if (had && m.Down && !w.Down && !m.Dead) { Knockouts++; if (Active && Live) Event("KNOCKOUT", $"{m.Name} is knocked out"); }
            _was[m.Id] = (m.Down, m.Dead);
        }
    }
    public string EnemyFaction = "";
    public int Enemies;

    public StreamLink(ModContext c, Chronicle log)
    {
        _c = c;
        _dir = Environment.GetEnvironmentVariable("AUTOPILOT_STREAM_DIR")
               ?? Path.GetFullPath(Path.Combine(c.Folder, "..", "..", "kenshibets"));
        var run = Path.Combine(_dir, "run.json");
        try
        {
            if (!File.Exists(run)) return;
            if (DateTime.UtcNow - File.GetLastWriteTimeUtc(run) > TimeSpan.FromMinutes(10)) { c.Log("kenshibets: run.json is older than 10 minutes, ignoring it"); return; }
            var j = JsonNode.Parse(File.ReadAllText(run))!.AsObject();
            RunId = (int?)j["runId"] ?? 0;
            _startGoal = (string?)j["goal"] ?? "";
            _startTargets = (string?)j["fightTargets"] ?? "";
            _maxRealMinutes = (int?)j["maxRealMinutes"] ?? 0;
            _maxGameDays = (int?)j["maxGameDays"] ?? 0;
            SquadName = (string?)j["squadName"];
            _hideHud = (bool?)j["stream"] ?? true;
            _speed = (double?)j["gameSpeed"] ?? 1;
            if (j["doctrine"] is JsonObject d)
            { Aggression = (float?)d["aggression"]; Caution = (float?)d["caution"]; Curiosity = (float?)d["curiosity"]; }
            if (j["start"] is JsonObject st) { _startId = (string?)st["id"] ?? ""; _startName = (string?)st["name"] ?? ""; }
            var args = Environment.GetCommandLineArgs();
            int ci = Array.IndexOf(args, "--control-dir");
            if (ci >= 0 && ci + 1 < args.Length) _control = args[ci + 1].Trim('"');
            if (_control is null) c.LogError("kenshibets: no --control-dir, so the game can't be paused while bets are open");
            Active = true;
            try { File.Delete(Path.Combine(_dir, "go.txt")); } catch (IOException) { }
            Apply(_startGoal, _startTargets, null);
            c.Log($"kenshibets: run {RunId} armed, waiting for go.txt");
        }
        catch (Exception e) when (e is IOException or JsonException or InvalidOperationException or FormatException)
        {
            c.LogError($"kenshibets: couldn't read run.json: {e.Message}");
        }
        log.Recorded += (kind, text) => { if (Active && Live) Event(KindOf(kind), text); };
    }

    // Goal and target names from the server: the plugin's own (GET_RICH, CONQUER, bandits,
    // patrols...) and plain words both work.
    static int GoalOf(string s) => s.Trim().ToUpperInvariant().Replace(' ', '_') switch
    {
        "FATE" or "FATE_DECIDES" or "RANDOM" => 0,
        "GET_RICH" or "RICH" or "MONEY" => 1,
        "BUILD_AN_ARMY" or "ARMY" or "RECRUIT" or "BUILD_ARMY" => 2,
        "GET_STRONG" or "STRONG" or "TRAIN" => 3,
        "CONQUER" or "TAKE_TOWNS" => 4,
        _ => -1,
    };
    static int TargetsOf(string s) => s.Trim().ToLowerInvariant() switch
    {
        "bandits" or "fair" or "bounties" => 0,
        "any" or "patrols" or "any enemy" or "everyone" => 1,
        "beasts" or "animals" or "hunt beasts" => 2,
        "grudges" or "grudge" or "revenge" => 3,
        _ => -1,
    };

    string? Apply(string goal, string targets, Chronicle? log)
    {
        var said = new List<string>();
        if (GoalOf(goal) is int g and >= 0) { Jobs.Goal = g; said.Add(Jobs.Goals[g].Name); }
        if (TargetsOf(targets) is int t and >= 0) { Jobs.Targets = t; said.Add("fight " + Jobs.TargetKinds[t].Name.ToLowerInvariant()); }
        return said.Count > 0 ? string.Join(", ", said) : null;
    }

    static string KindOf(string kind) => kind switch
    {
        "fight_won" => "FIGHT_WON", "fight_lost" => "FIGHT_LOST", "fight_picked" => "FIGHT_PICKED",
        "recruit" => "RECRUIT", "bounty" => "BOUNTY", "captive" => "CAPTURE", "town_taken" => "TOWN_TAKEN",
        "captive_us" => "ENSLAVED", "escape" or "rebellion" => "ESCAPED", "arrived" => "ARRIVED",
        "trade" => "TRADE", "loot" => "LOOT", "base_founded" => "BASE_FOUNDED", "base_built" => "BASE_BUILT",
        "goal" => "GOAL", "death" => "DEATH", "vote" => "VOTE", "trained" => "TRAINED", "siege" => "SIEGE", "grudge" => "GRUDGE",
        _ => "OTHER",
    };

    public void Event(string kind, string text, int day = -1)
    {
        lock (_lock)
        {
            if (day < 0) day = _hoursStart < 0 ? 1 : (int)((_hoursNow - _hoursStart) / 24) + 1;
            var e = new JsonObject { ["seq"] = ++_seq, ["day"] = day, ["kind"] = kind, ["text"] = text };
            if (kind is "FIGHT_WON" or "FIGHT_LOST" or "FIGHT_PICKED") e["fight"] = FightId;
            _events.Add(e);
            _progress = true;
            if (_events.Count > 30) _events.RemoveAt(0);
        }
    }

    // Once a second from the autopilot's tick. Returns false while the run waits for go.
    public bool Tick(World world, SquadView? v, Chronicle log, Fate? fate, string doing, string location, string goal)
    {
        if (!Active) return true;
        var now = DateTime.UtcNow;
        _hoursNow = world.GameHours;
        Shown.Stream = EndReason is not null ? $"run {RunId} over ({EndReason})"
                     : Live ? $"run {RunId} live" + (_vote.Length > 0 ? $", chat chose {_vote}" : "") + (FightId > 0 ? $", fight #{FightId}" : "")
                     : $"run {RunId} waiting for bets to lock";
        if (!_heldReady)
        {
            _heldReady = true;
            Agent("pause");                                     // hold still until the bets lock
            if (_hideHud) Agent("hud hide");                    // a clean picture for the stream
        }
        if (!Live && _goSeen)
        {
            Live = true; _liveAt = now; _hoursStart = world.GameHours;
            _catsStart = Money(world);
            log.Record("stream_live", "Bets are locked. The run is live");
        }
        if (Live && EndReason is null && now >= _nextPoll)
        {
            _nextPoll = now.AddSeconds(1);
            PollVote(log);
        }
        if (Live && v is not null)
        {
            _maxSize = Math.Max(_maxSize, v.Members.Count);
        }
        var all = SquadView.Everyone(world);
        _crew = all;
        if (Live && all.Count > 0) _maxSize = Math.Max(_maxSize, all.Count);
        if (Live && EndReason is null)
        {
            double hours = world.GameHours - _hoursStart;
            var living = all.Where(m => !m.Dead).ToList();
            bool taken = living.Count > 0 && living.All(m => m.Enslaved || m.Animal) && living.Any(m => m.Enslaved);
            if (taken && !_enslaved) { _enslaved = true; Event("ENSLAVED", "The whole crew is in chains"); }
            else if (!taken && _enslaved && living.Any(m => !m.Enslaved && !m.Animal)) _enslaved = false;
            if (_maxSize > 0 && (living.Count == 0 || living.All(m => m.Animal))) End("wipe", log);
            else if (_maxRealMinutes > 0 && now - _liveAt > TimeSpan.FromMinutes(_maxRealMinutes)) End("timeout", log);
            else if (_maxGameDays > 0 && hours >= _maxGameDays * 24) End("timeout", log);
            else if (Stalled(world, v)) End("stalled", log);
        }
        if (now >= _nextWrite) { _nextWrite = now.AddSeconds(2); Write(world, v, fate, doing, location, goal); }
        return Live && EndReason is null;
    }

    void PollVote(Chronicle log)
    {
        var path = Path.Combine(_dir, "vote.json");
        try
        {
            if (!File.Exists(path)) return;
            var j = JsonNode.Parse(File.ReadAllText(path))!.AsObject();
            int id = (int?)j["voteId"] ?? 0;
            if (id == _lastVote) return;
            _lastVote = id;
            if (Apply((string?)j["goal"] ?? "", (string?)j["fightTargets"] ?? "", log) is { } said)
            {
                _vote = said;
                string by = (string?)j["by"] is { Length: > 0 } b ? b : "Chat";
                log.Record("vote", $"{by} voted: {said}");
            }
        }
        catch (Exception e) when (e is IOException or JsonException or InvalidOperationException or FormatException) { }
    }

    // Stalled, in game time (knockouts in Kenshi last hours): nobody conscious for a
    // whole game day, or a game day with no events and nobody moving.
    double _nobodyUpSinceH = -1, _lastProgressH = -1;
    volatile bool _progress;
    bool Stalled(World world, SquadView? v)
    {
        double h = world.GameHours;
        if (_lastProgressH < 0) _lastProgressH = h;
        bool anyoneUp = _crew.Any(m => !m.Dead && !m.Down && !m.Animal);
        if (anyoneUp) _nobodyUpSinceH = -1; else if (_nobodyUpSinceH < 0) _nobodyUpSinceH = h;
        var at = _crew.Where(m => !m.Dead).Select(m => m.Pos).DefaultIfEmpty(_lastCentre).First();
        if (SquadView.Flat(at, _lastCentre) > 60) { _lastCentre = at; _progress = true; }
        if (_progress) { _progress = false; _lastProgressH = h; }
        return (_nobodyUpSinceH >= 0 && h - _nobodyUpSinceH > 24) || h - _lastProgressH > 24;
    }

    void End(string reason, Chronicle log)
    {
        EndReason = reason;
        _nextWrite = DateTime.MinValue;               // write "ended" before the pause stops the ticks
        Agent("pause");
        log.Record("stream_end", reason switch { "wipe" => "The run is over: everyone is gone", "timeout" => "Time's up. The run is over", _ => "The run is over" });
    }

    void Write(World world, SquadView? v, Fate? fate, string doing, string location, string goal)
    {
        var members = new JsonArray();
        int alive = 0, down = 0, dead = 0, enslaved = 0;
        foreach (var m in _crew)
        {
            if (m.Dead) dead++; else { alive++; if (m.Down) down++; if (m.Enslaved) enslaved++; }
            members.Add(new JsonObject { ["name"] = m.Name, ["alive"] = !m.Dead, ["down"] = m.Down, ["enslaved"] = m.Enslaved, ["animal"] = m.Animal, ["limbsMissing"] = 0, ["hp01"] = Math.Round(m.Blood, 2) });
        }
        double hours = _hoursStart < 0 ? 0 : world.GameHours - _hoursStart;
        var j = new JsonObject
        {
            ["runId"] = RunId,
            ["client"] = "meitou",
            ["phase"] = EndReason is not null ? "ended" : Live ? "live" : "ready",
            ["updated"] = DateTimeOffset.UtcNow.ToUnixTimeSeconds(),
            ["realSeconds"] = Live ? (long)(DateTime.UtcNow - _liveAt).TotalSeconds : 0,
            ["gameDay"] = (int)(hours / 24) + 1,
            ["gameHours"] = Math.Round(hours, 1),
            ["squad"] = new JsonObject { ["size"] = _crew.Count, ["alive"] = alive, ["down"] = down, ["dead"] = dead, ["enslaved"] = enslaved, ["maxSize"] = _maxSize, ["members"] = members },
            ["cats"] = Money(world),
            ["catsStart"] = Math.Max(0, _catsStart),
            ["enslaved"] = _enslaved,
            ["stats"] = Stats(),
            ["location"] = location,
            ["activity"] = doing,
            ["goal"] = goal,
            ["vote"] = new JsonObject { ["lastId"] = _lastVote, ["applied"] = _vote },
            ["combat"] = new JsonObject { ["active"] = v?.InCombat ?? false, ["id"] = FightId, ["enemyFaction"] = EnemyFaction, ["enemies"] = Enemies, ["us"] = v?.Standing ?? 0 },
            ["end"] = EndReason is null ? null : new JsonObject { ["reason"] = EndReason },
            ["fate"] = new JsonObject { ["seed"] = fate?.Seed ?? 0, ["crew"] = fate?.Crew ?? "", ["mood"] = fate?.Mood ?? "", ["rival"] = fate?.Rival ?? "", ["status"] = "" },
            ["start"] = new JsonObject { ["id"] = _startId, ["name"] = _startName },
            ["squadName"] = fate?.Crew ?? SquadName ?? "",
        };
        lock (_lock) j["events"] = new JsonArray(_events.Select(e => (JsonNode)e.DeepClone()).ToArray());
        _lastState = j;
        Save(j);
    }

    // While paused (ready or ended) the world doesn't tick: keep state.json fresh from the frame loop.
    void Refresh()
    {
        if (_lastState is not { } j || DateTime.UtcNow < _nextWrite) return;
        _nextWrite = DateTime.UtcNow.AddSeconds(2);
        lock (_saveLock) { j["updated"] = DateTimeOffset.UtcNow.ToUnixTimeSeconds(); Save(j); }
    }

    readonly object _saveLock = new();
    void Save(JsonObject j)
    {
        lock (_saveLock)
        try
        {
            Directory.CreateDirectory(_dir);
            string tmp = Path.Combine(_dir, "state.json.tmp"), fin = Path.Combine(_dir, "state.json");
            File.WriteAllText(tmp, j.ToJsonString());
            File.Move(tmp, fin, true);
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    Func<JsonObject> Stats = () => new JsonObject();
    public void StatsFrom(Chronicle log) => Stats = () => new JsonObject
    {
        ["fightsWon"] = log.Count("fight_won"), ["fightsLost"] = log.Count("fight_lost"), ["deaths"] = log.Count("death"),
        ["recruits"] = log.Count("recruit"), ["captures"] = log.Count("captive"), ["bounties"] = log.Count("bounty"),
        ["slavesSold"] = 0, ["townsTaken"] = log.Count("town_taken"), ["enslavedCount"] = log.Count("captive_us"),
        ["escapes"] = log.Count("escape"), ["limbsLost"] = 0, ["knockouts"] = Knockouts,
        ["outposts"] = log.Count("base_built"), ["votes"] = log.Count("vote"),
    };
}

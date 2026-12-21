// The autopilot's brain on Meitou: one decision per game second for the lead
// squad. Orders go through ModContext.Enqueue, the same commands the player's
// clicks make, so the game's own AI carries them out.

using System.Numerics;
using Meitou.Modding;
using Meitou.Simulation;
using Meitou.Simulation.Combat;
using Meitou.Simulation.FirstAid;
using Meitou.Simulation.Population;
using Meitou.Simulation.Towns;

namespace KenshiAutopilot;

sealed partial class AutopilotSystem : ITickSystem
{
    readonly ModContext _c;
    readonly Chronicle _log;
    readonly PopulationSystem? _pop;
    long _next;
    bool _started, _allDown;
    string _doing = "Getting started";
    long _nextStatus;

    // Travel
    string? _townName; Vector3 _townPos; long _travelSince; float _bestDist;
    readonly Queue<string> _visited = new();
    // Fights
    bool _wasFighting, _retreating, _pickedFight;
    long _retreatOrdered, _attackOrdered, _treatOrdered;
    int _foesAtStart;

    readonly Shopping _shop;
    readonly StreamLink _stream;
    public AutopilotSystem(ModContext c, Chronicle log, PopulationSystem? pop, StreamLink stream) { _c = c; _log = log; _pop = pop; _stream = stream; _shop = new Shopping(c, log, pop); _recruit = new Recruiting(c, log, pop); _captives = new Captives(c, log); }
    readonly Recruiting _recruit;
    public void Frame(ModFrame f) => _recruit.Frame(f);
    readonly Captives _captives;
    long _cageUntil;
    bool _cageTown;
    Fate? _fate;
    readonly HashSet<CharacterId> _downShown = new();

    // Cues for the director camera from what the squad is in the middle of.
    void Direct(SquadView v)
    {
        Director.Positions(v);
        if (Environment.GetEnvironmentVariable("AUTOPILOT_TEST_SHOT") == "down" && v.Members.FirstOrDefault() is { } t)
            Director.Cue(Shot.Down, t.Pos, $"{t.Name} goes down (test)", t.Id, 2);
        foreach (var m in v.Members.Where(m => !m.Dead))
        {
            if (m.Down && !m.PlayingDead) { if (_downShown.Add(m.Id)) Director.Cue(Shot.Down, m.Pos, $"{m.Name} goes down", m.Id, 4); }
            else _downShown.Remove(m.Id);
        }
        var fighting = v.Foes.Where(f => !f.Down && f.InCombat).ToList();
        if (v.InCombat && fighting.Count > 0)
        {
            var all = v.Up.Select(m => m.Pos).Concat(fighting.Select(f => f.Pos)).ToList();
            var mid = all.Aggregate(Vector3.Zero, (s, p) => s + p) / all.Count;
            float spread = all.Max(p => SquadView.Flat(p, mid));
            bool big = all.Count >= 6;
            Director.Cue(big ? Shot.BigFight : Shot.Fight, mid, big ? $"A brawl, {v.Standing} against {fighting.Count}" : "A fight",
                         seconds: 3, distance: Math.Clamp(spread * 1.6f + 50, 90, 450));
        }
    }
    int Goal;
    string? _lastTown;                     // just arrived in a town: try its cages
    static int BodyBounty(World world, SquadView v) =>
        v.Bodies.Sum(b => world.Characters.TryResolveNext(b.Id, out int s) && world.Characters.Cold(s) is { } c ? Captives.BountyOf(c) : 0);
    bool Busy(CharacterId id) => _carriers.Contains(id) || id == _captives.Captor;
    HashSet<CharacterId> BusySet() { var s = new HashSet<CharacterId>(_carriers); if (!_captives.Captor.IsNone) s.Add(_captives.Captor); return s; }

    const int Second = 30;

    public void SlowWorld(World world)
    {
        if (world.Tick < _next) return;
        _next = world.Tick + Second;
        _log.Hours = world.GameHours;
        if (!AutopilotMod.Engaged) return;
        var v = SquadView.Read(world, _pop);
        if (v is not null) _stream.Watch(v, _log);
        if (_stream.Active && !_stream.Tick(world, v, _log, _fate, _doing, _townName ?? (_lastTown is { } lt ? $"Near {lt}" : "Wilderness"), Shown.Goal)) return;
        if (v is null || v.Members.Count == 0)
        {
            if (_wasFighting) { _wasFighting = false; _retreating = false; _pickedFight = false; _log.Record("fight_lost", "Beaten: everyone went down"); }
            if (!_allDown && _started) { _allDown = true; _log.Record("all_down", "Everyone is down. Waiting to see who gets up"); }
            return;
        }
        if (_allDown) { _allDown = false; _log.Record("back_up", "Someone's back on their feet"); }
        if (world.Tick >= _nextStatus)
        {
            _nextStatus = world.Tick + 30 * Second;
            _c.Log($"status: {v.Standing}/{v.Members.Count(m => !m.Dead)} standing, {v.Foes.Count(f => !f.Down)} hostiles near, bodies={v.Bodies.Count} fought={_fought.Count} looted={_looted.Count} {_captives.Status} bodyBounty={BodyBounty(world, v)}, base={_base} mats={Carried(world, v, Meitou.Data.Gameplay.Construction.BuildingBuildData.BuildingMaterialsItem)}/{_materialsNeeded} spot={_spotScore:0}, "
                 + $"combat={v.InCombat}, retreating={_retreating}, heading={_townName ?? "-"}, {v.Money}c");
        }
        if (!_started)
        {
            _started = true;
            _log.Record("start", $"Autopilot engaged: {v.Members.Count(m => !m.Dead)} in the squad, {v.Money} cats");
            _fate = new Fate(world, v);
            if (_stream.Active) _fate.Shape(_stream.SquadName, _stream.Aggression, _stream.Caution, _stream.Curiosity);
            _log.Record("fate", $"Fate deals: {_fate.Line}");
            _fate.Write(_c);
            if (Environment.GetEnvironmentVariable("AUTOPILOT_TEST_BASE_MATS") is not null)
                foreach (var giver in v.Members)
                    _c.Enqueue(new Meitou.Simulation.DebugGiveItem(giver.Id, Meitou.Data.Gameplay.Construction.BuildingBuildData.BuildingMaterialsItem, 6) { Tick = world.Tick + 1 });
            if (Environment.GetEnvironmentVariable("AUTOPILOT_TEST_BUILDINGS") is not null)
            {
                var cs = world.SystemOf<Meitou.Simulation.Construction.ConstructionSystem>();
                foreach (var r in world.Players.Factions[0].Research.Offered(false, true).OrderBy(x => x))
                    if (cs?.Data(r) is { } d)
                        _c.Log($"building: {r} | {d.Name} | {d.Category} | mats {d.BuildMaterials} {string.Join(",", d.Materials.Select(m => m.Item + "x" + m.Required))} | town {d.CreatesPlayerTown}");
            }
        }

        if (_fate?.Drift(world, v, false) is { } mood) { _log.Record("mood", $"The mood shifts: {mood}"); _fate.Write(_c); }
        int goal = Jobs.Goal != 0 ? Jobs.Goal : _fate?.Mood switch
        {
            "Greedy" => 1, "Curious" => 2, "Careful" => 3, "Hungry for a fight" => v.Standing >= 5 ? 4 : 3, "Restless" => 2, _ => 1,
        };
        if (goal != Goal) { Goal = goal; _log.Record("goal", $"New goal: {Jobs.Goals[goal].Name}"); }
        Shown.Goal = Jobs.Goals[goal].Name + (Jobs.Goal == 0 ? " (Fate's choice)" : "");
        Shown.Fate = _fate?.Line ?? "";
        Direct(v);
        Shown.Set(_doing, $"{v.Standing} of {v.Members.Count(m => !m.Dead)} standing, {v.Money} cats"
                         + (v.Foes.Count(f => !f.Down) is int n && n > 0 ? $", {n} hostile nearby" : ""), _townName ?? "");
        if (Jobs.PlayDead && PlayDead(v, world.Tick)) { _doing = "Playing dead, waiting for a chance to run"; return; }
        FightBookkeeping(v, world.Tick);
        foreach (var f in v.Foes) if (f.InCombat && !f.State && !f.Animal) _fought.Add(f.Id);
        if (_captives.Carrying && (world.Tick / Second) % 5 == 0 && _captives.Tend(world, v, _cageTown)) _cageUntil = world.Tick + 45 * Second;
        _cageTown = false;
        if (Jobs.Retreat && Retreat(v, world.Tick)) { _doing = "Retreating"; return; }
        if (Jobs.Escape && Captivity(world, v)) return;
        if (Medic(v, world.Tick)) { _doing = "Patching up the wounded"; return; }
        if (v.InCombat) { _doing = "Fighting"; return; }          // let the game's fighting run
        if (Jobs.Loot && Loot(v, world.Tick)) { _doing = "Looting the beaten"; return; }
        if (Jobs.Bounty && _captives.Grab(world, v, _fought, BusySet(),
                f => _pop is { } p && p.Data.Relations.Knows(f) && p.Data.Relations.IsHostile(world.Players.Factions[0].Index, f))) { _doing = "Picking up a wanted captive"; return; }
        if (Siege(world, v)) { _doing = SiegeStatus; return; }
        if (Jobs.Fights && PickFight(v, world.Tick)) { _doing = "Picking a fight"; return; }
        if (Outpost(world, v)) { if (_base != BaseStep.Building) _doing = _base == BaseStep.Siting ? "Looking for open ground for a home" : _doing; return; }
        if (Train(world, v, _lastTown)) { _doing = $"Training at {_trainTown}"; return; }
        if (_shop.Run(world, v)) { _travelSince = Math.Max(_travelSince, world.Tick + 20 * Second); _doing = "Trading"; return; }
        if (_recruit.Run(world, v)) { _travelSince = Math.Max(_travelSince, world.Tick + 20 * Second); _doing = "Recruiting"; return; }
        if (Jobs.Travel) Travel(world, v);
        _doing = _townName is not null ? $"Walking to {_townName}" : "Looking around";
    }

    // --- Playing dead --------------------------------------------------------
    // A knocked-out member who comes round with enemies close by plays dead,
    // and the game only gets them up once no enemy is in sight, which near a
    // town's guards can be never. A player's order gets them up, so: lie
    // still while someone is coming for them, then make a run for it.
    long _fakingSince = -1, _lastBolt;
    bool PlayDead(SquadView v, long tick)
    {
        var faking = v.Faking.ToList();
        if (faking.Count == 0) { _fakingSince = -1; return false; }
        if (_fakingSince < 0)
        {
            _fakingSince = tick;
            _log.Record("play_dead", faking.Count == 1 ? $"{faking[0].Name} is playing dead" : $"{faking.Count} of the squad are playing dead");
        }
        // Someone hostile right on top of them and fighting: keep still.
        bool hunted = v.Foes.Any(f => !f.Down && f.InCombat && faking.Any(m => SquadView.Flat(f.Pos, m.Pos) < 400f));
        if (hunted || tick - _fakingSince < 20 * Second || tick - _lastBolt < 15 * Second) return v.Standing == 0;
        _lastBolt = tick;
        var c = Vector3.Zero; foreach (var m in faking) c += m.Pos; c /= faking.Count;
        var foes = v.Foes.Where(f => !f.Down).ToList();
        var away = foes.Count == 0 ? new Vector3(1, 0, 0) : c - foes.Aggregate(Vector3.Zero, (s, f) => s + f.Pos) / foes.Count;
        away.Y = 0; if (away.LengthSquared() < 1) away = new Vector3(1, 0, 0);
        var to = c + Vector3.Normalize(away) * 2500f;
        _log.Record("bolt", faking.Count == 1 ? $"{faking[0].Name} stops playing dead and makes a run for it" : "They stop playing dead and make a run for it");
        _c.Enqueue(new MoveOrder(faking.Select(m => m.Id).ToList(), to) { Tick = tick + 1 });
        _townName = null;                                 // pick a new destination once clear
        return true;
    }

    // --- Fights -------------------------------------------------------------

    void FightBookkeeping(SquadView v, long tick)
    {
        if (v.InCombat && !_wasFighting)
        {
            _foesAtStart = v.Foes.Count(f => !f.Down);
            _stream.FightId++;
            _stream.Enemies = _foesAtStart;
            int top = v.Foes.Where(f => !f.Down).GroupBy(f => f.Faction).OrderByDescending(g => g.Count()).Select(g => g.Key).DefaultIfEmpty(-1).First();
            _stream.EnemyFaction = top >= 0 && _pop?.Data.FactionRecord(top)?.Name is { } fn ? fn : v.Foes.FirstOrDefault()?.Name ?? "Someone";
            if (_stream.Active && _stream.Live) _stream.Event("FIGHT_START", $"Fight #{_stream.FightId}: {v.Standing} of us against {_foesAtStart} {_stream.EnemyFaction}");
        }
        if (!v.InCombat && _wasFighting)
        {
            int downFoes = v.Foes.Count(f => f.Down);
            if (_retreating) _log.Record("fight_lost", "Lost a fight and got away");
            else if (v.Up.Any(m => !m.Animal) || v.Members.All(m => m.Animal)) _log.Record("fight_won", downFoes > 0 ? $"Won a fight, {downFoes} enemies down" : "Came out of a fight on top");
            else _log.Record("fight_lost", "Beaten: only the animals are still standing");
            _retreating = false; _pickedFight = false;
        }
        _wasFighting = v.InCombat;
    }

    // Everyone the squad has traded blows with; once they're down or dead and
    // the fight is over, one of ours goes through their pockets.
    readonly HashSet<CharacterId> _fought = new(), _looted = new();
    long _lootUntil;

    bool Loot(SquadView v, long tick)
    {
        if (tick < _lootUntil) return true;                      // give the last looter time to walk over
        if (v.Foes.Any(f => !f.Down && !f.State && Vector3.Distance(f.Pos, v.Centre) < 1000)) return false;   // not with one still standing
        var body = v.Bodies.Where(b => _fought.Contains(b.Id) && !_looted.Contains(b.Id))
                           .OrderBy(b => Vector3.DistanceSquared(b.Pos, v.Centre)).FirstOrDefault();
        if (body.Name is null) return false;
        var looter = v.Up.Where(m => !Busy(m.Id)).OrderBy(m => Vector3.DistanceSquared(m.Pos, body.Pos)).FirstOrDefault();
        if (looter is null) return false;
        _looted.Add(body.Id);
        _c.Enqueue(new Meitou.Simulation.Carrying.LootOrder([looter.Id], body.Id) { Tick = tick + 1 });
        _log.Record("loot", $"{looter.Name} goes through {body.Name}'s pockets");
        Director.Cue(Shot.Hero, looter.Pos, $"{looter.Name} loots {body.Name}", looter.Id, 7);
        _lootUntil = tick + 30 * 12;
        if (_looted.Count > 500) _looted.Clear();
        return true;
    }

    bool Retreat(SquadView v, long tick)
    {
        if (!v.InCombat || v.Members.Count == 0) return false;
        int alive = v.Members.Count(m => !m.Dead);
        float standingShare = alive == 0 ? 0 : (float)v.Standing / alive;
        int foesUp = v.Foes.Count(f => !f.Down);
        float runShare = _fate?.RunShare ?? 0.5f;
        bool losing = standingShare < runShare || (foesUp >= 2 * Math.Max(1, v.Standing) && standingShare < Math.Max(0.8f, runShare));
        if (!losing) return false;
        if (!_retreating)
        {
            _log.Record("retreat", $"Outnumbered ({v.Standing} standing against {foesUp}). Running for it");
            var worst = v.Foes.Where(f => !f.Down && !f.Animal).GroupBy(f => f.Faction).OrderByDescending(g => g.Count()).FirstOrDefault();
            if (_fate is not null && worst is not null && worst.Key != _fate.RivalFaction && _pop is not null)
            {
                _fate.LostTo(worst.Key, _pop.Data.FactionRecord(worst.Key)?.Name ?? "them");
                _log.Record("grudge", $"{_fate.Crew} won't forget this. A grudge against {_fate.Rival}");
            }
            if (_fate?.Drift(null!, v, true) is { } m) _log.Record("mood", $"The mood shifts: {m}");
            _fate?.Write(_c);
        }
        _retreating = true;
        if (tick - _retreatOrdered < 8 * Second) return true;
        _retreatOrdered = tick;
        var away = v.Centre - v.FoeCentre(true); away.Y = 0;
        if (away.LengthSquared() < 1) away = new Vector3(1, 0, 0);
        var to = v.Centre + Vector3.Normalize(away) * 1800f;
        var up = v.Up.Select(m => m.Id).ToList();
        if (up.Count > 0) _c.Enqueue(new MoveOrder(up, to) { Tick = tick + 1 });
        return true;
    }

    readonly Dictionary<CharacterId, long> _treated = new();

    bool Medic(SquadView v, long tick)
    {
        if (v.InCombat && !_retreating) return false;
        if (!Jobs.Medic) return CarryDown(v, tick);
        // Patch up anyone bleeding, then anyone down who hasn't been seen to.
        var patient = v.Members.Where(m => !m.Dead && (m.Bleeding || (m.Down && tick - _treated.GetValueOrDefault(m.Id, -1_000_000) > 120 * Second)))
                               .OrderByDescending(m => m.Bleeding).ThenBy(m => m.Blood).FirstOrDefault();
        if (patient is not null)
        {
            var medic = v.Up.Where(m => m.Id != patient.Id && !m.InCombat && !m.Animal).OrderBy(m => SquadView.Flat(m.Pos, patient.Pos)).FirstOrDefault();
            if (medic is null) return false;
            if (tick - _treatOrdered < 10 * Second) return true;
            _treatOrdered = tick; _treated[patient.Id] = tick;
            _log.Record("medic", $"{medic.Name} patches up {patient.Name}");
            _c.Enqueue(new TreatOrder([medic.Id], patient.Id) { Tick = tick + 1 });
            return true;
        }
        return CarryDown(v, tick);
    }

    // Treated but still out cold: someone carries them so the squad can
    // move on rather than wait it out in the open.
    bool CarryDown(SquadView v, long tick)
    {
        if (!Jobs.Carry) return false;
        var down = v.Members.Where(m => !m.Dead && m.Down && !_carried.ContainsKey(m.Id)).ToList();
        foreach (var d in down)
        {
            var carrier = v.Up.Where(m => !m.InCombat && !Busy(m.Id) && !m.Animal).OrderBy(m => SquadView.Flat(m.Pos, d.Pos)).FirstOrDefault();
            if (carrier is null) break;
            _carried[d.Id] = carrier.Id; _carriers.Add(carrier.Id);
            _log.Record("carry", $"{carrier.Name} picks up {d.Name}");
            _c.Enqueue(new Meitou.Simulation.Carrying.PickUpOrder([carrier.Id], d.Id) { Tick = tick + 1 });
        }
        // Forget carries once the patient is up again.
        foreach (var id in _carried.Keys.ToList())
            if (v.Members.FirstOrDefault(m => m.Id == id) is not { Down: true }) { _carriers.Remove(_carried[id]); _carried.Remove(id); }
        return false;
    }

    readonly Dictionary<CharacterId, CharacterId> _carried = new();
    readonly HashSet<CharacterId> _carriers = new();

    bool PickFight(SquadView v, long tick)
    {
        if (v.Standing == 0 || v.Members.Any(m => !m.Dead && (m.Down || m.Bleeding))) return false;
        if (tick - _attackOrdered < 15 * Second) return _pickedFight;
        // Bandits and the like only: town factions' guards and patrols are
        // tougher than they look and bring friends.
        var foes = v.Foes.Where(f => !f.Down && Jobs.Targets switch
        {
            1 => !f.Animal,
            2 => !f.State,
            3 => _fate is not null && f.Faction == _fate.RivalFaction && !f.Animal,
            _ => !f.Animal && !f.State,
        }).ToList();
        if (foes.Count == 0) return false;
        // Only fights it should win: no more of them than us, and close by.
        // Rivals first, out of spite; then the nearest.
        var target = foes.OrderBy(f => _fate is not null && f.Faction == _fate.RivalFaction ? 0 : 1).ThenBy(f => SquadView.Flat(f.Pos, v.Centre)).First();
        int near = foes.Count(f => SquadView.Flat(f.Pos, target.Pos) < 800f);
        float odds = (_fate?.FightOdds ?? 1f) + (Goal == 3 ? 0.3f : Goal == 1 ? -0.3f : 0f) + (_fate is not null && target.Faction == _fate.RivalFaction ? 0.5f : 0f);
        if (near > v.Standing * odds || SquadView.Flat(target.Pos, v.Centre) > 1500f) return false;
        _attackOrdered = tick; _pickedFight = true;
        _log.Record("fight_picked", $"Picked a fight with {target.Name} ({near} of them, {v.Standing} of us)");
        _c.Enqueue(new AttackOrder(v.Up.Select(m => m.Id).ToList(), target.Id) { Tick = tick + 1 });
        return true;
    }

    // --- Travel -------------------------------------------------------------

    void Travel(World world, SquadView v)
    {
        long tick = world.Tick;
        if (_townName is not null)
        {
            float d = SquadView.Flat(v.Centre, _townPos);
            if (d < 600f)
            {
                _log.Record("arrived", $"Arrived at {_townName}");
                Remember(_townName);
                _lastTown = _townName;
                _townName = null;
                _travelSince = tick + 60 * Second;     // look around a minute before moving on
                _shop.Wanted = Jobs.Trade;
                _trainWanted = Jobs.Training;
                _cageTown = true;
                _recruit.Arrive(Jobs.Recruit && v.Money >= (Goal == 2 ? 600 : 1500));
                return;
            }
            if (d < _bestDist - 100f) { _bestDist = d; _travelSince = tick; }
            if (tick - _travelSince > 90 * Second)
            {
                _log.Record("stuck", $"Can't get to {_townName}, trying elsewhere");
                Remember(_townName); _townName = null;
                return;
            }
            if ((tick / Second) % 20 == 0) Order(v, _townPos, tick);   // re-issue now and then in case it was dropped
            return;
        }
        if (tick < _travelSince) return;

        var towns = TownReport.Entries(world, _pop?.Data);
        var near = towns.Where(t => !t.Name.Contains("Nest", StringComparison.OrdinalIgnoreCase)
                                    && !_visited.Contains(t.Name)
                                    && SquadView.Flat(t.Position, v.Centre) > t.Radius)
                        .OrderBy(t => SquadView.Flat(t.Position, v.Centre))
                        .Take(_fate?.TownChoices ?? 1).ToList();
        var pick = near.Count == 0 ? null : near[(int)((_fate?.Roll() ?? 0f) * near.Count) % near.Count];
        if (pick is null) { _visited.Clear(); return; }
        _townName = pick.Name; _townPos = pick.Position;
        _bestDist = SquadView.Flat(v.Centre, _townPos); _travelSince = tick;
        _log.Record("travel", $"Setting off for {pick.Name}");
        Order(v, _townPos, tick);
    }

    void Remember(string town)
    {
        _visited.Enqueue(town);
        while (_visited.Count > 6) _visited.Dequeue();
    }

    void Order(SquadView v, Vector3 to, long tick)
    {
        var who = v.Members.Where(m => !m.Dead && !m.Down && !(tick < _cageUntil && m.Id == _captives.Captor)).Select(m => m.Id).ToList();
        if (who.Count > 0) _c.Enqueue(new MoveOrder(who, to) { Tick = tick + 1 });
    }
}

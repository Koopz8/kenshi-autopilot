// Captivity: caged or in shackles, the squad bides its time, then gets out.
// Picking a lock is done at night when few are watching (or after enough
// hours that waiting stops making sense); whoever is free works on the
// others' locks; open shackles come off. Once everyone is free it either
// turns on the guards, when it outnumbers them, or runs.

using System.Numerics;
using Meitou.Simulation;
using Meitou.Simulation.Combat;
using Meitou.Simulation.Locks;

namespace KenshiAutopilot;

sealed partial class AutopilotSystem
{
    bool _captive;
    double _captiveSince;
    readonly Dictionary<CharacterId, long> _lockOrdered = new();

    bool Captivity(World world, SquadView v)
    {
        long tick = world.Tick;
        var table = world.Characters;
        var held = new List<(Member M, bool Caged, bool Locked, bool Open)>();
        foreach (var m in v.Members.Where(m => !m.Dead))
        {
            if (!table.TryResolveNext(m.Id, out int s) || table.Cold(s) is not { } c) continue;
            bool caged = c.IsImprisoned, locked = LockSystem.WornShackles(c) is not null, open = LockSystem.OpenShackles(c) is not null;
            if (caged || locked || open) held.Add((m, caged, locked, open));
        }
        if (held.Count == 0)
        {
            if (_captive) { _captive = false; BreakOut(world, v); }
            return false;
        }
        if (!_captive)
        {
            _captive = true; _captiveSince = world.GameHours;
            _log.Record("captive_us", held.Any(h => h.Caged) ? "Locked in a cage. Biding time and waiting for dark"
                                                              : "In chains. Biding time and waiting for dark");
        }
        double hour = world.GameHours % 24;
        bool dark = hour >= 21 || hour < 5;
        bool fedUp = world.GameHours - _captiveSince > 12;          // half a day: try anyway

        foreach (var h in held)
        {
            if (_lockOrdered.TryGetValue(h.M.Id, out long last) && tick - last < 60 * Second) continue;
            if (h.Open && !h.Locked) { Give(h.M.Id, new TakeOffShacklesOrder(h.M.Id) { Tick = tick + 1 }); continue; }
            if (h.M.Down || h.M.PlayingDead) continue;
            int watching = Watchers(world, h.M.Pos);
            if (!(dark && watching <= 1) && !fedUp) continue;
            if (h.Caged) { Give(h.M.Id, new PickLockOrder([h.M.Id], h.M.Id) { Tick = tick + 1 }); Note(h.M, "cage"); }
            else if (h.Locked) { Give(h.M.Id, new ShackleOrder([h.M.Id], h.M.Id, ShackleWork.Pick) { Tick = tick + 1 }); Note(h.M, "shackles"); }
        }
        // Whoever's free helps the others.
        var free = v.Up.Where(m => held.All(h => h.M.Id != m.Id)).ToList();
        foreach (var f in free)
        {
            if (_lockOrdered.TryGetValue(f.Id, out long last) && tick - last < 60 * Second) continue;
            var other = held.Where(h => h.Caged || h.Locked).OrderBy(h => Vector3.DistanceSquared(h.M.Pos, f.Pos)).FirstOrDefault();
            if (other.M is null) break;
            if (other.Caged) Give(f.Id, new PickLockOrder([f.Id], other.M.Id) { Tick = tick + 1 });
            else Give(f.Id, new ShackleOrder([f.Id], other.M.Id, ShackleWork.Pick) { Tick = tick + 1 });
            _log.Record("free_other", $"{f.Name} works on {other.M.Name}'s {(other.Caged ? "cage" : "shackles")}");
        }
        _doing = dark ? "Captive. Working the locks in the dark" : "Captive. Waiting for dark";
        return true;
    }

    void Give(CharacterId who, Meitou.Simulation.SimCommand order) { _lockOrdered[who] = order.Tick; _c.Enqueue(order); }
    void Note(Member m, string what)
    {
        if (!_notedPick.Add((m.Id, what))) return;
        Director.Cue(Shot.Hero, m.Pos, $"{m.Name} picks a lock", m.Id, 10);
        _log.Record("pick_lock", $"{m.Name} starts picking the lock on {(what == "cage" ? "the cage" : "the shackles")}");
    }
    readonly HashSet<(CharacterId, string)> _notedPick = new();

    // Conscious people near a point who aren't prisoners or slaves: the ones who'd notice.
    int Watchers(World world, Vector3 at)
    {
        var table = world.Characters; var hot = table.Previous; int n = 0;
        for (int s = 0; s < table.HighWater; s++)
        {
            if (!hot[s].Alive || table.Cold(s) is not { } c || c.IsPlayer || c.IsImprisoned || c.SlaveState == 1) continue;
            if (c.Medical is { Incapacitated: true } || Meitou.Simulation.Bodies.CharacterFacts.Animal(c)) continue;
            if (SquadView.Flat(hot[s].Position, at) < 700) n++;
        }
        return n;
    }

    void BreakOut(World world, SquadView v)
    {
        long tick = world.Tick;
        int guards = v.Members.Where(m => !m.Dead).Select(m => Watchers(world, m.Pos)).DefaultIfEmpty(0).Max();
        if (v.Standing >= 3 && guards > 0 && guards <= v.Standing)
        {
            var target = v.Foes.Where(f => !f.Down).OrderBy(f => SquadView.Flat(f.Pos, v.Centre)).FirstOrDefault();
            _log.Record("rebellion", $"Free! {v.Standing} of us against {guards} guards. Rebellion!");
            Director.Cue(Shot.BigFight, v.Centre, "Rebellion!", seconds: 8, distance: 200);
            if (target is not null) _c.Enqueue(new AttackOrder(v.Up.Select(m => m.Id).ToList(), target.Id) { Tick = tick + 1 });
            return;
        }
        // Run: away from the nearest town (the camp that held us).
        var camp = Meitou.Simulation.Towns.TownReport.Entries(world, _pop?.Data).OrderBy(t => SquadView.Flat(t.Position, v.Centre)).FirstOrDefault();
        var away = camp is null ? new Vector3(1, 0, 0) : v.Centre - camp.Position;
        away.Y = 0;
        if (away.LengthSquared() < 1) away = new Vector3(1, 0, 0);
        var to = v.Centre + Vector3.Normalize(away) * 5000;
        Order(v, to, tick);
        _townName = null; _travelSince = tick + 90 * Second;
        _log.Record("escape", "Free! Out of the chains and running for it");
    }
}

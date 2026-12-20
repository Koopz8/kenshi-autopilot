// Bounty hunting: a wanted enemy the squad knocks out gets slung over a
// shoulder and carried along. On arriving in each town the carrier is told
// to put them in the nearest free cage, which pays the bounty. If the captive comes round first, they're gone.

using System.Numerics;
using Meitou.Modding;
using Meitou.Simulation;
using Meitou.Simulation.Carrying;
using Meitou.Simulation.Crime;

namespace KenshiAutopilot;

sealed class Captives(ModContext c, Chronicle log)
{
    const int Second = 30;
    CharacterId _captive = CharacterId.None, _captor = CharacterId.None;
    string _captiveName = "";
    int _bounty;
    long _moneyBefore, _nextCage, _pickedAt;
    readonly HashSet<CharacterId> _skipped = new();
    public static int MinBounty = Environment.GetEnvironmentVariable("AUTOPILOT_TEST_MIN_BOUNTY") is { } t && int.TryParse(t, out int n) ? n : 100;

    public CharacterId Captor => _captive.IsNone ? CharacterId.None : _captor;
    public bool Carrying => !_captive.IsNone;
    public string Status => Carrying ? $"carrying {_captiveName} (bounty {_bounty} cats)" : "";

    public static int BountyOf(CharacterCold cold) =>
        cold.Bounties is { } ledger ? ledger.Entries.Where(e => e.Amount > 0).Sum(e => e.Amount) : 0;

    // A wanted foe who's out cold: pick them up. True while that's being set up.
    public bool Grab(World world, SquadView v, IReadOnlySet<CharacterId> fought, IReadOnlySet<CharacterId> busy, Func<int, bool> hostileFaction)
    {
        if (Carrying) return false;
        var table = world.Characters;
        foreach (var b in v.Bodies.OrderBy(b => Vector3.DistanceSquared(b.Pos, v.Centre)))
        {
            if (_skipped.Contains(b.Id)) continue;
            if (!table.TryResolveNext(b.Id, out int s) || table.Cold(s) is not { } cold) continue;
            if (!fought.Contains(b.Id) && !hostileFaction(cold.Faction)) continue;        // ours to take: beaten by us, or an enemy's
            if (cold.Medical is not { Unconscious: true, Dead: false } || cold.IsImprisoned) continue;
            int bounty = BountyOf(cold);
            if (bounty < MinBounty) { _skipped.Add(b.Id); continue; }
            var who = v.Up.Where(m => !busy.Contains(m.Id)).OrderBy(m => Vector3.DistanceSquared(m.Pos, b.Pos)).FirstOrDefault();
            if (who is null) return false;
            _captive = b.Id; _captor = who.Id; _captiveName = b.Name; _bounty = bounty;
            _moneyBefore = world.Players.Factions[0].Money; _pickedAt = world.Tick; _nextCage = world.Tick + 20 * Second;
            c.Enqueue(new PickUpOrder([who.Id], b.Id) { Tick = world.Tick + 1 });
            log.Record("captive", $"{who.Name} picks up {b.Name}, wanted for {bounty} cats");
            return true;
        }
        return false;
    }

    // Keep track of the captive; near a town, try a cage. True when a cage
    // order was just given (the carrier must be left to walk to it).
    public bool Tend(World world, SquadView v, bool nearTown)
    {
        if (!Carrying) return false;
        var table = world.Characters;
        long tick = world.Tick;
        if (!table.TryResolveNext(_captive, out int cs) || table.Cold(cs) is not { } captive || captive.Medical is { Dead: true })
        { log.Record("captive_lost", $"{_captiveName} didn't make it"); Drop(); return false; }
        if (captive.IsImprisoned)
        {
            long paid = world.Players.Factions[0].Money - _moneyBefore;
            log.Record("bounty", paid > 0 ? $"Turned in {_captiveName} for {paid} cats" : $"Locked {_captiveName} in a cage");
            Drop(); return false;
        }
        if (captive.Medical is not { Unconscious: true })
        { log.Record("captive_lost", $"{_captiveName} came round and got away"); Drop(); return false; }
        bool held = table.TryResolveNext(_captor, out int ps) && table.Cold(ps) is { Carrying: var held2 } && held2 == _captive;
        if (!held)
        {
            // Dropped (the carrier went down, or never got there): pick up again with whoever's free.
            if (tick - _pickedAt < 15 * Second) return false;
            var who = v.Up.OrderBy(m => Vector3.DistanceSquared(m.Pos, table.Previous[cs].Position)).FirstOrDefault();
            if (who is null) return false;
            _captor = who.Id; _pickedAt = tick;
            c.Enqueue(new PickUpOrder([who.Id], _captive) { Tick = tick + 1 });
            return false;
        }
        if (nearTown && tick >= _nextCage)
        {
            _nextCage = tick + 50 * Second;                   // once a town: the arrival pause is a minute
            c.Enqueue(new PutInCageOrder([_captor]) { Tick = tick + 1 });
            return true;
        }
        return false;
    }

    void Drop() { _skipped.Add(_captive); _captive = CharacterId.None; _captor = CharacterId.None; if (_skipped.Count > 300) _skipped.Clear(); }
}

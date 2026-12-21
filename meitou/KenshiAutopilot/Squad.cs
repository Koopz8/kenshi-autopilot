// A snapshot of the lead squad, read once per autopilot tick.

using System.Numerics;
using Meitou.Simulation;
using Meitou.Simulation.Bodies;
using Meitou.Simulation.Factions;
using Meitou.Simulation.Population;

namespace KenshiAutopilot;

sealed class Member
{
    public CharacterId Id;
    public string Name = "";
    public Vector3 Pos;
    public bool Down, Dead, Bleeding, InCombat;
    public bool Animal;                    // a dog, a pack bull: can't patch anyone up
    public bool Enslaved;                  // caged or in shackles (Everyone only)
    public bool PlayingDead;               // awake, lying still because enemies are near; takes orders
    public float Blood;                    // 0..1 of normal
}

sealed class Foe
{
    public CharacterId Id;
    public string Name = "";
    public Vector3 Pos;
    public bool Animal, Down, InCombat;
    public bool State;                     // of a faction that owns towns: guards, patrols, sentinels
    public int Faction;
}

sealed class SquadView
{
    public readonly List<Member> Members = new();
    public readonly List<Foe> Foes = new();
    public readonly List<(CharacterId Id, string Name, Vector3 Pos)> Bodies = new();   // knocked out or dead, not ours, within BodyRadius     // hostile, alive, within SenseRadius of the centre
    public Vector3 Centre;
    public int Standing;
    public bool InCombat;
    public long Money;
    public const float SenseRadius = 2500f;

    public IEnumerable<Member> Up => Members.Where(m => !m.Dead && !m.Down && !m.PlayingDead);
    public IEnumerable<Member> Faking => Members.Where(m => !m.Dead && m.PlayingDead);
    public Vector3 FoeCentre(bool fightingOnly)
    {
        var list = Foes.Where(f => !f.Down && (!fightingOnly || f.InCombat)).ToList();
        if (list.Count == 0) return Centre;
        var s = Vector3.Zero; foreach (var f in list) s += f.Pos; return s / list.Count;
    }

    // Everyone in every player squad, standing or not: the stream needs the crew's state
    // even when nobody is up (Read gives null then).
    public static List<Member> Everyone(World world)
    {
        var list = new List<Member>();
        var table = world.Characters;
        var hot = table.Previous;
        foreach (var s in SquadManagement.PlayerSquads(world))
            foreach (var id in s.Members)
            {
                var cold = table.IsAlive(id) ? table.Cold(id.Slot) : null;
                var m = new Member { Id = id, Name = cold?.Name ?? "?" };
                if (cold is null) { m.Dead = true; list.Add(m); continue; }
                var med = cold.Medical;
                m.Pos = hot[id.Slot].Position;
                m.Dead = med?.Dead == true;
                m.PlayingDead = med?.PlayingDead == true;
                m.Down = med?.Unconscious == true && !m.PlayingDead;
                m.Blood = med is null ? 1 : Math.Clamp(med.Blood / 100f, 0, 1);
                m.Animal = CharacterFacts.Animal(cold);
                m.Enslaved = cold.IsImprisoned || Meitou.Simulation.Locks.LockSystem.WornShackles(cold) is not null;
                list.Add(m);
            }
        return list;
    }

    public static SquadView? Read(World world, PopulationSystem? pop)
    {
        var squads = SquadManagement.PlayerSquads(world);
        if (squads.Count == 0 || world.Players.Factions.Count == 0) return null;
        var faction = world.Players.Factions[0];
        var table = world.Characters;
        var hot = table.Previous;

        // The lead squad: the biggest one with someone standing, so the run
        // carries on with whoever is left whatever the start or party size.
        Squad? lead = null; int best = 0;
        foreach (var s in squads)
        {
            int n = 0;
            foreach (var id in s.Members)
                if (table.IsAlive(id) && table.Cold(id.Slot) is { } c && (c.Medical is not { Incapacitated: true } || c.Medical.PlayingDead)) n++;
            if (n > best) { best = n; lead = s; }
        }
        if (lead is null) return null;

        var v = new SquadView { Money = faction.Money };
        foreach (var id in lead.Members)
        {
            var cold = table.IsAlive(id) ? table.Cold(id.Slot) : null;
            var m = new Member { Id = id, Name = cold?.Name ?? "?" };
            if (cold is null) { m.Dead = true; v.Members.Add(m); continue; }
            m.Pos = hot[id.Slot].Position;
            var med = cold.Medical;
            m.Dead = med?.Dead == true;
            m.PlayingDead = med?.PlayingDead == true;
            m.Down = med?.Unconscious == true && !m.PlayingDead;
            m.Bleeding = (med?.Bleeding ?? 0) > 0.01f;
            m.Blood = med is null ? 1 : Math.Clamp(med.Blood / 100f, 0, 1);
            m.InCombat = cold.InCombat;
            m.Animal = CharacterFacts.Animal(cold);
            v.Members.Add(m);
        }
        var up = v.Up.ToList();
        v.Standing = up.Count;
        v.InCombat = up.Any(m => m.InCombat);
        if (up.Count == 0) up = v.Members.Where(m => !m.Dead).ToList();
        if (up.Count == 0) return v;
        foreach (var m in up) v.Centre += m.Pos;
        v.Centre /= up.Count;

        // Who's around and hostile.
        var combat = world.SystemOf<Meitou.Simulation.Combat.CombatSystem>();
        var relations = pop?.Data.Relations;
        float r2 = SenseRadius * SenseRadius;
        var states = StateFactions(world, pop);
        for (int s = 0; s < table.HighWater; s++)
        {
            if (table.Cold(s) is not { } cold || cold.IsPlayer) continue;
            if (!hot[s].Alive && cold.Medical is not { Dead: true }) continue;
            var p = hot[s].Position;
            float dx = p.X - v.Centre.X, dz = p.Z - v.Centre.Z;
            if (dx * dx + dz * dz > r2) continue;
            if (cold.Medical is { Incapacitated: true } med && !med.PlayingDead
                && v.Members.Any(m => !m.Dead && Vector3.DistanceSquared(m.Pos, p) < BodyRadius * BodyRadius))
                v.Bodies.Add((table.IdOf(s), cold.Name, p));
            if (cold.Medical is { Dead: true }) continue;
            bool fightsUs = combat?.FightsFaction(world, s, cold, faction) == true;
            // Hostile: fighting us, or a faction we know is at war with us. An
            // unknown faction (the game's own test counts those as enemies)
            // is left alone, or a whole town reads as hostile.
            bool known = relations is not null && relations.Knows(cold.Faction);
            if (!fightsUs && !(known && relations!.IsHostile(faction.Index, cold.Faction))) continue;
            v.Foes.Add(new Foe
            {
                Id = table.IdOf(s), Name = cold.Name, Pos = p, Animal = CharacterFacts.Animal(cold),
                Down = cold.Medical?.Unconscious == true, InCombat = cold.InCombat || fightsUs, State = states.Contains(cold.Faction), Faction = cold.Faction,
            });
        }
        return v;
    }

    const float BodyRadius = 2000;

    static HashSet<int>? s_states;
    static HashSet<int> StateFactions(World world, PopulationSystem? pop)
    {
        if (s_states is not null) return s_states;
        var set = new HashSet<int>();
        var data = pop?.Data;
        if (data is null) return set;
        foreach (var t in Meitou.Simulation.Towns.TownReport.Entries(world, data))
            if (t.Placed is { } p && data.FactionOfSite(p.Index) is int f && f >= 0) set.Add(f);
        return s_states = set;
    }

    public static float Flat(Vector3 a, Vector3 b) => new Vector2(a.X - b.X, a.Z - b.Z).Length();
}

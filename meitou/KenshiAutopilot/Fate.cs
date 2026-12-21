// Fate: every run plays out differently. On engaging, the run is rolled from
// the world's seed and the squad itself: a crew name, a temperament (how
// readily it fights, how soon it runs, how it picks where to go) and a first
// mood. The mood drifts with what happens (beaten up: careful; broke:
// greedy; flush and whole: bloodthirsty) and with plain whims once a game
// day. A faction that beats the squad becomes its rival: rivals' people are
// fought at worse odds, out of spite. Deterministic: System.Random seeded
// from world state, never the shared generator.

using Meitou.Modding;
using Meitou.Simulation;

namespace KenshiAutopilot;

sealed class Fate
{
    static readonly string[] Adjectives = ["Rusty", "Hungry", "Dusty", "Grim", "Lucky", "Ragged", "Howling", "Crooked", "Sunburnt", "Wandering", "Bitter", "Iron"];
    static readonly string[] Nouns = ["Vultures", "Jackals", "Drifters", "Knives", "Scavengers", "Wolves", "Nobodies", "Outcasts", "Fists", "Bonedogs", "Pilgrims", "Thieves"];
    static readonly (string Name, float Aggro, float Caution, float Whim)[] Temperaments =
    [
        ("hot-headed bunch", 0.5f, -0.1f, 0.3f),
        ("careful lot", -0.3f, 0.2f, 0.2f),
        ("restless crew", 0.1f, 0f, 0.6f),
        ("steady company", 0f, 0.05f, 0.1f),
        ("reckless gang", 0.8f, -0.2f, 0.4f),
    ];

    readonly Random _rng;
    public readonly ulong Seed;
    public string Crew { get; private set; }
    public readonly string Temperament;
    float _aggro, _caution, _whim;

    // A stream run sets the crew's name and temperament (sliders 0..1, 0.5 is middling).
    public void Shape(string? crew, float? aggression, float? caution, float? curiosity)
    {
        if (crew is { Length: > 0 }) Crew = crew;
        if (aggression is { } a) _aggro = (a - 0.5f) * 1.6f;
        if (caution is { } c) _caution = (c - 0.5f) * 0.5f;
        if (curiosity is { } w) _whim = Math.Clamp(w, 0, 1);
    }
    public string Mood { get; private set; } = "";
    public string? Rival { get; private set; }
    public int RivalFaction { get; private set; } = -1;
    double _nextWhim;

    public Fate(World world, SquadView v)
    {
        ulong h = world.Seed ^ 0x9E3779B97F4A7C15UL;
        foreach (var m in v.Members) foreach (char ch in m.Name) h = (h ^ ch) * 0x100000001B3UL;
        h ^= (ulong)(world.GameHours * 1000);
        Seed = h;
        _rng = new Random((int)(h ^ (h >> 32)));
        Crew = $"The {Adjectives[_rng.Next(Adjectives.Length)]} {Nouns[_rng.Next(Nouns.Length)]}";
        var t = Temperaments[_rng.Next(Temperaments.Length)];
        Temperament = t.Name; _aggro = t.Aggro; _caution = t.Caution; _whim = t.Whim;
        Mood = Pick("Curious", "Hungry for a fight", "Greedy", "Careful");
        _nextWhim = world.GameHours + 24;
    }

    public float Roll() => (float)_rng.NextDouble();
    string Pick(params string[] options) => options[_rng.Next(options.Length)];

    // How many enemies per standing member it will take on.
    public float FightOdds => Math.Max(0.5f, 1f + _aggro + (Mood == "Hungry for a fight" ? 0.5f : 0) - (Mood == "Careful" ? 0.3f : 0));
    // Below this share of the squad standing, it runs.
    public float RunShare => Math.Clamp(0.5f + _caution + (Mood == "Careful" ? 0.15f : 0) - (Mood == "Hungry for a fight" ? 0.1f : 0), 0.25f, 0.8f);
    // Pick among this many nearest towns when choosing where to go.
    public int TownChoices => 1 + (int)MathF.Round(_whim * 4);
    public int SiegeMin => Math.Max(3, 6 - (int)MathF.Round(_aggro * 3));
    public bool Greedy => Mood == "Greedy";

    // Once a game day, or when things change: the mood moves.
    public string? Drift(World world, SquadView v, bool justLost)
    {
        string before = Mood;
        int alive = v.Members.Count(m => !m.Dead);
        if (justLost) Mood = "Careful";
        else if (world.GameHours >= _nextWhim)
        {
            _nextWhim = world.GameHours + 24;
            if (v.Money < 300) Mood = "Greedy";
            else if (v.Standing == alive && v.Money > 3000) Mood = "Hungry for a fight";
            else if (Roll() < 0.3f + _whim) Mood = Pick("Curious", "Hungry for a fight", "Greedy", "Careful", "Restless");
        }
        return Mood != before ? Mood : null;
    }

    public void LostTo(int faction, string name)
    {
        if (faction < 0 || faction == RivalFaction) return;
        RivalFaction = faction; Rival = name;
    }

    public string Line => $"{Crew}, a {Temperament}" + (Mood.Length > 0 ? $". Mood: {Mood}" : "") + (Rival is not null ? $". Grudge: {Rival}" : "");

    public void Write(ModContext c)
    {
        try
        {
            File.WriteAllText(Path.Combine(c.Folder, "autopilot_run.txt"),
                $"seed={Seed}\ncrew={Crew}\ntemperament={Temperament}\nmood={Mood}\nrival={Rival ?? ""}\n");
        }
        catch (IOException) { }
    }
}

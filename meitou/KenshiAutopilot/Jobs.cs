// What the autopilot is allowed to do, switched from the panel's Jobs tab,
// and what it's doing now, for the panel to show. The panel draws on the
// render thread while the world ticks, so this is the only state they share.

namespace KenshiAutopilot;

static class Jobs
{
    // What the run is after. 0 lets Fate choose, and change its mind with the mood.
    public static volatile int Goal;
    public static readonly (string Name, string Tip)[] Goals =
    [
        ("Fate decides", "The crew's mood picks the goal, and changes it"),
        ("Get rich", "Bounties and trade first; only safe fights"),
        ("Build an army", "Recruit at every bar it can afford"),
        ("Get strong", "Train often and take on tougher fights"),
        ("Conquer", "Besiege enemy towns sooner"),
    ];
    // Who it picks fights with.
    public static volatile int Targets;
    public static readonly (string Name, string Tip)[] TargetKinds =
    [
        ("Bandits", "Outlaws and drifters only; leaves town guards and patrols alone"),
        ("Any enemy", "Anyone hostile, guards and patrols included"),
        ("Hunt beasts", "Bandits and hostile animals"),
        ("Grudges", "Only the faction it holds a grudge against"),
    ];

    public static volatile bool Retreat = true, Medic = true, Carry = true, PlayDead = true, Fights = true, Loot = true, Trade = true, Recruit = true, Bounty = true, Conquest = true, Escape = true, Training = true, Base = true, Travel = true, Follow = true;

    public static readonly (string Name, string Tip, Func<bool> Get, Action<bool> Set)[] All =
    [
        ("Retreat",      "Run when the fight is going badly",                 () => Retreat,  v => Retreat = v),
        ("Medic",        "Patch up anyone bleeding or knocked out",           () => Medic,    v => Medic = v),
        ("Carry",        "Pick up members who stay knocked out",              () => Carry,    v => Carry = v),
        ("Play dead",    "Get up from playing dead and run when it's safe",   () => PlayDead, v => PlayDead = v),
        ("Pick fights",  "Attack bandits the squad should beat",              () => Fights,   v => Fights = v),
        ("Loot",         "Strip the people it beat",                          () => Loot,     v => Loot = v),
        ("Trade",        "Sell loot and buy food and first aid in towns",     () => Trade,    v => Trade = v),
        ("Recruit",      "Ask drifters in town to join when there's money",   () => Recruit,  v => Recruit = v),
        ("Bounties",     "Carry wanted enemies it knocks out to a town cage",  () => Bounty,   v => Bounty = v),
        ("Take towns",   "With 4+ standing, attack towns of factions at war with it", () => Conquest, v => Conquest = v),
        ("Escape",       "Caged or chained: pick the locks after dark, then rebel or run", () => Escape, v => Escape = v),
        ("Training",     "Spend two hours at a town's training dummies, once a day", () => Training, v => Training = v),
        ("Build a base", "With 3+ people and 3000 cats, buy materials and build an outpost to come home to", () => Base, v => Base = v),
        ("Travel",       "Walk to towns it hasn't seen lately",               () => Travel,   v => Travel = v),
        ("Director cam", "The camera cuts to the action, zooms for fights and goes letterbox for big moments (Ctrl+Shift+F)", () => Follow, v => Follow = v),
    ];
}

static class Shown
{
    static readonly object Lock = new();
    static string _doing = "Waiting for a game", _squad = "", _heading = "";
    public static volatile string Fate = "", Goal = "", Stream = "";

    public static void Set(string doing, string squad, string heading) { lock (Lock) { _doing = doing; _squad = squad; _heading = heading; } }
    public static void Doing(string doing) { lock (Lock) _doing = doing; }
    public static (string Doing, string Squad, string Heading) Get() { lock (Lock) return (_doing, _squad, _heading); }
}

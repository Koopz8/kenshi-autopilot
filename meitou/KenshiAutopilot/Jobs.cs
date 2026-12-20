// What the autopilot is allowed to do, switched from the panel's Jobs tab,
// and what it's doing now, for the panel to show. The panel draws on the
// render thread while the world ticks, so this is the only state they share.

namespace KenshiAutopilot;

static class Jobs
{
    public static volatile bool Retreat = true, Medic = true, Carry = true, PlayDead = true, Fights = true, Loot = true, Trade = true, Recruit = true, Bounty = true, Conquest = true, Escape = true, Training = true, Travel = true, Follow = true;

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
        ("Travel",       "Walk to towns it hasn't seen lately",               () => Travel,   v => Travel = v),
        ("Follow camera", "The camera glides after the squad and its fights (Ctrl+Shift+F)", () => Follow, v => Follow = v),
    ];
}

static class Shown
{
    static readonly object Lock = new();
    static string _doing = "Waiting for a game", _squad = "", _heading = "";
    public static volatile string Fate = "";

    public static void Set(string doing, string squad, string heading) { lock (Lock) { _doing = doing; _squad = squad; _heading = heading; } }
    public static void Doing(string doing) { lock (Lock) _doing = doing; }
    public static (string Doing, string Squad, string Heading) Get() { lock (Lock) return (_doing, _squad, _heading); }
}

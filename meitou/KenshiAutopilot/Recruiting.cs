// Recruiting in towns: when the squad has money to spare and room, the
// nearest member talks to someone whose dialogue can make them join (bar
// drifters, mostly) and steers the conversation towards a yes. The game's
// dialogue is free text, so the steering is by the words of each choice:
// accepting and asking to join over refusing and leaving, and never a price
// the squad can't pay.

using System.Numerics;
using System.Text.RegularExpressions;
using Meitou.Data.Gameplay;
using Meitou.Modding;
using Meitou.Simulation;
using Meitou.Simulation.Bodies;
using Meitou.Simulation.Dialogue;
using Meitou.Simulation.Population;

namespace KenshiAutopilot;

sealed class Recruiting(ModContext c, Chronicle log, PopulationSystem? pop)
{
    const int Second = 30;
    enum Step { Idle, Walking, Talking }
    volatile Step _step;
    CharacterId _talker, _target;
    string _targetName = "";
    long _deadline;
    int _choices;
    readonly HashSet<CharacterId> _asked = new();

    public bool Wanted;
    int _tries;
    long _moneyBefore;
    long _closeSince;

    public void Arrive(bool want) { Wanted = want; _tries = 0; }
    public int MaxSquad = 12;

    public bool Run(World world, SquadView v)
    {
        long tick = world.Tick;
        var talk = world.SystemOf<DialogueSystem>();
        if (talk is null || pop is null) { Wanted = false; return false; }
        switch (_step)
        {
            case Step.Idle:
                if (!Wanted) return false;
                Wanted = false;
                return Start(world, v, tick);
            case Step.Walking:
                if (talk.PublishConversation() is { } open && open.Npc == _target) { _step = Step.Talking; return true; }
                if (tick > _deadline) { Done(world, "never got to talk"); return false; }
                // Up close with no conversation: they had nothing to say. Try someone else.
                if (Near(world, v)) { if (_closeSince == 0) _closeSince = tick; } else _closeSince = 0;
                if (_closeSince > 0 && tick - _closeSince > 6 * Second)
                {
                    Done(world, "had nothing to say");
                    if (++_tries < 4) Wanted = true;
                    return false;
                }
                return true;
            default:
                // The conversation pauses the game, so Frame answers it; here
                // only its end is seen, once the game runs again.
                var view = talk.PublishConversation();
                if (view is null || view.Npc != _target) { Done(world, null); return false; }
                return true;
        }
    }

    // Called every frame on the host's thread, paused or not: picks a reply
    // a second, from the conversation the frame shows.
    double _lastChoice;
    double _clock;                                          // real seconds, summed from the frames
    public void Frame(ModFrame f)
    {
        _clock += f.Seconds;
        if (_step == Step.Idle || f.Snapshot.Conversation is not { } view || view.Npc != _target) return;
        if (_clock - _lastChoice < 1.0) return;
        _lastChoice = _clock;
        if (view.Choices.Count == 0 || ++_choices > 12) { c.Enqueue(new EndConversation { Tick = f.Tick }); return; }
        int pick = Pick(view, view.PlayerMoney);
        c.Log($"recruit: '{Short(view.Text)}' -> [{string.Join(" | ", view.Choices.Select(Short))}] picks {pick}");
        c.Enqueue(new DialogueChoice(pick) { Tick = f.Tick });
    }

    bool Start(World world, SquadView v, long tick)
    {
        if (v.Members.Count(m => !m.Dead) >= MaxSquad) return false;
        var data = pop!.Data;
        var table = world.Characters;
        var hot = table.Previous;
        var faction = world.Players.Factions[0];
        (CharacterId Id, string Name, Vector3 Pos, float D) best = default;
        best.D = float.MaxValue;
        for (int s = 0; s < table.HighWater; s++)
        {
            if (!hot[s].Alive || table.Cold(s) is not { } cold || cold.IsPlayer || cold.InCombat) continue;
            if (cold.Medical is { Incapacitated: true } || CharacterFacts.Animal(cold)) continue;
            var id = table.IdOf(s);
            if (_asked.Contains(id)) continue;
            float d = Vector3.Distance(hot[s].Position, v.Centre);
            if (d > 2500 || d >= best.D) continue;
            if (data.Relations.Knows(cold.Faction) && data.Relations.IsHostile(faction.Index, cold.Faction)) continue;
            if (cold.NpcClass is FundamentalType.LawEnforcement or FundamentalType.Military or FundamentalType.Trader or FundamentalType.Diplomat) continue;
            if (Meitou.Simulation.Trading.TradeSystem.ShopOf(world, cold) is not null) continue;
            if (!AtTheBar(world, data, cold)) continue;
            if (DialogueSystem.RecruitRefusal(world, data, id) is not null) continue;
            best = (id, cold.Name, hot[s].Position, d);
        }
        if (best.D == float.MaxValue) return false;
        var talker = v.Up.OrderBy(m => Vector3.DistanceSquared(m.Pos, best.Pos)).FirstOrDefault();
        if (talker is null) return false;
        _asked.Add(best.Id);
        _moneyBefore = v.Money;
        _talker = talker.Id; _target = best.Id; _targetName = best.Name; _choices = 0;
        _deadline = tick + 90 * Second;
        _step = Step.Walking; _closeSince = 0;
        c.Enqueue(new TalkOrder(_talker, _target) { Tick = tick + 1 });
        c.Log($"recruit: {talker.Name} goes to ask {best.Name} to join");
        Shown.Doing($"{talker.Name} goes to ask {best.Name} to join");
        return true;
    }

    // The people a town keeps at its bar for hire (its "bar squads"): the
    // only ones whose talk reliably leads to joining.
    static bool AtTheBar(World world, PopulationData data, Meitou.Simulation.CharacterCold cold)
    {
        if (cold.SquadId < 0 || world.Squads.Find(cold.SquadId) is not { Town: >= 0 } squad || squad.Town >= data.Sites.Count) return false;
        int f = data.FactionOfSite(squad.Town);
        return PopulationSystem.BarEntries(data.Sites[squad.Town].Town, f >= 0 ? data.FactionRecord(f) : null).Any(e => e.Id == squad.TemplateId);
    }

    bool Near(World world, SquadView v)
    {
        var t = world.Characters;
        if (!t.TryResolveNext(_target, out int ts) || !t.TryResolveNext(_talker, out int ps)) return false;
        return Vector3.Distance(t.Previous[ts].Position, t.Previous[ps].Position) < 200;
    }

    static readonly Regex Price = new(@"c\.\s*(\d[\d,]*)|(\d[\d,]*)\s*(?:c\b|cats)", RegexOptions.IgnoreCase);
    static readonly string[] Yes = ["join", "recruit", "hire", "come with", "travel with", "deal", "agreed", "accept", "yes", "sure", "ok", "fine", "here", "pay", "welcome", "let's go", "alright"];
    static readonly string[] No = ["no", "leave", "bye", "never mind", "nevermind", "forget", "not now", "later", "go away", "attack", "fight", "die", "decline", "too much", "can't afford"];

    static int Pick(ConversationView view, long money)
    {
        int best = 0, bestScore = int.MinValue;
        for (int i = 0; i < view.Choices.Count; i++)
        {
            string t = view.Choices[i].ToLowerInvariant();
            int score = 0;
            foreach (var w in Yes) if (Regex.IsMatch(t, $@"\b{Regex.Escape(w)}\b")) score += 3;
            foreach (var w in No) if (Regex.IsMatch(t, $@"\b{Regex.Escape(w)}\b")) score -= 4;
            // A price: fine while it leaves two thirds of the purse.
            if (Price.Match(t) is { Success: true } m
                && long.TryParse((m.Groups[1].Success ? m.Groups[1].Value : m.Groups[2].Value).Replace(",", ""), out long cost))
                score += cost * 3 <= money ? 2 : -20;
            if (score > bestScore) { bestScore = score; best = i; }
        }
        return best;
    }

    void Done(World world, string? why)
    {
        bool joined = world.Characters.TryResolveNext(_target, out int slot) && world.Characters.Cold(slot) is { IsPlayer: true };
        long paid = _moneyBefore - world.Players.Factions[0].Money;
        if (joined) log.Record("recruit", $"{_targetName} joins the squad");
        else if (paid > 0) log.Record("recruit", $"Hired {_targetName} for {paid} cats");
        else if (why is null) log.Record("recruit_no", $"{_targetName} didn't join");
        else c.Log($"recruit: {_targetName} {why}");
        _step = Step.Idle;
        if (_asked.Count > 200) _asked.Clear();
    }

    static string Short(string s) => s.Length > 60 ? s[..60] : s;
}

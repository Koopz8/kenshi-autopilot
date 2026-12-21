// Taking towns: once the squad is big enough, it marches on the nearest
// town held by a faction at war with it, attacks whoever there still stands,
// and when nobody hostile is left on their feet for half a minute the town is
// counted as taken. A siege that drags on past a quarter of an hour, or that
// ends with the squad on the ground, is given up.

using System.Numerics;
using Meitou.Simulation;
using Meitou.Simulation.Combat;
using Meitou.Simulation.Towns;

namespace KenshiAutopilot;

sealed partial class AutopilotSystem
{
    static readonly int SiegeMinStanding = Environment.GetEnvironmentVariable("AUTOPILOT_TEST_SIEGE_MIN") is { } t && int.TryParse(t, out int n) ? n : 6;
    readonly Dictionary<string, long> _tooStrong = new();   // town -> tick it may be looked at again
    string? _siegeTown;
    Vector3 _siegePos;
    float _siegeRadius;
    bool _siegeSeen;
    long _siegeSince, _siegeClear, _siegeAttack, _siegeNextLook;
    public static readonly List<string> Taken = new();

    public static string SiegeStatus { get; private set; } = "";

    // True while a siege has the squad's attention (it then owns travel).
    bool Siege(World world, SquadView v)
    {
        long tick = world.Tick;
        if (_siegeTown is null)
        {
            int min = Environment.GetEnvironmentVariable("AUTOPILOT_TEST_SIEGE_MIN") is not null ? SiegeMinStanding : _fate?.SiegeMin ?? SiegeMinStanding;
            if (Goal == 4) min = Math.Max(3, min - 2);
            else if (Goal == 1) min += 2;
            if (!Jobs.Conquest || v.Standing < min || tick < _siegeNextLook || _pop is null) return false;
            _siegeNextLook = tick + 60 * Second;
            var data = _pop.Data;
            var us = world.Players.Factions[0].Index;
            var pick = TownReport.Entries(world, data)
                .Where(t => t.Placed is { } p && data.FactionOfSite(p.Index) is int f && f >= 0 && f != us
                            && data.Relations.Knows(f) && data.Relations.IsHostile(us, f) && !Taken.Contains(t.Name)
                            && !(_tooStrong.TryGetValue(t.Name, out long until) && tick < until))
                .Where(t => SquadView.Flat(t.Position, v.Centre) < 25000)
                .OrderBy(t => SquadView.Flat(t.Position, v.Centre)).FirstOrDefault();
            if (pick is null) return false;
            _siegeTown = pick.Name; _siegePos = pick.Position; _siegeRadius = Math.Max(600, pick.Radius);
            _siegeSince = tick; _siegeClear = 0; _siegeAttack = 0; _siegeSeen = false;
            int owner = data.FactionOfSite(pick.Placed!.Index);
            _log.Record("siege", $"Marching on {pick.Name}, held by {data.FactionRecord(owner)?.Name ?? "enemies"}, {v.Standing} strong");
            _townName = pick.Name; _townPos = pick.Position; _bestDist = SquadView.Flat(v.Centre, _townPos); _travelSince = tick;
            Order(v, _townPos, tick);
        }
        SiegeStatus = $"Besieging {_siegeTown}";
        if (tick - _siegeSince > 15 * 60 * Second || v.Standing == 0 || _retreating)
        {
            _log.Record("siege_failed", _retreating ? $"Beaten back from {_siegeTown}" : $"Gave up on taking {_siegeTown}");
            _tooStrong[_siegeTown!] = tick + 2 * 60 * 60 * Second;
            EndSiege(tick); return false;
        }
        float d = SquadView.Flat(v.Centre, _siegePos);
        // Scouting: from the edge of sight, count who'd fight. Too many and it backs off.
        if (d < _siegeRadius + 2000 && _siegeClear == 0 && tick - _siegeAttack > 0 && _siegeAttack == 0)
        {
            int defenders = v.Foes.Count(f => !f.Down && !f.Animal && SquadView.Flat(f.Pos, _siegePos) < _siegeRadius + 600);
            if (defenders > v.Standing * 1.5)
            {
                _log.Record("siege_scouted", $"{_siegeTown} is too well held ({defenders} against our {v.Standing}). Backing off");
                _tooStrong[_siegeTown!] = tick + 2 * 60 * 60 * Second;
                EndSiege(tick); return false;
            }
        }
        if (d > _siegeRadius + 400)
        {
            // Still marching: travel does the walking, aimed at the town.
            _townName = _siegeTown; _townPos = _siegePos;
            if ((tick / Second) % 20 == 0) Order(v, _siegePos, tick);
            return true;
        }
        if (!_siegeSeen) { _siegeSeen = true; Director.Cue(Shot.Vista, _siegePos, $"{_siegeTown} comes into view", seconds: 8); }
        var enemies = v.Foes.Where(f => !f.Down && !f.Animal && SquadView.Flat(f.Pos, _siegePos) < _siegeRadius + 400).ToList();
        if (enemies.Count == 0)
        {
            if (_siegeClear == 0) _siegeClear = tick;
            if (tick - _siegeClear > 30 * Second)
            {
                Taken.Add(_siegeTown!);
                _log.Record("town_taken", $"Took {_siegeTown}! Nobody there is left standing against us");
                Director.Cue(Shot.Vista, _siegePos, $"{_siegeTown} is ours", seconds: 10);
                EndSiege(tick); return false;
            }
            // Sweep the town for anyone hiding.
            if ((tick / Second) % 15 == 0) Order(v, _siegePos, tick);
            return true;
        }
        _siegeClear = 0;
        if (tick - _siegeAttack > 10 * Second && !v.InCombat)
        {
            _siegeAttack = tick;
            var target = enemies.OrderBy(f => SquadView.Flat(f.Pos, v.Centre)).First();
            _c.Enqueue(new AttackOrder(v.Up.Select(m => m.Id).ToList(), target.Id) { Tick = tick + 1 });
            _pickedFight = true; _attackOrdered = tick;
        }
        return true;
    }

    void EndSiege(long tick)
    {
        _siegeTown = null; _townName = null; SiegeStatus = "";
        _siegeNextLook = tick + 10 * 60 * Second;      // rest a while before the next one
        _travelSince = tick + 60 * Second;
    }
}

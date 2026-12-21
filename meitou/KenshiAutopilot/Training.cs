// Training: in a town with training dummies, the squad spends a couple of
// game hours at them (one member to a dummy) before moving on. Once per town
// per day, so it doesn't settle in for good.

using Meitou.Simulation;
using Meitou.Simulation.Production;

namespace KenshiAutopilot;

sealed partial class AutopilotSystem
{
    double _trainUntil = -1;
    string? _trainTown;
    bool _trainWanted;
    readonly Dictionary<string, double> _trainedAt = new();   // town -> game hour last trained there

    bool Train(World world, SquadView v, string? town)
    {
        long tick = world.Tick;
        if (_trainUntil >= 0)
        {
            if (world.GameHours >= _trainUntil || v.InCombat || v.Members.Any(m => !m.Dead && m.Down))
            {
                _log.Record("trained", $"Done training at {_trainTown}");
                _trainUntil = -1; _travelSince = tick;
                return false;
            }
            _travelSince = tick + 30 * Second;
            return true;
        }
        if (!_trainWanted) return false;
        _trainWanted = false;
        if (town is null || (_trainedAt.TryGetValue(town, out double at) && world.GameHours - at < (Goal == 3 ? 10 : 24))) return false;
        if (Goal == 1 && v.Money < 500) return false;          // getting rich: no time for it
        var dummies = world.Fixtures.TrainingSpots.Where(d => SquadView.Flat(d.Position, v.Centre) < 3000)
                                                  .OrderBy(d => SquadView.Flat(d.Position, v.Centre)).ToList();
        _c.Log($"training: {dummies.Count} dummies near {town}");
        if (dummies.Count == 0) return false;
        var up = v.Up.ToList();
        int n = Math.Min(up.Count, dummies.Count);
        for (int i = 0; i < n; i++)
            _c.Enqueue(new OperateOrder([up[i].Id], dummies[i].Id) { Tick = tick + 1 });
        _trainedAt[town] = world.GameHours; _trainTown = town;
        _trainUntil = world.GameHours + 2;
        _travelSince = tick + 30 * Second;
        Director.Cue(Shot.Hero, up[0].Pos, $"Training in {town}", up[0].Id, 8);
        _log.Record("training", n == up.Count ? $"The squad trains at the dummies in {town}" : $"{n} of the squad train at the dummies in {town}");
        return true;
    }
}

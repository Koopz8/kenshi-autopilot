// Base building: once the crew has the people and the money, it saves up
// building materials at traders, walks out into open ground away from any
// town, lays out a small outpost (a shack, a campfire, a research bench and
// torches, whatever this game's data offers of those) and builds it. After
// that it's home: the crew comes back to it now and then between trips.

using System.Numerics;
using Meitou.Data.Gameplay.Construction;
using Meitou.Simulation;
using Meitou.Simulation.Construction;
using Meitou.Simulation.Towns;

namespace KenshiAutopilot;

sealed partial class AutopilotSystem
{
    enum BaseStep { None, Gathering, Siting, Building, Home }
    BaseStep _base;
    Vector3 _basePos, _baseSpot;
    string _baseName = "";
    readonly List<(string Record, Vector3 Offset)> _basePlan = new();
    int _materialsNeeded;
    float _spotScore;
    long _baseSince, _baseOrder, _nextHome;

    static readonly int BaseMinMoney = Environment.GetEnvironmentVariable("AUTOPILOT_TEST_BASE_MONEY") is { } t && int.TryParse(t, out int n) ? n : 3000;

    // True while the outpost has the squad's attention (it then owns travel).
    bool Outpost(World world, SquadView v)
    {
        long tick = world.Tick;
        int alive = v.Members.Count(m => !m.Dead);
        switch (_base)
        {
            case BaseStep.None:
                int need = Environment.GetEnvironmentVariable("AUTOPILOT_TEST_BASE_PEOPLE") is { } tp && int.TryParse(tp, out int np) ? np : Goal == 2 ? 2 : 3;
                if (!Jobs.Base || alive < need || v.Money < BaseMinMoney || v.InCombat) return false;
                if (!PlanBase(world)) return false;
                _base = BaseStep.Gathering; _baseSince = tick;
                _shop.MaterialsWanted = _materialsNeeded;
                _log.Record("base_plan", $"Saving up to build a home: {_materialsNeeded} building materials to buy");
                return false;

            case BaseStep.Gathering:
                if (!Jobs.Base) { Abandon("Gave up on building a home"); return false; }
                if (Carried(world, v, BuildingBuildData.BuildingMaterialsItem) < _materialsNeeded) return false;   // trading in towns does the buying
                _shop.MaterialsWanted = 0;
                if (PickSpot(world, v) is not { } spot) return false;
                _baseSpot = spot; _base = BaseStep.Siting; _baseSince = tick;
                _log.Record("base_site", "Materials bought. Heading out to find open ground for a home");
                Order(v, _baseSpot, tick);
                return true;

            case BaseStep.Siting:
                if (v.InCombat) return false;
                if (SquadView.Flat(v.Centre, _baseSpot) > 120)
                {
                    if (tick - _baseSince > 6 * 60 * Second) { _baseSpot = v.Centre; }   // close enough: build here
                    else { if ((tick / Second) % 15 == 0) Order(v, _baseSpot, tick); return true; }
                }
                _basePos = v.Centre;
                var plans = _basePlan.Select(p => new PlannedBuilding(p.Record, _basePos + p.Offset, Quaternion.Identity)).ToList();
                _c.Enqueue(new PlaceBuildings(plans) { Tick = tick + 1 });
                string crew = _fate?.Crew ?? "The crew";
                _baseName = crew.EndsWith('s') ? $"{crew}' Camp" : $"{crew}'s Camp";
                _base = BaseStep.Building; _baseSince = tick; _baseOrder = 0;
                _log.Record("base_founded", $"Founded {_baseName}. Everyone starts building");
                Director.Cue(Shot.Vista, _basePos, $"Founding {_baseName}", seconds: 8, distance: 400);
                return true;

            case BaseStep.Building:
            {
                if (v.InCombat) return false;
                var sites = BaseSites(world);
                if (sites.Count == 0 && tick - _baseSince > 20 * Second) { Abandon("The outpost couldn't be laid out here"); return false; }
                var todo = sites.Where(s => !s.Complete).ToList();
                if (sites.Count > 0 && todo.Count == 0)
                {
                    _base = BaseStep.Home; _nextHome = tick + 20 * 60 * Second;
                    _log.Record("base_built", $"{_baseName} is built. Home at last");
                    Director.Cue(Shot.Vista, _basePos, $"{_baseName} stands", seconds: 10, distance: 450);
                    _travelSince = tick + 60 * Second;
                    return false;
                }
                if (tick - _baseSince > 30 * 60 * Second) { Abandon("Ran out of materials or patience on the outpost"); return false; }
                if (tick - _baseOrder > 20 * Second && todo.Count > 0)
                {
                    _baseOrder = tick;
                    var site = todo.OrderBy(s => s.Progress).First();
                    _c.Enqueue(new BuildOrder(v.Up.Select(m => m.Id).ToList(), site.Id) { Tick = tick + 1 });
                    if (v.Up.FirstOrDefault() is { } b) Director.Cue(Shot.Hero, b.Pos, "Building the outpost", b.Id, 10);
                }
                _doing = $"Building {_baseName} ({sites.Count - todo.Count} of {sites.Count} done)";
                return true;
            }

            case BaseStep.Home:
                // Now and then, between trips, the crew goes home to rest.
                if (tick < _nextHome || v.InCombat || _townName is not null) return false;
                _nextHome = tick + 25 * 60 * Second;
                if (SquadView.Flat(v.Centre, _basePos) < 400) return false;
                _townName = _baseName; _townPos = _basePos; _bestDist = SquadView.Flat(v.Centre, _basePos); _travelSince = tick;
                _log.Record("base_home", $"Heading home to {_baseName}");
                Order(v, _basePos, tick);
                return false;
        }
        return false;
    }

    void Abandon(string why)
    {
        _log.Record("base_failed", why);
        _base = BaseStep.None; _shop.MaterialsWanted = 0;
        _travelSince = 0;
    }

    // Picks the outpost from what this game's data lets a new faction build.
    bool PlanBase(World world)
    {
        var cs = world.SystemOf<ConstructionSystem>();
        if (cs is null) return false;
        var offered = world.Players.Factions[0].Research.Offered(false, true)
            .Select(r => (Record: r, Data: cs.Data(r))).Where(x => x.Data is not null).ToList();
        bool OnlyMaterials(BuildingBuildData d) => d.Materials.All(m => m.Item == BuildingBuildData.BuildingMaterialsItem);
        var shack = offered.Where(x => x.Data!.Category == "BUILDINGS" && OnlyMaterials(x.Data)).OrderBy(x => x.Data!.BuildMaterials).FirstOrDefault();
        if (shack.Record is null) return false;
        _basePlan.Clear();
        _basePlan.Add((shack.Record, Vector3.Zero));
        if (offered.FirstOrDefault(x => x.Data!.Name.Contains("Campfire", StringComparison.OrdinalIgnoreCase) && OnlyMaterials(x.Data)) is { Record: { } fire })
            _basePlan.Add((fire, new Vector3(90, 0, 10)));
        if (offered.FirstOrDefault(x => x.Data!.Category == "TECH" && OnlyMaterials(x.Data)) is { Record: { } bench })
            _basePlan.Add((bench, new Vector3(-90, 0, 0)));
        if (offered.FirstOrDefault(x => x.Data!.Category == "LIGHTS" && OnlyMaterials(x.Data)) is { Record: { } light })
        {
            _basePlan.Add((light, new Vector3(60, 0, 80)));
            _basePlan.Add((light, new Vector3(-60, 0, 80)));
        }
        _materialsNeeded = _basePlan.Sum(p => (int)Math.Ceiling(cs.Data(p.Record)!.Materials.Sum(m => m.Required)));
        return true;
    }

    // Open ground: 3000 to 6000 out from where it stands, as far from every town as it can find.
    Vector3? PickSpot(World world, SquadView v)
    {
        var towns = TownReport.Entries(world, _pop?.Data).ToList();
        Vector3? best = null; float bestScore = 0;
        for (int i = 0; i < 12; i++)
        {
            float a = i * MathF.PI / 6 + (_fate?.Roll() ?? 0) * 0.5f;
            foreach (float r in new[] { 3000f, 4500f, 6000f })
            {
                var p = v.Centre + new Vector3(MathF.Cos(a) * r, 0, MathF.Sin(a) * r);
                float near = towns.Count == 0 ? 99999 : towns.Min(t => SquadView.Flat(t.Position, p) - t.Radius);
                if (near > bestScore) { bestScore = near; best = p; }
            }
        }
        _spotScore = bestScore;
        return bestScore > 1000 ? best : null;
    }

    List<BuildSite> BaseSites(World world)
    {
        int us = world.Players.Factions[0].Index;
        return world.Buildings.All.Where(s => s.Owner == us && SquadView.Flat(s.Position, _basePos) < 300).ToList();
    }

    static int Carried(World world, SquadView v, string record)
    {
        int n = 0;
        foreach (var m in v.Members.Where(m => !m.Dead))
            if (world.Characters.TryResolveNext(m.Id, out int s) && world.Characters.Cold(s)?.Inventory is { } inv)
                n += Count(inv, record);
        return n;
    }

    // Backpacks hold their own inventory: count inside them too.
    static int Count(Meitou.Simulation.Items.Inventory inv, string record)
    {
        int n = 0;
        foreach (var i in inv.Items)
        {
            if (i.Record == record) n += i.Quantity;
            if (i.Contents is { } bag) n += Count(bag, record);
        }
        return n;
    }
}

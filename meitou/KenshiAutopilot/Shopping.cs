// Trading on arrival in a town: the nearest member walks up to the nearest
// trader, sells what the squad carries in its packs (loot, mostly; worn gear
// and weapons stay, and so do food and first aid), then buys food when it's
// short and a first aid kit when it has none. One trade action a second, so
// the window's view (published with the snapshot) keeps up.

using System.Numerics;
using Meitou.Modding;
using Meitou.Simulation;
using Meitou.Simulation.Items;
using Meitou.Simulation.Population;
using Meitou.Simulation.Trading;

namespace KenshiAutopilot;

sealed class Shopping(ModContext c, Chronicle log, PopulationSystem? pop)
{
    const int Second = 30;
    enum Step { Idle, Walking, Open }
    Step _step;
    CharacterId _customer, _trader;
    string _traderName = "";
    long _deadline, _earned, _spent;
    int _sold, _boughtFood, _boughtKits;
    readonly HashSet<string> _unsellable = new();

    public bool Wanted;
    public int MaterialsWanted;                                   // building materials to have on hand (the outpost)
    int _boughtMaterials, _matTries, _matInto, _matHad, _matStart = -1;                                           // set on arrival in a town

    public bool Busy => _step != Step.Idle;

    public bool Run(World world, SquadView v)
    {
        long tick = world.Tick;
        var trade = world.SystemOf<TradeSystem>();
        if (trade is null || pop is null) { Wanted = false; return false; }
        switch (_step)
        {
            case Step.Idle:
                if (!Wanted) return false;
                Wanted = false;
                return Start(world, v, trade, tick);
            case Step.Walking:
                if (trade.PublishTrade() is { } view && view.Trader == _trader) { _step = Step.Open; return true; }
                if (tick > _deadline) { Finish(tick, "couldn't reach the trader"); return false; }
                return true;
            default:
                if (trade.PublishTrade() is not { } open || open.Trader != _trader) { Finish(tick, null); return false; }
                if (tick > _deadline || !Deal(world, v, open, tick)) Finish(tick, null);
                return true;
        }
    }

    bool Start(World world, SquadView v, TradeSystem trade, long tick)
    {
        var table = world.Characters;
        var hot = table.Previous;
        var relations = pop!.Data.Relations;
        var faction = world.Players.Factions[0];
        (CharacterId Id, string Name, Vector3 Pos, float D) best = default;
        best.D = float.MaxValue;
        for (int s = 0; s < table.HighWater; s++)
        {
            if (!hot[s].Alive || table.Cold(s) is not { } cold || cold.IsPlayer) continue;
            if (cold.Medical is { Incapacitated: true } || cold.InCombat) continue;
            if (TradeSystem.ShopOf(world, cold) is null) continue;
            if (relations.Knows(cold.Faction) && relations.IsHostile(faction.Index, cold.Faction)) continue;
            float d = Vector3.Distance(hot[s].Position, v.Centre);
            if (d < 2500 && d < best.D) best = (table.IdOf(s), cold.Name, hot[s].Position, d);
        }
        if (best.D == float.MaxValue) return false;
        var customer = v.Up.OrderBy(m => Vector3.DistanceSquared(m.Pos, best.Pos)).FirstOrDefault();
        if (customer is null) return false;
        _customer = customer.Id; _trader = best.Id; _traderName = best.Name;
        _earned = _spent = 0; _sold = _boughtFood = _boughtKits = _boughtMaterials = _matTries = _matInto = 0; _matStart = -1;
        _deadline = tick + 60 * Second;
        _step = Step.Walking;
        c.Enqueue(new OpenTrade(_customer, _trader) { Tick = tick + 1 });
        Shown.Doing($"{customer.Name} goes to trade with {best.Name}");
        return true;
    }

    bool Deal(World world, SquadView v, TradeView view, long tick)
    {
        var items = pop!.Data.Items;
        // Sell: anything in a pack that isn't food or medicine.
        foreach (var (who, goods) in view.GoodsOf.Count > 0 ? view.GoodsOf : new Dictionary<CharacterId, IReadOnlyList<TradeItemView>> { [view.Customer] = view.Goods })
            foreach (var g in goods)
            {
                if (g.Section is not ("main" or "backpack_content") || g.UnitPrice <= 0) continue;
                if (g.Stolen && !view.BuysStolen) continue;
                if (_unsellable.Contains(g.Record) || _unsellable.Contains(g.Record + "#" + g.Index)) continue;
                if (g.Record == Meitou.Data.Gameplay.Construction.BuildingBuildData.BuildingMaterialsItem) continue;   // kept for the outpost
                var info = items.Info(g.Record);
                if (info is null || info.IsFood || info.Function is ItemInfo.FirstAidKitFunction or ItemInfo.SplintKitFunction) continue;
                if (g.Price > view.ShopMoney) { _unsellable.Add(g.Record); continue; }
                c.Enqueue(new SellItem(g.Token, g.Quantity) { From = who, Tick = tick + 1 });
                _unsellable.Add(g.Record + "#" + g.Index);                       // one try per stack per visit
                _sold++; _earned += g.Price;
                return true;
            }

        // Buy: food up to two rations a head, and one first aid kit.
        int heads = v.Members.Count(m => !m.Dead);
        int food = 0; bool kit = false;
        foreach (var goods in view.GoodsOf.Values.Append(view.Goods))
            foreach (var g in goods)
            {
                var info = items.Info(g.Record);
                if (info is null) continue;
                if (info.IsFood) food += g.Quantity;
                if (info.Function == ItemInfo.FirstAidKitFunction) kit = true;
            }
        long money = view.PlayerMoney;
        if (food < heads * 2 && _boughtFood < heads * 2)
        {
            var cheapest = view.Stock.Where(s => items.Info(s.Record)?.IsFood == true && s.UnitPrice <= money / 4)
                                     .OrderBy(s => s.UnitPrice).FirstOrDefault();
            if (cheapest is not null)
            {
                c.Enqueue(new BuyItem(cheapest.Token, 1) { Into = _customer, Tick = tick + 1 });
                _boughtFood++; _spent += cheapest.UnitPrice;
                return true;
            }
        }
        // Building materials for the outpost: bulky, so spread over whoever has room. Each
        // member near the trader is tried in turn; a buy that didn't land moves to the next.
        if (MaterialsWanted > 0 && _matTries < 8)
        {
            const string Mats = Meitou.Data.Gameplay.Construction.BuildingBuildData.BuildingMaterialsItem;
            int have = view.GoodsOf.Values.Sum(goods => goods.Where(g => g.Record == Mats).Sum(g => g.Quantity));
            if (_matTries > 0 && have <= _matHad) _matInto++;          // the last one didn't fit
            _matHad = have;
            if (_matStart < 0) _matStart = have;
            _boughtMaterials = have - _matStart;
            var mats = view.Stock.FirstOrDefault(s => s.Record == Mats && s.UnitPrice > 0);
            var into = view.GoodsOf.Keys.Skip(_matInto).FirstOrDefault();
            if (mats is not null && have < MaterialsWanted && !into.IsNone)
            {
                int qty = (int)Math.Min(Math.Min(MaterialsWanted - have, mats.Quantity), money * 2 / 3 / mats.UnitPrice);
                if (qty > 0)
                {
                    c.Enqueue(new BuyItem(mats.Token, qty) { Into = into, Tick = tick + 1 });
                    _matTries++; _spent += qty * mats.UnitPrice;
                    return true;
                }
            }
        }
        if (!kit && _boughtKits == 0)
        {
            var aid = view.Stock.Where(s => items.Info(s.Record)?.Function == ItemInfo.FirstAidKitFunction && s.UnitPrice <= money / 3)
                                .OrderBy(s => s.UnitPrice).FirstOrDefault();
            if (aid is not null)
            {
                c.Enqueue(new BuyItem(aid.Token, 1) { Into = _customer, Tick = tick + 1 });
                _boughtKits++; _spent += aid.UnitPrice;
                return true;
            }
        }
        return false;
    }

    void Finish(long tick, string? why)
    {
        if (_step == Step.Open) c.Enqueue(new CloseTrade { Tick = tick + 1 });
        if (_step != Step.Idle)
        {
            var parts = new List<string>();
            if (_sold > 0) parts.Add($"sold {_sold} lot{(_sold == 1 ? "" : "s")} for {_earned} cats");
            if (_boughtFood > 0) parts.Add($"bought {_boughtFood} food");
            if (_boughtKits > 0) parts.Add("bought a first aid kit");
            if (_boughtMaterials > 0) parts.Add($"bought {_boughtMaterials} building materials");
            if (parts.Count > 0) log.Record("trade", $"Traded with {_traderName}: {string.Join(", ", parts)}");
            else if (why is not null) log.Record("trade_fail", $"Wanted to trade with {_traderName} but {why}");
        }
        _step = Step.Idle;
        _unsellable.RemoveWhere(r => r.Contains('#'));
    }
}

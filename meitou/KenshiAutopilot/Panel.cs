// The autopilot on screen: a small HUD card (movable and scalable in Meitou's
// HUD Edit Mode) with what the squad is doing, an Engage button and the last
// few chronicle lines, plus a bigger window with Status, Jobs and Story tabs.

using System.Numerics;
using Meitou.Data.Ui;
using Meitou.Modding;

namespace KenshiAutopilot;

static class Panel
{
    const string WindowId = "autopilot";
    static int _tab;
    static readonly Vector4 Good = new(0.30f, 0.55f, 0.25f, 1), Bad = new(0.65f, 0.25f, 0.20f, 1), Dim = new(0.35f, 0.32f, 0.28f, 1);

    static bool _opened;

    public static void Register(ModContext c, Chronicle log)
    {
        // A pill above the Command Dock opens and closes the window; the
        // window opens by itself the first time the HUD is drawn. (A HUD dock
        // is not used: its callback isn't told where the player moved it.)
        c.MeitouUi.AddUtilityPill("autopilot", 50, (ctx, ui, r) =>
        {
            // Opened by the pill, not on its own: it sits in the middle of the screen, over the action.
            if (!_opened) { _opened = true; if (Environment.GetEnvironmentVariable("AUTOPILOT_TEST_PANEL") is { } tp) { if (tp == "0") c.Interface.CloseWindow(WindowId); else c.Interface.OpenWindow(WindowId); } }
            bool on = AutopilotMod.Engaged;
            if (ui.Button("pill", r, on ? "Autopilot ON" : "Autopilot", selected: on, tooltip: "Open the autopilot window (Ctrl+Shift+P turns it on and off)"))
            {
                if (c.Interface.IsWindowOpen(WindowId)) c.Interface.CloseWindow(WindowId); else c.Interface.OpenWindow(WindowId);
            }
        });
        // Meitou 0.39 keys panels by the bare id but OpenWindow looks them up
        // as "mod:<mod id>:<id>", so register under the name it looks for.
        c.MeitouUi.AddPanel($"mod:{c.Id}:{WindowId}", new MeitouPanelOptions("Autopilot", Width: 440, Height: 500), (ctx, ui, r) => DrawWindow(log, ui, r));
    }

    static void DrawWindow(Chronicle log, IMeitouCanvas ui, UiRect r)
    {
        bool on = AutopilotMod.Engaged;
        if (ui.Button("engage", new UiRect(r.X + 10, r.Y + 6, r.Width - 20, 26), on ? "Engaged (click to stop)" : "Engage", selected: on, tooltip: "Ctrl+Shift+P"))
            AutopilotMod.Toggle(log);
        string[] tabs = ["Status", "Jobs", "Story"];
        float tw = (r.Width - 20) / tabs.Length;
        for (int i = 0; i < tabs.Length; i++)
            if (ui.Button("tab" + i, new UiRect(r.X + 10 + i * tw, r.Y + 38, tw - 6, 24), tabs[i], selected: _tab == i)) _tab = i;
        var body = new UiRect(r.X + 10, r.Y + 70, r.Width - 20, r.Height - 78);
        if (_tab == 0) DrawStatus(log, ui, body);
        else if (_tab == 1) DrawJobs(ui, body);
        else DrawStory(log, ui, body);
    }

    static void DrawStatus(Chronicle log, IMeitouCanvas ui, UiRect r)
    {
        var (doing, squad, heading) = Shown.Get();
        float y = r.Y;
        ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Autopilot", AutopilotMod.Engaged ? "Engaged" : "Off", AutopilotMod.Engaged ? Good : Bad); y += 26;
        ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Doing", Fit(doing, 52)); y += 26;
        ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Squad", Fit(squad, 52)); y += 26;
        ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Heading for", heading.Length > 0 ? heading : "-"); y += 26;
        if (Jobs.Follow && Director.Showing.Length > 0) { ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Camera on", Fit(Director.Showing, 48)); y += 26; }
        if (Shown.Goal.Length > 0) { ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Goal", Shown.Goal); y += 26; }
        if (Shown.Stream.Length > 0) { ui.KeyValue(new UiRect(r.X, y, r.Width, 22), "Kenshi Bets", Shown.Stream); y += 26; }
        if (Shown.Fate.Length > 0) { ui.Text(Fit(Shown.Fate, 66), r.X, y, 11, Dim); y += 18; }
        y += 4;
        ui.Rule(r.X, y, r.Width, soft: true); y += 10;
        (string, string)[] tally =
        [
            ("Fights won", "fight_won"), ("Fights picked", "fight_picked"), ("Retreats", "retreat"),
            ("Patched up", "medic"), ("Played dead", "play_dead"), ("Towns reached", "arrived"), ("Trips to a trader", "trade"), ("Looted", "loot"), ("Recruited", "recruit"), ("Bounties", "bounty"), ("Towns taken", "town_taken"), ("Training sessions", "training"), ("Outposts built", "base_built"),
        ];
        float half = r.Width / 2;
        for (int i = 0; i < tally.Length; i++)
            ui.KeyValue(new UiRect(r.X + (i % 2) * half, y + (i / 2) * 24, half - 10, 22), tally[i].Item1, log.Count(tally[i].Item2).ToString());
        y += (tally.Length + 1) / 2 * 24 + 6;
        foreach (var line in log.Recent(Math.Max(0, (int)((r.Y + r.Height - y) / 15))))
        { ui.Text(Fit(line, 60), r.X, y, 10, Dim); y += 15; }
    }

    static void DrawJobs(IMeitouCanvas ui, UiRect r)
    {
        float y = r.Y, half = (r.Width - 6) / 2;
        if (ui.Button("goal", new UiRect(r.X, y, half, 26), "Goal: " + Jobs.Goals[Jobs.Goal].Name, tooltip: Jobs.Goals[Jobs.Goal].Tip + " (click to change)"))
            Jobs.Goal = (Jobs.Goal + 1) % Jobs.Goals.Length;
        if (ui.Button("targets", new UiRect(r.X + half + 6, y, half, 26), "Fights: " + Jobs.TargetKinds[Jobs.Targets].Name, tooltip: Jobs.TargetKinds[Jobs.Targets].Tip + " (click to change)"))
            Jobs.Targets = (Jobs.Targets + 1) % Jobs.TargetKinds.Length;
        y += 34;
        for (int i = 0; i < Jobs.All.Length; i++)
        {
            var (name, tip, get, set) = Jobs.All[i];
            bool now = get();
            var cell = new UiRect(r.X + (i % 2) * (half + 6), y + (i / 2) * 32, half, 28);
            if (ui.StanceToggle("job-" + name, cell, name, now, tooltip: tip)) set(!now);
        }
    }

    static void DrawStory(Chronicle log, IMeitouCanvas ui, UiRect r)
    {
        var lines = log.Recent(40);
        float h = lines.Count * 16 + 8;
        float scroll = ui.BeginScrollWell("story", r, h);
        float y = r.Y + 4 - scroll;
        for (int i = lines.Count - 1; i >= 0; i--) { ui.Text(Fit(lines[i], 70), r.X + 6, y, 11); y += 16; }
        ui.EndScrollWell();
    }

    static string Fit(string s, int n) => s.Length <= n ? s : s[..(n - 1)] + "…";
}

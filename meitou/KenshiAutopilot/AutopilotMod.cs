// Kenshi Autopilot for Meitou: the squad plays itself.
//
// A port of the RE_Kenshi plugin (src/Autopilot). One tick system looks at the
// player's lead squad every second and, in order of urgency:
//   retreat  - a fight going badly: everyone standing runs from the enemy
//   medic    - after a fight: the healthiest member patches up the worst
//   fight    - picks fights it can win with hostiles nearby
//   travel   - otherwise walks to a town it hasn't seen lately
// Everything it does goes in the chronicle (autopilot_chronicle.txt in the
// mod folder) and the log. Ctrl+Shift+P engages and disengages it.

using Meitou.Game.Host.Input;
using Meitou.Modding;
using Meitou.Simulation;
using Meitou.Simulation.Population;

namespace KenshiAutopilot;

public sealed class AutopilotMod : IMod
{
    internal static volatile bool Engaged = true;

    static volatile AutopilotSystem? s_current;

    internal static void Toggle(Chronicle log)
    {
        Engaged = !Engaged;
        log.Note(Engaged ? "Autopilot engaged" : "Autopilot disengaged");
    }

    public void Initialize(ModContext c)
    {
        var chronicle = new Chronicle(c);
        var stream = new StreamLink(c, chronicle);
        stream.StatsFrom(chronicle);
        if (stream.Active) { Jobs.Follow = true; c.AddFrame(_ => stream.Frame()); }   // a stream always wants the director
        c.AddSystem("autopilot", b => s_current = new AutopilotSystem(c, chronicle, b.Find<PopulationSystem>(), stream), SystemAnchor.End);
        c.AddFrame(f => { if (Engaged) { s_current?.Frame(f); if (Jobs.Follow) Director.Frame(f.Snapshot, f.Speed); } });
        if (Environment.GetEnvironmentVariable("AUTOPILOT_TEST_CAMERA") is not null)
        {
            double clock = 0, next = 5;
            c.AddFrame(f => { clock += f.Seconds; if (clock >= next) { next += 10; c.Log($"camera: {Director.Debug}"); } });
        }
        Panel.Register(c, chronicle);
        c.AddCameraModifier(new Director(c));
        c.AddKeyAction("follow", "Autopilot: director camera on / off", _ => Jobs.Follow = !Jobs.Follow, Binding.Of(Key.F).With(KeyModifiers.Ctrl | KeyModifiers.Shift));
        c.AddKeyAction("toggle", "Autopilot: engage / disengage", _ => Toggle(chronicle), Binding.Of(Key.P).With(KeyModifiers.Ctrl | KeyModifiers.Shift));
        c.Log("loaded; Ctrl+Shift+P engages and disengages");
    }
}

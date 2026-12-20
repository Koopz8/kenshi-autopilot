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
        c.AddSystem("autopilot", b => s_current = new AutopilotSystem(c, chronicle, b.Find<PopulationSystem>()), SystemAnchor.End);
        c.AddFrame(f => { if (Engaged) s_current?.Frame(f); });
        Panel.Register(c, chronicle);
        c.AddKeyAction("toggle", "Autopilot: engage / disengage", _ => Toggle(chronicle), Binding.Of(Key.P).With(KeyModifiers.Ctrl | KeyModifiers.Shift));
        c.Log("loaded; Ctrl+Shift+P engages and disengages");
    }
}

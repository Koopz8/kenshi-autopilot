// Follow camera: while the autopilot is engaged and the switch is on, the
// camera glides after the action: the squad, or the middle of a fight it's
// in. Zoom and rotation stay the player's; only where it looks is ours.
// Ctrl+Shift+F, or the Follow camera switch, turns it off and gives the
// camera back where the player left it.

using System.Numerics;
using Meitou.Modding;

namespace KenshiAutopilot;

sealed class FollowCamera : ICameraModifier
{
    static readonly object s_lock = new();
    static Vector3 s_star;
    static bool s_has;
    Vector3 _pos;
    bool _on;

    public static void Star(Vector3 at) { lock (s_lock) { s_star = at; s_has = true; } }

    public void ModifyCamera(ref CameraModifierContext context)
    {
        if (!AutopilotMod.Engaged || !Jobs.Follow || context.IsFreeCamera || context.IsCinemaActive) { _on = false; return; }
        Vector3 star; lock (s_lock) { if (!s_has) return; star = s_star; }
        var cam = context.Camera;
        if (!_on) { _pos = cam.Target; _on = true; }
        float k = 1f - MathF.Exp(-(float)context.DeltaTime * 1.5f);     // about two-thirds of the way each second
        if (Vector3.Distance(_pos, star) > 20000) _pos = star;           // across the map: cut, don't crawl
        else _pos = Vector3.Lerp(_pos, star, k);
        cam.Target = _pos;
    }
}

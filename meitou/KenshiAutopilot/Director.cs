// Director camera: the camera as a TV director would run it. The autopilot
// sends cues as things happen (a fight starts, someone goes down, a lock is
// being picked, a town comes into view) and the director picks the most
// important one still running: it glides to it, sets the zoom for the shot
// and, for the big moments, frames the picture between letterbox bars with a
// shallow depth of field. Between cues it follows the squad from a travel
// distance and slowly circles it. A wheel or a drag of the player's own
// steps it aside for a while; Ctrl+Shift+F or the switch turns it off.

using System.Numerics;
using Meitou.Modding;
using Meitou.Simulation;

namespace KenshiAutopilot;

enum Shot { Travel, Hero, Fight, BigFight, Down, Vista }

sealed class Director : ICameraModifier
{
    readonly record struct Take(Shot Kind, Vector3 At, CharacterId Who, float Distance, int Importance, double Until, string Why);

    static readonly object s_lock = new();
    static readonly Dictionary<CharacterId, Vector3> s_where = new();
    static Vector3 s_squad;
    static bool s_has;
    static readonly List<Take> s_cues = new();
    static double s_now;                       // real seconds, the camera's clock
    public static volatile string Showing = "";

    // The game names its look switches "Meitou: <label>" (SettingsMenu.SwitchKey).
    const string LetterboxKey = "Meitou: Letterbox", DofKey = "Meitou: Depth of field";
    readonly ModContext _c;
    Vector3 _pos;
    float _dist, _yawDrift, _pitch;
    bool _on, _dramatic;
    float _rigDist, _rigYaw, _rigPitch, _yawOffset;
    public static volatile string Debug = "";
    string _lb = "";
    double _playerUntil;

    public Director(ModContext c) => _c = c;

    // From the sim: where everyone is now, and the squad's middle.
    public static void Positions(SquadView v)
    {
        lock (s_lock)
        {
            s_where.Clear();
            foreach (var m in v.Members) s_where[m.Id] = m.Pos;
            foreach (var f in v.Foes) s_where[f.Id] = f.Pos;
            s_members.Clear();
            s_members.AddRange(v.Members.Where(m => !m.Dead).Select(m => m.Id));
            if (s_members.Count > 0) { s_squad = Cluster(v.Members.Where(m => !m.Dead).Select(m => m.Pos).ToList()); s_has = true; }
        }
    }

    // Every frame, from the latest snapshot: the positions the sim reads only once a
    // second, so the camera keeps up with someone running.
    static volatile float s_speed = 1;

    public static void Frame(WorldSnapshot snapshot, double speed)
    {
        s_speed = (float)Math.Clamp(speed, 1, 10);   // at 5x the crew moves 5x as far each frame
        lock (s_lock)
        {
            if (s_where.Count == 0) return;
            s_pts.Clear();
            foreach (var c in snapshot.Characters)
            {
                if (!s_where.ContainsKey(c.Id)) continue;
                s_where[c.Id] = c.Position;
                if (s_members.Contains(c.Id)) s_pts.Add(c.Position);
            }
            if (s_pts.Count > 0) s_squad = Cluster(s_pts);
        }
    }
    static readonly List<CharacterId> s_members = new();
    static readonly List<Vector3> s_pts = new();

    // The middle of the biggest group: a pack animal or a straggler far off
    // would otherwise put the camera on empty ground between them.
    static Vector3 Cluster(List<Vector3> pts)
    {
        const float R = 400;
        Vector3 best = pts[0]; int bestN = 0;
        foreach (var p in pts)
        {
            int n = pts.Count(q => Vector3.Distance(p, q) < R);
            if (n > bestN) { bestN = n; best = p; }
        }
        Vector3 sum = Vector3.Zero; int k = 0;
        foreach (var q in pts) if (Vector3.Distance(best, q) < R) { sum += q; k++; }
        return sum / k;
    }

    public static void Cue(Shot kind, Vector3 at, string why, CharacterId who = default, float seconds = 6, float distance = 0)
    {
        int importance = kind switch { Shot.Down => 5, Shot.BigFight => 4, Shot.Vista => 3, Shot.Fight => 2, Shot.Hero => 1, _ => 0 };
        if (distance <= 0) distance = kind switch { Shot.Down => 55, Shot.Hero => 75, Shot.Fight => 110, Shot.BigFight => 200, Shot.Vista => 900, _ => 170 };
        lock (s_lock)
        {
            s_cues.RemoveAll(c => c.Kind == kind && c.Who == who && (who != default || kind is Shot.Fight or Shot.BigFight));
            s_cues.Add(new Take(kind, at, who, distance, importance, s_now + seconds, why));
        }
    }

    public void ModifyCamera(ref CameraModifierContext context)
    {
        lock (s_lock) s_now += context.DeltaTime;
        var cam = context.Camera;
        if (!AutopilotMod.Engaged || !Jobs.Follow || context.IsFreeCamera || context.IsCinemaActive || context.IsPhotoModeActive)
        {
            if (_on) Leave();
            return;
        }
        Take? cue = null; Vector3 squad; bool has;
        lock (s_lock)
        {
            s_cues.RemoveAll(c => c.Until < s_now);
            foreach (var c in s_cues)
                if (cue is null || c.Importance > cue.Value.Importance || (c.Importance == cue.Value.Importance && c.Until > cue.Value.Until)) cue = c;
            squad = s_squad; has = s_has;
            if (cue is { Who: var w } q && w != default && s_where.TryGetValue(w, out var p)) cue = q with { At = p };
        }
        if (!has && cue is null) return;
        float dt = (float)context.DeltaTime;
        // The camera arrives each frame as the rig placed it; what we change is for the
        // picture only. The rig's own zoom or angle moving means the player did it: let
        // them have the zoom for a while.
        if (!_on) { _pos = cam.Target; _dist = cam.Distance; _pitch = cam.Pitch; _on = true; _rigDist = cam.Distance; _rigYaw = cam.Yaw; _rigPitch = cam.Pitch; }
        if (MathF.Abs(cam.Distance - _rigDist) > 1f || MathF.Abs(cam.Pitch - _rigPitch) > 0.001f || MathF.Abs(cam.Yaw - _rigYaw) > 0.001f)
        {
            _playerUntil = s_now + 8; _yawOffset = 0;
        }
        _rigDist = cam.Distance; _rigYaw = cam.Yaw; _rigPitch = cam.Pitch;
        bool director = s_now >= _playerUntil;

        var shot = cue ?? new Take(Shot.Travel, squad, default, 170, 0, 0, "");
        Showing = director ? shot.Why : "";
        float glide = (shot.Kind is Shot.Down or Shot.Hero ? 4f : shot.Kind is Shot.Travel ? 3.5f : 2f) * s_speed;
        float k = 1f - MathF.Exp(-dt * glide);
        if (Vector3.Distance(_pos, shot.At) > 15000) _pos = shot.At; else _pos = Vector3.Lerp(_pos, shot.At, k);
        cam.Target = _pos + new Vector3(0, shot.Kind is Shot.Down or Shot.Hero ? 6 : 0, 0);   // chest height for close-ups
        if (director)
        {
            _dist += (shot.Distance - _dist) * (1f - MathF.Exp(-dt * 1.2f));
            cam.Distance = _dist;
            // A slow circle while travelling; still for the action.
            _yawDrift = shot.Kind == Shot.Travel ? 0.04f : shot.Kind == Shot.Vista ? 0.08f : 0f;
            _yawOffset += _yawDrift * dt;
            // Lower and closer for the action; the travel shot keeps the player's angle.
            // Looking down a little: low angles put walls and hills between the eye and the subject.
            float pitch = shot.Kind switch { Shot.Down => 0.5f, Shot.Hero => 0.5f, Shot.Fight or Shot.BigFight => 0.55f, Shot.Vista => 0.4f, _ => MathF.Max(_rigPitch, 0.7f) };   // travel looks down enough that dunes don't hide the crew
            _pitch += (pitch - _pitch) * (1f - MathF.Exp(-dt * 1.2f));
            cam.Pitch = _pitch;
            cam.Yaw = _rigYaw + _yawOffset;
        }
        else { _dist = cam.Distance; _pitch = cam.Pitch; }
        Debug = $"{shot.Kind} at {shot.At.X:0},{shot.At.Y:0},{shot.At.Z:0} cam {cam.Target.X:0},{cam.Target.Y:0},{cam.Target.Z:0} d{cam.Distance:0} director={director} dramatic={_dramatic} overrides={_lb}";

        bool dramatic = director && shot.Kind is Shot.Down or Shot.BigFight or Shot.Vista;
        if (dramatic)
        {
            context.CinematicView = true;
            context.FocusDistance = _dist;
            context.Aperture = shot.Kind == Shot.Vista ? 5.6f : 2.8f;
        }
        if (dramatic != _dramatic)
        {
            _dramatic = dramatic;
            if (dramatic) { _lb = _c.Graphics.Override(LetterboxKey, 1) + "/" + _c.Graphics.Override(DofKey, 1); }
            else { _c.Graphics.Release(LetterboxKey); _c.Graphics.Release(DofKey); context.FocusDistance = null; context.Aperture = null; }
        }
    }

    void Leave()
    {
        _on = false; Showing = "";
        if (_dramatic) { _dramatic = false; _c.Graphics.Release(LetterboxKey); _c.Graphics.Release(DofKey); }
    }
}

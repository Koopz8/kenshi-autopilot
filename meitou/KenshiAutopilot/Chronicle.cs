// The squad's story: one line per thing that happened, stamped with the
// in-game day and hour, written to autopilot_chronicle.txt in the mod folder
// and to the game log. Repeats within a minute fold into one line.

using Meitou.Modding;

namespace KenshiAutopilot;

sealed class Chronicle
{
    readonly ModContext _c;
    readonly string _file;
    readonly object _lock = new();
    string _last = "";
    int _repeat;
    DateTime _lastAt;
    public double Hours;                  // set by the system each tick
    public readonly Dictionary<string, int> Counts = new();
    readonly List<string> _recent = new();

    public List<string> Recent(int n) { lock (_lock) return _recent.Skip(Math.Max(0, _recent.Count - n)).ToList(); }
    public int Count(string kind) { lock (_lock) return Counts.GetValueOrDefault(kind); }

    public Chronicle(ModContext c)
    {
        _c = c;
        _file = Path.Combine(c.Folder, "autopilot_chronicle.txt");
    }

    public string Stamp()
    {
        // GameHours counts from midnight before day 1 began, as the HUD clock does.
        int day = Math.Max(1, (int)(Hours / 24)), minutes = (int)(Hours % 24 * 60);
        return $"Day {day}, {minutes / 60:00}:{minutes % 60:00}";
    }

    public event Action<string, string>? Recorded;

    public void Record(string kind, string text)
    {
        try { Recorded?.Invoke(kind, text); } catch (Exception) { }
        lock (_lock)
        {
            Counts[kind] = Counts.GetValueOrDefault(kind) + 1;
            var now = DateTime.UtcNow;
            if (text == _last && now - _lastAt < TimeSpan.FromMinutes(1)) { _repeat++; _lastAt = now; return; }
            if (_repeat > 0) Write($"  (x{_repeat + 1})");
            _last = text; _repeat = 0; _lastAt = now;
            Write($"{Stamp()} - {text}");
            _recent.Add($"{Stamp()}  {text}");
            if (_recent.Count > 40) _recent.RemoveAt(0);
        }
    }

    public void Note(string text) => Record("note", text);

    void Write(string line)
    {
        _c.Log(line);
        try { File.AppendAllText(_file, line + Environment.NewLine); } catch (IOException) { }
    }
}

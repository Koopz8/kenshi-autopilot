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

    public Chronicle(ModContext c)
    {
        _c = c;
        _file = Path.Combine(c.Folder, "autopilot_chronicle.txt");
    }

    public string Stamp()
    {
        int day = (int)(Hours / 24) + 1, hour = (int)(Hours % 24);
        return $"Day {day}, {hour:00}:00";
    }

    public void Record(string kind, string text)
    {
        lock (_lock)
        {
            Counts[kind] = Counts.GetValueOrDefault(kind) + 1;
            var now = DateTime.UtcNow;
            if (text == _last && now - _lastAt < TimeSpan.FromMinutes(1)) { _repeat++; _lastAt = now; return; }
            if (_repeat > 0) Write($"  (x{_repeat + 1})");
            _last = text; _repeat = 0; _lastAt = now;
            Write($"{Stamp()} - {text}");
        }
    }

    public void Note(string text) => Record("note", text);

    void Write(string line)
    {
        _c.Log(line);
        try { File.AppendAllText(_file, line + Environment.NewLine); } catch (IOException) { }
    }
}

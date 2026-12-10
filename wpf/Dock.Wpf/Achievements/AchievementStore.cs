// Reads a game's achievements the way the ReX runtime leaves them, for any recomp:
//
//   <dir>\<title id>.list.json   written by the game at every start: the list, with icons\*.png
//   <dir>\<title id>.toml        the unlocks: one [unlocked.<id>] table with a filetime each
//
// <dir> is the game's user data folder + "achievements" (for 3on3NHL,
// Documents\nhl3on3\achievements). Nothing here knows about any one game.

using System.Globalization;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace DockUi;

public sealed class AchievementEntry
{
    public uint Id { get; init; }
    public string Name { get; init; } = "";
    /// <summary>What it is for, as shown once earned.</summary>
    public string Description { get; init; } = "";
    /// <summary>As shown while locked (may be empty for secret ones).</summary>
    public string LockedDescription { get; init; } = "";
    public int Gamerscore { get; init; }
    public ImageSource? Icon { get; init; }
    /// <summary>Null while locked; DateTime.MinValue when unlocked at an unknown time.</summary>
    public DateTime? UnlockedAt { get; init; }

    public bool Unlocked => UnlockedAt != null;

    /// <summary>The text to show: the locked wording until earned, like the in-game panel.</summary>
    public string Text
    {
        get
        {
            string text = Unlocked ? Description : LockedDescription;
            if (string.IsNullOrWhiteSpace(text)) text = Unlocked ? LockedDescription : Description;
            return string.IsNullOrWhiteSpace(text) ? "Secret" : text;
        }
    }

    /// <summary>"Dec 9, 2026", or empty while locked or when the day is unknown.</summary>
    public string Day => UnlockedAt is { } at && at != DateTime.MinValue
        ? at.ToString("MMM d, yyyy", CultureInfo.InvariantCulture) : "";
}

public sealed record AchievementSummary(
    IReadOnlyList<AchievementEntry> Entries, int Earned, int Total, int EarnedPoints, int TotalPoints)
{
    public double Fraction => Total == 0 ? 0 : (double)Earned / Total;
}

public static partial class AchievementStore
{
    /// <summary>The list in the game's order with its unlocks, or null until the game has
    /// written its list (it does at every start).</summary>
    public static AchievementSummary? Load(string dir, string titleId)
    {
        ListFile? list;
        try
        {
            string path = Path.Combine(dir, $"{titleId}.list.json");
            if (!File.Exists(path)) return null;
            list = JsonSerializer.Deserialize<ListFile>(File.ReadAllText(path));
        }
        catch (Exception ex) when (ex is IOException or JsonException or UnauthorizedAccessException)
        {
            return null;
        }
        if (list?.Achievements is not { Count: > 0 } items) return null;

        var unlocked = LoadUnlocks(Path.Combine(dir, $"{titleId}.toml"));
        var entries = items.Select(a => new AchievementEntry
        {
            Id = a.Id,
            Name = a.Name,
            Description = a.Description,
            LockedDescription = a.LockedDescription,
            Gamerscore = a.Gamerscore,
            Icon = LoadIcon(dir, a.Icon),
            UnlockedAt = unlocked.TryGetValue(a.Id, out var at) ? at : null,
        }).ToList();
        return new AchievementSummary(entries, entries.Count(e => e.Unlocked), entries.Count,
            entries.Where(e => e.Unlocked).Sum(e => e.Gamerscore), entries.Sum(e => e.Gamerscore));
    }

    sealed class ListFile
    {
        [JsonPropertyName("achievements")] public List<Item>? Achievements { get; set; }

        public sealed class Item
        {
            [JsonPropertyName("id")] public uint Id { get; set; }
            [JsonPropertyName("name")] public string Name { get; set; } = "";
            [JsonPropertyName("description")] public string Description { get; set; } = "";
            [JsonPropertyName("locked_description")] public string LockedDescription { get; set; } = "";
            [JsonPropertyName("gamerscore")] public int Gamerscore { get; set; }
            [JsonPropertyName("icon")] public string Icon { get; set; } = "";
        }
    }

    [GeneratedRegex(@"^\s*\[unlocked\.(\d+)\]\s*$")]
    private static partial Regex TableLine();

    [GeneratedRegex(@"^\s*filetime\s*=\s*(\d+)\s*$")]
    private static partial Regex FiletimeLine();

    static Dictionary<uint, DateTime> LoadUnlocks(string path)
    {
        var result = new Dictionary<uint, DateTime>();
        try
        {
            if (!File.Exists(path)) return result;
            uint? current = null;
            foreach (string line in File.ReadAllLines(path))
            {
                if (TableLine().Match(line) is { Success: true } table &&
                    uint.TryParse(table.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture, out uint id))
                {
                    current = id;
                    result[id] = DateTime.MinValue;
                }
                else if (current is { } cur && FiletimeLine().Match(line) is { Success: true } time &&
                         long.TryParse(time.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture, out long ft))
                {
                    try { result[cur] = DateTime.FromFileTimeUtc(ft).ToLocalTime(); }
                    catch (ArgumentOutOfRangeException) { }
                }
                else if (line.TrimStart().StartsWith('['))
                {
                    current = null;
                }
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        return result;
    }

    static ImageSource? LoadIcon(string dir, string relative)
    {
        if (string.IsNullOrEmpty(relative)) return null;
        string path = Path.Combine(dir, relative.Replace('/', Path.DirectorySeparatorChar));
        if (!File.Exists(path)) return null;
        try
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;  // don't keep the file open
            image.UriSource = new Uri(Path.GetFullPath(path));
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception ex) when (ex is IOException or NotSupportedException or UnauthorizedAccessException)
        {
            return null;
        }
    }
}

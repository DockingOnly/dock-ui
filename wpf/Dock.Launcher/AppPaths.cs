using System.Text.Json;

namespace DockUi.Launcher;

/// <summary>Where the launcher keeps things. Everything the player keeps lives next to the
/// launcher; the temporary build tree lives in %LOCALAPPDATA% so long or odd release folder
/// paths never reach the compiler. A game's own paths (its mods, its user data) stay in the
/// game's launcher.</summary>
public static class AppPaths
{
    public static readonly string BaseDir = AppContext.BaseDirectory.TrimEnd('\\', '/');

    static GameProfile Game => GameProfile.Current;

    public static string GameDir => Path.Combine(BaseDir, "game");
    public static string GameExe => Path.Combine(BaseDir, Game.ExeName);
    public static string GameSettings => Path.Combine(BaseDir, Game.Id + ".toml");
    public static string BuildInfoFile => Path.Combine(BaseDir, Game.Id + ".build.json");
    public static string LauncherSettingsFile => Path.Combine(BaseDir, "launcher.json");
    public static string LogsDir => Path.Combine(BaseDir, "logs");
    public static string BuildLog => Path.Combine(LogsDir, "build.log");
    public static string ReportsDir => Path.Combine(BaseDir, "reports");

    /// <summary>The buildkit the release ships next to the launcher, or the folder
    /// &lt;EnvPrefix&gt;_BUILDKIT names.</summary>
    public static string KitDir => Environment.GetEnvironmentVariable(Game.EnvPrefixOrDefault + "_BUILDKIT") is { Length: > 0 } dir
        ? dir : Path.Combine(BaseDir, "buildkit");
    public static string KitSource => Path.Combine(KitDir, "source");
    public static string KitSdk => Path.Combine(KitDir, "sdk");

    /// <summary>RecompLauncher's data folder for this game ({data}, set while it runs us), where
    /// everything we write outside the game's folder has to go.</summary>
    public static string? RecompLauncherData =>
        Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA") is { Length: > 0 } dir ? dir : null;

    /// <summary>The temporary build tree, removed after a successful build. Under RecompLauncher
    /// it goes in {data}/cache, which its backups leave out.</summary>
    public static string WorkDir => RecompLauncherData is { } data
        ? Path.Combine(data, "cache", "build")
        : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), Game.Id, "build");

    public static bool GameUnpacked => File.Exists(Path.Combine(GameDir, "default.xex"));
    public static bool GameBuilt => File.Exists(GameExe);

    /// <summary>True when the launcher can write next to itself (not in Program Files, say).</summary>
    public static bool BaseDirWritable()
    {
        try
        {
            string probe = Path.Combine(BaseDir, ".write-test");
            File.WriteAllText(probe, "");
            File.Delete(probe);
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return false; }
    }
}

public static class Json
{
    public static readonly JsonSerializerOptions Options = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };

    public static T? Load<T>(string path) where T : class
    {
        try { return File.Exists(path) ? JsonSerializer.Deserialize<T>(File.ReadAllText(path), Options) : null; }
        catch (Exception ex) when (ex is IOException or JsonException or UnauthorizedAccessException) { return null; }
    }

    public static void Save<T>(string path, T value) => File.WriteAllText(path, JsonSerializer.Serialize(value, Options));
}

/// <summary>Reads and writes single keys in the game's .toml, line by line, so the player's
/// comments and other settings stay as they are. A key of a table is named dotted
/// ("title.game_root") and is found however the file writes it: at the top level as
/// "title.game_root = ...", or as "game_root = ..." under [title] (the SDK 0.13 games save their
/// settings that way, as tables).</summary>
public static class GameConfig
{
    /// <summary>The file the calls without a path read and write: the game's .toml.</summary>
    static string DefaultPath => AppPaths.GameSettings;

    /// <summary>A key as TOML reads it: "a.b" for "a . b". Null for a key this doesn't read
    /// (quoted parts), which then never matches.</summary>
    static string? Normalize(string text)
    {
        string[] parts = text.Split('.');
        for (int i = 0; i < parts.Length; i++)
        {
            parts[i] = parts[i].Trim();
            if (parts[i].Length == 0 || !parts[i].All(c => char.IsAsciiLetterOrDigit(c) || c == '_' || c == '-')) return null;
        }
        return string.Join('.', parts);
    }

    /// <summary>The line's table header: true for "[a.b]" (name "a.b") and for "[[a]]" (name
    /// null: a key there is in an array, which these calls don't touch).</summary>
    static bool IsHeader(string line, out string? name)
    {
        name = null;
        string t = line.Trim();
        if (!t.StartsWith('[')) return false;
        if (t.StartsWith("[[", StringComparison.Ordinal)) return true;
        int end = t.IndexOf(']');
        if (end > 0) name = Normalize(t[1..end]);
        return true;
    }

    /// <summary>For each line, the table it's in: "" at the top level, null in an array of
    /// tables or under a header this doesn't read.</summary>
    static string?[] Tables(List<string> lines)
    {
        var tables = new string?[lines.Count];
        string? table = "";
        for (int i = 0; i < lines.Count; i++)
        {
            if (IsHeader(lines[i], out string? name)) table = name;
            tables[i] = table;
        }
        return tables;
    }

    /// <summary>The key the line sets, as it's written there ("b.c" in "  b . c = 1"); null for a
    /// comment, a header, a blank line or a key this doesn't read.</summary>
    static string? KeyOf(string line)
    {
        string t = line.TrimStart();
        if (t.Length == 0 || t[0] == '#' || t[0] == '[') return null;
        int eq = t.IndexOf('=');
        return eq > 0 ? Normalize(t[..eq]) : null;
    }

    /// <summary>The full key line i sets ("title.game_root" for "game_root = ..." under
    /// [title]), or null.</summary>
    static string? FullKey(List<string> lines, string?[] tables, int i) =>
        tables[i] is { } table && KeyOf(lines[i]) is { } key ? (table.Length == 0 ? key : table + "." + key) : null;

    /// <summary>The value of key (quotes removed, a double-quoted string's escapes read), or null
    /// when it isn't set. Like the game, the last line wins if a key is given twice.</summary>
    public static string? Get(string key) => Get(DefaultPath, key);

    public static string? Get(string path, string key)
    {
        if (!File.Exists(path)) return null;
        var lines = File.ReadAllLines(path).ToList();
        string?[] tables = Tables(lines);
        string? value = null;
        for (int i = 0; i < lines.Count; i++)
        {
            if (FullKey(lines, tables, i) != key) continue;
            value = ValueOf(lines[i][(lines[i].IndexOf('=') + 1)..]);
        }
        return value;
    }

    /// <summary>A value as the game reads it: a string without its quotes (and a basic string's
    /// escapes read), anything else up to a comment.</summary>
    static string ValueOf(string text)
    {
        string v = text.Trim();
        if (v.StartsWith('\''))
        {
            int end = v.IndexOf('\'', 1);
            return end > 0 ? v[1..end] : v[1..];
        }
        if (v.StartsWith('"'))
        {
            var sb = new System.Text.StringBuilder();
            for (int i = 1; i < v.Length; i++)
            {
                char c = v[i];
                if (c == '"') break;
                if (c == '\\' && i + 1 < v.Length)
                {
                    char e = v[++i];
                    switch (e)
                    {
                        case 'n': sb.Append('\n'); break;
                        case 't': sb.Append('\t'); break;
                        case 'r': sb.Append('\r'); break;
                        case 'u' when i + 4 < v.Length && int.TryParse(v.AsSpan(i + 1, 4), System.Globalization.NumberStyles.HexNumber, null, out int u):
                            sb.Append((char)u);
                            i += 4;
                            break;
                        default: sb.Append(e); break;  // \\ and \" (and anything else as itself)
                    }
                    continue;
                }
                sb.Append(c);
            }
            return sb.ToString();
        }
        int hash = v.IndexOf('#');
        return (hash >= 0 ? v[..hash] : v).Trim();
    }

    /// <summary>Sets key = tomlValue (already quoted if it is a string). Where the key is set
    /// already, that line is replaced (in its table, as the file writes it) and any repeat
    /// dropped. A new key goes at the end of the deepest table the file has for it ("[title]"
    /// for "title.game_root", as "game_root = ..."), or at the top level above the first [table]
    /// (at the end it would be that table's), dotted, as Dock UI's WriteTomlLine does. Either way
    /// the file stays TOML the game reads: a dotted top-level key next to a [table] header of the
    /// same name is one table defined twice, which toml++ refuses.</summary>
    public static void Set(string key, string tomlValue) => Set(DefaultPath, key, tomlValue);

    public static void Set(string path, string key, string tomlValue)
    {
        string text = File.Exists(path) ? File.ReadAllText(path) : "";
        // Split on '\n' alone, so each line keeps its own ending ("\r" too): a file edited by
        // hand and by the game can mix them. New lines take the file's usual one.
        string cr = text.Contains("\r\n") ? "\r" : "";
        var lines = text.Length == 0 ? new List<string>() : text.Split('\n').ToList();
        if (lines.Count > 0 && lines[^1].Length == 0) lines.RemoveAt(lines.Count - 1);
        string?[] tables = Tables(lines);
        bool done = false;
        for (int i = 0; i < lines.Count; i++)
        {
            if (FullKey(lines, tables, i) != key) continue;
            if (done)
            {
                lines.RemoveAt(i);
                tables = Tables(lines);
                i--;
                continue;
            }
            string line = lines[i];
            string indent = line[..(line.Length - line.TrimStart().Length)];
            string written = line.TrimStart()[..line.TrimStart().IndexOf('=')].TrimEnd();
            lines[i] = $"{indent}{written} = {tomlValue}" + (line.EndsWith('\r') ? "\r" : "");
            done = true;
        }
        if (!done) Insert(lines, tables, key, tomlValue, cr);
        if (lines.Count > 0 && !lines[^1].EndsWith('\r')) lines[^1] += cr;  // the last line ends like the rest
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, string.Join('\n', lines) + "\n");
        Replace(tmp, path);
    }

    static void Insert(List<string> lines, string?[] tables, string key, string tomlValue, string cr)
    {
        // The deepest table header that holds the key: [gpu.xenos], else [gpu], for
        // "gpu.xenos.present_letterbox".
        int header = -1;
        string table = "";
        for (int i = 0; i < lines.Count; i++)
        {
            if (!IsHeader(lines[i], out string? name) || name == null) continue;
            if (key.StartsWith(name + ".", StringComparison.Ordinal) && name.Length > table.Length)
            {
                header = i;
                table = name;
            }
        }
        if (header >= 0)
        {
            // After the table's last line that isn't blank, with the indentation of its keys.
            int end = header + 1;
            while (end < lines.Count && !IsHeader(lines[end], out _)) end++;
            while (end > header + 1 && lines[end - 1].Trim().Length == 0) end--;
            string indent = lines[header][..(lines[header].Length - lines[header].TrimStart().Length)];
            for (int i = end - 1; i > header; i--)
            {
                if (KeyOf(lines[i]) == null) continue;
                indent = lines[i][..(lines[i].Length - lines[i].TrimStart().Length)];
                break;
            }
            lines.Insert(end, $"{indent}{key[(table.Length + 1)..]} = {tomlValue}{cr}");
            return;
        }
        int at = lines.FindIndex(l => IsHeader(l, out _));
        if (at < 0) at = lines.Count;
        while (at > 0 && lines[at - 1].Trim().Length == 0) at--;  // above the blank lines too
        lines.Insert(at, $"{key} = {tomlValue}{cr}");
    }

    /// <summary>Removes every line that sets key (at the top level or in its table), so the game
    /// uses its default. Every other line stays byte for byte, line endings included.</summary>
    public static void Remove(string key) => Remove(DefaultPath, key);

    public static void Remove(string path, string key)
    {
        if (!File.Exists(path)) return;
        // Split on '\n' alone: a removed line takes its own ending ("\r" too) with it.
        var lines = File.ReadAllText(path).Split('\n').ToList();
        string?[] tables = Tables(lines);
        var keep = new List<string>(lines.Count);
        for (int i = 0; i < lines.Count; i++)
        {
            if (FullKey(lines, tables, i) != key) keep.Add(lines[i]);
        }
        if (keep.Count == lines.Count) return;
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, string.Join('\n', keep));
        Replace(tmp, path);
    }

    /// <summary>Puts the new file in place. Anything reading the file at that moment (the game,
    /// a virus scanner) makes the move fail, so it tries again for about a second.</summary>
    static void Replace(string tmp, string path)
    {
        for (int attempt = 1; ; attempt++)
        {
            try
            {
                File.Move(tmp, path, overwrite: true);
                return;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException && attempt < 20)
            {
                Thread.Sleep(50);
            }
        }
    }
}

/// <summary>buildkit/kit.json: identifies the sources and SDK the release ships.</summary>
public sealed class KitInfo
{
    public string Version { get; set; } = "";
    public static KitInfo? Load()
    {
        if (!Directory.Exists(AppPaths.KitSource) || !Directory.Exists(AppPaths.KitSdk)) return null;
        return Json.Load<KitInfo>(Path.Combine(AppPaths.KitDir, "kit.json")) ?? new KitInfo { Version = "dev" };
    }
}

/// <summary>&lt;Id&gt;.build.json, written next to the game after a successful build.</summary>
public sealed class BuildInfo
{
    public string KitVersion { get; set; } = "";
    public string XexSha256 { get; set; } = "";
    public string Toolchain { get; set; } = "";
    public DateTime BuiltAt { get; set; }
    public static BuildInfo? Load() => Json.Load<BuildInfo>(AppPaths.BuildInfoFile);
}

/// <summary>launcher.json: the launcher's own settings.</summary>
public sealed class LauncherSettings
{
    public bool CloseOnPlay { get; set; } = true;
    /// <summary>Ask GitHub for new releases (at most twice a day).</summary>
    public bool CheckForUpdates { get; set; } = true;
    public DateTime LastUpdateCheck { get; set; }
    public string? LatestTag { get; set; }
    public string? LatestUrl { get; set; }
    /// <summary>The newest crash dump the launcher has already pointed out.</summary>
    public DateTime LastCrashSeen { get; set; }
    public static LauncherSettings Load() => Json.Load<LauncherSettings>(AppPaths.LauncherSettingsFile) ?? new();
    public void Save()
    {
        try { Json.Save(AppPaths.LauncherSettingsFile, this); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}

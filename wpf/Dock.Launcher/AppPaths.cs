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

/// <summary>Reads and writes single top-level keys in the game's .toml, line by line, so the
/// player's comments and other settings stay as they are (the game edits it the same way).</summary>
public static class GameConfig
{
    /// <summary>The file the calls without a path read and write: the game's .toml.</summary>
    static string DefaultPath => AppPaths.GameSettings;

    static bool IsKey(string line, string key)
    {
        string t = line.TrimStart();
        if (!t.StartsWith(key, StringComparison.Ordinal)) return false;
        string rest = t[key.Length..].TrimStart();
        return rest.StartsWith('=');
    }

    /// <summary>The value of key (quotes removed), or null when it isn't set. Like the game,
    /// the last line wins if a key is given twice.</summary>
    public static string? Get(string key) => Get(DefaultPath, key);

    public static string? Get(string path, string key)
    {
        if (!File.Exists(path)) return null;
        string? value = null;
        foreach (string line in File.ReadAllLines(path))
        {
            if (!IsKey(line, key)) continue;
            string v = line[(line.IndexOf('=') + 1)..];
            int hash = v.IndexOf('#');
            if (hash >= 0 && !v[..hash].Contains('"')) v = v[..hash];
            value = v.Trim().Trim('"');
        }
        return value;
    }

    /// <summary>Sets key = tomlValue (already quoted if it is a string): replaces the first
    /// line that sets it and drops any repeats, or adds it at the top level, above the first
    /// [table] (at the end it would be that table's), as the game's own writer does (Dock UI's
    /// WriteTomlLine). A key of a table goes in dotted: "title.game_root".</summary>
    public static void Set(string key, string tomlValue) => Set(DefaultPath, key, tomlValue);

    public static void Set(string path, string key, string tomlValue)
    {
        string text = File.Exists(path) ? File.ReadAllText(path) : "";
        // Split on '\n' alone, so each line keeps its own ending ("\r" too): a file edited by
        // hand and by the game can mix them. New lines take the file's usual one.
        string cr = text.Contains("\r\n") ? "\r" : "";
        var lines = text.Length == 0 ? new List<string>() : text.Split('\n').ToList();
        if (lines.Count > 0 && lines[^1].Length == 0) lines.RemoveAt(lines.Count - 1);
        bool done = false;
        for (int i = 0; i < lines.Count; i++)
        {
            if (!IsKey(lines[i], key)) continue;
            if (done) { lines.RemoveAt(i--); continue; }
            lines[i] = $"{key} = {tomlValue}" + (lines[i].EndsWith('\r') ? "\r" : "");
            done = true;
        }
        if (!done)
        {
            int at = lines.FindIndex(l => l.TrimStart().StartsWith('['));
            if (at < 0) at = lines.Count;
            while (at > 0 && lines[at - 1].Trim().Length == 0) at--;  // above the blank lines too
            lines.Insert(at, $"{key} = {tomlValue}{cr}");
        }
        if (lines.Count > 0 && !lines[^1].EndsWith('\r')) lines[^1] += cr;  // the last line ends like the rest
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, string.Join('\n', lines) + "\n");
        Replace(tmp, path);
    }

    /// <summary>Removes every line that sets key, so the game uses its default. Every other
    /// line stays byte for byte, line endings included.</summary>
    public static void Remove(string key) => Remove(DefaultPath, key);

    public static void Remove(string path, string key)
    {
        if (!File.Exists(path)) return;
        // Split on '\n' alone: a removed line takes its own ending ("\r" too) with it.
        var lines = File.ReadAllText(path).Split('\n').ToList();
        if (lines.RemoveAll(line => IsKey(line, key)) == 0) return;
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, string.Join('\n', lines));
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

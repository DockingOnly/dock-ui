using System.IO.Compression;
using System.Text;
using Microsoft.Win32;

namespace DockUi.Launcher;

/// <summary>"Report a problem": one zip with what's needed to look into a problem.</summary>
public static class ProblemReport
{
    static GameProfile Game => GameProfile.Current;

    public static string ReportsDir => AppPaths.ReportsDir;
    const int GameLogsKept = 3;

    /// <summary>The newest crash dump the game wrote in logs\ (<see cref="GameProfile.CrashDumpPattern"/>), if any.</summary>
    public static FileInfo? NewestCrashDump()
    {
        try
        {
            var dir = new DirectoryInfo(AppPaths.LogsDir);
            return dir.Exists
                ? dir.GetFiles(Game.CrashDumpPattern).OrderByDescending(f => f.LastWriteTimeUtc).FirstOrDefault()
                : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
    }

    /// <summary>Writes reports\problem-report-&lt;date&gt;-&lt;time&gt;.zip and returns its path.</summary>
    public static string Create(KitInfo? kit)
    {
        Directory.CreateDirectory(ReportsDir);
        string zipPath = Path.Combine(ReportsDir, $"problem-report-{DateTime.Now:yyyyMMdd-HHmmss}.zip");
        using var zip = ZipFile.Open(zipPath, ZipArchiveMode.Create);

        var logs = new DirectoryInfo(AppPaths.LogsDir);
        if (logs.Exists)
        {
            foreach (var log in logs.GetFiles(Game.Id + "_*.log").OrderByDescending(f => f.LastWriteTimeUtc).Take(GameLogsKept))
                Add(zip, log.FullName, "logs/" + log.Name);
            Add(zip, AppPaths.BuildLog, "logs/build.log");
        }
        if (NewestCrashDump() is { } dump) Add(zip, dump.FullName, "logs/" + dump.Name);
        Add(zip, AppPaths.GameSettings, Path.GetFileName(AppPaths.GameSettings));
        Add(zip, AppPaths.BuildInfoFile, Path.GetFileName(AppPaths.BuildInfoFile));
        Add(zip, AppPaths.LauncherSettingsFile, "launcher.json");
        foreach (string file in Game.ReportFiles)
            Add(zip, Path.Combine(AppPaths.BaseDir, file), file.Replace('\\', '/'));

        var system = zip.CreateEntry("system.txt");
        using (var w = new StreamWriter(system.Open(), new UTF8Encoding(false)))
            w.Write(SystemSummary(kit));
        return zipPath;
    }

    // Copies a file even while the game still has it open (its current log).
    static void Add(ZipArchive zip, string path, string name)
    {
        try
        {
            if (!File.Exists(path)) return;
            using var src = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            using var dst = zip.CreateEntry(name, CompressionLevel.Optimal).Open();
            src.CopyTo(dst);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }

    static string SystemSummary(KitInfo? kit)
    {
        var s = new StringBuilder();
        var launcher = GameProfile.LauncherVersion;
        s.AppendLine($"Report made:   {DateTime.Now:yyyy-MM-dd HH:mm:ss zzz}");
        s.AppendLine($"Port version:  {kit?.Version ?? "(no buildkit)"}");
        s.AppendLine($"Launcher:      {launcher?.ToString(3)}");
        var build = BuildInfo.Load();
        s.AppendLine(build == null
            ? "Game build:    (not built)"
            : $"Game build:    kit {build.KitVersion}, {build.Toolchain}, built {build.BuiltAt:yyyy-MM-dd HH:mm}");
        s.AppendLine($"Windows:       {WindowsVersion()}");
        s.AppendLine($"CPU:           {Registry.GetValue(@"HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0", "ProcessorNameString", null)?.ToString()?.Trim() ?? "?"} ({Environment.ProcessorCount} threads)");
        s.AppendLine($"Memory:        {GC.GetGCMemoryInfo().TotalAvailableMemoryBytes / (1024.0 * 1024 * 1024):0.0} GB");
        foreach (string gpu in Gpus()) s.AppendLine($"GPU:           {gpu}");
        var dump = NewestCrashDump();
        s.AppendLine($"Newest crash:  {(dump == null ? "none" : $"{dump.Name} ({dump.LastWriteTime:yyyy-MM-dd HH:mm})")}");
        return s.ToString();
    }

    static string WindowsVersion()
    {
        const string key = @"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion";
        string display = Registry.GetValue(key, "DisplayVersion", null) as string ?? "";
        var v = Environment.OSVersion.Version;
        string name = v.Build >= 22000 ? "Windows 11" : "Windows 10";
        return $"{name} {display} (build {v.Build}.{Registry.GetValue(key, "UBR", 0)})".Replace("  ", " ");
    }

    // Display adapters from the registry: name, driver version and dedicated memory.
    static IEnumerable<string> Gpus()
    {
        var found = new List<string>();
        try
        {
            using var cls = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}");
            if (cls == null) return found;
            foreach (string sub in cls.GetSubKeyNames().Where(n => n.Length == 4 && n.All(char.IsDigit)))
            {
                try
                {
                    using var k = cls.OpenSubKey(sub);
                    if (k?.GetValue("DriverDesc") is not string name) continue;
                    string driver = k.GetValue("DriverVersion") as string ?? "?";
                    string mem = k.GetValue("HardwareInformation.qwMemorySize") is long bytes && bytes > 0
                        ? $", {bytes / (1024.0 * 1024 * 1024):0.#} GB" : "";
                    found.Add($"{name} (driver {driver}{mem})");
                }
                catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException) { }
            }
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException) { }
        return found.Distinct();
    }
}

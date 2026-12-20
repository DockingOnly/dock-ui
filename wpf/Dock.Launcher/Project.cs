using System.Reflection;
using System.Text.Json;

namespace DockUi.Launcher;

/// <summary>The port's GitHub project: its releases, and where players report problems.</summary>
public static class Project
{
    static string? _repo;

    /// <summary>The GitHub repository releases come from ("owner/name"): the profile's
    /// <see cref="GameProfile.Repo"/>, else the "Repo" assembly metadata the launcher's release
    /// build stamps in. Empty in a build without one: then the update check and the "new issue"
    /// link stay off.</summary>
    public static string Repo => _repo ??= Clean(GameProfile.Current.Repo ?? StampedRepo());
    public static string RepoUrl => Repo.Length > 0 ? "https://github.com/" + Repo : "";
    public static string? NewIssueUrl => Repo.Length > 0 ? RepoUrl + "/issues/new" : null;
    static string LatestReleaseApi => $"https://api.github.com/repos/{Repo}/releases/latest";

    static string? StampedRepo() => Assembly.GetEntryAssembly()?
        .GetCustomAttributes<AssemblyMetadataAttribute>()
        .FirstOrDefault(a => a.Key == "Repo")?.Value;

    static string Clean(string? repo) => repo is { } r && r.Contains('/') ? r.Trim() : "";

    /// <summary>The port version this folder holds: the buildkit's, else the launcher's own.</summary>
    public static Version? CurrentVersion(KitInfo? kit)
    {
        if (kit is { Version.Length: > 0 } && kit.Version != "dev" && TryParse(kit.Version, out var v)) return v;
        var asm = GameProfile.LauncherVersion;
        return asm == null ? null : new Version(asm.Major, asm.Minor, Math.Max(asm.Build, 0));
    }

    /// <summary>"v1.2.1" or "1.2.1" (anything after a '-' or '+' is ignored).</summary>
    public static bool TryParse(string text, out Version version)
    {
        string t = text.Trim().TrimStart('v', 'V');
        int cut = t.IndexOfAny(['-', '+']);
        if (cut >= 0) t = t[..cut];
        if (Version.TryParse(t, out var parsed))
        {
            version = new Version(parsed.Major, parsed.Minor, Math.Max(parsed.Build, 0));
            return true;
        }
        version = new Version(0, 0, 0);
        return false;
    }

    /// <summary>A release. Zip is its Windows download, known only right after asking GitHub
    /// (never from the answer saved in launcher.json).</summary>
    public sealed record Release(Version Version, string Tag, string Url, Updater.Asset? Zip = null);

    /// <summary>True under RecompLauncher, which brings its players every release itself (its
    /// DEVELOPERS.md update rule): then the launcher neither checks for nor installs updates.</summary>
    public static bool UnderRecompLauncher => Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1";

    /// <summary>The newest full release on GitHub (pre-releases are left out), asked at most
    /// twice a day; between checks the answer saved in launcher.json is used. Null when it
    /// can't be found out, when update checks are off in launcher.json ("CheckForUpdates"), or
    /// under RecompLauncher. force (Check for updates, Update now) always asks GitHub, even
    /// with automatic checks off.</summary>
    public static async Task<Release?> LatestReleaseAsync(LauncherSettings settings, bool force = false)
    {
        if (Repo.Length == 0 || UnderRecompLauncher) return null;
        if (!force && !settings.CheckForUpdates) return null;
        if (!force && DateTime.UtcNow - settings.LastUpdateCheck < TimeSpan.FromHours(12))
            return settings.LatestTag is { Length: > 0 } tag && TryParse(tag, out var cached)
                ? new Release(cached, tag, settings.LatestUrl ?? RepoUrl + "/releases/latest") : null;
        try
        {
            using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(force ? 15 : 6) };
            http.DefaultRequestHeaders.UserAgent.ParseAdd(GameProfile.Current.UserAgentOrDefault);
            http.DefaultRequestHeaders.Accept.ParseAdd("application/vnd.github+json");
            using var doc = JsonDocument.Parse(await http.GetStringAsync(LatestReleaseApi));
            string tag = doc.RootElement.GetProperty("tag_name").GetString() ?? "";
            string url = doc.RootElement.TryGetProperty("html_url", out var u) ? u.GetString() ?? "" : "";
            if (!url.StartsWith(RepoUrl + "/", StringComparison.Ordinal)) url = RepoUrl + "/releases/latest";
            settings.LastUpdateCheck = DateTime.UtcNow;
            settings.LatestTag = tag;
            settings.LatestUrl = url;
            settings.Save();
            return TryParse(tag, out var v) ? new Release(v, tag, url, Updater.FindZip(doc.RootElement)) : null;
        }
        catch (Exception ex) when (ex is HttpRequestException or TaskCanceledException or JsonException
                                       or KeyNotFoundException or InvalidOperationException)
        {
            return null;
        }
    }
}

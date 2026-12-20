using System.Reflection;

namespace DockUi.Launcher;

/// <summary>What makes a launcher one game's: its names, its Xbox 360 title, and the few places
/// where a game does something of its own. A launcher sets it once, first thing at startup,
/// before anything else in this library runs:
///
/// <code>
/// GameProfile.Use(new GameProfile
/// {
///     Id = "nbajam",
///     Title = "NBA JAM: On Fire Edition",
///     TitleId = 0x584111EC,
///     KnownXexSha256 = "2f7de1...",
/// });
/// </code>
///
/// Everything else (where files go, what the build is called, which process is the game)
/// follows from <see cref="Id"/>, the name the port's CMake project, executable and settings
/// file share.</summary>
public sealed class GameProfile
{
    static GameProfile? _current;

    /// <summary>The game this launcher is for. Reading it before <see cref="Use"/> is a bug in
    /// the launcher, so it throws rather than guessing.</summary>
    public static GameProfile Current =>
        _current ?? throw new InvalidOperationException("Call GameProfile.Use(...) at startup, before the launcher core runs.");

    public static void Use(GameProfile profile) => _current = profile;

    /// <summary>The port's short name: &lt;Id&gt;.exe, &lt;Id&gt;.toml, &lt;Id&gt;.build.json,
    /// &lt;Id&gt;_manifest.toml and the &lt;Id&gt;_codegen target in the buildkit's source,
    /// &lt;Id&gt;_*.log in logs\, and the game's folders in %LOCALAPPDATA% and %TEMP%.</summary>
    public required string Id { get; init; }

    /// <summary>The game as players know it: "NBA JAM: On Fire Edition".</summary>
    public required string Title { get; init; }

    /// <summary>The Xbox 360 title ID a copy has to carry, in its package and in default.xex.</summary>
    public required uint TitleId { get; init; }

    /// <summary>SHA-256 (lower-case hex) of the default.xex the port's function list was made for.
    /// Another copy still builds, with a warning.</summary>
    public required string KnownXexSha256 { get; init; }

    /// <summary>The game came on a disc, so what players have is a disc image (.iso): the
    /// launcher's messages ask for one first. Packages and unpacked folders are taken either way.</summary>
    public bool OnDisc { get; init; }

    /// <summary>The game reads its files straight from a disc image: the key in its .toml that
    /// names them, dotted when it is a table's (NHL Legacy's title.game_root, the SDK's setting). Set, a disc image the player picks isn't
    /// unpacked: the build takes default.xex out of it, and the install points the game at the
    /// image where it is. Null: a disc image is unpacked into game\ like a package.</summary>
    public string? DiscImageSetting { get; init; }

    /// <summary>What the build makes besides the exe and its DLLs that goes next to the launcher
    /// too: files or folders, as paths in the build folder (NHL's dock-fonts and its save
    /// import tool).</summary>
    public IReadOnlyList<string> InstallExtra { get; init; } = [];

    /// <summary>The launcher's own name, which a release names its exe after (the AssemblyName
    /// in the launcher's .csproj). The running launcher's by default.</summary>
    public string LauncherName { get; init; } = Assembly.GetEntryAssembly()?.GetName().Name ?? "Launcher";

    /// <summary>Starts the names of the environment variables developers set: &lt;prefix&gt;_BUILDKIT
    /// (another buildkit folder) and the &lt;prefix&gt;_LAUNCHER_* test switches in
    /// <see cref="ToolchainLocator"/>. <see cref="Id"/> in capitals by default.</summary>
    public string? EnvPrefix { get; init; }

    /// <summary>What the launcher calls itself to GitHub. "&lt;Id&gt;-launcher" by default.</summary>
    public string? UserAgent { get; init; }

    /// <summary>The GitHub repository releases come from ("owner/name"). By default the "Repo"
    /// assembly metadata of the launcher, which a release build stamps in
    /// (&lt;AssemblyMetadata Include="Repo" Value="$(Repo)" /&gt;). Empty: no update check and no
    /// "new issue" link.</summary>
    public string? Repo { get; init; }

    /// <summary>How the release's Windows zip ends; any other .zip in the release is the
    /// fallback.</summary>
    public string ReleaseZipSuffix { get; init; } = "-windows-x64.zip";

    /// <summary>Top-level files and folders next to the launcher that belong to the player, on top
    /// of the ones every game has (game\, the exe, its .toml and .build.json, launcher.json,
    /// logs\, reports\): an update never replaces them, even when a release ships one.</summary>
    public IReadOnlyList<string> PlayerOwned { get; init; } = [];

    /// <summary>Files next to the launcher a problem report takes along, besides the logs, the
    /// game's .toml and .build.json and launcher.json. Video.pending, say.</summary>
    public IReadOnlyList<string> ReportFiles { get; init; } = [];

    /// <summary>The game's crash dumps in logs\. The newest goes in a problem report and is what
    /// the launcher points out after a crash.</summary>
    public string CrashDumpPattern { get; init; } = "*.dmp";

    /// <summary>Runs at the end of a build's install step, after the exe and its DLLs are in
    /// place and before the build tree is removed, for files of the game's own: patch notes, a
    /// mods folder. Its argument is the build's copy of the port's source.</summary>
    public Action<string>? AfterInstall { get; init; }

    /// <summary>Lets an update treat one of the release's top-level entries specially; see
    /// <see cref="UpdateSwap"/>. Returns true when it has dealt with the entry, so the update
    /// leaves it alone; false to have it swapped in like any other.</summary>
    public Func<UpdateSwap, bool>? UpdateEntry { get; init; }

    /// <summary>Added to KEEP.txt when an update could not be undone completely: where the
    /// player's own files that <see cref="UpdateEntry"/> moved may be.</summary>
    public string? UndoIncompleteHint { get; init; }

    /// <summary>The running launcher's version (its .csproj's Version), not this library's.</summary>
    public static Version? LauncherVersion => Assembly.GetEntryAssembly()?.GetName().Version;

    internal string EnvPrefixOrDefault => EnvPrefix ?? Id.ToUpperInvariant();
    internal string UserAgentOrDefault => UserAgent ?? Id + "-launcher";
    internal string ExeName => Id + ".exe";
    internal string TitleIdHex => TitleId.ToString("X8");
}

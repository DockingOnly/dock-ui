using DockUi.Launcher;

namespace DockUi.Launcher.Tests;

/// <summary>The one profile every test runs under (the profile is process-wide, and test
/// classes run in parallel, so they all share this one).</summary>
static class TestGame
{
    public const uint TitleId = 0x4D5307E6;

    static TestGame() => GameProfile.Use(new GameProfile
    {
        Id = "testgame",
        Title = "Test Game",
        TitleId = TitleId,
        KnownXexSha256 = new string('0', 64),
        LauncherName = "Test Launcher",
        Repo = "owner/testgame",
        PlayerOwned = ["mods"],
        DiscImageSetting = "title.game_root",
    });

    public static void Use() { }  // runs the static constructor
}

/// <summary>A folder under %TEMP% that goes away after the test.</summary>
sealed class TempDir : IDisposable
{
    public string Path { get; } = System.IO.Path.Combine(System.IO.Path.GetTempPath(), "dock-launcher-tests", Guid.NewGuid().ToString("N"));

    public TempDir() => Directory.CreateDirectory(Path);

    public string File(string relative, string text = "")
    {
        string path = System.IO.Path.Combine(Path, relative);
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(path)!);
        System.IO.File.WriteAllText(path, text);
        return path;
    }

    public string Read(string relative) => System.IO.File.ReadAllText(System.IO.Path.Combine(Path, relative));

    public bool Exists(string relative) => System.IO.File.Exists(System.IO.Path.Combine(Path, relative))
                                           || Directory.Exists(System.IO.Path.Combine(Path, relative));

    public void Dispose()
    {
        try { Directory.Delete(Path, recursive: true); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}

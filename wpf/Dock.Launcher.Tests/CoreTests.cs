using System.Buffers.Binary;
using System.Text.Json;
using DockUi.Launcher;

namespace DockUi.Launcher.Tests;

public class GameConfigTests
{
    [Fact]
    public void SetReplacesTheKeyAndKeepsEverythingElse()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", "# the player's note\r\nvsync = true\r\nwidth = 1280 # pixels\r\nvsync = false\r\n");
        GameConfig.Set(toml, "vsync", "false");
        Assert.Equal("# the player's note\r\nvsync = false\r\nwidth = 1280 # pixels\r\n", File.ReadAllText(toml));
        GameConfig.Set(toml, "name", "\"Pat\"");
        Assert.EndsWith("name = \"Pat\"\r\n", File.ReadAllText(toml));
    }

    [Fact]
    public void ANewKeyGoesAboveTheFirstTable()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", "vsync = true\n\n[gpu]\nscale = 3\n");
        GameConfig.Set(toml, "mod", "\"x\"");
        Assert.Equal("vsync = true\nmod = \"x\"\n\n[gpu]\nscale = 3\n", File.ReadAllText(toml));
        string tablesOnly = dir.File("tables.toml", "[ui]\nfullscreen = true\n");
        GameConfig.Set(tablesOnly, "title.game_root", "\"D:/g.iso\"");
        Assert.Equal("title.game_root = \"D:/g.iso\"\n[ui]\nfullscreen = true\n", File.ReadAllText(tablesOnly));
        // Mixed line endings (edited by hand and by the game): each line keeps its own.
        string mixed = dir.File("mixed.toml", "# mine\n[gpu]\nscale = 1\r\n");
        GameConfig.Set(mixed, "title.game_root", "\"D:/g.iso\"");
        Assert.Equal("# mine\ntitle.game_root = \"D:/g.iso\"\r\n[gpu]\nscale = 1\r\n", File.ReadAllText(mixed));
    }

    [Fact]
    public void GetTakesTheLastLineAndDropsCommentsOutsideQuotes()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", "width = 640\nwidth = 1280 # pixels\nname = \"A # B\"\nwidthx = 1\n");
        Assert.Equal("1280", GameConfig.Get(toml, "width"));
        Assert.Equal("A # B", GameConfig.Get(toml, "name"));
        Assert.Null(GameConfig.Get(toml, "height"));
        Assert.Null(GameConfig.Get(Path.Combine(dir.Path, "missing.toml"), "width"));
    }

    [Fact]
    public void RemoveLeavesOtherLinesByteForByte()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", "a = 1\r\nvsync = true\nb = 2\r\nvsync = false\r\n");
        GameConfig.Remove(toml, "vsync");
        Assert.Equal("a = 1\r\nb = 2\r\n", File.ReadAllText(toml));
    }
}

public class ProjectTests
{
    public ProjectTests() => TestGame.Use();

    [Theory]
    [InlineData("v1.2.1", "1.2.1")]
    [InlineData("1.3", "1.3.0")]
    [InlineData(" V2.0.5-beta+7 ", "2.0.5")]
    public void ParsesReleaseTags(string tag, string expected)
    {
        Assert.True(Project.TryParse(tag, out var v));
        Assert.Equal(Version.Parse(expected), v);
    }

    [Fact]
    public void RejectsWhatIsNoVersion() => Assert.False(Project.TryParse("latest", out _));

    [Fact]
    public void RepoComesFromTheProfile()
    {
        Assert.Equal("https://github.com/owner/testgame", Project.RepoUrl);
        Assert.Equal("https://github.com/owner/testgame/issues/new", Project.NewIssueUrl);
    }
}

public class BuildTests
{
    [Theory]
    [InlineData(16, 16, false, 14)]   // two GB for Windows, then one job per GB
    [InlineData(64, 12, false, 12)]   // then no more than the CPU threads
    [InlineData(2, 8, false, 1)]
    [InlineData(16, 16, true, 7)]     // half after running out of memory
    public void JobsFollowMemoryAndThreads(long ramGb, int threads, bool lowMemory, int expected) =>
        Assert.Equal(expected, BuildPipeline.Jobs(ramGb, threads, lowMemory));

    [Fact]
    public void EveryStageHasATitle() =>
        Assert.Equal(Enum.GetValues<Stage>(), BuildPipeline.StageTitles.Select(t => t.Stage));

    [Theory]
    [InlineData(new string[0], "")]
    [InlineData(new[] { "A" }, "A")]
    [InlineData(new[] { "A", "B" }, "A and B")]
    [InlineData(new[] { "A", "B", "C" }, "A, B and C")]
    public void JoinsNames(string[] names, string expected) => Assert.Equal(expected, ToolchainLocator.JoinNames(names));
}

public class GameSourceTests
{
    public GameSourceTests() => TestGame.Use();

    /// <summary>A default.xex as far as CheckXex reads it: the magic, one optional header (the
    /// execution info), and the title ID 12 bytes into it.</summary>
    static byte[] Xex(uint titleId)
    {
        var xex = new byte[0x40];
        "XEX2"u8.CopyTo(xex);
        BinaryPrimitives.WriteUInt32BigEndian(xex.AsSpan(0x14), 1);
        BinaryPrimitives.WriteUInt32BigEndian(xex.AsSpan(0x18), 0x00040006);
        BinaryPrimitives.WriteUInt32BigEndian(xex.AsSpan(0x1C), 0x20);
        BinaryPrimitives.WriteUInt32BigEndian(xex.AsSpan(0x20 + 12), titleId);
        return xex;
    }

    [Fact]
    public void AcceptsTheProfilesGame() => GameSource.CheckXex(Xex(TestGame.TitleId));

    [Fact]
    public void NamesAnotherGamesTitleId()
    {
        var ex = Assert.Throws<GameSourceException>(() => GameSource.CheckXex(Xex(0x58410975)));
        Assert.Equal("That's a different game, not Test Game.", ex.Message);
        Assert.Equal("Its title ID is 58410975; this port needs 4D5307E6.", ex.Hint);
    }

    [Fact]
    public void RejectsWhatIsNoXex() =>
        Assert.Throws<GameSourceException>(() => GameSource.CheckXex(new byte[0x40]));

    [Fact]
    public void ReadsAFolderAsAnUnpackedCopy()
    {
        using var dir = new TempDir();
        File.WriteAllBytes(Path.Combine(dir.Path, "default.xex"), Xex(TestGame.TitleId));
        var source = GameSource.Resolve(dir.Path);
        Assert.Equal(SourceKind.Folder, source.Kind);
        Assert.Equal("Test Game", source.DisplayName);
        Assert.False(source.IsKnownVersion);
    }
}

public class FindZipTests
{
    public FindZipTests() => TestGame.Use();

    static JsonElement Release(params (string Name, string Url)[] assets) => JsonDocument.Parse(JsonSerializer.Serialize(new
    {
        assets = assets.Select(a => new { name = a.Name, browser_download_url = a.Url, size = 10, digest = "sha256:ABCD" }),
    })).RootElement;

    const string Ours = "https://github.com/owner/testgame/releases/download/v1.0.0/";

    [Fact]
    public void PrefersTheWindowsZip()
    {
        var zip = Updater.FindZip(Release(("src.zip", Ours + "src.zip"), ("game-1.0.0-windows-x64.zip", Ours + "game-1.0.0-windows-x64.zip")));
        Assert.Equal("game-1.0.0-windows-x64.zip", zip?.Name);
        Assert.Equal("abcd", zip?.Sha256);
    }

    [Fact]
    public void TakesAnyZipOfOursOtherwise() =>
        Assert.Equal("other.zip", Updater.FindZip(Release(("other.zip", Ours + "other.zip")))?.Name);

    [Fact]
    public void RefusesDownloadsFromElsewhere() =>
        Assert.Null(Updater.FindZip(Release(("game-windows-x64.zip", "https://example.com/game-windows-x64.zip"))));
}

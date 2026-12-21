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

    // The settings file as an SDK 0.13 game saves it (toml++ writing the whole table): every key
    // in its table, strings in single quotes, a table inside another indented.
    const string Saved =
        "[gpu]\nanisotropic_override = 5\nresolution_scale_x = 3\n\n" +
        "    [gpu.xenos]\n    present_letterbox = true\n\n" +
        "[nhllegacy]\nframe_rate = 144\n\n" +
        "[title]\ngame_root = 'D:/Games/NHL #1.iso'\n";

    [Fact]
    public void GetFindsAKeyInItsTable()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", Saved);
        Assert.Equal("D:/Games/NHL #1.iso", GameConfig.Get(toml, "title.game_root"));
        Assert.Equal("true", GameConfig.Get(toml, "gpu.xenos.present_letterbox"));
        Assert.Equal("144", GameConfig.Get(toml, "nhllegacy.frame_rate"));
        // The same name in a table isn't the top level's, nor another table's.
        Assert.Null(GameConfig.Get(toml, "frame_rate"));
        Assert.Null(GameConfig.Get(toml, "game_root"));
        Assert.Null(GameConfig.Get(toml, "gpu.present_letterbox"));
        // Dotted at the top level, as the launcher writes a key the file has no table for.
        string top = dir.File("top.toml", "title . game_root = \"D:/g.iso\" # mine\n[ui]\nfullscreen = true\n");
        Assert.Equal("D:/g.iso", GameConfig.Get(top, "title.game_root"));
        Assert.Equal("true", GameConfig.Get(top, "ui.fullscreen"));
        Assert.Null(GameConfig.Get(top, "fullscreen"));
    }

    [Fact]
    public void GetReadsStringsAsTheGameDoes()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml",
            "path = \"C:\\\\Games\\\\a \\\"b\\\"\"\nlit = 'A # B' # note\nuni = \"\\u00e9\"\n[[mods]]\nname = 'x'\n");
        Assert.Equal("C:\\Games\\a \"b\"", GameConfig.Get(toml, "path"));
        Assert.Equal("A # B", GameConfig.Get(toml, "lit"));
        Assert.Equal("é", GameConfig.Get(toml, "uni"));
        Assert.Null(GameConfig.Get(toml, "mods.name"));  // an array of tables: not read
        Assert.Null(GameConfig.Get(toml, "name"));
    }

    [Fact]
    public void SetReplacesAKeyWhereTheTableHasIt()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", Saved);
        GameConfig.Set(toml, "title.game_root", "\"E:/g.iso\"");
        GameConfig.Set(toml, "gpu.xenos.present_letterbox", "false");
        GameConfig.Set(toml, "nhllegacy.frame_rate", "60");
        Assert.Equal(
            "[gpu]\nanisotropic_override = 5\nresolution_scale_x = 3\n\n" +
            "    [gpu.xenos]\n    present_letterbox = false\n\n" +
            "[nhllegacy]\nframe_rate = 60\n\n" +
            "[title]\ngame_root = \"E:/g.iso\"\n",
            File.ReadAllText(toml));
    }

    [Fact]
    public void ANewKeyGoesIntoTheDeepestTableTheFileHasForIt()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", Saved);
        GameConfig.Set(toml, "gpu.xenos.swap_post_effect", "'fxaa'");
        GameConfig.Set(toml, "gpu.resolution_scale_y", "3");
        GameConfig.Set(toml, "nhllegacy.widescreen", "true");
        Assert.Equal(
            "[gpu]\nanisotropic_override = 5\nresolution_scale_x = 3\nresolution_scale_y = 3\n\n" +
            "    [gpu.xenos]\n    present_letterbox = true\n    swap_post_effect = 'fxaa'\n\n" +
            "[nhllegacy]\nframe_rate = 144\nwidescreen = true\n\n" +
            "[title]\ngame_root = 'D:/Games/NHL #1.iso'\n",
            File.ReadAllText(toml));
        // A table the file has only the start of: the rest of the key goes in dotted.
        string gpu = dir.File("gpu.toml", "[gpu]\r\nresolution_scale_x = 2\r\n\r\n[ui]\r\nfullscreen = true\r\n");
        GameConfig.Set(gpu, "gpu.xenos.readback_resolve", "'fast'");
        Assert.Equal("[gpu]\r\nresolution_scale_x = 2\r\nxenos.readback_resolve = 'fast'\r\n\r\n[ui]\r\nfullscreen = true\r\n",
            File.ReadAllText(gpu));
        Assert.Equal("fast", GameConfig.Get(gpu, "gpu.xenos.readback_resolve"));
    }

    [Fact]
    public void ANewKeyGoesUnderTheTemplatesCommentedLine()
    {
        // A settings file written by hand, as a package ships it: the table there, its key
        // commented out. The key goes into the table (above it, dotted, the file would define
        // [title] twice and the game couldn't read it).
        using var dir = new TempDir();
        string toml = dir.File("game.toml",
            "# Settings.\r\n\r\n[title]\r\n# Where your game is:\r\n# game_root = 'D:\\Games\\NHL Legacy.iso'\r\n\r\n[ui]\r\n# fullscreen = false\r\n");
        GameConfig.Set(toml, "title.game_root", "\"D:/g.iso\"");
        GameConfig.Set(toml, "ui.fullscreen", "false");
        Assert.Equal(
            "# Settings.\r\n\r\n[title]\r\n# Where your game is:\r\n# game_root = 'D:\\Games\\NHL Legacy.iso'\r\ngame_root = \"D:/g.iso\"\r\n\r\n" +
            "[ui]\r\n# fullscreen = false\r\nfullscreen = false\r\n",
            File.ReadAllText(toml));
        Assert.Equal("D:/g.iso", GameConfig.Get(toml, "title.game_root"));
    }

    [Fact]
    public void RemoveTakesTheKeyOutOfItsTable()
    {
        using var dir = new TempDir();
        string toml = dir.File("game.toml", Saved + "frame_rate = 1\n");  // [title]'s, not the top level's
        GameConfig.Remove(toml, "frame_rate");
        Assert.Equal(Saved + "frame_rate = 1\n", File.ReadAllText(toml));
        GameConfig.Remove(toml, "title.game_root");
        GameConfig.Remove(toml, "title.frame_rate");
        Assert.Equal(Saved.Replace("game_root = 'D:/Games/NHL #1.iso'\n", ""), File.ReadAllText(toml));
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

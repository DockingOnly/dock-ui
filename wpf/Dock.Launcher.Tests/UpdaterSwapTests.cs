using DockUi.Launcher;

namespace DockUi.Launcher.Tests;

/// <summary>The update's swap: a release's files in, the old ones out, the player's left alone,
/// and the game's hook (NHL's portraits inside roster\, nbajam's mods readme) along for the ride
/// and the undo.</summary>
public class UpdaterSwapTests
{
    public UpdaterSwapTests() => TestGame.Use();

    /// <summary>Like 3 on 3 NHL's: the player's portraits in roster\headshots-user\ move into
    /// the release's roster folder, so they come along when it is swapped in.</summary>
    static bool KeepHeadshots(UpdateSwap swap)
    {
        if (swap.Name != "roster") return false;
        string live = Path.Combine(swap.LiveEntry, "headshots-user");
        if (!Directory.Exists(live)) return false;
        string shipped = Path.Combine(swap.NewEntry, "headshots-user");
        if (Directory.Exists(shipped)) Directory.Delete(shipped, recursive: true);
        swap.Move(live, shipped);
        return false;
    }

    /// <summary>Like nbajam's: mods\ is the player's, but the release's readme in it is copied over.</summary>
    static bool RefreshModsReadme(UpdateSwap swap)
    {
        if (swap.Name != "mods") return false;
        swap.AfterSwap(() => File.Copy(Path.Combine(swap.NewEntry, "README.txt"), Path.Combine(swap.LiveEntry, "README.txt"), true));
        return true;
    }

    static bool BothHooks(UpdateSwap swap) => KeepHeadshots(swap) || RefreshModsReadme(swap);

    static (TempDir Dir, string New, string Live, string Old) Folders()
    {
        var dir = new TempDir();
        string live = Path.Combine(dir.Path, "live"), fresh = Path.Combine(dir.Path, "new"), old = Path.Combine(dir.Path, "old");
        dir.File("live/Test Launcher.exe", "launcher 1");
        dir.File("live/buildkit/kit.json", "1");
        dir.File("live/roster/roster.json", "roster 1");
        dir.File("live/roster/headshots-user/me.png", "my face");
        dir.File("live/testgame.toml", "player settings");
        dir.File("live/mods/README.txt", "readme 1");
        dir.File("live/mods/mine/mod.toml", "my mod");
        dir.File("new/Test Launcher.exe", "launcher 2");
        dir.File("new/buildkit/kit.json", "2");
        dir.File("new/roster/roster.json", "roster 2");
        dir.File("new/roster/headshots-user/README.txt", "put yours here");
        dir.File("new/testgame.toml", "release defaults");
        dir.File("new/mods/README.txt", "readme 2");
        return (dir, fresh, live, old);
    }

    [Fact]
    public void SwapsTheReleaseInAndKeepsThePlayers()
    {
        var (dir, fresh, live, old) = Folders();
        using (dir)
        {
            Updater.Swap(fresh, live, old, BothHooks);

            Assert.Equal("launcher 2", dir.Read("live/Test Launcher.exe"));
            Assert.Equal("2", dir.Read("live/buildkit/kit.json"));
            Assert.Equal("roster 2", dir.Read("live/roster/roster.json"));
            Assert.Equal("my face", dir.Read("live/roster/headshots-user/me.png"));       // the hook's move
            Assert.False(dir.Exists("live/roster/headshots-user/README.txt"));            // the release's copy made way
            Assert.Equal("player settings", dir.Read("live/testgame.toml"));              // the player's, always
            Assert.Equal("readme 2", dir.Read("live/mods/README.txt"));                   // AfterSwap ran
            Assert.Equal("my mod", dir.Read("live/mods/mine/mod.toml"));
            Assert.Equal("launcher 1", dir.Read("old/Test Launcher.exe"));
            Assert.Equal("roster 1", dir.Read("old/roster/roster.json"));
        }
    }

    [Fact]
    public void UndoesEverythingWhenAFileIsInUse()
    {
        var (dir, fresh, live, old) = Folders();
        using (dir)
        {
            // Entries swap in directory order; "zz" comes after roster\, so the hook's move and
            // the roster swap have happened when this one fails.
            dir.File("live/zz.dll", "old dll");
            dir.File("new/zz.dll", "new dll");
            using (new FileStream(Path.Combine(live, "zz.dll"), FileMode.Open, FileAccess.Read, FileShare.None))
                Assert.Throws<Updater.UpdateException>(() => Updater.Swap(fresh, live, old, BothHooks));

            Assert.Equal("launcher 1", dir.Read("live/Test Launcher.exe"));
            Assert.Equal("roster 1", dir.Read("live/roster/roster.json"));
            Assert.Equal("my face", dir.Read("live/roster/headshots-user/me.png"));       // moved back too
            Assert.Equal("readme 1", dir.Read("live/mods/README.txt"));                   // AfterSwap never ran
            Assert.Equal("old dll", dir.Read("live/zz.dll"));
            Assert.False(Directory.EnumerateFileSystemEntries(old).Any());
        }
    }
}

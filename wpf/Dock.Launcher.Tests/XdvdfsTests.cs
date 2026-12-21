using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using DockUi.Launcher;

namespace DockUi.Launcher.Tests;

/// <summary>Writes small XDVDFS disc images for the tests: the layout of a real one, and no game
/// data. Each folder's entries form a balanced binary tree, written root first, never crossing a
/// sector, the rest of the sector 0xFF, as on a disc.</summary>
sealed class DiscBuilder
{
    public sealed class Node
    {
        public required string Name { get; init; }
        public byte[]? Data { get; init; }
        public List<Node>? Children { get; init; }
        /// <summary>An empty folder written as a sector of 0xFF instead of a size of 0.</summary>
        public bool FilledEmpty { get; init; }
        public bool IsDir => Children != null;
        internal uint Sector;
        internal uint Size;
    }

    sealed record Tree(Node Node, Tree? Left, Tree? Right);

    const int S = XdvdfsImage.SectorSize;
    readonly Node _root;
    uint _next = 33;  // after the 32 empty sectors and the volume descriptor

    public long Partition { get; }
    public uint RootSector => _root.Sector;
    public uint RootSize => _root.Size;
    /// <summary>Where each entry's record starts in the image file, by path ("media/sub").</summary>
    public Dictionary<string, long> Records { get; } = new(StringComparer.OrdinalIgnoreCase);
    /// <summary>Where each folder's table starts in the image file ("" is the root).</summary>
    public Dictionary<string, long> Tables { get; } = new(StringComparer.OrdinalIgnoreCase);

    public DiscBuilder(long partition, params Node[] children)
    {
        Partition = partition;
        _root = Dir("", children);
    }

    public static Node Dir(string name, params Node[] children) => new() { Name = name, Children = [.. children] };
    public static Node EmptyFilled(string name) => new() { Name = name, Children = [], FilledEmpty = true };
    public static Node File(string name, byte[] data) => new() { Name = name, Data = data };

    /// <summary>A default.xex with only what the launcher checks: the magic and the title ID in
    /// its execution info header.</summary>
    public static byte[] Xex(uint titleId)
    {
        var x = new byte[0x100];
        "XEX2"u8.CopyTo(x);
        BinaryPrimitives.WriteUInt32BigEndian(x.AsSpan(0x14), 1);
        BinaryPrimitives.WriteUInt32BigEndian(x.AsSpan(0x18), 0x00040006);
        BinaryPrimitives.WriteUInt32BigEndian(x.AsSpan(0x1C), 0x40);
        BinaryPrimitives.WriteUInt32BigEndian(x.AsSpan(0x40 + 12), titleId);
        return x;
    }

    static int RecordSize(Node n) => (14 + Encoding.Latin1.GetByteCount(n.Name) + 3) & ~3;

    static Tree? Balance(List<Node> sorted, int lo, int hi)
    {
        if (lo > hi) return null;
        int mid = (lo + hi) / 2;
        return new Tree(sorted[mid], Balance(sorted, lo, mid - 1), Balance(sorted, mid + 1, hi));
    }

    /// <summary>Each node's offset in its folder's table, root first, and the table's size.</summary>
    static (Dictionary<Tree, int> At, int Size) Place(Node dir)
    {
        var sorted = dir.Children!.OrderBy(c => c.Name, StringComparer.OrdinalIgnoreCase).ToList();
        var tree = Balance(sorted, 0, sorted.Count - 1);
        var at = new Dictionary<Tree, int>(ReferenceEqualityComparer.Instance);
        int pos = 0;
        void Visit(Tree? t)
        {
            if (t == null) return;
            int size = RecordSize(t.Node);
            if (pos / S != (pos + size - 1) / S) pos = (pos / S + 1) * S;  // never across a sector
            at[t] = pos;
            pos += size;
            Visit(t.Left);
            Visit(t.Right);
        }
        Visit(tree);
        return (at, Math.Max(S, (pos + S - 1) / S * S));
    }

    void Allocate(Node dir)
    {
        if (dir.Children!.Count == 0)
        {
            if (dir.FilledEmpty) { dir.Sector = _next++; dir.Size = S; }
            return;
        }
        int size = Place(dir).Size;
        dir.Sector = _next;
        dir.Size = (uint)size;
        _next += (uint)(size / S);
        foreach (var child in dir.Children)
        {
            if (child.IsDir) { Allocate(child); continue; }
            child.Sector = _next;
            child.Size = (uint)child.Data!.Length;
            _next += (uint)((child.Data.Length + S - 1) / S);
        }
    }

    long Offset(uint sector) => Partition + (long)sector * S;

    void WriteDir(FileStream fs, Node dir, string path)
    {
        if (dir.Size == 0) return;
        Tables[path] = Offset(dir.Sector);
        var table = new byte[dir.Size];
        Array.Fill(table, (byte)0xFF);
        if (dir.Children!.Count > 0)
        {
            var (at, _) = Place(dir);
            foreach (var (t, pos) in at)
            {
                var r = table.AsSpan(pos);
                BinaryPrimitives.WriteUInt16LittleEndian(r, (ushort)(t.Left == null ? 0 : at[t.Left] / 4));
                BinaryPrimitives.WriteUInt16LittleEndian(r[2..], (ushort)(t.Right == null ? 0 : at[t.Right] / 4));
                BinaryPrimitives.WriteUInt32LittleEndian(r[4..], t.Node.Sector);
                BinaryPrimitives.WriteUInt32LittleEndian(r[8..], t.Node.Size);
                r[12] = (byte)(t.Node.IsDir ? 0x10 : 0x80);
                byte[] name = Encoding.Latin1.GetBytes(t.Node.Name);
                r[13] = (byte)name.Length;
                name.CopyTo(r[14..]);
                // The record's padding is zero on a disc; the rest of the sector stays 0xFF.
                r[(14 + name.Length)..RecordSize(t.Node)].Clear();
                Records[path.Length == 0 ? t.Node.Name : path + "/" + t.Node.Name] = Offset(dir.Sector) + pos;
            }
        }
        fs.Position = Offset(dir.Sector);
        fs.Write(table);
        foreach (var child in dir.Children)
        {
            string childPath = path.Length == 0 ? child.Name : path + "/" + child.Name;
            if (child.IsDir) { WriteDir(fs, child, childPath); continue; }
            fs.Position = Offset(child.Sector);
            fs.Write(child.Data);
        }
    }

    public string Write(string file)
    {
        Allocate(_root);
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        using var fs = new FileStream(file, FileMode.Create, FileAccess.ReadWrite);
        fs.SetLength(Offset(_next));
        var descriptor = new byte[S];
        "MICROSOFT*XBOX*MEDIA"u8.CopyTo(descriptor);
        BinaryPrimitives.WriteUInt32LittleEndian(descriptor.AsSpan(0x14), _root.Sector);
        BinaryPrimitives.WriteUInt32LittleEndian(descriptor.AsSpan(0x18), _root.Size);
        "MICROSOFT*XBOX*MEDIA"u8.CopyTo(descriptor.AsSpan(0x7EC));
        fs.Position = Offset(32);
        fs.Write(descriptor);
        WriteDir(fs, _root, "");
        return file;
    }

    /// <summary>Overwrites bytes of a written image (to damage it).</summary>
    public static void Patch(string file, long at, ReadOnlySpan<byte> bytes)
    {
        using var fs = new FileStream(file, FileMode.Open, FileAccess.Write);
        fs.Position = at;
        fs.Write(bytes);
    }

    public static void PatchU16(string file, long at, ushort value)
    {
        Span<byte> b = stackalloc byte[2];
        BinaryPrimitives.WriteUInt16LittleEndian(b, value);
        Patch(file, at, b);
    }

    public static void PatchU32(string file, long at, uint value)
    {
        Span<byte> b = stackalloc byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(b, value);
        Patch(file, at, b);
    }
}

public class XdvdfsTests
{
    public XdvdfsTests() => TestGame.Use();

    static byte[] Bytes(int n, int seed)
    {
        var b = new byte[n];
        new Random(seed).NextBytes(b);
        return b;
    }

    static readonly byte[] Deep = Bytes(5000, 1);
    static readonly byte[] Big = Bytes(5 * XdvdfsImage.SectorSize + 17, 2);
    static readonly byte[] Xex = DiscBuilder.Xex(TestGame.TitleId);

    /// <summary>A small disc: default.xex, nested folders, a file over several sectors, an empty
    /// file, two kinds of empty folder, and enough names in the root for a tree three deep.</summary>
    static DiscBuilder Sample(long partition = 0, byte[]? xex = null) => new(partition,
        DiscBuilder.File("default.xex", xex ?? Xex),
        DiscBuilder.Dir("media",
            DiscBuilder.Dir("sub", DiscBuilder.File("deep.bin", Deep)),
            DiscBuilder.File("big.bin", Big)),
        DiscBuilder.File("a.txt", "a"u8.ToArray()),
        DiscBuilder.File("b.txt", "bb"u8.ToArray()),
        DiscBuilder.File("c.txt", "ccc"u8.ToArray()),
        DiscBuilder.File("empty.bin", []),
        DiscBuilder.File("zz", "two"u8.ToArray()),
        DiscBuilder.Dir("nothing"),
        DiscBuilder.EmptyFilled("blank"),
        DiscBuilder.Dir("$SystemUpdate", DiscBuilder.File("su20076000_00000000", Bytes(4000, 5))));

    static readonly string[] SampleFiles =
        ["$SystemUpdate/su20076000_00000000", "a.txt", "b.txt", "c.txt", "default.xex", "empty.bin", "media/big.bin", "media/sub/deep.bin", "zz"];

    static List<string> FilePaths(XdvdfsImage disc) => disc.ReadEntries().Where(e => !e.IsDirectory)
        .Select(e => e.Path.Replace('\\', '/')).Order(StringComparer.Ordinal).ToList();

    [Theory]
    [InlineData(0L)]
    [InlineData(0x2080000L)]
    [InlineData(0xFD90000L)]
    [InlineData(0x18300000L)]
    public void FindsThePartitionAndReadsEveryFile(long partition)
    {
        using var dir = new TempDir();
        string iso = Sample(partition).Write(Path.Combine(dir.Path, "game.iso"));
        using var disc = XdvdfsImage.TryOpen(iso);
        Assert.NotNull(disc);
        Assert.Equal(partition, disc.PartitionOffset);
        Assert.Equal(SampleFiles, FilePaths(disc));
        Assert.Equal(Deep, disc.ReadFile(disc.Find("media/sub/deep.bin")!));
        Assert.Equal(Big, disc.ReadFile(disc.Find(@"MEDIA\BIG.BIN")!));
        Assert.Empty(disc.ReadFile(disc.Find("empty.bin")!));
        Assert.Null(disc.Find("media"));  // a folder, not a file
    }

    [Fact]
    public void ExtractsEveryFileAsItIs()
    {
        using var dir = new TempDir();
        string iso = Sample(0x2080000).Write(Path.Combine(dir.Path, "game.iso"));
        string outDir = Path.Combine(dir.Path, "out");
        (long Done, long Total) last = default;
        using (var disc = XdvdfsImage.TryOpen(iso)!)
            disc.ExtractAll(outDir, new SyncProgress(p => last = p), CancellationToken.None);
        Assert.Equal(Deep, File.ReadAllBytes(Path.Combine(outDir, "media", "sub", "deep.bin")));
        Assert.Equal(Big, File.ReadAllBytes(Path.Combine(outDir, "media", "big.bin")));
        Assert.Equal(Xex, File.ReadAllBytes(Path.Combine(outDir, "default.xex")));
        Assert.Equal(0, new FileInfo(Path.Combine(outDir, "empty.bin")).Length);
        Assert.True(Directory.Exists(Path.Combine(outDir, "nothing")));
        Assert.True(Directory.Exists(Path.Combine(outDir, "blank")));
        Assert.False(Directory.Exists(Path.Combine(outDir, "$SystemUpdate")));  // the console's, not the game's
        long total = Deep.Length + Big.Length + Xex.Length + 1 + 2 + 3 + 3;
        Assert.Equal((total, total), last);
    }

    [Fact]
    public void ExtractingStopsWhenCancelled()
    {
        using var dir = new TempDir();
        string iso = Sample().Write(Path.Combine(dir.Path, "game.iso"));
        using var disc = XdvdfsImage.TryOpen(iso)!;
        using var cancel = new CancellationTokenSource();
        cancel.Cancel();
        Assert.Throws<OperationCanceledException>(() => disc.ExtractAll(Path.Combine(dir.Path, "out"), null, cancel.Token));
    }

    [Fact]
    public void WalksEveryBranchOfALargeFolder()
    {
        // 300 names: a tree nine deep, and a table over several sectors.
        var files = Enumerable.Range(0, 300).Select(i => DiscBuilder.File($"file{i:D3}.bin", Bytes(i % 7 * 300, i))).ToArray();
        using var dir = new TempDir();
        string iso = new DiscBuilder(0, [DiscBuilder.File("default.xex", Xex), DiscBuilder.Dir("many", files)])
            .Write(Path.Combine(dir.Path, "game.iso"));
        using var disc = XdvdfsImage.TryOpen(iso)!;
        Assert.Equal(301, disc.ReadEntries().Count(e => !e.IsDirectory));
        for (int i = 0; i < 300; i += 37)
            Assert.Equal(Bytes(i % 7 * 300, i), disc.ReadFile(disc.Find($"many/file{i:D3}.bin")!));
    }

    [Fact]
    public void ResolveTakesADiscImageAndAFolderHoldingOne()
    {
        using var dir = new TempDir();
        string iso = Sample(0xFD90000).Write(Path.Combine(dir.Path, "disc", "My Game (USA).iso"));
        string sha = Convert.ToHexString(SHA256.HashData(Xex)).ToLowerInvariant();

        var source = GameSource.Resolve(iso);
        Assert.Equal(SourceKind.DiscImage, source.Kind);
        Assert.Equal(sha, source.XexSha256);
        Assert.Equal(Deep.Length + Big.Length + Xex.Length + 9, source.Size);

        var found = GameSource.Resolve(dir.Path);
        Assert.Equal(SourceKind.DiscImage, found.Kind);
        Assert.Equal(Path.GetFullPath(iso), found.Path);
    }

    [Fact]
    public void AnotherGamesDiscIsRefused()
    {
        using var dir = new TempDir();
        string iso = Sample(xex: DiscBuilder.Xex(0x41560817)).Write(Path.Combine(dir.Path, "other.iso"));
        var ex = Assert.Throws<GameSourceException>(() => GameSource.Resolve(iso));
        Assert.Contains("different game", ex.Message);
        Assert.Null(GameSource.FindDiscImage(dir.Path, maxDepth: 2));
    }

    [Fact]
    public void ADiscWithoutTheGameIsRefused()
    {
        using var dir = new TempDir();
        string iso = new DiscBuilder(0, DiscBuilder.File("video.wmv", Bytes(3000, 9))).Write(Path.Combine(dir.Path, "extras.iso"));
        var ex = Assert.Throws<GameSourceException>(() => GameSource.Resolve(iso));
        Assert.Contains("default.xex is missing", ex.Message);
    }

    [Fact]
    public void AFileThatIsNoDiscIsNotOpened()
    {
        using var dir = new TempDir();
        string file = Path.Combine(dir.Path, "notes.iso");
        File.WriteAllBytes(file, Bytes(200_000, 3));
        Assert.Null(XdvdfsImage.TryOpen(file));
        File.WriteAllBytes(file, []);
        Assert.Null(XdvdfsImage.TryOpen(file));
        Assert.Throws<GameSourceException>(() => GameSource.Resolve(file));
    }

    [Theory]
    [InlineData("entry-loops")]
    [InlineData("folder-loops")]
    [InlineData("file-past-end")]
    [InlineData("folder-past-end")]
    [InlineData("table-too-short")]
    [InlineData("name-dotdot")]
    [InlineData("name-slash")]
    [InlineData("name-empty")]
    public void ADamagedDiscFailsWithAMessage(string damage)
    {
        using var dir = new TempDir();
        var b = Sample();
        string iso = b.Write(Path.Combine(dir.Path, "game.iso"));
        long root = b.Tables[""];
        switch (damage)
        {
            case "entry-loops":
                // An entry that isn't the tree's root, its left child pointing back at itself.
                var record = b.Records.Where(r => r.Value > root && !r.Key.Contains('/')).First().Value;
                DiscBuilder.PatchU16(iso, record, (ushort)((record - root) / 4));
                break;
            case "folder-loops":
                DiscBuilder.PatchU32(iso, b.Records["media"] + 4, b.RootSector);
                DiscBuilder.PatchU32(iso, b.Records["media"] + 8, b.RootSize);
                break;
            case "file-past-end":
                DiscBuilder.PatchU32(iso, b.Records["media/big.bin"] + 8, 0x7FFFFFFF);
                break;
            case "folder-past-end":
                DiscBuilder.PatchU32(iso, b.Records["media"] + 4, 0x00FFFFFF);
                break;
            case "table-too-short":
                DiscBuilder.PatchU32(iso, b.Partition + 32 * XdvdfsImage.SectorSize + 0x18, 8);
                break;
            case "name-dotdot":
                DiscBuilder.Patch(iso, b.Records["zz"] + 14, ".."u8);
                break;
            case "name-slash":
                DiscBuilder.Patch(iso, b.Records["zz"] + 14, "z/"u8);
                break;
            case "name-empty":
                DiscBuilder.Patch(iso, b.Records["a.txt"] + 13, [0]);
                break;
        }
        using (var disc = XdvdfsImage.TryOpen(iso)!)
            Assert.Throws<InvalidDataException>(() => disc.ReadEntries());
        var ex = Assert.Throws<GameSourceException>(() => GameSource.FromDiscImage(iso));
        Assert.Contains("damaged", ex.Message);
        Assert.False(string.IsNullOrWhiteSpace(ex.Hint));
    }

    [Fact]
    public void TheDiscImageGoesInTheTomlAndComesBack()
    {
        using var dir = new TempDir();
        // The player's file with tables, as the game writes it: the key goes above them, where
        // TOML reads it as the top level's (at the end it would be [ui]'s).
        string toml = dir.File("game.toml", "# the player's\r\nvsync = true\r\n\r\n[gpu]\r\nresolution_scale_x = 3\r\n\r\n[ui]\r\nfullscreen = true\r\n");
        string image = Path.Combine(dir.Path, "Games (USA, Europe)", "NHL Légacy, #1.iso");
        GameSource.UseDiscImage(toml, image);
        string line = "title.game_root = \"" + image.Replace('\\', '/') + "\"";  // no backslashes to escape
        Assert.Equal("# the player's\r\nvsync = true\r\n" + line + "\r\n\r\n[gpu]\r\nresolution_scale_x = 3\r\n\r\n[ui]\r\nfullscreen = true\r\n",
            File.ReadAllText(toml));
        Assert.Equal(image, GameSource.DiscImageIn(toml));
        GameSource.UseDiscImage(toml, image + ".2");  // again: one line, replaced in place
        Assert.Single(File.ReadAllLines(toml), l => l.StartsWith("title.game_root", StringComparison.Ordinal));
        Assert.Equal(2, Array.IndexOf(File.ReadAllLines(toml), File.ReadAllLines(toml).First(l => l.StartsWith("title.game_root", StringComparison.Ordinal))));
    }

    [Fact]
    public void TheImageIsFoundAfterTheGameSavedItsSettings()
    {
        // The game saves its settings as tables (SDK 0.13, toml++): the launcher's top-level
        // line comes back as game_root under [title], in single quotes. The launcher must still
        // find it, and pointing the game at another image must change that line, not add a
        // dotted one above [title], which the game would refuse to read.
        using var dir = new TempDir();
        string image = Path.Combine(dir.Path, "Games", "NHL Legacy.iso");
        string saved = "[nhllegacy]\r\nframe_rate = 120\r\n\r\n[title]\r\ngame_root = '" + image.Replace('\\', '/') + "'\r\n";
        string toml = dir.File("game.toml", saved);
        Assert.Equal(image, GameSource.DiscImageIn(toml));
        GameSource.UseDiscImage(toml, image + ".2");
        Assert.Equal(saved.Replace("'" + image.Replace('\\', '/') + "'", "\"" + (image + ".2").Replace('\\', '/') + "\""),
            File.ReadAllText(toml));
        Assert.Equal(image + ".2", GameSource.DiscImageIn(toml));
        Assert.DoesNotContain(File.ReadAllLines(toml), l => l.StartsWith("title.", StringComparison.Ordinal));
    }

    [Fact]
    public void TheInstalledCopyIsTheImageTheTomlNames()
    {
        using var dir = new TempDir();
        string image = Sample().Write(Path.Combine(dir.Path, "disc", "game.iso"));
        string gameDir = Path.Combine(dir.Path, "game");
        Directory.CreateDirectory(gameDir);
        File.WriteAllBytes(Path.Combine(gameDir, "default.xex"), Xex);
        string toml = Path.Combine(dir.Path, "game.toml");

        Assert.Equal(SourceKind.Folder, GameSource.Installed(toml, gameDir)!.Kind);  // no key: the folder
        GameSource.UseDiscImage(toml, image);
        var installed = GameSource.Installed(toml, gameDir)!;
        Assert.Equal(SourceKind.DiscImage, installed.Kind);  // the key wins, as in the game
        Assert.True(installed.PlaysInPlace);
        Assert.Equal(Path.GetFullPath(image), installed.Path);
        File.Move(image, image + ".moved");
        Assert.Null(GameSource.Installed(toml, gameDir));  // the image is gone: nothing to play
        GameConfig.Remove(toml, "title.game_root");
        File.Delete(Path.Combine(gameDir, "default.xex"));
        Assert.Null(GameSource.Installed(toml, gameDir));
    }

    [Fact]
    public void TakesDefaultXexOutOfTheImage()
    {
        using var dir = new TempDir();
        string image = Sample(0x2080000).Write(Path.Combine(dir.Path, "game.iso"));
        string xex = GameSource.TakeXex(image, Path.Combine(dir.Path, "build", "game"));
        Assert.Equal(Path.Combine(dir.Path, "build", "game", "default.xex"), xex);
        Assert.Equal(Xex, File.ReadAllBytes(xex));
        string other = new DiscBuilder(0, DiscBuilder.File("video.wmv", Bytes(3000, 9))).Write(Path.Combine(dir.Path, "extras.iso"));
        Assert.Throws<GameSourceException>(() => GameSource.TakeXex(other, Path.Combine(dir.Path, "x")));
    }

    /// <summary>Progress&lt;T&gt; posts to the thread pool; this reports on the caller's thread.</summary>
    sealed class SyncProgress(Action<(long, long)> report) : IProgress<(long Done, long Total)>
    {
        public void Report((long Done, long Total) value) => report(value);
    }
}

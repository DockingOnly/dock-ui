using System.Buffers.Binary;
using System.Security.Cryptography;

namespace DockUi.Launcher;

public enum SourceKind
{
    /// <summary>An Xbox 360 STFS package (the file inside &lt;title ID&gt;\000D0000).</summary>
    Package,
    /// <summary>A folder holding an already unpacked copy (with default.xex).</summary>
    Folder,
    /// <summary>The game folder next to the launcher, unpacked earlier.</summary>
    Installed,
    /// <summary>An Xbox 360 disc image (.iso): a full dump or a trimmed one.</summary>
    DiscImage,
}

/// <summary>The player's copy of the game, checked to be the profile's game
/// (<see cref="GameProfile.TitleId"/>).</summary>
public sealed class GameSource
{
    static GameProfile Game => GameProfile.Current;

    public required SourceKind Kind { get; init; }
    public required string Path { get; init; }
    public required string DisplayName { get; init; }
    public required long Size { get; init; }
    public required string XexSha256 { get; init; }
    public byte[]? Thumbnail { get; init; }

    public bool IsKnownVersion => string.Equals(XexSha256, Game.KnownXexSha256, StringComparison.OrdinalIgnoreCase);

    /// <summary>A disc image the game is played from where it is (<see cref="GameProfile.DiscImageSetting"/>),
    /// rather than unpacked.</summary>
    public bool PlaysInPlace => Kind == SourceKind.DiscImage && Game.DiscImageSetting != null;

    /// <summary>The copy the game uses now: the disc image its .toml points it at, else the game
    /// folder unpacked earlier. Null when there is none, or it's gone or can't be read.</summary>
    public static GameSource? Installed() => Installed(AppPaths.GameSettings, AppPaths.GameDir);

    internal static GameSource? Installed(string toml, string gameDir)
    {
        try
        {
            if (DiscImageIn(toml) is { } image) return File.Exists(image) ? FromDiscImage(image) : null;
            if (File.Exists(System.IO.Path.Combine(gameDir, "default.xex"))) return FromFolder(gameDir);
        }
        catch (Exception ex) when (ex is GameSourceException or IOException or UnauthorizedAccessException) { }
        return null;
    }

    /// <summary>True when the game has a copy to play: the disc image it's pointed at is there, or
    /// a game folder was unpacked. Cheaper than <see cref="Installed()"/>: nothing is read.</summary>
    public static bool HasInstalledCopy => InstalledDiscImage() is { } image ? File.Exists(image) : AppPaths.GameUnpacked;

    /// <summary>The disc image the game's .toml points it at, whether or not it's still there;
    /// null when the game doesn't run from one.</summary>
    public static string? InstalledDiscImage() => DiscImageIn(AppPaths.GameSettings);

    internal static string? DiscImageIn(string toml) =>
        Game.DiscImageSetting is { } key && GameConfig.Get(toml, key) is { Length: > 0 } path
            ? path.Replace('/', System.IO.Path.DirectorySeparatorChar)
            : null;

    /// <summary>Points the game at a disc image (<see cref="GameProfile.DiscImageSetting"/> in
    /// its .toml), with forward slashes so the TOML string needs no escapes.</summary>
    public static void UseDiscImage(string image) => UseDiscImage(AppPaths.GameSettings, image);

    internal static void UseDiscImage(string toml, string image)
    {
        if (Game.DiscImageSetting is not { } key) return;
        GameConfig.Set(toml, key, "\"" + System.IO.Path.GetFullPath(image).Replace('\\', '/') + "\"");
    }

    /// <summary>Takes default.xex out of a disc image into a folder (for the recompile) and
    /// returns its path there.</summary>
    public static string TakeXex(string image, string folder)
    {
        using var disc = XdvdfsImage.TryOpen(image)
            ?? throw new GameSourceException("Your disc image can no longer be read.", "Was it moved or deleted?");
        var entry = disc.Find("default.xex")
            ?? throw new GameSourceException("The disc image doesn't hold a game (default.xex is missing).");
        Directory.CreateDirectory(folder);
        string dest = System.IO.Path.Combine(folder, "default.xex");
        using (var output = File.Create(dest)) disc.CopyTo(entry, output, null, CancellationToken.None);
        return dest;
    }

    /// <summary>Works out what the player pointed at: a package, a disc image, a folder with
    /// either somewhere inside it, or an unpacked copy. Throws <see cref="GameSourceException"/>
    /// with a message for the player when it is none of those.</summary>
    public static GameSource Resolve(string path)
    {
        if (File.Exists(path))
        {
            if (string.Equals(System.IO.Path.GetFileName(path), "default.xex", StringComparison.OrdinalIgnoreCase))
                return FromFolder(System.IO.Path.GetDirectoryName(path)!);
            if (StfsPackage.TryOpen(path) is { } pkg)
            {
                pkg.Dispose();
                return FromPackage(path);
            }
            if (XdvdfsImage.TryOpen(path) is { } disc)
            {
                disc.Dispose();
                return FromDiscImage(path);
            }
            throw Game.OnDisc
                ? new GameSourceException("That file isn't an Xbox 360 disc image or package.",
                    $"Pick the disc image of {Game.Title} (a .iso file).")
                : new GameSourceException("That file isn't an Xbox 360 package.",
                    $"Pick the file inside {Game.TitleIdHex}\\000D0000 (its name is a long string of letters and digits).");
        }
        if (Directory.Exists(path))
        {
            if (File.Exists(System.IO.Path.Combine(path, "default.xex")))
                return FromFolder(path);
            if (Game.OnDisc && FindDiscImage(path, maxDepth: 2) is { } image) return FromDiscImage(image);
            if (FindPackage(path, maxDepth: 4) is { } package) return FromPackage(package);
            if (!Game.OnDisc && FindDiscImage(path, maxDepth: 2) is { } image2) return FromDiscImage(image2);
            throw Game.OnDisc
                ? new GameSourceException($"No {Game.Title} disc image was found in that folder.",
                    "Pick the disc image itself (a .iso file), or the folder it's in.")
                : new GameSourceException($"No {Game.Title} package was found in that folder.",
                    $"Pick the {Game.TitleIdHex} folder, or the file inside {Game.TitleIdHex}\\000D0000.");
        }
        throw new GameSourceException("That file or folder no longer exists.");
    }

    public static GameSource FromDiscImage(string file)
    {
        using var disc = XdvdfsImage.TryOpen(file)
            ?? throw new GameSourceException("That file isn't an Xbox 360 disc image.",
                $"Pick the disc image of {Game.Title} (a .iso file).");
        IReadOnlyList<XdvdfsImage.Entry> entries;
        byte[] xex;
        try
        {
            entries = disc.ReadEntries();
            var xexEntry = disc.Find("default.xex")
                ?? throw new GameSourceException("The disc image doesn't hold a game (default.xex is missing).",
                    "It may be a disc of videos or demos rather than the game.");
            xex = disc.ReadFile(xexEntry);
        }
        catch (Exception ex) when (ex is InvalidDataException or IOException or EndOfStreamException)
        {
            throw new GameSourceException("The disc image looks damaged and can't be read.", ex.Message);
        }
        CheckXex(xex);
        return new GameSource
        {
            Kind = SourceKind.DiscImage,
            Path = System.IO.Path.GetFullPath(file),
            DisplayName = Game.Title,
            Size = disc.FilesSize,
            XexSha256 = Convert.ToHexString(SHA256.HashData(xex)).ToLowerInvariant(),
        };
    }

    public static GameSource FromPackage(string file)
    {
        using var pkg = StfsPackage.TryOpen(file)
            ?? throw new GameSourceException("That file isn't an Xbox 360 package.",
                $"Pick the file inside {Game.TitleIdHex}\\000D0000 (its name is a long string of letters and digits).");
        if (pkg.TitleId != Game.TitleId)
            throw new GameSourceException($"That package is “{pkg.DisplayName}”, not {Game.Title}.",
                $"Its title ID is {pkg.TitleId:X8}; this port needs {Game.TitleIdHex}.");

        List<StfsPackage.Entry> entries;
        try { entries = pkg.ReadEntries(); }
        catch (Exception ex) when (ex is IOException or ArgumentException or EndOfStreamException)
        {
            throw new GameSourceException("The package looks damaged and can't be read.", ex.Message);
        }
        var xexEntry = entries.FirstOrDefault(e => !e.IsDirectory
            && string.Equals(e.Path, "default.xex", StringComparison.OrdinalIgnoreCase))
            ?? throw new GameSourceException("The package doesn't contain the game (default.xex is missing).",
                "This may be a title update or other add-on rather than the game itself.");
        byte[] xex = pkg.ReadFile(xexEntry);
        CheckXex(xex);
        return new GameSource
        {
            Kind = SourceKind.Package,
            Path = file,
            DisplayName = string.IsNullOrWhiteSpace(pkg.DisplayName) ? Game.Title : pkg.DisplayName,
            Size = new FileInfo(file).Length,
            XexSha256 = Convert.ToHexString(SHA256.HashData(xex)).ToLowerInvariant(),
            Thumbnail = pkg.Thumbnail,
        };
    }

    public static GameSource FromFolder(string folder)
    {
        string full = System.IO.Path.GetFullPath(folder);
        byte[] xex = File.ReadAllBytes(System.IO.Path.Combine(full, "default.xex"));
        CheckXex(xex);
        bool installed = string.Equals(full.TrimEnd('\\'), AppPaths.GameDir.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase);
        long size = new DirectoryInfo(full).EnumerateFiles("*", SearchOption.AllDirectories).Sum(f => f.Length);
        return new GameSource
        {
            Kind = installed ? SourceKind.Installed : SourceKind.Folder,
            Path = full,
            DisplayName = Game.Title,
            Size = size,
            XexSha256 = Convert.ToHexString(SHA256.HashData(xex)).ToLowerInvariant(),
        };
    }

    /// <summary>Checks the XEX2 magic and the title ID in its execution info header.</summary>
    public static void CheckXex(byte[] xex)
    {
        if (xex.Length < 0x20 || !xex.AsSpan(0, 4).SequenceEqual("XEX2"u8))
            throw new GameSourceException("default.xex is damaged or not an Xbox 360 executable.");
        uint count = BinaryPrimitives.ReadUInt32BigEndian(xex.AsSpan(0x14));
        for (uint i = 0; i < count && 0x18 + i * 8 + 8 <= xex.Length; i++)
        {
            int at = (int)(0x18 + i * 8);
            uint key = BinaryPrimitives.ReadUInt32BigEndian(xex.AsSpan(at));
            if (key != 0x00040006) continue;  // execution info
            uint offset = BinaryPrimitives.ReadUInt32BigEndian(xex.AsSpan(at + 4));
            if (offset + 16 > xex.Length) break;
            uint title = BinaryPrimitives.ReadUInt32BigEndian(xex.AsSpan((int)offset + 12));
            if (title != Game.TitleId)
                throw new GameSourceException($"That's a different game, not {Game.Title}.",
                    $"Its title ID is {title:X8}; this port needs {Game.TitleIdHex}.");
            return;
        }
    }

    /// <summary>Looks for the game's disc image (a .iso holding its default.xex) in a folder and a
    /// few levels below it.</summary>
    public static string? FindDiscImage(string root, int maxDepth)
    {
        var options = new EnumerationOptions { RecurseSubdirectories = true, MaxRecursionDepth = maxDepth, IgnoreInaccessible = true };
        IEnumerable<string> files;
        try { files = Directory.EnumerateFiles(root, "*.iso", options); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
        foreach (string file in files)
        {
            try
            {
                using var disc = XdvdfsImage.TryOpen(file);
                if (disc?.Find("default.xex") is not { } xex || xex.Size < 0x20) continue;
                var head = disc.ReadFile(xex);
                CheckXex(head);
                return file;
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException or EndOfStreamException or GameSourceException) { }
        }
        return null;
    }

    /// <summary>Looks for the game's package in a folder and a few levels below it.</summary>
    public static string? FindPackage(string root, int maxDepth, IEnumerable<string>? skipDirs = null)
    {
        var skip = new HashSet<string>(skipDirs ?? [], StringComparer.OrdinalIgnoreCase);
        var options = new EnumerationOptions { RecurseSubdirectories = true, MaxRecursionDepth = maxDepth, IgnoreInaccessible = true };
        IEnumerable<string> files;
        try { files = Directory.EnumerateFiles(root, "*", options); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
        foreach (string file in files)
        {
            if (skip.Any(d => file.StartsWith(d + System.IO.Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))) continue;
            if (System.IO.Path.GetExtension(file).Length > 0) continue;  // packages have no extension
            try
            {
                if (new FileInfo(file).Length < 1 << 20) continue;
                using var pkg = StfsPackage.TryOpen(file);
                if (pkg?.TitleId == Game.TitleId) return file;
            }
            catch (IOException) { }
        }
        return null;
    }
}

public sealed class GameSourceException(string message, string? hint = null) : Exception(message)
{
    public string? Hint { get; } = hint;
}

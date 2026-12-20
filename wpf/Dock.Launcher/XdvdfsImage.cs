using System.Buffers.Binary;
using System.Text;

namespace DockUi.Launcher;

/// <summary>Reads files out of an Xbox 360 (or Xbox) disc image: the XDVDFS game partition of a
/// full dump (redump's XGD1, XGD2 and XGD3 layouts) or a trimmed image that holds only the
/// partition (extract-xiso's).</summary>
/// <remarks>
/// The partition starts with 32 empty sectors, then the volume descriptor: the magic
/// <c>MICROSOFT*XBOX*MEDIA</c>, the root directory's sector and size (little-endian), and the
/// magic again at 0x7EC. A directory is a binary tree of entries: the left and right child's
/// offsets in 4-byte units from the directory's start (0 for none), the start sector, the size,
/// the attributes (0x10 a directory), the name's length and the name. Entries are 4-byte aligned
/// and never cross a sector; 0xFF fills the rest of a sector. Sectors count from the partition.
/// A damaged image fails with <see cref="InvalidDataException"/>, never a hang: every directory
/// and entry is visited once, and every offset and size is checked against the file.
/// </remarks>
public sealed class XdvdfsImage : IDisposable
{
    public const int SectorSize = 2048;
    const int DescriptorSector = 32;
    const int MaxDepth = 64;
    const int MaxEntries = 1_000_000;
    const int MaxDirectoryBytes = 64 << 20;
    static ReadOnlySpan<byte> Magic => "MICROSOFT*XBOX*MEDIA"u8;

    /// <summary>Where the game partition starts, tried in this order: a trimmed image (0), then
    /// full dumps of XGD3, XGD2 and XGD1 discs.</summary>
    public static readonly IReadOnlyList<long> PartitionOffsets = [0, 0x2080000, 0xFD90000, 0x18300000];

    /// <summary>The console system update every Xbox 360 disc carries. A game never reads it, so
    /// unpacking leaves it out (as extract-xiso does).</summary>
    public const string SystemUpdateFolder = "$SystemUpdate";

    /// <summary>Whether an entry is the system update folder or inside it.</summary>
    public static bool InSystemUpdate(Entry e) =>
        e.Path.Equals(SystemUpdateFolder, StringComparison.OrdinalIgnoreCase) ||
        e.Path.StartsWith(SystemUpdateFolder + System.IO.Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    /// <summary>A file or folder on the disc. <see cref="Offset"/> is where its data starts in the
    /// image file.</summary>
    public sealed record Entry(string Path, bool IsDirectory, long Offset, long Size);

    readonly FileStream _stream;
    readonly uint _rootSector;
    readonly uint _rootSize;
    List<Entry>? _entries;

    public long PartitionOffset { get; }
    public long Length { get; }

    XdvdfsImage(FileStream stream, long partition, uint rootSector, uint rootSize)
    {
        _stream = stream;
        PartitionOffset = partition;
        Length = stream.Length;
        _rootSector = rootSector;
        _rootSize = rootSize;
    }

    /// <summary>Opens a disc image, or returns null if the file holds no XDVDFS partition at any
    /// known offset.</summary>
    public static XdvdfsImage? TryOpen(string path)
    {
        FileStream? stream = null;
        try
        {
            stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 16);
            var descriptor = new byte[SectorSize];
            foreach (long partition in PartitionOffsets)
            {
                long at = partition + (long)DescriptorSector * SectorSize;
                if (at + SectorSize > stream.Length) continue;
                stream.Position = at;
                stream.ReadExactly(descriptor);
                if (!descriptor.AsSpan(0, 20).SequenceEqual(Magic) || !descriptor.AsSpan(0x7EC, 20).SequenceEqual(Magic))
                    continue;
                uint rootSector = BinaryPrimitives.ReadUInt32LittleEndian(descriptor.AsSpan(0x14));
                uint rootSize = BinaryPrimitives.ReadUInt32LittleEndian(descriptor.AsSpan(0x18));
                var image = new XdvdfsImage(stream, partition, rootSector, rootSize);
                stream = null;  // the image owns it now
                return image;
            }
            return null;
        }
        catch (IOException) { return null; }
        catch (UnauthorizedAccessException) { return null; }
        finally { stream?.Dispose(); }
    }

    long SectorOffset(uint sector) => PartitionOffset + (long)sector * SectorSize;

    /// <summary>Every file and folder on the disc, folders before what they hold. Read once and
    /// kept.</summary>
    public IReadOnlyList<Entry> ReadEntries()
    {
        if (_entries != null) return _entries;
        var entries = new List<Entry>();
        var seenDirectories = new HashSet<uint>();
        var pending = new Stack<(uint Sector, uint Size, string Path, int Depth)>();
        pending.Push((_rootSector, _rootSize, "", 0));
        while (pending.Count > 0)
        {
            var (sector, size, path, depth) = pending.Pop();
            if (size == 0) continue;  // an empty folder
            if (!seenDirectories.Add(sector))
                throw new InvalidDataException($"The folder {Show(path)} is listed twice (a loop in the disc's tables).");
            if (depth > MaxDepth) throw new InvalidDataException($"The folders nest more than {MaxDepth} deep.");
            if (size > MaxDirectoryBytes) throw new InvalidDataException($"The folder {Show(path)}'s table is {size:N0} bytes, too large.");
            long start = SectorOffset(sector);
            if (start + size > Length) throw new InvalidDataException($"The folder {Show(path)} lies past the end of the image.");
            var table = new byte[size];
            _stream.Position = start;
            _stream.ReadExactly(table);

            // The tree's nodes, each visited once (a loop in a damaged table would otherwise spin).
            var seen = new HashSet<int>();
            var nodes = new Stack<int>();
            nodes.Push(0);
            var children = new List<(uint Sector, uint Size, string Path)>();
            while (nodes.Count > 0)
            {
                int at = nodes.Pop();
                if (!seen.Add(at)) throw new InvalidDataException($"The folder {Show(path)}'s table loops.");
                if (at + 14 > table.Length) throw new InvalidDataException($"An entry in {Show(path)} runs past its table.");
                ushort left = BinaryPrimitives.ReadUInt16LittleEndian(table.AsSpan(at));
                ushort right = BinaryPrimitives.ReadUInt16LittleEndian(table.AsSpan(at + 2));
                if (left == 0xFFFF && right == 0xFFFF && at == 0) break;  // a folder with nothing in it
                uint fileSector = BinaryPrimitives.ReadUInt32LittleEndian(table.AsSpan(at + 4));
                uint fileSize = BinaryPrimitives.ReadUInt32LittleEndian(table.AsSpan(at + 8));
                byte attributes = table[at + 12];
                int nameLength = table[at + 13];
                if (nameLength == 0 || at + 14 + nameLength > table.Length)
                    throw new InvalidDataException($"An entry's name in {Show(path)} is damaged.");
                string name = Encoding.Latin1.GetString(table, at + 14, nameLength);
                CheckName(name, path);
                string full = path.Length == 0 ? name : path + System.IO.Path.DirectorySeparatorChar + name;
                bool isDirectory = (attributes & 0x10) != 0;
                long offset = SectorOffset(fileSector);
                if (!isDirectory && offset + fileSize > Length)
                    throw new InvalidDataException($"{Show(full)} lies past the end of the image.");
                entries.Add(new Entry(full, isDirectory, offset, fileSize));
                if (entries.Count > MaxEntries) throw new InvalidDataException($"The disc lists more than {MaxEntries:N0} files.");
                if (isDirectory) children.Add((fileSector, fileSize, full));
                if (left != 0 && left != 0xFFFF) nodes.Push(left * 4);
                if (right != 0 && right != 0xFFFF) nodes.Push(right * 4);
            }
            foreach (var child in children) pending.Push((child.Sector, child.Size, child.Path, depth + 1));
        }
        // Folders before their files, and an order that reads the disc from start to end.
        _entries = entries.OrderBy(e => e.IsDirectory ? 0 : 1).ThenBy(e => e.IsDirectory ? e.Path.Length : e.Offset).ToList();
        return _entries;
    }

    static string Show(string path) => path.Length == 0 ? "at the disc's root" : $"“{path}”";

    /// <summary>A name the disc gives is used as a file name when unpacking, so it must not reach
    /// outside the folder it's unpacked into.</summary>
    static void CheckName(string name, string folder)
    {
        if (name is "." or ".." || name.IndexOfAny(['/', '\\', ':', '\0']) >= 0 ||
            name.IndexOfAny(System.IO.Path.GetInvalidFileNameChars()) >= 0)
            throw new InvalidDataException($"An entry in {Show(folder)} has a name no file can have.");
    }

    /// <summary>The file at a path on the disc (case ignored), or null.</summary>
    public Entry? Find(string path)
    {
        string wanted = path.Replace('/', System.IO.Path.DirectorySeparatorChar).Replace('\\', System.IO.Path.DirectorySeparatorChar);
        return ReadEntries().FirstOrDefault(e => !e.IsDirectory && string.Equals(e.Path, wanted, StringComparison.OrdinalIgnoreCase));
    }

    /// <summary>Reads one file into memory.</summary>
    public byte[] ReadFile(Entry entry)
    {
        if (entry.Size > Array.MaxLength) throw new InvalidDataException($"{entry.Path} is too large to read into memory.");
        var data = new byte[entry.Size];
        _stream.Position = entry.Offset;
        _stream.ReadExactly(data);
        return data;
    }

    /// <summary>Copies one file to a stream, reporting each piece's length.</summary>
    public void CopyTo(Entry entry, Stream output, Action<int>? advanced, CancellationToken cancel)
    {
        var buffer = new byte[1 << 20];
        _stream.Position = entry.Offset;
        long remaining = entry.Size;
        while (remaining > 0)
        {
            cancel.ThrowIfCancellationRequested();
            int n = (int)Math.Min(remaining, buffer.Length);
            _stream.ReadExactly(buffer, 0, n);
            output.Write(buffer, 0, n);
            remaining -= n;
            advanced?.Invoke(n);
        }
    }

    /// <summary>The bytes the game's files add up to: what <see cref="ExtractAll"/> writes.</summary>
    public long FilesSize => ReadEntries().Where(e => !e.IsDirectory && !InSystemUpdate(e)).Sum(e => e.Size);

    /// <summary>Extracts the game's files into outDir (everything but the system update),
    /// reporting (bytesDone, bytesTotal).</summary>
    public void ExtractAll(string outDir, IProgress<(long Done, long Total)>? progress, CancellationToken cancel)
    {
        var entries = ReadEntries().Where(e => !InSystemUpdate(e)).ToList();
        long total = FilesSize;
        long done = 0, reported = 0;
        Directory.CreateDirectory(outDir);
        foreach (var entry in entries)
        {
            cancel.ThrowIfCancellationRequested();
            string dest = System.IO.Path.Combine(outDir, entry.Path);
            if (entry.IsDirectory)
            {
                Directory.CreateDirectory(dest);
                continue;
            }
            Directory.CreateDirectory(System.IO.Path.GetDirectoryName(dest)!);
            using (var output = new FileStream(dest, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 16))
            {
                output.SetLength(entry.Size);
                CopyTo(entry, output, n =>
                {
                    done += n;
                    if (done - reported >= 16 << 20) { reported = done; progress?.Report((done, total)); }
                }, cancel);
            }
        }
        progress?.Report((done, total));
    }

    public void Dispose() => _stream.Dispose();
}

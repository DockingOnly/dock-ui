using System.Diagnostics;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;

namespace DockUi.Launcher;

/// <summary>Installs a newer release from GitHub over this folder (Update now).
///
/// The release zip (tools/make_release.ps1) is downloaded into .update\ next to the launcher,
/// checked against the SHA-256 GitHub lists for it, and unpacked there. Then each top-level
/// file and folder the release ships (the launcher, buildkit\, licenses\, README.txt,
/// recomplauncher.json, and whatever else the game ships) is swapped in: the old one is moved to
/// .update\old\ and the new one moved into place. Moves on one drive are renames, so this takes
/// a moment and can be undone if one fails; Windows lets a running program's file be renamed,
/// which is how the launcher replaces itself. Everything the player owns stays: the game folder,
/// &lt;Id&gt;.exe, &lt;Id&gt;.toml, &lt;Id&gt;.build.json, launcher.json, logs, reports, the profile's
/// <see cref="GameProfile.PlayerOwned"/>, and the user data in Documents. A game with player files
/// inside a folder a release replaces keeps them with <see cref="GameProfile.UpdateEntry"/>. The
/// new launcher starts, deletes .update\ and offers to rebuild the game.</summary>
public static class Updater
{
    public sealed record Asset(string Name, string Url, long Size, string? Sha256);

    static GameProfile Game => GameProfile.Current;

    /// <summary>What a release names the launcher (AssemblyName in the launcher's .csproj).</summary>
    static string LauncherExe => Game.LauncherName + ".exe";

    static string Root => Path.Combine(AppPaths.BaseDir, ".update");
    static string OldDir => Path.Combine(Root, "old");
    static string NewDir => Path.Combine(Root, "new");
    static string DoneFile => Path.Combine(Root, "updated.json");
    static string KeepFile => Path.Combine(Root, "KEEP.txt");

    /// <summary>The player's, never replaced even if a release held one.</summary>
    static HashSet<string> PlayerOwned() => new(
        ["game", Game.ExeName, Game.Id + ".toml", Game.Id + ".build.json", "launcher.json", "logs", "reports", ".update",
         .. Game.PlayerOwned],
        StringComparer.OrdinalIgnoreCase);

    public sealed class UpdateException(string message) : Exception(message);

    public sealed record Done(string Version, string? Url);

    static Task _cleanup = Task.CompletedTask;

    /// <summary>Set when undoing a failed swap couldn't move everything back: then nothing in
    /// .update\ is deleted, since player files a <see cref="GameProfile.UpdateEntry"/> moved may be
    /// in .update\new.</summary>
    static bool _undoIncomplete;

    /// <summary>At startup: what the last update installed (null if none), and removes .update\
    /// in the background. The launcher that ran the update may still be closing, holding its
    /// old file, so this tries for a while.</summary>
    public static Done? FinishPending()
    {
        if (!Directory.Exists(Root) || File.Exists(KeepFile)) return null;
        Done? done = Json.Load<Done>(DoneFile);
        _cleanup = Task.Run(async () =>
        {
            for (int attempt = 0; attempt < 30; attempt++)
            {
                try
                {
                    if (!Directory.Exists(Root)) return;
                    foreach (var f in new DirectoryInfo(Root).EnumerateFiles("*", SearchOption.AllDirectories))
                        f.Attributes = FileAttributes.Normal;  // read-only files would stop the delete
                    Directory.Delete(Root, recursive: true);
                    return;
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    await Task.Delay(500);
                }
            }
        });
        return done;
    }

    /// <summary>The release's Windows zip from GitHub's answer (null when it has none). Only a
    /// download from this repository's own releases is accepted.</summary>
    public static Asset? FindZip(JsonElement release)
    {
        if (!release.TryGetProperty("assets", out var assets) || assets.ValueKind != JsonValueKind.Array) return null;
        string prefix = $"{Project.RepoUrl}/releases/download/";
        Asset? best = null;
        foreach (var a in assets.EnumerateArray())
        {
            string name = a.TryGetProperty("name", out var n) ? n.GetString() ?? "" : "";
            string url = a.TryGetProperty("browser_download_url", out var u) ? u.GetString() ?? "" : "";
            if (!name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) || !url.StartsWith(prefix, StringComparison.Ordinal)) continue;
            long size = a.TryGetProperty("size", out var s) && s.TryGetInt64(out long sz) ? sz : 0;
            string? sha = a.TryGetProperty("digest", out var d) && d.ValueKind == JsonValueKind.String && d.GetString() is { } digest
                          && digest.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase) ? digest[7..].ToLowerInvariant() : null;
            var asset = new Asset(name, url, size, sha);
            if (name.EndsWith(Game.ReleaseZipSuffix, StringComparison.OrdinalIgnoreCase)) return asset;
            best ??= asset;
        }
        return best;
    }

    /// <summary>Downloads, checks and installs release. progress gets 0..1 and what is happening.
    /// Returns the new launcher's path, to start in place of this one. Throws UpdateException
    /// with a message for the player when it can't; then nothing in the folder has changed.
    /// Cancelling works until the files start moving.</summary>
    public static async Task<string> InstallAsync(Project.Release release, Action<double, string> progress, CancellationToken ct)
    {
        if (release.Zip is not { } zip)
            throw new UpdateException("This release has no Windows download on GitHub.");
        await _cleanup;
        if (File.Exists(KeepFile))
            throw new UpdateException($"An earlier update left files to put back in {Root} (KEEP.txt says how). Sort that out first.");
        try
        {
            if (Directory.Exists(Root)) Directory.Delete(Root, recursive: true);
            Directory.CreateDirectory(Root);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            throw new UpdateException($"Couldn't clear the .update folder: {ex.Message}");
        }
        File.SetAttributes(Root, File.GetAttributes(Root) | FileAttributes.Hidden);
        _undoIncomplete = false;

        string zipPath = Path.Combine(Root, zip.Name);
        try
        {
            await DownloadAsync(zip, zipPath, release.Version, progress, ct);
            progress(1, "Unpacking");
            string root = await Task.Run(() => Unpack(zipPath, ct), ct);
            CheckRelease(root, release.Version);
            File.Delete(zipPath);
            ct.ThrowIfCancellationRequested();
            progress(1, "Installing");
            await Task.Run(() => Swap(root, AppPaths.BaseDir, OldDir, Game.UpdateEntry));
            Json.Save(DoneFile, new Done(release.Version.ToString(), release.Url));
            return Path.Combine(AppPaths.BaseDir, LauncherExe);
        }
        catch (Exception ex) when (ex is not UpdateException)
        {
            CleanUpFailed();
            if (ex is OperationCanceledException) throw;
            throw new UpdateException(ex switch
            {
                HttpRequestException or TaskCanceledException => "The download stopped: " + ex.Message,
                InvalidDataException => "The download isn't a readable zip file.",
                _ => ex.Message,
            });
        }
        catch (UpdateException)
        {
            CleanUpFailed();
            throw;
        }
    }

    static async Task DownloadAsync(Asset zip, string path, Version version, Action<double, string> progress, CancellationToken ct)
    {
        using var http = new HttpClient { Timeout = Timeout.InfiniteTimeSpan };
        http.DefaultRequestHeaders.UserAgent.ParseAdd(Game.UserAgentOrDefault);
        using var response = await http.GetAsync(zip.Url, HttpCompletionOption.ResponseHeadersRead, ct);
        response.EnsureSuccessStatusCode();
        long total = response.Content.Headers.ContentLength ?? zip.Size;
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        await using (var input = await response.Content.ReadAsStreamAsync(ct))
        await using (var output = File.Create(path))
        {
            var buffer = new byte[1 << 17];
            long done = 0;
            var clock = Stopwatch.StartNew();
            int read;
            // A stalled connection never ends on its own: give up after a minute without data.
            using var stall = CancellationTokenSource.CreateLinkedTokenSource(ct);
            while (true)
            {
                stall.CancelAfter(TimeSpan.FromSeconds(60));
                try { read = await input.ReadAsync(buffer, stall.Token); }
                catch (OperationCanceledException) when (!ct.IsCancellationRequested)
                {
                    throw new UpdateException("The download stopped: GitHub sent nothing for a minute.");
                }
                if (read == 0) break;
                await output.WriteAsync(buffer.AsMemory(0, read), ct);
                sha.AppendData(buffer, 0, read);
                done += read;
                if (clock.ElapsedMilliseconds > 100 || done == total)
                {
                    clock.Restart();
                    progress(total > 0 ? (double)done / total : 0,
                        total > 0 ? $"Downloading {version} · {done / 1048576.0:N0} of {total / 1048576.0:N0} MB" : $"Downloading {version}");
                }
            }
            if (zip.Size > 0 && done != zip.Size)
                throw new UpdateException($"The download ended early ({done / 1048576.0:N0} of {zip.Size / 1048576.0:N0} MB).");
        }
        string hash = Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant();
        if (zip.Sha256 != null && hash != zip.Sha256)
            throw new UpdateException("The download doesn't match the checksum GitHub lists for it, so it wasn't installed.");
    }

    /// <summary>Unpacks into .update\new and returns the folder holding the launcher (the zip's
    /// root, or its one top folder if someone repacked it that way).</summary>
    static string Unpack(string zipPath, CancellationToken ct)
    {
        string dest = Path.GetFullPath(NewDir) + Path.DirectorySeparatorChar;
        using (var archive = ZipFile.OpenRead(zipPath))
        {
            foreach (var entry in archive.Entries)
            {
                ct.ThrowIfCancellationRequested();
                string target = Path.GetFullPath(Path.Combine(dest, entry.FullName));
                if (!target.StartsWith(dest, StringComparison.OrdinalIgnoreCase))
                    throw new UpdateException($"The download holds a file outside its folder ({entry.FullName}), so it wasn't installed.");
                if (entry.FullName.EndsWith('/') || entry.FullName.EndsWith('\\'))
                {
                    Directory.CreateDirectory(target);
                    continue;
                }
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                entry.ExtractToFile(target, overwrite: true);
            }
        }
        if (File.Exists(Path.Combine(NewDir, LauncherExe))) return NewDir;
        var dirs = Directory.GetDirectories(NewDir);
        if (dirs.Length == 1 && Directory.GetFiles(NewDir).Length == 0 && File.Exists(Path.Combine(dirs[0], LauncherExe))) return dirs[0];
        throw new UpdateException($"The download has no {LauncherExe}, so it wasn't installed.");
    }

    static void CheckRelease(string root, Version version)
    {
        var kit = Json.Load<KitInfo>(Path.Combine(root, "buildkit", "kit.json"));
        if (kit == null || !Project.TryParse(kit.Version, out var v))
            throw new UpdateException("The download has no buildkit, so it wasn't installed.");
        if (v != version)
            throw new UpdateException($"The download holds version {kit.Version}, not {version}, so it wasn't installed.");
    }

    /// <summary>Moves the release's files into place, keeping the old ones in .update\old.
    /// If any move fails, the ones already made are undone.</summary>
    internal static void Swap(string root, string liveDir, string oldDir, Func<UpdateSwap, bool>? hook)
    {
        Directory.CreateDirectory(oldDir);
        var moves = new List<(string From, string To)>();
        var after = new List<Action>();
        var playerOwned = PlayerOwned();
        try
        {
            foreach (string entry in Directory.EnumerateFileSystemEntries(root).ToList())
            {
                string name = Path.GetFileName(entry);
                string target = Path.Combine(liveDir, name);
                if (hook != null && hook(new UpdateSwap(name, entry, target, moves, after))) continue;
                if (playerOwned.Contains(name)) continue;
                if (File.Exists(target) || Directory.Exists(target)) Move(target, Path.Combine(oldDir, name), moves);
                Move(entry, target, moves);
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            for (int i = moves.Count - 1; i >= 0; i--)
            {
                try { MoveOnce(moves[i].To, moves[i].From); }
                catch (Exception) { _undoIncomplete = true; }  // best effort; the rest still goes back
            }
            throw new UpdateException(
                $"A file in the launcher's folder is in use ({ex.Message}). Close the game and anything else using that folder, then try again.");
        }
        foreach (var action in after)
        {
            try { action(); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }  // the update itself is done
        }
    }

    /// <summary>A virus scanner looking at a new file can hold it for a moment: tries for about two seconds.</summary>
    internal static void Move(string from, string to, List<(string, string)> moves)
    {
        for (int attempt = 1; ; attempt++)
        {
            try
            {
                MoveOnce(from, to);
                moves.Add((from, to));
                return;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException && attempt < 10)
            {
                Thread.Sleep(200);
            }
        }
    }

    static void MoveOnce(string from, string to)
    {
        if (Directory.Exists(from)) Directory.Move(from, to);
        else File.Move(from, to);
    }

    /// <summary>After a failed update: removes the download, but keeps .update\old if an undo
    /// left anything there, marked with KEEP.txt so no clean-up deletes it.</summary>
    static void CleanUpFailed()
    {
        try
        {
            if (_undoIncomplete)
            {
                File.WriteAllText(KeepFile,
                    "An update couldn't be undone completely. The files in the \"old\" folder belong next to the launcher: " +
                    "move them back. " + (Game.UndoIncompleteHint is { Length: > 0 } hint ? hint + " " : "") +
                    "Then delete this .update folder.\r\n");
                return;
            }
            bool oldLeft = Directory.Exists(OldDir) && Directory.EnumerateFileSystemEntries(OldDir).Any();
            if (!oldLeft) { if (Directory.Exists(Root)) Directory.Delete(Root, recursive: true); }
            else
            {
                if (Directory.Exists(NewDir)) Directory.Delete(NewDir, recursive: true);
                File.WriteAllText(KeepFile,
                    "An update couldn't be undone completely. The files in the \"old\" folder belong next to the launcher: " +
                    "move them back, then delete this .update folder.\r\n");
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
}

/// <summary>One top-level entry of a release, as an update is about to swap it in, handed to
/// <see cref="GameProfile.UpdateEntry"/>. A game uses it to keep player files that live inside a
/// folder a release replaces (move them into <see cref="NewEntry"/> with <see cref="Move"/>, so
/// they travel with the swap and back on an undo), or to refresh a readme in a player-owned
/// folder (<see cref="AfterSwap"/>).</summary>
public sealed class UpdateSwap
{
    readonly List<(string From, string To)> _moves;
    readonly List<Action> _after;

    internal UpdateSwap(string name, string newEntry, string liveEntry, List<(string, string)> moves, List<Action> after)
    {
        Name = name;
        NewEntry = newEntry;
        LiveEntry = liveEntry;
        _moves = moves;
        _after = after;
    }

    /// <summary>The entry's name: "roster", "mods", "README.txt".</summary>
    public string Name { get; }
    /// <summary>The release's copy, in .update\new.</summary>
    public string NewEntry { get; }
    /// <summary>Where it goes, next to the launcher (it may not exist yet).</summary>
    public string LiveEntry { get; }

    /// <summary>Moves a file or folder as part of the update: undone, with the rest, if the update
    /// fails. Throws an IOException when it can't, which fails the update.</summary>
    public void Move(string from, string to) => Updater.Move(from, to, _moves);

    /// <summary>Runs once every entry is in place. IO errors in it are ignored: the update is done
    /// by then, so keep it to things like readmes.</summary>
    public void AfterSwap(Action action) => _after.Add(action);
}

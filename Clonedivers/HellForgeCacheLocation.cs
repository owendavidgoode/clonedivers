using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Clonedivers;

/// <summary>Resolves explicit per-install cache locations without following linked paths.</summary>
public static class HellForgeCacheLocation
{
    public static string Resolve(string installRoot) => Resolve(installRoot,
#if !LINUX_NATIVE_LAUNCHER
        ReadLocations()
#else
        new Dictionary<string, string>()
#endif
    );

#if !LINUX_NATIVE_LAUNCHER
    static Dictionary<string, string> ReadLocations()
    {
        var path = PreferencesPath();
        return HellForgePreferences.Load(path).CacheLocations;
    }

    static string PreferencesPath()
    {
        var path = HellForgePreferences.FilePath;
        FileSafety.RejectLink(path);
        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(path)!);
        return path;
    }

    // Offline relocation. Keep the original intact as rollback material, including on a
    // cross-volume move. Only the final, same-directory renames publish data and preferences.
    internal static void Relocate(string installRoot, string destination, CancellationToken ct,
        Func<string, long>? availableBytes = null)
    {
        var root = Normalize(installRoot);
        ct.ThrowIfCancellationRequested();
        var prefs = PreferencesPath();
        var preferences = HellForgePreferences.Load(prefs);
        var locations = preferences.CacheLocations;
        var previous = File.Exists(prefs) ? File.ReadAllText(prefs) : null;
        var source = Resolve(root, locations);
        var target = Resolve(root, new Dictionary<string, string> { [root] = destination });
        if (PlatformPaths.Comparer.Equals(source, target)) return;
        if (Within(target, source) || Within(source, target) || Directory.Exists(target) || Within(prefs, source) || Within(prefs, target))
            throw new InvalidDataException("Choose a new cache folder outside the current cache.");

        var key = locations.Keys.SingleOrDefault(k => PlatformPaths.Comparer.Equals(Normalize(k), root)) ?? root;
        locations[key] = target;
        var document = previous == null ? JsonSerializer.SerializeToNode(preferences, HellForgePack.Json)!.AsObject()
            : JsonNode.Parse(previous)!.AsObject();
        var property = document.Select(p => p.Key).SingleOrDefault(k => k.Equals("CacheLocations", StringComparison.OrdinalIgnoreCase));
        document[property ?? "CacheLocations"] = JsonSerializer.SerializeToNode(locations);
        var updated = JsonSerializer.SerializeToUtf8Bytes(document);
        if (updated.Length > 64 * 1024) throw new InvalidDataException("Updated preferences exceed the size limit.");

        var parent = Path.GetDirectoryName(target)!;
        var entries = Inventory(source, ct);
        Directory.CreateDirectory(parent);
        long free = (availableBytes == null ? HellForgePack.AvailableExportBytes(parent) : availableBytes(parent))
            ?? throw new IOException("Could not determine available space on the destination volume.");
        if (free < 0) throw new IOException("Invalid available space on the destination volume.");
        foreach (var entry in entries)
        {
            if (free < entry.Bytes) throw new IOException("Not enough available space to relocate the cache.");
            free -= entry.Bytes;
        }
        var staging = FileSafety.Child(parent, $".relocate-{Guid.NewGuid():N}");
        Directory.CreateDirectory(staging);
        bool published = false;
        try
        {
            foreach (var entry in entries)
            {
                ct.ThrowIfCancellationRequested();
                var dest = Path.Combine(staging, entry.Relative);
                FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(dest)!);
                FileSafety.RejectLink(dest);
                if (entry.Directory) { Directory.CreateDirectory(dest); continue; }
                var from = Path.Combine(source, entry.Relative);
                FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(from)!);
                FileSafety.RejectLink(from);
                using var input = File.OpenRead(from);
                using (var output = new FileStream(dest, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    input.CopyTo(output);
                    output.Flush(true);
                }
                input.Position = 0;
                using (var copy = File.OpenRead(dest))
                    if (copy.Length != entry.Bytes || !SHA256.HashData(input).AsSpan().SequenceEqual(SHA256.HashData(copy)))
                        throw new IOException("Cache copy verification failed.");
                File.SetLastWriteTimeUtc(dest, entry.Modified);
            }
            if (!entries.SequenceEqual(Inventory(source, ct)))
                throw new IOException("Cache changed during relocation.");
            ct.ThrowIfCancellationRequested();
            FileSafety.RejectLinkedAncestors(staging);
            if (previous != (File.Exists(prefs) ? File.ReadAllText(prefs) : null))
                throw new IOException("Preferences changed during relocation.");
            Directory.Move(staging, target);
            published = true;
            FileSafety.WriteAtomic(prefs, updated);
        }
        catch
        {
            // Only remove the tree this operation created, never merge into or clean an existing cache.
            if (published) Directory.Move(target, staging);
            Directory.Delete(staging, recursive: true);
            throw;
        }
    }

    static (string Relative, bool Directory, long Bytes, DateTime Modified)[] Inventory(string root, CancellationToken ct)
    {
        var entries = new List<(string Relative, bool Directory, long Bytes, DateTime Modified)>();
        var pending = new Stack<DirectoryInfo>();
        pending.Push(new DirectoryInfo(root));
        while (pending.TryPop(out var directory))
        {
            FileSafety.RejectLink(directory.FullName);
            foreach (var item in directory.EnumerateFileSystemInfos())
            {
                ct.ThrowIfCancellationRequested();
                FileSafety.RejectLink(item.FullName);
                if (item is DirectoryInfo child) pending.Push(child);
                entries.Add((Path.GetRelativePath(root, item.FullName), item is DirectoryInfo,
                    item is FileInfo file ? file.Length : 0, item.LastWriteTimeUtc));
            }
        }
        return entries.OrderBy(e => e.Relative, StringComparer.Ordinal).ToArray();
    }
#endif

    internal static string Resolve(string installRoot, IReadOnlyDictionary<string, string>? locations)
    {
        var root = Normalize(installRoot);
        string? selected = null;
        var seen = new HashSet<string>(PlatformPaths.Comparer);
        if (locations is null) throw new InvalidDataException("Cache locations cannot be null.");
        foreach (var (installation, cache) in locations)
        {
            var configuredRoot = Normalize(installation);
            if (!seen.Add(configuredRoot)) throw new InvalidDataException("Duplicate cache location for the same installation.");
            if (string.Equals(root, configuredRoot, PlatformPaths.Comparison)) selected = Normalize(cache);
        }
        var result = selected is null
            ? Path.Combine(Path.GetDirectoryName(root)!, "Clonedivers-HellForge-cache")
            : Normalize(selected);
        if (Within(result, root) || Within(root, result))
            throw new InvalidDataException("The cache and installation folders must not overlap.");
        // Check every existing ancestor, including a linked cache root. Never resolve links
        // into an approved destination: a persisted override must name its canonical path.
        // A saved installation identity may itself be a junction. Never traverse it to
        // select the cache, or permit a cache inside its physical installation.
        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(root)!);
        if (File.Exists(root)) throw new InvalidDataException("Installation path is not a directory.");
        if (new DirectoryInfo(root).LinkTarget != null)
        {
            var physical = new DirectoryInfo(root).ResolveLinkTarget(true)?.FullName;
            if (physical == null || Within(result, physical) || Within(physical, result))
                throw new InvalidDataException("Cache overlaps a linked installation.");
        }
        CheckDirectory(result);
        return result;
    }

    static void CheckDirectory(string path)
    {
        for (var dir = new DirectoryInfo(path); dir != null; dir = dir.Parent)
        {
            FileSafety.RejectLink(dir.FullName);
            if (File.Exists(dir.FullName)) throw new InvalidDataException("A cache or installation ancestor is a file.");
        }
    }

    static bool Within(string child, string parent) =>
        string.Equals(child, parent, PlatformPaths.Comparison) ||
        child.StartsWith(parent + Path.DirectorySeparatorChar, PlatformPaths.Comparison);

    static string Normalize(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || !Path.IsPathFullyQualified(path) ||
            path != path.Trim() || path.StartsWith(@"\\", StringComparison.Ordinal) || path.StartsWith("//", StringComparison.Ordinal))
            throw new InvalidDataException("Choose a full local directory path for the cache and installation.");
        var parts = path[Path.GetPathRoot(path)!.Length..].Split(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
        if (parts.Any(p => p == ".." || (OperatingSystem.IsWindows() && p != "." &&
            (p.Contains(':') || p.EndsWith(' ') || p.EndsWith('.')))))
            throw new InvalidDataException("Cache and installation paths must not contain parent traversal or aliases.");
        var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        if (full.StartsWith(@"\\", StringComparison.Ordinal))
            throw new InvalidDataException("Choose a local directory path, not a network or device path.");
        if (Path.GetDirectoryName(full) is null)
            throw new InvalidDataException("Choose a directory, not a drive root, for the cache and installation.");
        return full;
    }
}

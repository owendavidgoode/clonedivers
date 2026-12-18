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
        var path = HellForgePreferences.FilePath;
        FileSafety.RejectLink(path);
        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(path)!);
        return HellForgePreferences.Load(path).CacheLocations;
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

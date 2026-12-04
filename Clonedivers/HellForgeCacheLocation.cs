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
        var preferencesPath = HellForgePreferences.FilePath;
        FileSafety.RejectLink(preferencesPath);
        for (var directory = new DirectoryInfo(Path.GetDirectoryName(preferencesPath)!); directory != null; directory = directory.Parent)
            FileSafety.RejectLink(directory.FullName);
        return HellForgePreferences.Load(preferencesPath).CacheLocations;
    }
#endif

    internal static string Resolve(string installRoot, IReadOnlyDictionary<string, string>? locations)
    {
        var root = Normalize(installRoot);
        string? selected = null;
        var seen = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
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
        for (var directory = new DirectoryInfo(result); directory != null; directory = directory.Parent)
            FileSafety.RejectLink(directory.FullName);
        if (File.Exists(result)) throw new InvalidDataException("The cache location must be a directory.");
        return result;
    }

    static bool Within(string child, string parent) =>
        string.Equals(child, parent, PlatformPaths.Comparison) ||
        child.StartsWith(parent + Path.DirectorySeparatorChar, PlatformPaths.Comparison);

    static string Normalize(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || !Path.IsPathFullyQualified(path) ||
            path != path.Trim() || path.StartsWith(@"\\", StringComparison.Ordinal))
            throw new InvalidDataException("Choose a full local directory path for the cache and installation.");
        var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
        if (full.StartsWith(@"\\", StringComparison.Ordinal))
            throw new InvalidDataException("Choose a local directory path, not a network or device path.");
        if (Path.GetDirectoryName(full) is null)
            throw new InvalidDataException("Choose a directory, not a drive root, for the cache and installation.");
        return full;
    }
}

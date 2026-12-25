using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace Clonedivers;

/// <summary>Validated, source-scoped metadata for offline use. Test feeds never replace the public cache.</summary>
public static class ManifestStore
{
    public const string ProfileFeed = "https://raw.githubusercontent.com/owendavidgoode/clonedivers/main/manifest-v3-current.json";
    const string PublicCacheFile = "metadata-public-v3.json";

    // Keep a usable profile pack during a feed outage, but do not lose the independent
    // launcher upgrade advertised by the legacy fallback. CanSelfUpdate still checks
    // the release URL, version and digest before the UI offers it.
    // Without saved profiles the frozen legacy pack (built for an older game) must not become current.
    public static Manifest PreserveProfiles(Manifest? saved, Manifest fresh)
    {
        ValidateForUse(fresh);
        if (saved?.Format == 3 && fresh.Format < 3) return new Manifest { Format = saved.Format, Pack = saved.Pack, App = fresh.App ?? saved.App };
        if (LegacyFallbacks.TryGetValue(fresh, out _)) throw new InvalidDataException("The profile feed is unavailable. Pack information will load when it responds.");
        return fresh;
    }

    static readonly System.Runtime.CompilerServices.ConditionalWeakTable<Manifest, object> LegacyFallbacks = new();
    internal static Manifest MarkLegacyFallback(Manifest manifest) { if (manifest.Format < 3) LegacyFallbacks.AddOrUpdate(manifest, manifest); return manifest; }

    public static void ValidateForUse(Manifest manifest)
    {
        if (manifest.Pack?.Files is not { Count: > 0 } files)
            throw new InvalidDataException("Pack information is incomplete. Using previously saved information if available.");
        long total = 0;
        foreach (var file in files)
        {
            if (file == null || file.Size < 0 || file.Size > long.MaxValue - total)
                throw new InvalidDataException("Invalid total pack size.");
            total += file.Size;
        }
        if (!manifest.Pack.IsPublished || !manifest.Pack.IsPerFile)
            throw new InvalidDataException("Pack information is incomplete. Using previously saved information if available.");
    }

    public static string CachePath(string? source, string? directory = null)
    {
        directory ??= Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Clonedivers");
        if (string.IsNullOrWhiteSpace(source)) return Path.Combine(directory, PublicCacheFile);
        var name = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(source))).ToLowerInvariant();
        return Path.Combine(directory, $"metadata-{name}.json");
    }

    static void RequireReleaseUrls(Manifest manifest)
    {
        if (manifest.Pack == null) return;
        foreach (var file in manifest.Pack.Files)
        {
            if (file.Url.Length == 0 || (manifest.Format == 1 && file.Name.Length == 0)) continue;
            if (!Uri.TryCreate(file.Url, UriKind.Absolute, out var uri) || uri.Scheme != "https" || uri.Host != "github.com" ||
                !uri.IsDefaultPort || uri.UserInfo.Length != 0 ||
                !uri.AbsolutePath.StartsWith("/owendavidgoode/clonedivers/releases/download/", StringComparison.Ordinal))
                throw new InvalidDataException("Only Clonedivers GitHub release assets may be downloaded.");
        }
    }

    public static Manifest? Load(string path)
    {
        try
        {
            FileSafety.RejectLink(Path.GetDirectoryName(Path.GetFullPath(path))!);
            FileSafety.RejectLink(path);
            if (!File.Exists(path) || new FileInfo(path).Length > 16 * 1024 * 1024) return null;
            var manifest = Manifest.Parse(File.ReadAllText(path));
            ValidateForUse(manifest);
            if (string.Equals(Path.GetFileName(path), PublicCacheFile, PlatformPaths.Comparison)) RequireReleaseUrls(manifest);
            return manifest;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or InvalidOperationException or JsonException or ArgumentException)
        { return null; }
    }

    public static void Save(string path, Manifest manifest)
    {
        // Serialization itself evaluates the computed TotalSize property.
        ValidateForUse(manifest);
        var json = JsonSerializer.Serialize(manifest);
        Manifest.Parse(json);
        FileSafety.RejectLink(path); FileSafety.RejectLink(path + ".tmp");
        var directory = Path.GetDirectoryName(Path.GetFullPath(path))!;
        FileSafety.RejectLink(directory);
        Directory.CreateDirectory(directory);
        File.WriteAllText(path + ".tmp", json);
        File.Move(path + ".tmp", path, overwrite: true);
    }

    public static async Task<Manifest> FetchAsync(string? source, CancellationToken ct)
    {
        if (!string.IsNullOrWhiteSpace(source)) return await Pack.FetchManifestAsync(source, ct);
        try
        {
            var current = await Pack.FetchManifestAsync(ProfileFeed, ct);
            if (current.Format != 3) throw new InvalidDataException("The profile feed has an unsupported format.");
            RequireReleaseUrls(current);
            return current;
        }
        catch (Exception) when (!ct.IsCancellationRequested)
        {
            // The old feed remains readable throughout the coordinated launcher rollout.
            var legacy = await Pack.FetchManifestAsync(null, ct);
            RequireReleaseUrls(legacy);
            return MarkLegacyFallback(legacy);
        }
    }
}

using System.Security.Cryptography;
using System.Text.Json;

namespace Clonedivers;

/// <summary>A fixed, build-matched Star Wars selection. Never installs into either game's data folder.</summary>
public static class HellForgePack
{
    public const string SupportedBuild = "25480438";
    public const string ReceiptName = "clonedivers-export.json";
    public static readonly JsonSerializerOptions Json = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };

    public sealed record Selection(string Mode, string Texture, string Version, string GameBuild, string ManifestSha256,
        Dictionary<string, bool> Options, List<PackFile> Files);
    public sealed record Plan(Selection Selection, string Output, Dictionary<string, string> Local)
    {
        public Dictionary<string, string> BaseLocal { get; init; } = new(StringComparer.OrdinalIgnoreCase);
        public List<PackFile> Missing => Selection.Files.Where(f => f.Size > 0 && !Local.ContainsKey(f.Sha256)).DistinctBy(f => f.Sha256).ToList();
        public long Bytes => Selection.Files.Sum(f => f.Size);
    }
    public sealed class Receipt
    {
        public int Format { get; set; } = 1;
        public Selection? Selection { get; set; }
        public bool RuntimeTested { get; set; }
    }

    public static string PackId(string mode) => "pack." + GuidFor(mode);
    static string GuidFor(string mode) => mode switch {
        "empire" => "ef3458f5-f409-4f24-8933-05fdc10a0061",
        "commandos" => "b7b312b3-d764-4c7e-a287-3ce7e6b65851",
        "clonedivers" => "e9f12495-c8e7-49f8-89d3-53538a9e9939",
        _ => throw new ArgumentException("Unknown Star Wars mode.")
    };
    public static bool IsOurPack(string id) => new[] { "empire", "commandos", "clonedivers" }.Any(m => id == PackId(m));

    /// <summary>
    /// True for any official or stray/demo/legacy Clonedivers or EmpireDivers Star Wars overhaul pack
    /// (such as local test/demo exports like pack.ef3458f5-f409-4f24-8933-05fdc10a2101) so mode switches
    /// disable competing overhaul packs and launch guards reject overlapping Star Wars overhauls.
    /// Note: reserves HellForge pack.* display-name prefixes "Clonedivers*" and "EmpireDivers*" for full
    /// Star Wars visual overhaul packs (sub-addons or gameplay mods should use distinct names or non-pack IDs).
    /// </summary>
    public static bool IsStarWarsOverhaulMod(HellForgeMod mod)
    {
        ArgumentNullException.ThrowIfNull(mod);
        if (IsOurPack(mod.Id)) return true;
        if (!mod.Id.StartsWith("pack.", StringComparison.OrdinalIgnoreCase)) return false;
        if (mod.Id.StartsWith("pack.ef3458f5-f409-4f24-8933-", StringComparison.OrdinalIgnoreCase) ||
            mod.Id.StartsWith("pack.b7b312b3-d764-4c7e-a287-", StringComparison.OrdinalIgnoreCase) ||
            mod.Id.StartsWith("pack.e9f12495-", StringComparison.OrdinalIgnoreCase))
            return true;
        var trimmed = mod.Name?.TrimStart() ?? "";
        return trimmed.StartsWith("Clonedivers", StringComparison.OrdinalIgnoreCase) ||
               trimmed.StartsWith("EmpireDivers", StringComparison.OrdinalIgnoreCase);
    }

    public static Selection Select(Manifest feed, string manifestSha, string mode, string texture, IReadOnlyDictionary<string, bool>? changes = null)
    {
        _ = GuidFor(mode);
        var pack = feed.Pack ?? throw new InvalidDataException("No pack in feed.");
        if (feed.Format != 3 || pack.GameBuild != SupportedBuild || pack.IsBroken || !FileSafety.IsSha256(manifestSha))
            throw new InvalidDataException($"Export requires a working format-3 pack targeting HellForge build {SupportedBuild}.");
        var options = pack.Options.ToDictionary(o => o.Id, o => o.Default, StringComparer.OrdinalIgnoreCase);
        if (changes != null)
        {
            if (changes.TryGetValue("droids", out var droidsVal) && !droidsVal &&
                !changes.GetValueOrDefault("mixed-droids") && !changes.GetValueOrDefault("mixed_droids"))
            {
                if (options.ContainsKey("mixed-droids")) options["mixed-droids"] = false;
                if (options.ContainsKey("mixed_droids")) options["mixed_droids"] = false;
            }
            if (changes.TryGetValue("covenant", out var covVal) && !covVal &&
                !changes.GetValueOrDefault("mixed-covenant") && !changes.GetValueOrDefault("mixed_covenant"))
            {
                if (options.ContainsKey("mixed-covenant")) options["mixed-covenant"] = false;
                if (options.ContainsKey("mixed_covenant")) options["mixed_covenant"] = false;
            }
            foreach (var (id, on) in changes)
            {
                if (!options.ContainsKey(id)) throw new ArgumentException($"Unknown pack option: {id}");
                options[id] = on;
            }
        }
        options["empire"] = mode == "empire";
        options["commandos"] = mode == "commandos";
        if (options.GetValueOrDefault("mixed-droids") || options.GetValueOrDefault("mixed_droids"))
            options["droids"] = true;
        if (options.GetValueOrDefault("mixed-covenant") || options.GetValueOrDefault("mixed_covenant"))
            options["covenant"] = true;
        var files = Pack.EffectiveFiles(pack, id => options.GetValueOrDefault(id), texture, explicitMode: mode);
        FileSafety.ValidateTargets(files);
        return new(mode, texture, pack.Version, SupportedBuild, manifestSha, options, files);
    }

    sealed record CachedPinnedManifest(Manifest Feed, string Sha256, HashSet<string> SupportedProfiles);
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, CachedPinnedManifest> PinnedManifestCache = new(StringComparer.Ordinal);

    static CachedPinnedManifest LoadCachedPinnedManifest(string resourceName) =>
        PinnedManifestCache.GetOrAdd(resourceName, static name =>
        {
            using var stream = typeof(HellForgePack).Assembly.GetManifestResourceStream(name)
                ?? throw new InvalidDataException("This launcher has no pinned HellForge pack catalog.");
            using var memory = new MemoryStream();
            stream.CopyTo(memory);
            var bytes = memory.ToArray();
            var sha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
            var feed = Manifest.Parse(System.Text.Encoding.UTF8.GetString(bytes));
            var profiles = feed.Pack != null
                ? PackProfiles.Supported(feed.Pack).Select(p => p.Id).ToHashSet(StringComparer.OrdinalIgnoreCase)
                : new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            return new CachedPinnedManifest(feed, sha, profiles);
        });

    static CachedPinnedManifest PrimaryManifest(string mode) => LoadCachedPinnedManifest(
        mode == "empire" ? "Clonedivers.HellForge.Empire.Manifest.json" : "Clonedivers.HellForge.Manifest.json");

    internal static string PinnedRevision(string mode)
    {
        var pack = PrimaryManifest(mode).Feed.Pack ?? throw new InvalidDataException("No pack in feed.");
        return pack.Version[(pack.Version.LastIndexOf('-') + 1)..];
    }

    public static Selection PinnedSelection(string mode, string texture, IReadOnlyDictionary<string, bool>? changes = null)
    {
        var primary = PrimaryManifest(mode);
        CachedPinnedManifest? fallback = null;
        if (mode == "empire" && texture is "lighter" or "reduced1024" or "reduced512" or "potato256")
        {
            var alt = texture is "reduced512" or "potato256" && typeof(HellForgePack).Assembly.GetManifestResourceInfo("Clonedivers.HellForge.Empire.Potato.Manifest.json") != null
                ? "Clonedivers.HellForge.Empire.Potato.Manifest.json"
                : typeof(HellForgePack).Assembly.GetManifestResourceInfo("Clonedivers.HellForge.Empire.Lighter.Manifest.json") != null
                    ? "Clonedivers.HellForge.Empire.Lighter.Manifest.json" : null;
            if (alt != null) fallback = LoadCachedPinnedManifest(alt);
        }
        return ResolveSelectionFromFeeds(primary.Feed, primary.Sha256, fallback?.Feed, fallback?.Sha256, mode, texture, changes);
    }

    public static Selection ResolveSelection(byte[] bytes, byte[]? lighterFallbackBytes, string mode, string texture, IReadOnlyDictionary<string, bool>? changes = null)
    {
        var primaryFeed = Manifest.Parse(System.Text.Encoding.UTF8.GetString(bytes));
        var primarySha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
        Manifest? fallbackFeed = null;
        string? fallbackSha = null;
        if (lighterFallbackBytes != null)
        {
            fallbackFeed = Manifest.Parse(System.Text.Encoding.UTF8.GetString(lighterFallbackBytes));
            fallbackSha = Convert.ToHexString(SHA256.HashData(lighterFallbackBytes)).ToLowerInvariant();
        }
        return ResolveSelectionFromFeeds(primaryFeed, primarySha, fallbackFeed, fallbackSha, mode, texture, changes);
    }

    static Selection ResolveSelectionFromFeeds(Manifest primaryFeed, string primarySha, Manifest? fallbackFeed, string? fallbackSha,
        string mode, string texture, IReadOnlyDictionary<string, bool>? changes)
    {
        var requested = changes != null ? new Dictionary<string, bool>(changes, StringComparer.OrdinalIgnoreCase) : new Dictionary<string, bool>(StringComparer.OrdinalIgnoreCase);
        requested.Remove("deathtrooper");
        if (mode == "empire")
        {
            var empireChanges = new Dictionary<string, bool>(StringComparer.OrdinalIgnoreCase);
            foreach (var key in new[] { "droids", "covenant", "mixed-droids", "mixed_droids", "mixed-covenant", "mixed_covenant" })
                if (requested.TryGetValue(key, out var value)) empireChanges[key] = value;
            requested = empireChanges;
        }
        var feed = primaryFeed;
        var activeSha = primarySha;
        static bool HasProfile(PackManifest candidate, string id) =>
            PackProfiles.Supported(candidate).Any(p => string.Equals(p.Id, id, StringComparison.OrdinalIgnoreCase));
        if (mode == "empire" && texture is "lighter" or "reduced1024" or "reduced512" or "potato256" && fallbackFeed != null && fallbackSha != null &&
            !HasProfile(feed.Pack!, texture) &&
            !(texture == "reduced1024" && HasProfile(feed.Pack!, "lighter")) &&
            !(texture == "potato256" && HasProfile(feed.Pack!, "reduced512")))
        {
            feed = fallbackFeed;
            activeSha = fallbackSha;
        }
        var pack = feed.Pack!;
        var resolvedTexture = texture;
        if (!HasProfile(pack, resolvedTexture))
        {
            if (string.Equals(resolvedTexture, "potato256", StringComparison.OrdinalIgnoreCase))
                resolvedTexture = HasProfile(pack, "reduced512") ? "reduced512" : HasProfile(pack, "lighter") ? "lighter" : HasProfile(pack, "full") ? "full" : resolvedTexture;
            else if (string.Equals(resolvedTexture, "reduced512", StringComparison.OrdinalIgnoreCase))
                resolvedTexture = HasProfile(pack, "lighter") ? "lighter" : HasProfile(pack, "full") ? "full" : resolvedTexture;
            else if (string.Equals(resolvedTexture, "reduced1024", StringComparison.OrdinalIgnoreCase))
                resolvedTexture = HasProfile(pack, "lighter") ? "lighter" : HasProfile(pack, "full") ? "full" : resolvedTexture;
        }
        var optionIds = pack.Options.Select(o => o.Id).ToHashSet(StringComparer.OrdinalIgnoreCase);
        foreach (var futureKey in new[] { "mixed-droids", "mixed_droids" })
        {
            if (requested.TryGetValue(futureKey, out var mixedOn))
            {
                if (mixedOn) requested["droids"] = true;
                if (!optionIds.Contains(futureKey)) requested.Remove(futureKey);
            }
        }
        foreach (var futureCovKey in new[] { "mixed-covenant", "mixed_covenant" })
        {
            if (requested.TryGetValue(futureCovKey, out var mixedCovOn))
            {
                if (mixedCovOn) requested["covenant"] = true;
                if (!optionIds.Contains(futureCovKey)) requested.Remove(futureCovKey);
            }
        }
        if (requested.TryGetValue("droids", out var reqDroids) && !reqDroids &&
            !requested.GetValueOrDefault("mixed-droids") && !requested.GetValueOrDefault("mixed_droids"))
        {
            if (optionIds.Contains("mixed-droids")) requested["mixed-droids"] = false;
            if (optionIds.Contains("mixed_droids")) requested["mixed_droids"] = false;
        }
        if (requested.TryGetValue("covenant", out var reqCov) && !reqCov &&
            !requested.GetValueOrDefault("mixed-covenant") && !requested.GetValueOrDefault("mixed_covenant"))
        {
            if (optionIds.Contains("mixed-covenant")) requested["mixed-covenant"] = false;
            if (optionIds.Contains("mixed_covenant")) requested["mixed_covenant"] = false;
        }
        if (mode == "empire" && optionIds.Contains("deathtrooper"))
        {
            requested["deathtrooper"] = false;
        }
        else
        {
            requested.Remove("deathtrooper");
        }
        if (mode == "empire" && !pack.Files.Any(f => PackProfiles.Includes(f, "empire", resolvedTexture) &&
            (string.Equals(f.Option, "covenant", StringComparison.OrdinalIgnoreCase) || string.Equals(f.UnlessOption, "covenant", StringComparison.OrdinalIgnoreCase))))
        {
            requested["covenant"] = false;
        }
        // Prune Empire's conditional rows on a non-mutating PackManifest copy so cached manifests stay 100% immutable!
        if (mode == "empire")
        {
            bool RawEnabled(string id) => PackExtras.AlwaysOn(pack, id) || requested.GetValueOrDefault(id, pack.Options.FirstOrDefault(o => o.Id == id)?.Default ?? false);
            bool Enabled(string id) => RawEnabled(id)
                || (string.Equals(id, "droids", StringComparison.OrdinalIgnoreCase) && (RawEnabled("mixed-droids") || RawEnabled("mixed_droids")))
                || (string.Equals(id, "covenant", StringComparison.OrdinalIgnoreCase) && (RawEnabled("mixed-covenant") || RawEnabled("mixed_covenant")));
            var prunedFiles = pack.Files.Where(f => PackProfiles.Includes(f, mode, resolvedTexture) &&
                (f.Option == null || Enabled(f.Option)) && (f.UnlessOption == null || !Enabled(f.UnlessOption))).ToList();
            pack = new PackManifest
            {
                Version = pack.Version,
                GameBuild = pack.GameBuild,
                GameDepots = pack.GameDepots,
                Status = pack.Status,
                StatusNotes = pack.StatusNotes,
                Options = pack.Options,
                TextureProfiles = pack.TextureProfiles,
                Files = prunedFiles
            };
            feed = new Manifest { Format = feed.Format, App = feed.App, Pack = pack };
        }
        return Select(feed, activeSha, mode, resolvedTexture, requested);
    }

    // A local candidate can ship the changed blobs beside the launcher. Treat them
    // as ordinary sources so the planner and exporter still check the pinned hashes.
    internal static IEnumerable<string> WithLocalAppearanceAssets(IEnumerable<string> sources, string baseDirectory)
    {
        var assets = new DirectoryInfo(Path.Combine(baseDirectory, "appearance-assets"));
        return assets.Exists && !assets.Attributes.HasFlag(FileAttributes.ReparsePoint)
            ? sources.Append(assets.FullName) : sources;
    }

    public static async Task<Plan> PlanAsync(Selection selection, string output, IEnumerable<string> sources,
        IProgress<string>? progress = null, CancellationToken ct = default, IProgress<OperationProgress>? richProgress = null)
    {
        output = Path.GetFullPath(output);
        if (Directory.Exists(output) || File.Exists(output)) throw new IOException("Output already exists; choose a new folder.");
        RejectInstallationOutput(output);
        // An interrupted export keeps its hash-verified files; completed pack backups keep
        // previous-pack bytes so texture/option toggles can reuse them without re-downloading.
        var exports = new DirectoryInfo(Path.GetDirectoryName(output)!);
        if (string.Equals(exports.Name, "exports", PlatformPaths.Comparison))
        {
            var extra = new List<string>();
            if (exports.Exists && !exports.Attributes.HasFlag(FileAttributes.ReparsePoint))
                extra.AddRange(exports.EnumerateDirectories()
                    .Where(d => !d.Attributes.HasFlag(FileAttributes.ReparsePoint) && !d.Name.StartsWith("deleting-", StringComparison.OrdinalIgnoreCase))
                    .OrderByDescending(d => d.LastWriteTimeUtc).Take(32).Select(d => d.FullName));
            if (exports.Parent is { Exists: true } cache && !cache.Attributes.HasFlag(FileAttributes.ReparsePoint))
            {
                var backups = new DirectoryInfo(Path.Combine(cache.FullName, "backups"));
                if (backups.Exists && !backups.Attributes.HasFlag(FileAttributes.ReparsePoint))
                    extra.AddRange(CompletedBackupPacks(backups));
            }
            if (extra.Count > 0) sources = sources.Concat(extra).ToList();
        }
        sources = WithLocalAppearanceAssets(sources, AppContext.BaseDirectory);
        var sizes = selection.Files.Where(f => f.Size > 0).Select(f => f.Size).ToHashSet();
        var allDeltas = selection.Files.Where(f => f.Size > 0).SelectMany(f => f.EffectiveDeltas).ToList();
        var sizedDeltaBases = allDeltas.Where(d => d.BaseSize is > 0).Select(d => d.BaseSize!.Value).ToHashSet();
        bool hasUnsizedDeltaBase = allDeltas.Any(d => d.BaseSize is null);
        var bySize = new Dictionary<long, List<string>>();
        var unsizedCandidates = hasUnsizedDeltaBase ? new List<string>() : null;
        progress?.Report("Finding reusable pack files…");
        richProgress?.Report(new("Scanning local cache", "Checking existing folders for reusable files…", IsIndeterminate: true, CanCancel: true));
        int scannedFiles = 0;
        foreach (var source in sources.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            var root = Path.GetFullPath(source);
            FileSafety.RejectLink(root);
            if (!Directory.Exists(root)) throw new DirectoryNotFoundException(root);
            if (Within(output, root)) throw new IOException("Output must be outside every source folder.");
            foreach (var file in new DirectoryInfo(root).EnumerateFiles("*", new EnumerationOptions {
                RecurseSubdirectories = true, AttributesToSkip = FileAttributes.ReparsePoint, IgnoreInaccessible = false }))
            {
                ct.ThrowIfCancellationRequested();
                scannedFiles++;
                if (richProgress != null && scannedFiles % 64 == 0)
                    richProgress.Report(new("Scanning local cache", $"Checked {scannedFiles:N0} local files…", IsIndeterminate: true, CanCancel: true));
                if (sizes.Contains(file.Length) || sizedDeltaBases.Contains(file.Length))
                {
                    if (!bySize.TryGetValue(file.Length, out var list)) bySize[file.Length] = list = [];
                    list.Add(file.FullName);
                }
                else if (unsizedCandidates != null && file.Length > 0 && file.Length <= PackFileDelta.MaxBaseBytes)
                {
                    unsizedCandidates.Add(file.FullName);
                }
            }
        }
        var local = new System.Collections.Concurrent.ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var groups = selection.Files.Where(f => f.Size > 0).DistinctBy(f => f.Sha256).GroupBy(f => f.Size).ToList();
        var totalCheckFiles = groups.Sum(g => g.Count());
        long totalCheckBytes = groups.Sum(g => g.Key * g.Count());
        int checkedFiles = 0;
        long checkedBytes = 0;
        var speed = new SpeedTracker();
        var progressGate = new object();
        string? hashCacheFile = string.Equals(exports.Name, "exports", PlatformPaths.Comparison) && exports.Parent != null
            ? Path.Combine(exports.Parent.FullName, PackArtifactEngine.HashCacheFileName)
            : null;
        var hashCache = PackArtifactEngine.LoadHashCache(hashCacheFile);

        await Parallel.ForEachAsync(
            groups,
            new ParallelOptions { MaxDegreeOfParallelism = PackArtifactEngine.DefaultParallelism, CancellationToken = ct },
            async (group, token) =>
            {
                var hashes = group.Select(f => f.Sha256).ToHashSet(StringComparer.OrdinalIgnoreCase);
                foreach (var path in bySize.GetValueOrDefault(group.Key) ?? [])
                {
                    var hash = await PackArtifactEngine.HashWithMetadataCacheAsync(path, hashCache, token);
                    if (hashes.Contains(hash) && local.TryAdd(hash, path))
                    {
                        var nowFiles = Interlocked.Increment(ref checkedFiles);
                        var nowBytes = Interlocked.Add(ref checkedBytes, group.Key);
                        if (richProgress != null)
                        {
                            lock (progressGate)
                            {
                                var (rate, eta) = speed.Update(nowBytes, totalCheckBytes);
                                richProgress.Report(new("Verifying cached files", $"Reusing {local.Count} local files", nowFiles, totalCheckFiles, nowBytes, totalCheckBytes, rate, eta, CanCancel: true));
                            }
                        }
                    }
                    if (hashes.All(local.ContainsKey)) break;
                }
                // Account for uncached files in this size group so the bar advances smoothly to 100%.
                var missed = hashes.Count(h => !local.ContainsKey(h));
                if (missed > 0)
                {
                    var nowFiles = Interlocked.Add(ref checkedFiles, missed);
                    var nowBytes = Interlocked.Add(ref checkedBytes, group.Key * missed);
                    if (richProgress != null)
                    {
                        lock (progressGate)
                        {
                            var (rate, eta) = speed.Update(nowBytes, totalCheckBytes);
                            richProgress.Report(new("Verifying cached files", $"Checked {nowFiles}/{totalCheckFiles} files ({local.Count} cached)", nowFiles, totalCheckFiles, nowBytes, totalCheckBytes, rate, eta, CanCancel: true));
                        }
                    }
                }
            });

        var baseLocal = new System.Collections.Concurrent.ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var missingDeltas = selection.Files
            .Where(f => f.Size > 0 && !local.ContainsKey(f.Sha256))
            .SelectMany(f => f.EffectiveDeltas)
            .ToList();
        if (missingDeltas.Count > 0)
        {
            foreach (var delta in missingDeltas)
            {
                if (local.TryGetValue(delta.BaseSha256, out var alreadyFound))
                    baseLocal.TryAdd(delta.BaseSha256, alreadyFound);
            }

            var remainingSizedGroups = missingDeltas
                .Where(d => d.BaseSize is > 0 && !baseLocal.ContainsKey(d.BaseSha256))
                .GroupBy(d => d.BaseSize!.Value)
                .ToList();
            if (remainingSizedGroups.Count > 0)
            {
                await Parallel.ForEachAsync(
                    remainingSizedGroups,
                    new ParallelOptions { MaxDegreeOfParallelism = PackArtifactEngine.DefaultParallelism, CancellationToken = ct },
                    async (group, token) =>
                    {
                        var wantedBaseHashes = group.Select(d => d.BaseSha256).ToHashSet(StringComparer.OrdinalIgnoreCase);
                        foreach (var path in bySize.GetValueOrDefault(group.Key) ?? [])
                        {
                            var hash = await PackArtifactEngine.HashWithMetadataCacheAsync(path, hashCache, token);
                            if (wantedBaseHashes.Contains(hash))
                                baseLocal.TryAdd(hash, path);
                            if (wantedBaseHashes.All(baseLocal.ContainsKey)) break;
                        }
                    });
            }

            var remainingUnsized = missingDeltas
                .Where(d => d.BaseSize is null && !baseLocal.ContainsKey(d.BaseSha256))
                .Select(d => d.BaseSha256)
                .ToHashSet(StringComparer.OrdinalIgnoreCase);
            if (remainingUnsized.Count > 0)
            {
                var candidatePaths = bySize.Values.SelectMany(v => v)
                    .Concat(unsizedCandidates ?? [])
                    .Distinct(PlatformPaths.Comparer)
                    .ToList();
                await Parallel.ForEachAsync(
                    candidatePaths,
                    new ParallelOptions { MaxDegreeOfParallelism = PackArtifactEngine.DefaultParallelism, CancellationToken = ct },
                    async (path, token) =>
                    {
                        if (remainingUnsized.All(baseLocal.ContainsKey)) return;
                        var hash = await PackArtifactEngine.HashWithMetadataCacheAsync(path, hashCache, token);
                        if (remainingUnsized.Contains(hash))
                            baseLocal.TryAdd(hash, path);
                    });
            }
        }

        PackArtifactEngine.SaveHashCache(hashCacheFile, hashCache);
        return new(selection, output, new Dictionary<string, string>(local, StringComparer.OrdinalIgnoreCase))
        {
            BaseLocal = new Dictionary<string, string>(baseLocal, StringComparer.OrdinalIgnoreCase)
        };
    }

    static IEnumerable<string> CompletedBackupPacks(DirectoryInfo backups)
    {
        var packs = new List<string>();
        foreach (var folder in backups.EnumerateDirectories().OrderByDescending(d => d.LastWriteTimeUtc))
        {
            if (folder.Attributes.HasFlag(FileAttributes.ReparsePoint) || folder.Name.StartsWith("deleting-", StringComparison.OrdinalIgnoreCase)) continue;
            try
            {
                var outcome = Path.Combine(folder.FullName, "outcome.json");
                FileSafety.RejectLink(outcome);
                if (!File.Exists(outcome) || new FileInfo(outcome).Length > 16384) continue;
                using var record = JsonDocument.Parse(File.ReadAllText(outcome));
                if (record.RootElement.ValueKind != JsonValueKind.Object ||
                    !record.RootElement.TryGetProperty("outcome", out var state) ||
                    state.ValueKind != JsonValueKind.String ||
                    state.GetString() is not ("applied" or "restored")) continue;
                var previous = new DirectoryInfo(Path.Combine(folder.FullName, "previous-pack"));
                if (!previous.Exists || previous.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                packs.Add(previous.FullName);
                if (packs.Count >= 32) break;
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or InvalidOperationException or KeyNotFoundException)
            {
                // Ignore damaged or unreadable backup metadata during reuse discovery.
            }
        }
        return packs;
    }

    internal const long ExportReserve = 64L * 1024 * 1024;
    internal static string? ContainingVolume(string output, IEnumerable<string> volumes, bool windows)
    {
        var comparison = windows ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
        var separator = windows ? '\\' : '/';
        return volumes.OrderByDescending(v => v.Length).FirstOrDefault(volume => {
            var prefix = volume.TrimEnd('\\', '/');
            return output.Equals(prefix, comparison) || output.StartsWith(prefix + separator, comparison);
        });
    }
    internal static string VolumeKey(string output)
    {
        try
        {
            var full = Path.GetFullPath(output);
            var volume = ContainingVolume(full, DriveInfo.GetDrives().Select(d => d.Name), OperatingSystem.IsWindows());
            if (volume != null)
                return OperatingSystem.IsWindows() ? volume.ToUpperInvariant() : volume;
            var root = Path.GetPathRoot(full) ?? full;
            return OperatingSystem.IsWindows() ? root.ToUpperInvariant() : root;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or System.Security.SecurityException or ArgumentException)
        {
            return output;
        }
    }

    /// <summary>
    /// Reclaims a freshly created export folder if the subsequent <see cref="HellForgeClient.InstallPackAsync"/> step fails
    /// due to low disk space, preserving any newly downloaded network files inside <c>appearance-downloads</c> so zero network
    /// bytes are lost while reclaiming all ~12 GiB of duplicated local copies immediately.
    /// </summary>
    internal static void ReclaimFailedInstallExport(Plan plan, Exception error)
    {
        if (plan == null || error is OperationCanceledException) return;
        if (error is not IOException io || !io.Message.Contains("Not enough", StringComparison.OrdinalIgnoreCase)) return;
        try
        {
            var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(plan.Output));
            if (!Directory.Exists(full)) return;
            var parent = Path.GetDirectoryName(full);
            if (parent == null || !string.Equals(Path.GetFileName(parent), "exports", StringComparison.OrdinalIgnoreCase)) return;
            FileSafety.RejectLink(parent);
            FileSafety.RejectLink(full);
            var cacheRoot = Path.GetDirectoryName(parent)!;
            using var lease = TryLockDownloads(cacheRoot);
            if (lease == null || OwnedExport(new DirectoryInfo(full)) is not { } selection ||
                SelectionIdentity(selection) != SelectionIdentity(plan.Selection)) return;

            var cache = DownloadCache(full);
            foreach (var dl in plan.Missing)
            {
                var exportedAsset = FileSafety.Child(full, dl.Name);
                PackArtifactEngine.ClearReadOnlyIfPresent(exportedAsset);
                // If the cache path is busy or already holds a partial, preserve both copies.
                File.Move(exportedAsset, CachedAsset(cache, dl), overwrite: false);
            }
            DeleteStorageFolder(cacheRoot, full);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException) { }
    }

    internal static long? AvailableExportBytes(string output)
    {
        try
        {
            var volume = ContainingVolume(Path.GetFullPath(output), DriveInfo.GetDrives().Select(d => d.Name), OperatingSystem.IsWindows());
            return volume == null ? null : new DriveInfo(volume).AvailableFreeSpace;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or System.Security.SecurityException or ArgumentException)
        { return null; } // unavailable capacity is not evidence of a full disk; actual writes remain checked
    }
    public static Task ExportAsync(Plan plan, bool download, IProgress<string>? progress = null, CancellationToken ct = default,
        IProgress<(long Done, long Total)>? bytes = null, IProgress<OperationProgress>? richProgress = null) =>
        ExportAsync(plan, download, progress, ct, AvailableExportBytes, bytes: bytes, richProgress: richProgress);

    internal static async Task ExportAsync(Plan plan, bool download, IProgress<string>? progress, CancellationToken ct, Func<string, long?> availableBytes,
        Func<PackFile, string, CancellationToken, Task>? downloadFile = null, IProgress<(long Done, long Total)>? bytes = null,
        Func<PackFile, string, IProgress<(long Done, long Total)>, CancellationToken, Task>? downloadWithProgress = null,
        IProgress<OperationProgress>? richProgress = null)
    {
        ct.ThrowIfCancellationRequested();
        FileSafety.ValidateTargets(plan.Selection.Files);
        if (plan.Missing.Count > 0 && !download) throw new IOException("Missing content. Add source folders or allow verified downloads.");
        if (Directory.Exists(plan.Output) || File.Exists(plan.Output)) throw new IOException("Output already exists; choose a new folder.");
        RejectInstallationOutput(plan.Output);
        var cache = DownloadCache(plan.Output);
        if (Within(cache, Path.GetFullPath(plan.Output))) throw new IOException("Choose an export folder outside the appearance download cache.");
        var exportVol = VolumeKey(plan.Output);
        long linkableBytes = plan.Selection.Files
            .Where(f => f.Size > 0 && plan.Local.TryGetValue(f.Sha256, out var src) &&
                        PackArtifactEngine.IsManagedImmutableBlobSource(src, f.Size, f.Sha256) &&
                        string.Equals(VolumeKey(src), exportVol, StringComparison.Ordinal))
            .Sum(f => f.Size);
        long concurrentWorkingBytes = plan.Missing
            .Select(f => f.Size)
            .OrderByDescending(sz => sz)
            .Take(PackArtifactEngine.DefaultParallelism)
            .Sum();
        var needed = checked(Math.Max(0L, plan.Bytes - linkableBytes) + ExportReserve + concurrentWorkingBytes); // non-linked export copies plus 4-stream cached download working reserve
        if (availableBytes(plan.Output) is long free && free < needed)
            throw new IOException($"Not enough space to prepare the pack files: {Pack.FormatBytes(needed)} needed for this copy including working space, {Pack.FormatBytes(Math.Max(0, free))} available. Free space on this drive, then try again.");
        ct.ThrowIfCancellationRequested();
        var started = DateTime.UtcNow;
        var inFlightTargets = new System.Collections.Concurrent.ConcurrentDictionary<string, Pack.FileSnapshot>(PlatformPaths.Comparer);
        bool createdOutputDir = false;
        int ownedVerifiedFiles = 0;
        int foreignMetadataDetected = 0;
        try
        {
            RejectInstallationOutput(cache);
            FileSafety.RejectLinkedAncestors(cache);
            FileSafety.RejectLink(cache);
            Directory.CreateDirectory(cache);
            using var lease = new FileStream(FileSafety.Child(cache, "download.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);

            // Re-check output absence AFTER acquiring download.lock so a losing writer never creates,
            // deletes, or marks a winning writer's active export directory.
            var fullOutput = Path.GetFullPath(plan.Output);
            FileSafety.RejectLinkedAncestors(fullOutput);
            if (Directory.Exists(fullOutput) || File.Exists(fullOutput))
                throw new IOException("Output already exists; choose a new folder.");
            Directory.CreateDirectory(fullOutput);
            createdOutputDir = true;

            await ExportFilesAsync(plan, download, cache, progress, ct,
                (target, active, inode) =>
                {
                    if (target == null) return;
                    if (active)
                    {
                        if (inode is { } snap)
                            inFlightTargets[target] = snap;
                    }
                    else
                    {
                        inFlightTargets.TryRemove(target, out _);
                        if (!target.EndsWith(".json", StringComparison.OrdinalIgnoreCase) &&
                            !target.EndsWith(".tmp", StringComparison.OrdinalIgnoreCase) &&
                            File.Exists(target))
                        {
                            Interlocked.Increment(ref ownedVerifiedFiles);
                        }
                    }
                },
                availableBytes, downloadFile, bytes, downloadWithProgress, richProgress,
                recordOwnedSnapshot: (target, snap) =>
                {
                    if (snap is { } s) inFlightTargets[target] = s;
                },
                disownTarget: target =>
                {
                    inFlightTargets.TryRemove(target, out _);
                    Interlocked.Exchange(ref foreignMetadataDetected, 1);
                });
            try { PruneAbandonedExports(plan, started); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
        catch
        {
            // Keep verified files for the next plan to reuse; drop only files and directories created
            // by THIS export attempt using handle-locked FileSnapshot inode identity verification.
            try
            {
                foreach (var (path, ownedInode) in inFlightTargets)
                    PackArtifactEngine.DeleteOwnedFileByInode(path, ownedInode);
                if (createdOutputDir && Directory.Exists(plan.Output))
                {
                    if (!Directory.EnumerateFileSystemEntries(plan.Output).Any())
                    {
                        Directory.Delete(plan.Output);
                    }
                    else if (Volatile.Read(ref ownedVerifiedFiles) > 0 &&
                             Volatile.Read(ref foreignMetadataDetected) == 0 &&
                             IsLauncherExport(Path.GetFileName(plan.Output)))
                    {
                        // Never clear ReadOnly on retained verified hardlinks in plan.Output: hardlinks share
                        // inode attributes with managed immutable source blobs. Only write the resume marker.
                        var resumePath = FileSafety.Child(plan.Output, ResumeMarker);
                        if (!File.Exists(resumePath))
                        {
                            using var marker = File.Open(resumePath, FileMode.CreateNew, FileAccess.Write);
                        }
                    }
                }
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
            throw;
        }
    }
    internal static FileStream? TryLockDownloads(string cacheRoot)
    {
        try
        {
            var downloads = FileSafety.Child(cacheRoot, "appearance-downloads");
            FileSafety.RejectLinkedAncestors(downloads);
            Directory.CreateDirectory(downloads);
            return new FileStream(FileSafety.Child(downloads, "download.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { return null; }
    }
    internal static string DownloadCache(string output)
    {
        var parent = new DirectoryInfo(Path.GetDirectoryName(Path.GetFullPath(output))!);
        // Both frontends choose a new GUID under exports for every attempt.
        return Path.Combine(parent.Name == "exports" ? parent.Parent!.FullName : parent.FullName, "appearance-downloads");
    }
    internal static Action<string>? BeforeExportSealForTests { get; set; }
    static string CachedAsset(string cache, PackFile file) => FileSafety.Child(cache, file.Sha256.ToLowerInvariant() + ".partial");
    static async Task ExportFilesAsync(Plan plan, bool download, string cache, IProgress<string>? progress, CancellationToken ct, Action<string?, bool, Pack.FileSnapshot?> writing,
        Func<string, long?> availableBytes, Func<PackFile, string, CancellationToken, Task>? downloadFile, IProgress<(long Done, long Total)>? bytes,
        Func<PackFile, string, IProgress<(long Done, long Total)>, CancellationToken, Task>? downloadWithProgress,
        IProgress<OperationProgress>? richProgress = null,
        Action<string, Pack.FileSnapshot?>? recordOwnedSnapshot = null,
        Action<string>? disownTarget = null)
    {
        var written = new List<(string TargetPath, string Hash, long Size, Pack.FileSnapshot? ExactSnapshot)>();
        var writtenGate = new object();
        void RecordVerifiedTarget(string targetPath, string hash, long size, Pack.FileSnapshot? exactSnap)
        {
            lock (writtenGate) written.Add((targetPath, hash, size, exactSnap));
        }
        var exported = new System.Collections.Concurrent.ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        int done = 0;
        long completedBytes = 0;
        long highestReportedBytes = 0;
        int totalFiles = plan.Selection.Files.Count;
        var speed = new SpeedTracker();
        var progressGate = new object();
        var cacheFile = ExportCacheFile(plan.Output);
        var hashCache = PackArtifactEngine.LoadHashCache(cacheFile);

        bytes?.Report((0, plan.Bytes));
        richProgress?.Report(new(plan.Missing.Count > 0 ? "Downloading Star Wars pack" : "Copying cached pack files",
            null, 0, totalFiles, 0, plan.Bytes, CanCancel: true));

        void ReportAggregate(long candidateTotal, string stage, string subStep, int itemIndex)
        {
            lock (progressGate)
            {
                long clamped = Math.Clamp(candidateTotal, 0L, plan.Bytes);
                if (clamped < highestReportedBytes) return;
                highestReportedBytes = clamped;
                bytes?.Report((clamped, plan.Bytes));
                if (richProgress != null)
                {
                    var (rate, eta) = speed.Update(clamped, plan.Bytes);
                    richProgress.Report(new(stage, subStep, Math.Clamp(itemIndex, 1, Math.Max(1, totalFiles)), totalFiles, clamped, plan.Bytes, rate, eta, CanCancel: true));
                }
            }
        }

        // Phase 1: Stage zero-byte companions and locally available cached files (using O(1) verified hardlinks for managed immutable blobs).
        var networkNeeded = new List<PackFile>();
        foreach (var file in plan.Selection.Files)
        {
            ct.ThrowIfCancellationRequested();
            if (file.Size == 0)
            {
                var target = FileSafety.Child(plan.Output, file.Name);
                Pack.FileSnapshot? emptyHandleSnap;
                await using (var emptyStream = new FileStream(target, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    var createdEmptyInode = PackArtifactEngine.ReadHandleSnapshot(target, emptyStream.SafeFileHandle);
                    writing(target, true, createdEmptyInode);
                    if (OperatingSystem.IsWindows())
                        File.SetLastWriteTimeUtc(emptyStream.SafeFileHandle, DateTime.UtcNow);
                    emptyHandleSnap = Pack.FileSnapshot.TryRead(emptyStream.SafeFileHandle);
                }
                PackArtifactEngine.AfterCopyHandleClosedForTests?.Invoke(target);
                if (new FileInfo(target).Length != 0)
                    throw new InvalidDataException($"Export hash mismatch: {file.Name}");
                RecordVerifiedTarget(target, PackFile.EmptySha, 0L, emptyHandleSnap);
                writing(target, false, null);
                exported.TryAdd(file.Sha256, target);
                int nowDone = Interlocked.Increment(ref done);
                ReportAggregate(Interlocked.Read(ref completedBytes), "Preparing cached pack files", $"Copying {file.Name}", nowDone);
                if (nowDone % 100 == 0) progress?.Report($"Verified {Math.Min(nowDone, totalFiles)}/{totalFiles} files…");
                continue;
            }

            string? localSource = null;
            if (exported.TryGetValue(file.Sha256, out var prior) && File.Exists(prior))
                localSource = prior;
            else if (plan.Local.TryGetValue(file.Sha256, out var found) && File.Exists(found))
                localSource = found;

            if (localSource == null)
            {
                networkNeeded.Add(file);
                continue;
            }

            var localTarget = FileSafety.Child(plan.Output, file.Name);
            long baseDone = Interlocked.Read(ref completedBytes);
            long fileReported = 0;
            void ReportLocal(long value)
            {
                fileReported = Math.Max(fileReported, Math.Clamp(value, 0, file.Size));
                ReportAggregate(baseDone + fileReported, "Preparing cached pack files", $"Copying {file.Name}", Volatile.Read(ref done) + 1);
            }

            string actualSha;
            Pack.FileSnapshot? localExactSnap;
            if (PackArtifactEngine.IsManagedImmutableBlobSource(localSource, file.Size, file.Sha256, hashCache))
            {
                (actualSha, localExactSnap) = await PackArtifactEngine.LinkOrCopyVerifiedWithSnapshotAsync(
                    localSource, localTarget, file.Size, file.Sha256, hashCache, ct, ReportLocal, setReadOnly: false, availableBytes: availableBytes,
                    onCreatedWithInode: (_, inode) => writing(localTarget, true, inode));
            }
            else
            {
                (actualSha, localExactSnap) = await PackArtifactEngine.CopyAndHashWithSnapshotAsync(
                    localSource, localTarget, file.Size, ct, ReportLocal,
                    onCreatedWithInode: (_, inode) => writing(localTarget, true, inode));
            }

            if (new FileInfo(localTarget).Length != file.Size || !string.Equals(actualSha, file.Sha256, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Export hash mismatch: {file.Name}");

            RecordVerifiedTarget(localTarget, actualSha, file.Size, localExactSnap);
            writing(localTarget, false, null);
            exported.TryAdd(file.Sha256, localTarget);
            var afterFile = Interlocked.Add(ref completedBytes, file.Size);
            int curDone = Interlocked.Increment(ref done);
            ReportAggregate(afterFile, "Preparing cached pack files", $"Copying {file.Name}", curDone);
            if (curDone % 100 == 0) progress?.Report($"Verified {Math.Min(curDone, totalFiles)}/{totalFiles} files…");
        }

        // Phase 2: Bounded 4-stream concurrent download prefetch & delta reconstruction for missing network shards.
        if (networkNeeded.Count > 0)
        {
            if (!download)
                throw new IOException($"Cached Star Wars pack source is missing: {networkNeeded[0].Name}. Add source folders or allow verified downloads.");

            var missingGroups = networkNeeded
                .GroupBy(f => f.Sha256, StringComparer.OrdinalIgnoreCase)
                .Select(g => g.ToArray())
                .ToList();

            long remainingExport = Math.Max(0L, plan.Bytes - Interlocked.Read(ref completedBytes));
            long maxConcurrentWorking = missingGroups
                .Select(g => g[0].Size)
                .OrderByDescending(sz => sz)
                .Take(PackArtifactEngine.DefaultParallelism)
                .Sum();
            long fallbackNeeded = checked(remainingExport + ExportReserve + maxConcurrentWorking);
            if (availableBytes(plan.Output) is long fallbackFree && fallbackFree < fallbackNeeded)
                throw new IOException($"Not enough space to download missing pack file {missingGroups[0][0].Name}: {Pack.FormatBytes(fallbackNeeded)} needed, {Pack.FormatBytes(Math.Max(0L, fallbackFree))} available.");

            long inFlightReportedSum = 0;
            string? ResolveBasePath(string baseSha256) =>
                exported.TryGetValue(baseSha256, out var exp) && File.Exists(exp) ? exp :
                plan.Local.TryGetValue(baseSha256, out var loc) && File.Exists(loc) ? loc :
                plan.BaseLocal.TryGetValue(baseSha256, out var bLoc) && File.Exists(bLoc) ? bLoc : null;

            await Parallel.ForEachAsync(
                missingGroups,
                new ParallelOptions
                {
                    MaxDegreeOfParallelism = PackArtifactEngine.DefaultParallelism,
                    CancellationToken = ct
                },
                async (targetsForHash, token) =>
                {
                    token.ThrowIfCancellationRequested();
                    var primary = targetsForHash[0];
                    var primaryTarget = FileSafety.Child(plan.Output, primary.Name);
                    string? cached = null;
                    int multiplier = targetsForHash.Length;
                    long groupTotalBytes = primary.Size * multiplier;
                    long groupReported = 0;

                    void ReportGroupProgress(long primaryDone, string stage, string subStep)
                    {
                        long scaled = Math.Clamp(primaryDone, 0L, primary.Size) * multiplier;
                        long delta;
                        long snapshotTotal;
                        lock (progressGate)
                        {
                            delta = scaled - groupReported;
                            if (delta <= 0 && scaled > 0) return;
                            if (delta > 0)
                            {
                                groupReported = scaled;
                                inFlightReportedSum += delta;
                            }
                            snapshotTotal = Interlocked.Read(ref completedBytes) + inFlightReportedSum;
                        }
                        ReportAggregate(snapshotTotal, stage, subStep, Volatile.Read(ref done) + 1);
                    }

                    bool deltaApplied = false;
                    string actualSha = "";
                    Pack.FileSnapshot? primaryExactSnap = null;
                    foreach (var delta in primary.EffectiveDeltas.OrderBy(d => d.Size))
                    {
                        delta.Validate();
                        var candidateBase = ResolveBasePath(delta.BaseSha256);
                        if (candidateBase is null) continue;

                        var fullBase = Path.GetFullPath(candidateBase);
                        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(fullBase)!);
                        FileSafety.RejectLink(fullBase);
                        if (!File.Exists(fullBase)) continue;
                        if (delta.BaseSize is { } expectedBaseLen && new FileInfo(fullBase).Length != expectedBaseLen)
                            continue;

                        var deltaCached = FileSafety.Child(cache, delta.Sha256.ToLowerInvariant() + ".cdelta.partial");
                        FileSafety.RejectLink(deltaCached);
                        var deltaAsset = new PackFile
                        {
                            Name = primary.Name + ".cdelta",
                            Url = delta.Url,
                            Size = delta.Size,
                            Sha256 = delta.Sha256
                        };
                        bool createdPrimaryInDelta = false;
                        Pack.FileSnapshot? deltaCreatedInode = null;
                        try
                        {
                            progress?.Report($"Patching {Math.Min(Volatile.Read(ref done) + 1, totalFiles)}/{totalFiles} via delta ({Pack.FormatBytes(delta.Size)} vs {Pack.FormatBytes(primary.Size)})");
                            if (downloadWithProgress != null) await downloadWithProgress(deltaAsset, deltaCached, new ByteProgress(_ => { }), token);
                            else if (downloadFile == null) await Pack.DownloadAsync(deltaAsset, deltaCached, null, token);
                            else await downloadFile(deltaAsset, deltaCached, token);

                            var deltaInfo = new FileInfo(deltaCached);
                            if (!deltaInfo.Exists || deltaInfo.Length != delta.Size)
                                throw new InvalidDataException($"Delta download size mismatch: {primary.Name}");
                            var deltaActualSha = await PackArtifactEngine.HashFileAsync(deltaCached, token);
                            if (!string.Equals(deltaActualSha, delta.Sha256, StringComparison.OrdinalIgnoreCase))
                                throw new InvalidDataException($"Delta download hash mismatch: {primary.Name}");

                            (actualSha, _) = await PackArtifactEngine.ApplyDeltaWithSnapshotAsync(
                                fullBase,
                                deltaCached,
                                primaryTarget,
                                primary.Size,
                                primary.Sha256,
                                delta.BaseSha256,
                                token,
                                b => ReportGroupProgress(b, "Downloading Star Wars pack", $"Patching {primary.Name}"),
                                onCreatedWithInode: (_, inode) => { createdPrimaryInDelta = true; deltaCreatedInode = inode; writing(primaryTarget, true, inode); });
                            primaryExactSnap = null; // rename from .cdelta-tmp changes metadata; require read-locked rehash at sealing
                            deltaApplied = true;
                            break;
                        }
                        catch (OperationCanceledException) when (token.IsCancellationRequested)
                        {
                            throw;
                        }
                        catch (InvalidDataException ex) when (ex.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                        {
                            throw;
                        }
                        catch (Exception ex) when (ex is IOException or HttpRequestException or InvalidDataException or TimeoutException)
                        {
                            if (createdPrimaryInDelta)
                            {
                                PackArtifactEngine.DeleteOwnedFileByInode(primaryTarget, deltaCreatedInode);
                                writing(primaryTarget, false, null);
                            }
                        }
                        finally
                        {
                            try { PackArtifactEngine.DeleteFileClearingReadOnly(deltaCached); }
                            catch (Exception cleanupErr) when (cleanupErr is IOException or UnauthorizedAccessException) { }
                        }
                    }

                    if (!deltaApplied)
                    {
                        progress?.Report($"Downloading {Math.Min(Volatile.Read(ref done) + 1, totalFiles)}/{totalFiles}: {Pack.FormatBytes(primary.Size)}");
                        if (!ReleaseSigning.IsPinnedReleaseAssetUrl(primary.Url))
                            throw new InvalidDataException("Only Clonedivers GitHub release assets may be downloaded.");
                        cached = CachedAsset(cache, primary);
                        FileSafety.RejectLink(cached);
                        if (File.Exists(cached))
                        {
                            PackArtifactEngine.ClearReadOnlyIfPresent(cached);
                            var existingPartialLen = new FileInfo(cached).Length;
                            if (existingPartialLen <= primary.Size)
                                ReportGroupProgress(existingPartialLen, "Downloading Star Wars pack", $"Downloading {primary.Name}");
                        }
                        if (downloadWithProgress != null)
                            await downloadWithProgress(primary, cached, new ByteProgress(p => ReportGroupProgress(p.Done, "Downloading Star Wars pack", $"Downloading {primary.Name}")), token);
                        else if (downloadFile == null)
                            await Pack.DownloadAsync(primary, cached, new ByteProgress(p => ReportGroupProgress(p.Done, "Downloading Star Wars pack", $"Downloading {primary.Name}")), token);
                        else
                            await downloadFile(primary, cached, token);

                        if (new FileInfo(cached).Length != primary.Size)
                            throw new InvalidDataException($"Download hash mismatch: {primary.Name}");
                        (actualSha, primaryExactSnap) = await PackArtifactEngine.CopyAndHashWithSnapshotAsync(
                            cached, primaryTarget, primary.Size, token,
                            onCreatedWithInode: (_, inode) => writing(primaryTarget, true, inode));
                        if (!string.Equals(actualSha, primary.Sha256, StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException($"Download hash mismatch: {primary.Name}");
                    }

                    if (new FileInfo(primaryTarget).Length != primary.Size || !string.Equals(actualSha, primary.Sha256, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException($"Export hash mismatch: {primary.Name}");

                    RecordVerifiedTarget(primaryTarget, actualSha, primary.Size, primaryExactSnap);
                    writing(primaryTarget, false, null);
                    exported.TryAdd(primary.Sha256, primaryTarget);

                    for (int dupIdx = 1; dupIdx < targetsForHash.Length; dupIdx++)
                    {
                        var dup = targetsForHash[dupIdx];
                        var dupTarget = FileSafety.Child(plan.Output, dup.Name);
                        var (dupSha, dupExactSnap) = await PackArtifactEngine.CopyAndHashWithSnapshotAsync(
                            primaryTarget, dupTarget, dup.Size, token,
                            onCreatedWithInode: (_, inode) => writing(dupTarget, true, inode));
                        if (new FileInfo(dupTarget).Length != dup.Size || !string.Equals(dupSha, dup.Sha256, StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException($"Export hash mismatch: {dup.Name}");
                        RecordVerifiedTarget(dupTarget, dupSha, dup.Size, dupExactSnap);
                        writing(dupTarget, false, null);
                    }

                    // Only this asset is known to be complete. Other hashes can belong to paused selections.
                    if (cached != null) PackArtifactEngine.DeleteFileClearingReadOnly(cached);

                    long finalSnapshot;
                    lock (progressGate)
                    {
                        inFlightReportedSum -= groupReported;
                        var nextCompleted = Interlocked.Add(ref completedBytes, groupTotalBytes);
                        finalSnapshot = nextCompleted + inFlightReportedSum;
                    }
                    int finishedCount = Interlocked.Add(ref done, multiplier);
                    ReportAggregate(finalSnapshot, "Downloading Star Wars pack", $"Downloading {primary.Name}", finishedCount);
                    if (finishedCount / 100 > (finishedCount - multiplier) / 100)
                        progress?.Report($"Verified {Math.Min(finishedCount, totalFiles)}/{totalFiles} files…");
                });
        }

        static bool SameCreatedInode(Pack.FileSnapshot createdHandleSnap, Pack.FileSnapshot postCloseSnap, long expectedLength) =>
            createdHandleSnap.Length == expectedLength &&
            postCloseSnap.Length == expectedLength &&
            createdHandleSnap.Volume == postCloseSnap.Volume &&
            createdHandleSnap.IdLow == postCloseSnap.IdLow &&
            createdHandleSnap.IdHigh == postCloseSnap.IdHigh &&
            createdHandleSnap.Created == postCloseSnap.Created;

        var manifestPath = FileSafety.Child(plan.Output, "manifest.json");
        var manifestBytes = ExportManifest(plan.Selection);
        Pack.FileSnapshot? manifestCreatedInode;
        Pack.FileSnapshot? manifestHandleSnap;
        await using (var manifestStream = new FileStream(manifestPath, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        {
            manifestCreatedInode = PackArtifactEngine.ReadHandleSnapshot(manifestPath, manifestStream.SafeFileHandle);
            writing(manifestPath, true, manifestCreatedInode);
            await manifestStream.WriteAsync(manifestBytes, ct);
            await manifestStream.FlushAsync(ct);
            manifestStream.Flush(flushToDisk: true);
            manifestHandleSnap = PackArtifactEngine.ReadHandleSnapshot(manifestPath, manifestStream.SafeFileHandle);
        }
        var manifestSnap = PackArtifactEngine.ReadSnapshot(manifestPath);
        if (manifestHandleSnap is not { } mAnchor ||
            manifestSnap is not { } mPostClose ||
            !SameCreatedInode(mAnchor, mPostClose, manifestBytes.Length))
        {
            disownTarget?.Invoke(manifestPath);
            throw new InvalidDataException("Export manifest changed immediately after creation.");
        }
        recordOwnedSnapshot?.Invoke(manifestPath, manifestSnap);

        var receiptPath = FileSafety.Child(plan.Output, ReceiptName);
        var receiptTemp = receiptPath + ".tmp";
        var receiptBytes = JsonSerializer.SerializeToUtf8Bytes(new Receipt { Selection = plan.Selection }, Json);
        FileSafety.RejectLink(receiptTemp);
        bool createdReceiptTemp = false;
        bool capturedReceiptTempSnap = false;
        Pack.FileSnapshot? receiptCreatedInode = null;
        Pack.FileSnapshot? receiptTempSnap = null;
        try
        {
            Pack.FileSnapshot? receiptHandleSnap;
            await using (var receiptFile = new FileStream(receiptTemp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                receiptCreatedInode = PackArtifactEngine.ReadHandleSnapshot(receiptTemp, receiptFile.SafeFileHandle);
                createdReceiptTemp = true;
                writing(receiptTemp, true, receiptCreatedInode);
                await receiptFile.WriteAsync(receiptBytes, ct);
                await receiptFile.FlushAsync(ct);
                receiptFile.Flush(flushToDisk: true);
                receiptHandleSnap = PackArtifactEngine.ReadHandleSnapshot(receiptTemp, receiptFile.SafeFileHandle);
            }
            receiptTempSnap = PackArtifactEngine.ReadSnapshot(receiptTemp);
            if (receiptHandleSnap is not { } rAnchor ||
                receiptTempSnap is not { } rPostClose ||
                !SameCreatedInode(rAnchor, rPostClose, receiptBytes.Length))
            {
                createdReceiptTemp = false;
                disownTarget?.Invoke(receiptTemp);
                throw new InvalidDataException("Export receipt staging file changed immediately after creation.");
            }
            capturedReceiptTempSnap = true;
            recordOwnedSnapshot?.Invoke(receiptTemp, receiptTempSnap);
            ct.ThrowIfCancellationRequested();
            BeforeExportSealForTests?.Invoke(plan.Output);

            // Hold a FileShare.Read handle on every payload blob across verification, strict ReadOnly sealing,
            // and post-seal FileSnapshot capture. Skip rehashing ONLY when all 10 FileSnapshot fields (including
            // ChangeTime and NTFS USN) match the exact handle-captured snapshot; otherwise recompute SHA-256
            // directly from the locked handle before sealing.
            var verifiedStamps = new List<(string FullPath, PackArtifactEngine.CachedArtifactStamp Stamp)>(written.Count);
            var verifiedTicks = DateTime.UtcNow.Ticks;
            foreach (var (targetPath, hash, expectedSize, exactSnap) in written)
            {
                FileSafety.RejectLink(targetPath);
                Pack.FileSnapshot? lockedPreSealSnap;
                await using (var verifyStream = new FileStream(
                    targetPath,
                    FileMode.Open,
                    FileAccess.Read,
                    FileShare.Read,
                    65536,
                    FileOptions.Asynchronous | FileOptions.SequentialScan))
                {
                    if (verifyStream.Length != expectedSize)
                        throw new InvalidDataException($"Export file changed before receipt sealing: {Path.GetFileName(targetPath)}");

                    lockedPreSealSnap = PackArtifactEngine.ReadHandleSnapshot(targetPath, verifyStream.SafeFileHandle);
                    bool exactContinuity =
                        exactSnap is { } expectedExact &&
                        lockedPreSealSnap is { } observedExact &&
                        PackArtifactEngine.CanReuseHash(observedExact) &&
                        observedExact == expectedExact;

                    if (!exactContinuity)
                    {
                        if (expectedSize > 0)
                        {
                            var rehashedBytes = await SHA256.HashDataAsync(verifyStream, ct);
                            var rehashed = Convert.ToHexString(rehashedBytes).ToLowerInvariant();
                            if (!string.Equals(rehashed, hash, StringComparison.OrdinalIgnoreCase))
                                throw new InvalidDataException($"Export file changed after verification: {Path.GetFileName(targetPath)}");
                        }
                        else if (!string.Equals(PackFile.EmptySha, hash, StringComparison.OrdinalIgnoreCase))
                        {
                            throw new InvalidDataException($"Export file changed after verification: {Path.GetFileName(targetPath)}");
                        }
                    }

                    // Mandatory strict ReadOnly sealing while verifyStream (FileShare.Read) blocks concurrent writers/deleters:
                    PackArtifactEngine.SealFileReadOnlyStrict(targetPath);
                }

                // Read post-seal snapshot after verifyStream closes so NTFS USN_REASON_CLOSE from sealing is finalized.
                var postSealSnap = PackArtifactEngine.ReadSnapshot(targetPath);
                var info = new FileInfo(targetPath);
                info.Refresh();
                if (!info.Exists || info.Length != expectedSize || (info.Attributes & FileAttributes.ReadOnly) == 0)
                    throw new IOException($"Export file could not be sealed read-only: {Path.GetFileName(targetPath)}");
                if (lockedPreSealSnap is { } anchor && (postSealSnap is not { } observedPostSeal ||
                    !anchor.MatchesInodeAndWriteTime(observedPostSeal, expectedSize)))
                {
                    throw new InvalidDataException($"Export file changed during receipt sealing: {Path.GetFileName(targetPath)}");
                }

                verifiedStamps.Add((
                    info.FullName,
                    new PackArtifactEngine.CachedArtifactStamp(info.Length, info.LastWriteTimeUtc.Ticks, info.CreationTimeUtc.Ticks, hash, verifiedTicks)
                    {
                        Snapshot = postSealSnap
                    }));
            }

            // Hold BOTH manifestVerify and receiptVerify open with FileShare.Read ONLY (denying FileShare.Write AND
            // FileShare.Delete) across identity/byte verification AND exclusive FileMode.CreateNew receipt publication
            // so no competing replacement can ever be published to receiptPath or deleted by failure cleanup.
            FileSafety.RejectLink(manifestPath);
            if (!File.Exists(manifestPath))
            {
                disownTarget?.Invoke(manifestPath);
                throw new InvalidDataException("Export manifest disappeared before receipt publication.");
            }
            FileSafety.RejectLink(receiptTemp);
            if (!File.Exists(receiptTemp))
            {
                createdReceiptTemp = false;
                disownTarget?.Invoke(receiptTemp);
                throw new InvalidDataException("Export receipt staging file disappeared before publication.");
            }
            FileSafety.RejectLink(receiptPath);

            await using (var manifestVerify = new FileStream(manifestPath, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                var observedManifestSnap = PackArtifactEngine.ReadHandleSnapshot(manifestPath, manifestVerify.SafeFileHandle);
                if (manifestSnap is not { } expectedManifest ||
                    observedManifestSnap is not { } actualManifest ||
                    actualManifest != expectedManifest ||
                    manifestVerify.Length != manifestBytes.Length)
                {
                    disownTarget?.Invoke(manifestPath);
                    throw new InvalidDataException("Export manifest changed before receipt publication.");
                }
                var manifestCheckBuf = new byte[manifestBytes.Length];
                await manifestVerify.ReadExactlyAsync(manifestCheckBuf, ct);
                if (!manifestCheckBuf.AsSpan().SequenceEqual(manifestBytes))
                {
                    disownTarget?.Invoke(manifestPath);
                    throw new InvalidDataException("Export manifest content changed before receipt publication.");
                }

                await using (var receiptVerify = new FileStream(receiptTemp, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    var observedReceiptSnap = PackArtifactEngine.ReadHandleSnapshot(receiptTemp, receiptVerify.SafeFileHandle);
                    if (receiptTempSnap is not { } expectedReceipt ||
                        observedReceiptSnap is not { } actualReceipt ||
                        actualReceipt != expectedReceipt ||
                        receiptVerify.Length != receiptBytes.Length)
                    {
                        createdReceiptTemp = false;
                        disownTarget?.Invoke(receiptTemp);
                        throw new InvalidDataException("Export receipt staging file changed before publication.");
                    }
                    var receiptCheckBuf = new byte[receiptBytes.Length];
                    await receiptVerify.ReadExactlyAsync(receiptCheckBuf, ct);
                    if (!receiptCheckBuf.AsSpan().SequenceEqual(receiptBytes))
                    {
                        createdReceiptTemp = false;
                        disownTarget?.Invoke(receiptTemp);
                        throw new InvalidDataException("Export receipt staging content changed before publication.");
                    }

                    await using var receiptOut = new FileStream(receiptPath, FileMode.CreateNew, FileAccess.Write, FileShare.None);
                    var receiptOutInode = PackArtifactEngine.ReadHandleSnapshot(receiptPath, receiptOut.SafeFileHandle);
                    writing(receiptPath, true, receiptOutInode);
                    await receiptOut.WriteAsync(receiptCheckBuf, ct);
                    await receiptOut.FlushAsync(ct);
                    receiptOut.Flush(flushToDisk: true);
                }
            }

            // Delete our verified staging file by locked handle inode (never by path!).
            PackArtifactEngine.DeleteOwnedFileByInode(receiptTemp, receiptTempSnap, requireExactSnapshot: true);
            createdReceiptTemp = false;
            writing(receiptTemp, false, null);

            if (cacheFile != null)
            {
                foreach (var (fullPath, stamp) in verifiedStamps)
                {
                    if (stamp.Snapshot is { } snap && PackArtifactEngine.ReadSnapshot(fullPath) == snap)
                        hashCache[fullPath] = stamp;
                }
                PackArtifactEngine.SaveHashCache(cacheFile, hashCache);
            }

            // Export succeeded completely: release metadata ownership from failure cleanup.
            writing(manifestPath, false, null);
            writing(receiptPath, false, null);
        }
        finally
        {
            if (createdReceiptTemp)
            {
                PackArtifactEngine.DeleteOwnedFileByInode(
                    receiptTemp,
                    capturedReceiptTempSnap ? receiptTempSnap : receiptCreatedInode,
                    requireExactSnapshot: capturedReceiptTempSnap);
                writing(receiptTemp, false, null);
            }
        }
    }
    internal sealed class ByteProgress(Action<(long Done, long Total)> report) : IProgress<(long Done, long Total)>
    { public void Report((long Done, long Total) value) => report(value); }
    internal static byte[] ExportManifest(Selection selection)
    {
        var name = selection.Mode == "empire" ? "EmpireDivers" : "Clonedivers";
        return JsonSerializer.SerializeToUtf8Bytes(new {
            Version = 1, Guid = GuidFor(selection.Mode), Name = $"{name} {selection.Version} ({selection.Texture})",
            Description = "Star Wars pack for HellForge. Choose difficulties 1–12 in game. Gameplay and multiplayer validation pending.", Options = Array.Empty<object>()
        }, Json);
    }
    static bool MatchesPayload(FileInfo file, PackFile expected)
    {
        if (file.Length != expected.Size) return false;
        using var stream = file.OpenRead();
        return Convert.ToHexString(SHA256.HashData(stream)).Equals(expected.Sha256, StringComparison.OrdinalIgnoreCase);
    }
    const string ResumeMarker = ".clonedivers-resume";
    internal static bool IsLauncherExport(string name) =>
        System.Text.RegularExpressions.Regex.IsMatch(name, "^(clonedivers|commandos|empire|linux)-[0-9a-f]{32}$");
    static bool MatchesExportMode(string name, string mode) =>
        name.StartsWith(mode + "-", StringComparison.Ordinal) || name.StartsWith("linux-", StringComparison.Ordinal);

    // The completed selection includes empty companions and duplicate payloads omitted from plan.Local.
    static void PruneAbandonedExports(Plan plan, DateTime before)
    {
        var exports = new DirectoryInfo(Path.GetDirectoryName(Path.GetFullPath(plan.Output))!);
        if (exports.Name != "exports" || !exports.Exists || exports.Attributes.HasFlag(FileAttributes.ReparsePoint)) return;
        var completed = plan.Selection.Files.ToDictionary(f => f.Name, PlatformPaths.Comparer);
        bool Unexpected(FileSystemInfo entry)
        {
            if (entry is not FileInfo file || file.Attributes.HasFlag(FileAttributes.ReparsePoint)) return true;
            if (file.Name == ResumeMarker) return file.Length != 0;
            return !completed.TryGetValue(file.Name, out var payload) || !MatchesPayload(file, payload);
        }
        foreach (var folder in exports.EnumerateDirectories())
            try
            {
                if (folder.Attributes.HasFlag(FileAttributes.ReparsePoint) || folder.LastWriteTimeUtc >= before || File.Exists(Path.Combine(folder.FullName, ReceiptName)) ||
                    !IsLauncherExport(folder.Name) || !MatchesExportMode(folder.Name, plan.Selection.Mode) ||
                    !File.Exists(FileSafety.Child(folder.FullName, ResumeMarker)) || folder.EnumerateFileSystemInfos().Any(Unexpected)) continue;
                DeleteStorageFolder(exports.Parent!.FullName, folder.FullName);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
    }

    internal static Selection? ReadStorageReceipt(string folder)
    {
        var path = Path.Combine(folder, ReceiptName);
        for (var parent = new DirectoryInfo(folder); parent != null; parent = parent.Parent) FileSafety.RejectLink(parent.FullName);
        FileSafety.RejectLink(path);
        if (!File.Exists(path)) return null;
        using var document = JsonDocument.Parse(FileSafety.ReadMetadata(path, 4 * 1024 * 1024));
        // Receipt.Format defaults to 1 for new exports. Cleanup needs an explicit format on disk.
        var keys = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        if (document.RootElement.ValueKind != JsonValueKind.Object ||
            document.RootElement.EnumerateObject().Any(p => !keys.Add(p.Name)) || !keys.Contains(nameof(Receipt.Format)))
            throw new InvalidDataException("Invalid export receipt.");
        var receipt = document.RootElement.Deserialize<Receipt>(Json);
        if (receipt?.Format != 1 || receipt.Selection == null || receipt.Selection.Options == null ||
            receipt.Selection.Version == null || receipt.Selection.Texture == null ||
            receipt.Selection.GameBuild == null || receipt.Selection.ManifestSha256 == null)
            throw new InvalidDataException("Invalid export receipt.");
        _ = GuidFor(receipt.Selection.Mode); FileSafety.ValidateTargets(receipt.Selection.Files);
        return receipt.Selection;
    }
    internal static string SelectionIdentity(Selection s) => JsonSerializer.Serialize(new {
        s.Mode, s.Texture, s.Version, s.GameBuild, s.ManifestSha256,
        Options = s.Options.OrderBy(p => p.Key, StringComparer.Ordinal),
        Files = s.Files.OrderBy(f => f.Name, StringComparer.Ordinal).Select(f => new { f.Name, f.Size, f.Sha256 })
    });
    internal static string StorageName(string name) =>
        System.Text.RegularExpressions.Regex.Replace(name, "^deleting-([0-9a-f]{32}-)?", "");

    internal static bool IsPackBackup(string name) =>
        System.Text.RegularExpressions.Regex.IsMatch(name, @"^\d{8}-\d{6}-(regular-)?[0-9a-f]{32}$");

    internal static Selection? OwnedExport(DirectoryInfo folder, bool verifyPayloads = true)
    {
        try
        {
            var name = StorageName(folder.Name);
            if (!IsLauncherExport(name) || ReadStorageReceipt(folder.FullName) is not { } selection ||
                !FileSafety.IsSha256(selection.ManifestSha256) || string.IsNullOrWhiteSpace(selection.Version) ||
                string.IsNullOrWhiteSpace(selection.Texture) || string.IsNullOrWhiteSpace(selection.GameBuild) ||
                !MatchesExportMode(name, selection.Mode)) return null;
            var expected = selection.Files.ToDictionary(f => f.Name, PlatformPaths.Comparer);
            bool hasManifest = false;
            foreach (var entry in folder.EnumerateFileSystemInfos())
            {
                if (entry is not FileInfo file || file.Attributes.HasFlag(FileAttributes.ReparsePoint)) return null;
                if (file.Name == ReceiptName) continue;
                if (file.Name == "manifest.json")
                {
                    var generated = ExportManifest(selection);
                    if (file.Length != generated.Length || !FileSafety.ReadMetadata(file.FullName, generated.Length).Span.SequenceEqual(generated)) return null;
                    hasManifest = true;
                    continue;
                }
                if (!expected.Remove(file.Name, out var payload) || file.Length != payload.Size ||
                    verifyPayloads && !MatchesPayload(file, payload)) return null;
            }
            // An interrupted DeleteStorageFolder can leave only part of the recorded inventory.
            if (folder.Name == name && (!hasManifest || expected.Count != 0)) return null;
            return selection;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or ArgumentException or InvalidOperationException or NotSupportedException)
        { return null; }
    }
    internal static List<string> SupersededExports(string exports, HashSet<string> selections)
    {
        FileSafety.RejectLink(exports);
        if (!Directory.Exists(exports)) return [];
        var receipts = new List<(DirectoryInfo Folder, Selection Selection)>();
        foreach (var folder in new DirectoryInfo(exports).EnumerateDirectories())
        {
            if (IsLauncherExport(folder.Name) && OwnedExport(folder, verifyPayloads: false) is { } selection) receipts.Add((folder, selection));
        }
        return receipts.GroupBy(r => r.Selection.Mode).SelectMany(group => group.OrderByDescending(r => r.Folder.LastWriteTimeUtc)
            .ThenBy(r => r.Folder.Name, StringComparer.Ordinal).Skip(1))
            .Where(r => !selections.Contains(SelectionIdentity(r.Selection)) && OwnedExport(r.Folder) != null)
            .Select(r => r.Folder.FullName).ToList();
    }
    internal static void DeleteStorageFolder(string cache, string folder)
    {
        cache = Path.TrimEndingDirectorySeparator(Path.GetFullPath(cache));
        folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
        if (folder.Equals(cache, StringComparison.OrdinalIgnoreCase) || !Within(folder, cache)) throw new IOException("Storage cleanup escaped its cache.");
        for (var parent = new DirectoryInfo(folder); parent != null; parent = parent.Parent) FileSafety.RejectLink(parent.FullName);
        if (!Directory.Exists(folder)) return;
        RejectLinksInTree(folder);

        var active = folder;
        var name = Path.GetFileName(folder);
        if (!name.StartsWith("deleting-", StringComparison.Ordinal))
        {
            var parent = Path.GetDirectoryName(folder)!;
            var renamed = Path.Combine(parent, "deleting-" + name);
            if (Directory.Exists(renamed) || File.Exists(renamed))
                renamed = Path.Combine(parent, "deleting-" + Guid.NewGuid().ToString("N") + "-" + name);
            FileSafety.RejectLink(renamed);
            try
            {
                Directory.Move(folder, renamed);
                active = renamed;
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException)
            {
                // If an open handle blocks renaming now, delete contents before markers so cleanup remains retryable.
            }
        }

        var (directories, files) = CollectStorageTree(active);
        Exception? failure = null;
        // Delete previous-pack and other content before marker files so an interrupted or locked
        // delete keeps its identifying marker (or deleting-* name) for subsequent retry.
        foreach (var file in files.Where(f => !IsStorageMarker(active, f))
                     .OrderBy(f => string.Equals(Path.GetDirectoryName(f), active, PlatformPaths.Comparison) ? 1 : 0))
        {
            try { PackArtifactEngine.DeleteFileClearingReadOnly(file); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { failure ??= error; }
        }
        if (failure != null) System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(failure).Throw();

        for (int i = directories.Count - 1; i >= 1; i--)
            Directory.Delete(directories[i], false);

        foreach (var file in files.Where(f => IsStorageMarker(active, f)))
            PackArtifactEngine.DeleteFileClearingReadOnly(file);

        Directory.Delete(active, false);
    }

    static void RejectLinksInTree(string folder)
    {
        var pending = new Stack<string>();
        pending.Push(folder);
        while (pending.TryPop(out var directory))
        {
            FileSafety.RejectLink(directory);
            foreach (var path in Directory.EnumerateFileSystemEntries(directory))
            {
                FileSafety.RejectLink(path);
                if (Directory.Exists(path)) pending.Push(path);
            }
        }
    }

    static (List<string> Directories, List<string> Files) CollectStorageTree(string folder)
    {
        var directories = new List<string>();
        var files = new List<string>();
        var queue = new Queue<string>();
        queue.Enqueue(folder);
        while (queue.TryDequeue(out var directory))
        {
            FileSafety.RejectLink(directory);
            directories.Add(directory);
            foreach (var path in Directory.EnumerateFileSystemEntries(directory))
            {
                FileSafety.RejectLink(path);
                if (Directory.Exists(path)) queue.Enqueue(path);
                else files.Add(path);
            }
        }
        return (directories, files);
    }

    static bool IsStorageMarker(string root, string file) =>
        string.Equals(Path.GetDirectoryName(file), root, PlatformPaths.Comparison) &&
        (Path.GetFileName(file).Equals("outcome.json", StringComparison.OrdinalIgnoreCase) ||
         Path.GetFileName(file).Equals(ReceiptName, StringComparison.OrdinalIgnoreCase));

    internal static async Task CopyLocalAsync(string source, string target, long expected, CancellationToken ct, Action<long>? bytes = null)
    {
        _ = await PackArtifactEngine.CopyAndHashAsync(source, target, expected, ct, bytes);
    }
    internal static Task CopyExactAsync(Stream input, Stream output, long expected, CancellationToken ct, Action<long>? bytes = null) =>
        PackArtifactEngine.CopyExactStreamAsync(input, output, expected, ct, bytes);

    sealed record VerifyStamp(string Folder, string Identity, long VerifiedUtcTicks, long ReceiptSize, long ReceiptTicks, long ReceiptCreationTicks,
        long ManifestSize, long ManifestTicks, long ManifestCreationTicks, Dictionary<string, VerifyFileStamp> Files);
    sealed record VerifyFileStamp(long Size, long LastWriteTicks, long CreationTicks, Pack.FileSnapshot? Snapshot, string? Sha256 = null);

    static string? ExportCacheFile(string folder)
    {
        var exports = new DirectoryInfo(folder).Parent;
        return exports?.Parent != null && exports.Name.Equals("exports", PlatformPaths.Comparison)
            ? Path.Combine(exports.Parent.FullName, PackArtifactEngine.HashCacheFileName) : null;
    }

    internal static async Task VerifyExportAsync(string folder, Selection expected, IProgress<(long Done, long Total)>? bytes,
        CancellationToken ct, string? cacheRoot = null)
    {
        await VerifyMetadataAsync(folder, expected, ct);
        var cacheFile = ExportCacheFile(folder);
        if (cacheRoot == null || !string.Equals(cacheFile, Path.Combine(cacheRoot, PackArtifactEngine.HashCacheFileName), PlatformPaths.Comparison))
            cacheFile = null;
        var stamps = PackArtifactEngine.LoadHashCache(cacheFile);
        await PackArtifactEngine.VerifyPackFilesAsync(folder, expected.Files, bytes, ct, cache: stamps);
        await VerifyFolderMetadataAsync(folder, expected, ct);
        PackArtifactEngine.SaveHashCache(cacheFile, stamps);
    }

    public static Task VerifyAsync(string folder, Selection expected, CancellationToken ct = default) =>
        VerifyAsync(folder, expected, null, ct);

    public static async Task VerifyAsync(string folder, Selection expected, IProgress<(long Done, long Total)>? bytes, CancellationToken ct = default)
    {
        await VerifyMetadataAsync(folder, expected, ct);
        await VerifyContentAsync(folder, expected, bytes, ct);
    }

    public static Task<bool> VerifyForLaunchAsync(string folder, Selection expected, string? verifyCachePath,
        IProgress<(long Done, long Total)>? bytes = null, CancellationToken ct = default) =>
        VerifyInstalledAsync(folder, expected, verifyCachePath, bytes, ct);

    internal static async Task<bool> VerifyInstalledAsync(string folder, Selection expected, string? verifyCachePath,
        IProgress<(long Done, long Total)>? bytes, CancellationToken ct, bool forceFull = false,
        Action<string, long>? payloadRead = null)
    {
        ct.ThrowIfCancellationRequested();
        var before = CaptureLayout(folder, expected);
        await VerifyMetadataAsync(folder, expected, ct);
        var cache = PackArtifactEngine.LoadHashCache(null);
        var previous = forceFull || verifyCachePath == null ? null : ReadLayout(verifyCachePath, before);
        var migrate = previous == null && !forceFull && verifyCachePath != null &&
            Path.GetFileName(verifyCachePath) == $"verify-cache-{PackId(expected.Mode)}.json";
        if (migrate) previous = ReadLayout(Path.Combine(Path.GetDirectoryName(verifyCachePath!)!, "verify-cache.json"), before);
        // A layout miss has no trusted change list. A second payload can have
        // changed in place with its old length and timestamps restored. Hash
        // everything on a miss; only an intact layout can reuse individual
        // stamps, still subject to the engine's per-file two-second guard.
        if (previous != null && SameMetadata(previous, before) &&
            before.Files.All(pair => previous.Files.TryGetValue(pair.Key, out var old) && old != null &&
                (old with { Sha256 = null }) == pair.Value))
        {
            foreach (var file in expected.Files)
            {
                var old = previous.Files[file.Name];
                // The selection identifies the request. Only a prior verification can attest the bytes.
                if (!PackArtifactEngine.CanReuseHash(old.Snapshot) || old.Sha256 == null ||
                    !old.Sha256.Equals(file.Sha256, StringComparison.OrdinalIgnoreCase)) continue;
                cache[Path.Combine(before.Folder, file.Name)] = new(old.Size, old.LastWriteTicks,
                    old.CreationTicks, old.Sha256, previous.VerifiedUtcTicks) { Snapshot = old.Snapshot };
            }
        }
        else previous = null;

        int reads = 0;
        await PackArtifactEngine.VerifyPackFilesAsync(folder, expected.Files, bytes, ct, cache: cache,
            payloadRead: (path, size) =>
            {
                Interlocked.Increment(ref reads);
                payloadRead?.Invoke(path, size);
            });
        await VerifyFolderMetadataAsync(folder, expected, ct);
        var after = CaptureLayout(folder, expected);
        if (!SameMetadata(before, after) || before.Files.Any(pair => after.Files[pair.Key] != pair.Value))
            throw new InvalidDataException("The installed pack changed during verification. Retry before launching.");
        ct.ThrowIfCancellationRequested();
        // Empty payloads never issue reads, so zero reads alone cannot establish a cache hit.
        bool warm = previous != null && reads == 0 && before.Files.Values.All(f => PackArtifactEngine.CanReuseHash(f.Snapshot));
        if (verifyCachePath != null && (!warm || migrate))
        {
            foreach (var file in expected.Files)
            {
                var state = before.Files[file.Name];
                if (cache.TryGetValue(Path.Combine(before.Folder, file.Name), out var verified) &&
                    verified.Snapshot == state.Snapshot)
                    before.Files[file.Name] = state with { Sha256 = verified.Sha256 };
            }
            SaveVerifiedLayout(before, verifyCachePath);
        }
        return warm;
    }

    // Fast readiness only. Every launch runs VerifyForLaunchAsync.
    public static async Task VerifyMetadataAsync(string folder, Selection expected, CancellationToken ct = default)
    {
        FileSafety.RejectLink(folder);
        var receiptPath = FileSafety.Child(folder, ReceiptName);
        if (!File.Exists(receiptPath) || new FileInfo(receiptPath).Length > 4 * 1024 * 1024) throw new InvalidDataException("Pack receipt missing or oversized; prepare the pack again.");
        var receipt = JsonSerializer.Deserialize<Receipt>(await File.ReadAllTextAsync(receiptPath, ct), Json);
        if (receipt?.Format != 1 || receipt.Selection is not { } actual || actual.GameBuild != expected.GameBuild ||
            actual.ManifestSha256 != expected.ManifestSha256 || actual.Mode != expected.Mode || actual.Texture != expected.Texture ||
            actual.Version != expected.Version || actual.Files == null || !SameFiles(actual.Files, expected.Files) || actual.Options == null ||
            actual.Options.Count != expected.Options.Count || expected.Options.Any(pair => !actual.Options.TryGetValue(pair.Key, out var value) || value != pair.Value))
            throw new InvalidDataException("This pack does not match the selected mode/options; prepare it again.");
    }
    static async Task VerifyContentAsync(string folder, Selection expected, IProgress<(long Done, long Total)>? bytes, CancellationToken ct)
    {
        // Compare to the trusted catalog, not only the mutable receipt, using bounded-parallel 1 MiB SequentialScan reads.
        await PackArtifactEngine.VerifyPackFilesAsync(folder, expected.Files, bytes, ct);
        await VerifyFolderMetadataAsync(folder, expected, ct);
    }

    static async Task VerifyFolderMetadataAsync(string folder, Selection expected, CancellationToken ct)
    {
        var present = Directory.EnumerateFiles(folder).Select(p => Path.GetFileName(p)).ToHashSet(PlatformPaths.Comparer);
        var allowed = expected.Files.Select(f => f.Name).Append("manifest.json").Append(ReceiptName);
        if (!present.SetEquals(allowed)) throw new InvalidDataException("The pack contains unexpected files; prepare it again.");
        var manifestPath = FileSafety.Child(folder, "manifest.json");
        FileSafety.RejectLink(manifestPath);
        using var manifest = JsonDocument.Parse(await File.ReadAllTextAsync(manifestPath, ct));
        if (manifest.RootElement.GetProperty("Guid").GetString() != GuidFor(expected.Mode) ||
            manifest.RootElement.GetProperty("Options").GetArrayLength() != 0 || manifest.RootElement.TryGetProperty("Include", out _))
            throw new InvalidDataException("The cosmetic pack manifest changed; prepare it again.");
        if (Directory.EnumerateDirectories(folder).Any()) throw new InvalidDataException("Unexpected folders in the Star Wars pack.");
    }

    static bool SameMetadata(VerifyStamp a, VerifyStamp b) =>
        a.ReceiptSize == b.ReceiptSize && a.ReceiptTicks == b.ReceiptTicks && a.ReceiptCreationTicks == b.ReceiptCreationTicks &&
        a.ManifestSize == b.ManifestSize && a.ManifestTicks == b.ManifestTicks && a.ManifestCreationTicks == b.ManifestCreationTicks;

    static VerifyStamp? ReadLayout(string path, VerifyStamp current)
    {
        try
        {
            for (var parent = new DirectoryInfo(Path.GetFullPath(path)); parent != null; parent = parent.Parent)
                FileSafety.RejectLink(parent.FullName);
            if (!File.Exists(path) || new FileInfo(path).Length > 4 * 1024 * 1024) return null;
            var stamp = JsonSerializer.Deserialize<VerifyStamp>(File.ReadAllText(path), Json);
            return stamp?.Files != null && stamp.Files.Count == current.Files.Count &&
                stamp.VerifiedUtcTicks > 0 && stamp.VerifiedUtcTicks <= current.VerifiedUtcTicks &&
                string.Equals(stamp.Folder, current.Folder, PlatformPaths.Comparison) &&
                stamp.Identity == current.Identity ? stamp : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or ArgumentException or NotSupportedException)
        { return null; }
    }

    static VerifyStamp CaptureLayout(string folder, Selection expected)
    {
        var started = DateTime.UtcNow.Ticks;
        VerifyFileStamp Read(string name, bool payload = false)
        {
            var info = new FileInfo(FileSafety.Child(folder, name));
            if (!info.Exists) throw new InvalidDataException($"Missing pack file: {name}.");
            return new(info.Length, info.LastWriteTimeUtc.Ticks, info.CreationTimeUtc.Ticks,
                payload ? PackArtifactEngine.ReadSnapshot(info.FullName) : null);
        }
        var receipt = Read(ReceiptName);
        var manifest = Read("manifest.json");
        var files = expected.Files.ToDictionary(f => f.Name, f => Read(f.Name, payload: true), StringComparer.OrdinalIgnoreCase);
        return new(Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder)), SelectionIdentity(expected), started,
            receipt.Size, receipt.LastWriteTicks, receipt.CreationTicks,
            manifest.Size, manifest.LastWriteTicks, manifest.CreationTicks, files);
    }

    static void SaveVerifiedLayout(VerifyStamp stamp, string verifyCachePath)
    {
        try
        {
            for (var parent = new DirectoryInfo(Path.GetFullPath(verifyCachePath)); parent != null; parent = parent.Parent)
                FileSafety.RejectLink(parent.FullName);
            var directory = Path.GetDirectoryName(Path.GetFullPath(verifyCachePath))!;
            Directory.CreateDirectory(directory);
            var temp = verifyCachePath + ".tmp";
            FileSafety.RejectLink(temp);
            File.WriteAllText(temp, JsonSerializer.Serialize(stamp, Json));
            File.Move(temp, verifyCachePath, overwrite: true);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException) { }
    }

    static bool SameFiles(List<PackFile> a, List<PackFile> b) => a.Count == b.Count &&
        a.OrderBy(f => f.Name, StringComparer.Ordinal).Zip(b.OrderBy(f => f.Name, StringComparer.Ordinal)).All(p =>
            p.First.Name == p.Second.Name && p.First.Size == p.Second.Size && p.First.Sha256 == p.Second.Sha256);

    static void RejectInstallationOutput(string output)
    {
        for (var parent = new DirectoryInfo(Path.GetDirectoryName(output)!); parent != null; parent = parent.Parent)
        {
            FileSafety.RejectLink(parent.FullName);
            if (parent.Name.Equals("steamapps", StringComparison.OrdinalIgnoreCase) || File.Exists(Path.Combine(parent.FullName, "hellforge-install.json")))
                throw new IOException("Export outside Steam and HellForge installations, then import through HellForge.");
        }
    }
    static bool Within(string path, string root) => path.Equals(root, StringComparison.OrdinalIgnoreCase) || path.StartsWith(Path.TrimEndingDirectorySeparator(root) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);
    public static Task<string> HashAsync(string path, CancellationToken ct = default) =>
        PackArtifactEngine.HashFileAsync(path, ct);
}

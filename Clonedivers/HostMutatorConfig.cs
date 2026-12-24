using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Clonedivers;

public sealed record HostMutatorOptions
{
    [JsonPropertyName("format")]
    public int Format { get; init; } = 1;

    [JsonPropertyName("chaosIntensity")]
    public string ChaosIntensity { get; init; } = "standard";

    [JsonPropertyName("heavySeaf")]
    public string HeavySeaf { get; init; } = "standard";

    [JsonPropertyName("fasterCorpseCleanup")]
    public bool FasterCorpseCleanup { get; init; } = true;

    [JsonPropertyName("theaterPreset")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? TheaterPreset { get; init; }

    [JsonPropertyName("activeMode")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public string? ActiveMode { get; init; }

    [JsonPropertyName("corpseDelaySeconds")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? CorpseDelaySeconds { get; init; }

    [JsonPropertyName("corpseTurboReaper")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public bool? CorpseTurboReaper { get; init; }

    [JsonPropertyName("targetActiveUnits")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? TargetActiveUnits { get; init; }

    [JsonPropertyName("virtualTheaterBudget")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? VirtualTheaterBudget { get; init; }

    [JsonPropertyName("spawnRadiusMinM")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? SpawnRadiusMinM { get; init; }

    [JsonPropertyName("spawnRadiusMaxM")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? SpawnRadiusMaxM { get; init; }

    [JsonPropertyName("seafWaveCeiling")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? SeafWaveCeiling { get; init; }

    [JsonPropertyName("mapRadiusPermille")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? MapRadiusPermille { get; init; }

    [JsonPropertyName("updatedUtc")]
    public DateTimeOffset UpdatedUtc { get; init; } = DateTimeOffset.UtcNow;

    [JsonInclude, JsonExtensionData]
    internal Dictionary<string, JsonElement>? Extra { get; init; }

    [JsonIgnore]
    public bool IsUltrakillTheater =>
        HostMutatorConfig.IsUltrakillTheater(TheaterPreset, ChaosIntensity);

    public void Validate()
    {
        if (Format != 1 ||
            !HostMutatorConfig.IsValidChaosIntensity(ChaosIntensity) ||
            !HostMutatorConfig.IsValidHeavySeaf(HeavySeaf) ||
            (TheaterPreset != null && !HostMutatorConfig.IsValidTheaterPreset(TheaterPreset)) ||
            (ActiveMode != null && !HostMutatorConfig.IsValidActiveMode(ActiveMode)) ||
            CorpseDelaySeconds is < 0 or > 120 ||
            TargetActiveUnits is < 12 or > 8000 ||
            VirtualTheaterBudget is < 12 or > 20000 ||
            SpawnRadiusMinM is < 28 or > 400 ||
            SpawnRadiusMaxM is < 45 or > 950 ||
            (SpawnRadiusMinM is { } rMin && SpawnRadiusMaxM is { } rMax && rMin > rMax) ||
            SeafWaveCeiling is < 6 or > 600 ||
            MapRadiusPermille is < 380 or > 950)
        {
            throw new InvalidDataException("Unsupported host gameplay mutator options.");
        }
    }
}

/// <summary>
/// Reads and atomically writes &lt;installRoot&gt;/mods/clonedivers-host-options.json (symlink-safe, UTF-8 without BOM)
/// so host-authoritative mods can read runtime intensity and Level 12 ULTRAKILL theater budgets without altering HellForge co-op mod hashes.
/// </summary>
public static class HostMutatorConfig
{
    public const string FileName = "clonedivers-host-options.json";

    // cd_json_skip_value_ starts each extension at depth 1 and rejects depth > 16.
    const int NativeMaxDepth = 16;
    static readonly JsonSerializerOptions WriteJson = new()
    {
        MaxDepth = NativeMaxDepth,
        WriteIndented = true,
        PropertyNameCaseInsensitive = true
    };

    const int MaxBytes = 64 * 1024;
    static readonly object WriteGate = new();
    static readonly UTF8Encoding StrictUtf8 = new(false, true);

    public static bool IsValidChaosIntensity(string? value) =>
        value is "standard" or "off" or "total-war" or "ultrakill" or "clone-wars" or "galactic-civil-war";

    public static bool IsValidHeavySeaf(string? value) =>
        value is "standard" or "heavy" or "constant" or "clone-wars" or "galactic-civil-war";

    public static bool IsValidTheaterPreset(string? value) =>
        value is "standard" or "level12-ultrakill" or "clone-wars" or "galactic-civil-war";

    public static bool IsValidActiveMode(string? value) =>
        value is "empire" or "clonedivers" or "clones" or "commandos" or "regular" or "auto";

    public static bool IsUltrakillTheater(string? theaterPreset, string? chaosIntensity = null) =>
        theaterPreset is "level12-ultrakill" or "clone-wars" or "galactic-civil-war" ||
        chaosIntensity is "ultrakill" or "clone-wars" or "galactic-civil-war";

    static string NormalizeCloneWarsAlias(string value) =>
        value == "galactic-civil-war" ? "clone-wars" : value;

    public static HostMutatorOptions BuildOptions(
        string chaosIntensity,
        string heavySeaf,
        bool fasterCorpseCleanup,
        string? theaterPreset = null,
        DateTimeOffset? updatedUtc = null,
        string? activeMode = null)
    {
        var normalizedTheater = string.IsNullOrWhiteSpace(theaterPreset)
            ? "standard"
            : NormalizeCloneWarsAlias(theaterPreset.Trim());
        var normalizedChaos = NormalizeCloneWarsAlias(chaosIntensity);
        var normalizedSeaf = NormalizeCloneWarsAlias(heavySeaf);
        var normalizedMode = string.IsNullOrWhiteSpace(activeMode) ? null : activeMode.Trim();
        if (normalizedMode == "clones") normalizedMode = "clonedivers";
        bool isCloneWars = normalizedTheater == "clone-wars";
        bool isUltrakill = isCloneWars || normalizedTheater == "level12-ultrakill";

        if (!isUltrakill)
        {
            var std = new HostMutatorOptions
            {
                Format = 1,
                ChaosIntensity = normalizedChaos,
                HeavySeaf = normalizedSeaf,
                FasterCorpseCleanup = fasterCorpseCleanup,
                ActiveMode = normalizedMode,
                UpdatedUtc = updatedUtc ?? DateTimeOffset.UtcNow
            };
            std.Validate();
            return std;
        }

        var effectiveChaos = normalizedChaos switch
        {
            "off" => "off",
            "total-war" => isCloneWars ? "total-war" : "ultrakill",
            _ => isCloneWars ? "clone-wars" : "ultrakill"
        };
        var effectiveSeaf = isCloneWars
            ? (normalizedSeaf == "standard" ? "clone-wars" : normalizedSeaf)
            : (normalizedSeaf == "standard" ? "constant" : normalizedSeaf);

        var uk = new HostMutatorOptions
        {
            Format = 1,
            ChaosIntensity = effectiveChaos,
            HeavySeaf = effectiveSeaf,
            FasterCorpseCleanup = fasterCorpseCleanup,
            TheaterPreset = normalizedTheater,
            ActiveMode = normalizedMode,
            CorpseDelaySeconds = null,
            CorpseTurboReaper = null,
            TargetActiveUnits = isCloneWars ? 820 : 720,
            VirtualTheaterBudget = isCloneWars ? 2050 : 1650,
            SpawnRadiusMinM = 55,
            SpawnRadiusMaxM = 365,
            SeafWaveCeiling = isCloneWars ? 78 : 54,
            MapRadiusPermille = 920,
            UpdatedUtc = updatedUtc ?? DateTimeOffset.UtcNow
        };
        uk.Validate();
        return uk;
    }

    public static string GetFilePath(string installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot))
            throw new ArgumentException("Install root is required.", nameof(installRoot));

        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
        FileSafety.RejectLinkedAncestors(root);

        var mods = FileSafety.Child(root, "mods");
        return FileSafety.Child(mods, FileName);
    }

    public static HostMutatorOptions Read(string installRoot)
    {
        var path = GetFilePath(installRoot);
        try
        {
            var bytes = FileSafety.ReadMetadata(path, MaxBytes);
            StrictUtf8.GetCharCount(bytes.Span); // Validate even strings in otherwise unexamined extensions.
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = NativeMaxDepth });
            var keys = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            if (doc.RootElement.ValueKind != JsonValueKind.Object ||
                doc.RootElement.EnumerateObject().Any(p => !keys.Add(p.Name)))
                throw new InvalidDataException("Expected unique host option names.");
            var parsed = doc.RootElement.Deserialize<HostMutatorOptions>(WriteJson)!;
            parsed.Validate();
            if (parsed.Extra != null)
            {
                var extraKeys = parsed.Extra.Keys
                    .Where(k => string.Equals(k, "IsUltrakillTheater", StringComparison.OrdinalIgnoreCase))
                    .ToArray();
                if (extraKeys.Length > 0)
                {
                    var cleaned = new Dictionary<string, JsonElement>(parsed.Extra, StringComparer.Ordinal);
                    foreach (var k in extraKeys) cleaned.Remove(k);
                    parsed = parsed with { Extra = cleaned.Count == 0 ? null : cleaned };
                }
            }
            if (parsed.TheaterPreset == "galactic-civil-war" ||
                parsed.ChaosIntensity == "galactic-civil-war" ||
                parsed.HeavySeaf == "galactic-civil-war" ||
                parsed.ActiveMode == "clones")
            {
                parsed = parsed with
                {
                    TheaterPreset = parsed.TheaterPreset == "galactic-civil-war" ? "clone-wars" : parsed.TheaterPreset,
                    ChaosIntensity = NormalizeCloneWarsAlias(parsed.ChaosIntensity),
                    HeavySeaf = NormalizeCloneWarsAlias(parsed.HeavySeaf),
                    ActiveMode = parsed.ActiveMode == "clones" ? "clonedivers" : parsed.ActiveMode
                };
            }
            // v2.2.0–v2.3.5 hardcoded this pair for both theaters. Match native natural decay.
            if (parsed.IsUltrakillTheater && parsed.CorpseDelaySeconds == 0 && parsed.CorpseTurboReaper == true)
                return parsed with { CorpseDelaySeconds = null, CorpseTurboReaper = false };
            return parsed;
        }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return new(); }
        catch (Exception e) when (e is JsonException or DecoderFallbackException)
        { throw new InvalidDataException("Invalid host options. The existing file was preserved.", e); }
    }

    public static void Write(string installRoot, HostMutatorOptions options)
    {
        ArgumentNullException.ThrowIfNull(options);
        options.Validate();

        lock (WriteGate)
        {
            // Callers rebuild the known settings. Preserve extensions from the latest valid file.
            var current = Read(installRoot);
            var bytes = JsonSerializer.SerializeToUtf8Bytes(options with { Extra = current.Extra }, WriteJson);
            if (bytes.Length > MaxBytes) throw new InvalidDataException("Host mutator options file is oversized.");
            FileSafety.WriteAtomic(GetFilePath(installRoot), bytes);
        }
    }

    public static HostMutatorOptions Write(
        string installRoot,
        string chaosIntensity,
        string heavySeaf,
        bool fasterCorpseCleanup,
        DateTimeOffset? updatedUtc = null)
    {
        var options = new HostMutatorOptions
        {
            Format = 1,
            ChaosIntensity = chaosIntensity,
            HeavySeaf = heavySeaf,
            FasterCorpseCleanup = fasterCorpseCleanup,
            UpdatedUtc = updatedUtc ?? DateTimeOffset.UtcNow
        };
        Write(installRoot, options);
        return options;
    }
}

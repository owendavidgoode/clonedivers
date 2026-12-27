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

    [JsonPropertyName("directorMode")]
    public string DirectorMode { get; init; } = HostMutatorConfig.DefaultDirectorMode;

    [JsonPropertyName("fasterCorpseCleanup")]
    public bool FasterCorpseCleanup { get; init; } = true;

    [JsonPropertyName("tacticalRadioComms")]
    public bool TacticalRadioComms { get; init; } = true;

    [JsonPropertyName("tacticalRadioVolumePct")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? TacticalRadioVolumePct { get; init; }

    [JsonPropertyName("walkerHudOpacityPct")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? WalkerHudOpacityPct { get; init; }

    [JsonPropertyName("walkerStartFirstPerson")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public bool? WalkerStartFirstPerson { get; init; }

    [JsonPropertyName("walkerToggleVk")]
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public int? WalkerToggleVk { get; init; }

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

    public HostMutatorOptions WithDirectorPreset(string? directorMode, DateTimeOffset? updatedUtc = null) =>
        HostMutatorConfig.ApplyDirectorPreset(this, directorMode, updatedUtc);

    public void Validate()
    {
        if (Format != 1 ||
            !HostMutatorConfig.IsValidChaosIntensity(ChaosIntensity) ||
            !HostMutatorConfig.IsValidHeavySeaf(HeavySeaf) ||
            !HostMutatorConfig.IsValidDirectorMode(DirectorMode) ||
            (TheaterPreset != null && !HostMutatorConfig.IsValidTheaterPreset(TheaterPreset)) ||
            (ActiveMode != null && !HostMutatorConfig.IsValidActiveMode(ActiveMode)) ||
            CorpseDelaySeconds is < 0 or > 120 ||
            TargetActiveUnits is < 12 or > 8000 ||
            VirtualTheaterBudget is < 12 or > 20000 ||
            SpawnRadiusMinM is < 28 or > 400 ||
            SpawnRadiusMaxM is < 45 or > 950 ||
            (SpawnRadiusMinM is { } rMin && SpawnRadiusMaxM is { } rMax && rMin > rMax) ||
            SeafWaveCeiling is < 6 or > 600 ||
            MapRadiusPermille is < 380 or > 950 ||
            TacticalRadioVolumePct is < HostMutatorConfig.MinRadioVolumePct or > HostMutatorConfig.MaxRadioVolumePct ||
            WalkerHudOpacityPct is < HostMutatorConfig.MinWalkerHudOpacityPct or > HostMutatorConfig.MaxWalkerHudOpacityPct ||
            (WalkerToggleVk is { } vk && !HostMutatorConfig.IsValidWalkerToggleVk(vk)))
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
    public const string DefaultDirectorMode = "standard";
    public const string CampaignArcDirectorMode = "campaign-arc";
    public const string AdaptiveFrontlineDirectorMode = "adaptive-frontline";
    public const string BehindEnemyLinesDirectorMode = "behind-enemy-lines";

    public const int MinRadioVolumePct = 25;
    public const int MaxRadioVolumePct = 150;
    public const int DefaultRadioVolumePct = 100;
    public const int MinWalkerHudOpacityPct = 15;
    public const int MaxWalkerHudOpacityPct = 100;
    public const int DefaultWalkerHudOpacityPct = 90;
    public const int DefaultWalkerToggleVk = 0x76; // VK_F7 (excludes 0x77 VK_F8 HellForge live editor)

    public static bool IsValidWalkerToggleVk(int vk) =>
        vk is (>= 0x70 and <= 0x87 and not 0x77) or 0x04 or 0x05 or 0x06;

    public static IReadOnlyList<string> ValidDirectorModes { get; } =
    [
        DefaultDirectorMode,
        CampaignArcDirectorMode,
        AdaptiveFrontlineDirectorMode,
        BehindEnemyLinesDirectorMode
    ];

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

    public static bool IsValidDirectorMode(string? value) =>
        value is DefaultDirectorMode
            or CampaignArcDirectorMode
            or AdaptiveFrontlineDirectorMode
            or BehindEnemyLinesDirectorMode;

    public static string NormalizeDirectorMode(string? directorMode)
    {
        if (string.IsNullOrWhiteSpace(directorMode)) return DefaultDirectorMode;
        var trimmed = directorMode.Trim();
        if (!IsValidDirectorMode(trimmed))
            throw new InvalidDataException("Unsupported host gameplay mutator options.");
        return trimmed;
    }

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
        string? activeMode = null,
        string? directorMode = null,
        bool tacticalRadioComms = true)
    {
        var normalizedTheater = string.IsNullOrWhiteSpace(theaterPreset)
            ? "standard"
            : NormalizeCloneWarsAlias(theaterPreset.Trim());
        var normalizedChaos = NormalizeCloneWarsAlias(chaosIntensity);
        var normalizedSeaf = NormalizeCloneWarsAlias(heavySeaf);
        var normalizedMode = string.IsNullOrWhiteSpace(activeMode) ? null : activeMode.Trim();
        if (normalizedMode == "clones") normalizedMode = "clonedivers";
        var normalizedDirector = NormalizeDirectorMode(directorMode);
        var ts = updatedUtc ?? DateTimeOffset.UtcNow;
        bool isCloneWars = normalizedTheater == "clone-wars";
        bool isUltrakill = isCloneWars || normalizedTheater == "level12-ultrakill";

        if (!isUltrakill)
        {
            var std = new HostMutatorOptions
            {
                Format = 1,
                ChaosIntensity = normalizedChaos,
                HeavySeaf = normalizedSeaf,
                DirectorMode = DefaultDirectorMode,
                FasterCorpseCleanup = fasterCorpseCleanup,
                TacticalRadioComms = tacticalRadioComms,
                ActiveMode = normalizedMode,
                UpdatedUtc = ts
            };
            std.Validate();
            return normalizedDirector == DefaultDirectorMode
                ? std
                : ApplyDirectorPreset(std, normalizedDirector, ts);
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
            DirectorMode = DefaultDirectorMode,
            FasterCorpseCleanup = fasterCorpseCleanup,
            TacticalRadioComms = tacticalRadioComms,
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
            UpdatedUtc = ts
        };
        uk.Validate();
        return normalizedDirector == DefaultDirectorMode
            ? uk
            : ApplyDirectorPreset(uk, normalizedDirector, ts);
    }

    public static HostMutatorOptions ApplyDirectorPreset(
        string? directorMode,
        string? theaterPreset = "clone-wars",
        string? activeMode = null,
        DateTimeOffset? updatedUtc = null) =>
        BuildOptions("standard", "standard", fasterCorpseCleanup: true, theaterPreset: theaterPreset,
            updatedUtc: updatedUtc, activeMode: activeMode, directorMode: directorMode);

    public static HostMutatorOptions ApplyDirectorPreset(
        HostMutatorOptions options,
        string? directorMode,
        DateTimeOffset? updatedUtc = null)
    {
        ArgumentNullException.ThrowIfNull(options);
        var mode = NormalizeDirectorMode(directorMode);
        var ts = updatedUtc ?? DateTimeOffset.UtcNow;

        if (!options.IsUltrakillTheater)
        {
            var stdUpdated = mode == BehindEnemyLinesDirectorMode
                ? options with
                {
                    DirectorMode = mode,
                    SpawnRadiusMinM = 38,
                    SpawnRadiusMaxM = 160,
                    SeafWaveCeiling = 8,
                    UpdatedUtc = ts
                }
                : options with
                {
                    DirectorMode = mode,
                    TargetActiveUnits = null,
                    VirtualTheaterBudget = null,
                    SpawnRadiusMinM = null,
                    SpawnRadiusMaxM = null,
                    SeafWaveCeiling = null,
                    MapRadiusPermille = null,
                    UpdatedUtc = ts
                };
            stdUpdated.Validate();
            return stdUpdated;
        }

        bool isCloneWars = NormalizeCloneWarsAlias(options.TheaterPreset ?? "") == "clone-wars" ||
                           NormalizeCloneWarsAlias(options.ChaosIntensity) == "clone-wars";
        var ukUpdated = mode switch
        {
            CampaignArcDirectorMode => options with
            {
                DirectorMode = mode,
                TargetActiveUnits = isCloneWars ? 820 : 720,
                VirtualTheaterBudget = isCloneWars ? 2150 : 1800,
                SpawnRadiusMinM = 50,
                SpawnRadiusMaxM = 380,
                SeafWaveCeiling = isCloneWars ? 84 : 60,
                MapRadiusPermille = 920,
                UpdatedUtc = ts
            },
            BehindEnemyLinesDirectorMode => options with
            {
                DirectorMode = mode,
                TargetActiveUnits = isCloneWars ? 680 : 600,
                VirtualTheaterBudget = isCloneWars ? 1400 : 1200,
                SpawnRadiusMinM = 38,
                SpawnRadiusMaxM = 220,
                SeafWaveCeiling = 8,
                MapRadiusPermille = 920,
                UpdatedUtc = ts
            },
            _ => options with
            {
                DirectorMode = mode,
                TargetActiveUnits = isCloneWars ? 820 : 720,
                VirtualTheaterBudget = isCloneWars ? 2050 : 1650,
                SpawnRadiusMinM = 55,
                SpawnRadiusMaxM = 365,
                SeafWaveCeiling = isCloneWars ? 78 : 54,
                MapRadiusPermille = 920,
                UpdatedUtc = ts
            }
        };
        ukUpdated.Validate();
        return ukUpdated;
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
            if (parsed.DirectorMode is null) parsed = parsed with { DirectorMode = DefaultDirectorMode };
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

    public static void Write(string installRoot, HostMutatorOptions options, bool? legoArcade = null)
    {
        ArgumentNullException.ThrowIfNull(options);
        options.Validate();

        lock (WriteGate)
        {
            // Callers rebuild the known settings. Preserve extensions from the latest valid file.
            var current = Read(installRoot);
            var mergedExtra = current.Extra;
            if (legoArcade.HasValue)
            {
                mergedExtra = mergedExtra != null
                    ? new Dictionary<string, JsonElement>(mergedExtra, StringComparer.Ordinal)
                    : new Dictionary<string, JsonElement>(StringComparer.Ordinal);
                mergedExtra["legoArcade"] = JsonSerializer.SerializeToElement(legoArcade.Value);
            }
            var bytes = JsonSerializer.SerializeToUtf8Bytes(options with { Extra = mergedExtra }, WriteJson);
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

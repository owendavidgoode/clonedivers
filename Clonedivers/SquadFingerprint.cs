using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

/// <summary>
/// Short label for comparing gameplay presets. Starting with r23, includes every pinned gameplay
/// content hash. The launch integrity checks and Forge peer validation are still authoritative.
/// </summary>
public static class SquadFingerprint
{
    static readonly HashSet<string> KnownClientOnlyCodeMods = new(StringComparer.Ordinal)
    {
        HellForgePreset.CleanExit,
        HellForgePreset.LegoCompactLeafWriter,
        HellForgePreset.EmpireLegoYoda,
        HellForgePreset.EmpireAtstWriter,
        HellForgePreset.EmpireTieSwitch,
        HellForgePreset.EmpireCameraPullback,
        HellForgePreset.TitanfallWalkerHud,
        HellForgePreset.StarWarsLocalization,
        HellForgePreset.DedicatedMeleeSlot,
        HellForgePreset.LegoArcadeStudBlaster
    };

    static readonly HashSet<string> RequiredGameplayIds =
        HellForgePreset.Required.Select(r => r.Id)
            .Append("skyeshade.vanilla-plus")
            .ToHashSet(StringComparer.Ordinal);

    public static string ExtractCatalogPrefix(string? catalogId = null)
    {
        var id = string.IsNullOrWhiteSpace(catalogId) ? HellForgeGameplayCatalog.Current.Id : catalogId.Trim();
        var match = Regex.Match(id, @"-(r\d+[a-z0-9]*)$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        if (match.Success) return match.Groups[1].Value.ToLowerInvariant();
        var cleaned = Regex.Replace(id, @"[^a-zA-Z0-9]", "").ToLowerInvariant();
        return string.IsNullOrEmpty(cleaned) ? "r8" : cleaned[..Math.Min(cleaned.Length, 6)];
    }

    /// <summary>True when a pinned catalog artifact ID affects co-op gameplay state.</summary>
    public static bool IsCatalogGameplayArtifact(string? modId, HellForgeGameplayCatalog? catalog = null)
    {
        if (string.IsNullOrWhiteSpace(modId)) return false;
        var id = modId.Trim();
        if (KnownClientOnlyCodeMods.Contains(id) || HellForgePack.IsOurPack(id)) return false;
        var cat = catalog ?? HellForgeGameplayCatalog.Current;
        var artifact = cat.Artifacts.FirstOrDefault(a => string.Equals(a.Id, id, StringComparison.Ordinal));
        return artifact != null && !artifact.Source.Contains("gameplay false", StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>True when an enabled mod affects co-op gameplay state rather than local visuals/client-only rendering.</summary>
    public static bool IsGameplayMod(HellForgeMod mod)
    {
        ArgumentNullException.ThrowIfNull(mod);
        if (!mod.Enabled) return false;

        // 1. Star Wars visual/cosmetic packs (Clones, Delta Squad, Empire) are always client-only.
        if (HellForgePack.IsStarWarsOverhaulMod(mod)) return false;

        // 2. Project client-only code mods declaring gameplay:false (per-player co-op).
        if (KnownClientOnlyCodeMods.Contains(mod.Id)) return false;

        var catalogArtifact = HellForgeGameplayCatalog.Current.Artifacts.FirstOrDefault(a => a.Id == mod.Id);
        if (catalogArtifact != null)
            return !catalogArtifact.Source.Contains("gameplay false", StringComparison.OrdinalIgnoreCase);

        // 3. Explicit gameplay vs client/cosmetic tags and local cosmetic pack.* overlays.
        if (mod.Tags is { Length: > 0 })
        {
            bool hasGameplayTag = mod.Tags.Any(t => t.Equals("gameplay", StringComparison.OrdinalIgnoreCase));
            if (hasGameplayTag) return true;
            bool hasClientOnlyTag = mod.Tags.Any(t =>
                t.Equals("client", StringComparison.OrdinalIgnoreCase) ||
                t.Equals("client-only", StringComparison.OrdinalIgnoreCase) ||
                t.Equals("cosmetic", StringComparison.OrdinalIgnoreCase) ||
                t.Equals("visual", StringComparison.OrdinalIgnoreCase));
            if (hasClientOnlyTag) return false;
        }
        if (HellForgePreset.IsOptionalModeOverlay(mod) || HellForgePreset.IsOptionalLegoArcadeOverlay(mod)) return false;

        // 4. Inspect on-disk manifest if present for custom user mods (symlink-safe).
        if (!string.IsNullOrWhiteSpace(mod.Folder) && !RequiredGameplayIds.Contains(mod.Id))
        {
            try
            {
                if (Directory.Exists(mod.Folder) && (File.GetAttributes(mod.Folder) & FileAttributes.ReparsePoint) == 0)
                {
                    var hfModJson = Path.Combine(mod.Folder, "hellforge-mod.json");
                    if (File.Exists(hfModJson) && (File.GetAttributes(hfModJson) & FileAttributes.ReparsePoint) == 0 &&
                        new FileInfo(hfModJson).Length <= 64 * 1024)
                    {
                        using var doc = JsonDocument.Parse(File.ReadAllText(hfModJson));
                        if (doc.RootElement.ValueKind == JsonValueKind.Object &&
                            doc.RootElement.TryGetProperty("gameplay", out var gp) &&
                            gp.ValueKind == JsonValueKind.False)
                        {
                            return false;
                        }
                    }
                    else
                    {
                        // Pure cosmetic pack folder (manifest.json without hellforge-mod.json) not in RequiredGameplayIds.
                        var cosmeticManifest = Path.Combine(mod.Folder, "manifest.json");
                        if (File.Exists(cosmeticManifest) &&
                            (mod.Tags == null || !mod.Tags.Any(t => t.Equals("gameplay", StringComparison.OrdinalIgnoreCase))))
                        {
                            return false;
                        }
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { }
        }

        return true;
    }

    public static string Compute(HellForgeMods? mods, string? catalogId = null)
    {
        var prefix = ExtractCatalogPrefix(catalogId);
        if (mods == null || mods.Mods.Count == 0)
            return $"{prefix}-0000";

        var entries = mods.Mods
            .Where(IsGameplayMod)
            .Select(m => (Id: m.Id.Trim(), VersionToken: NormalizeVersion(m.Id, m.Version, m.Name)))
            .OrderBy(e => e.Id, StringComparer.Ordinal)
            .ThenBy(e => e.VersionToken, StringComparer.Ordinal)
            .ToList();

        if (entries.Count == 0)
            return $"{prefix}-0000";

        return FormatCode(prefix, entries, HellForgeGameplayCatalog.Current);
    }

    public static string Compute(HellForgeGameplayCatalog? catalog = null, bool includeOptionalGameplay = true)
    {
        var cat = catalog ?? HellForgeGameplayCatalog.Current;
        var prefix = ExtractCatalogPrefix(cat.Id);
        var entries = new List<(string Id, string VersionToken)>();

        foreach (var artifact in cat.Artifacts)
        {
            if (KnownClientOnlyCodeMods.Contains(artifact.Id) ||
                artifact.Source.Contains("gameplay false", StringComparison.OrdinalIgnoreCase))
                continue;
            if (artifact.Optional && !includeOptionalGameplay)
                continue;

            entries.Add((artifact.Id.Trim(), NormalizeVersion(artifact.Id, artifact.Version, artifact.Name)));
        }

        // Include bundled required gameplay mods in cat.Order (e.g. hellforge.editor, skyeshade.hell-forge, skyeshade.vanilla-plus).
        var addedIds = entries.Select(e => e.Id).ToHashSet(StringComparer.Ordinal);
        foreach (var id in cat.Order)
        {
            if (addedIds.Contains(id) || KnownClientOnlyCodeMods.Contains(id) || HellForgePack.IsOurPack(id))
                continue;
            var req = HellForgePreset.Required.FirstOrDefault(r => r.Id == id);
            if (req.Id != null)
                entries.Add((req.Id, NormalizeVersion(req.Id, req.Version, req.Name)));
            else if (id == "skyeshade.vanilla-plus")
                entries.Add((id, NormalizeVersion(id, "", "Vanilla Plus")));
        }

        var sorted = entries
            .OrderBy(e => e.Id, StringComparer.Ordinal)
            .ThenBy(e => e.VersionToken, StringComparer.Ordinal)
            .ToList();

        return sorted.Count == 0 ? $"{prefix}-0000" : FormatCode(prefix, sorted, cat);
    }

    /// <summary>Ordered optional catalog artifact IDs used for the compact squad optional-mod hex bitmask.</summary>
    public static IReadOnlyList<string> GetOptionalCatalogIds(HellForgeGameplayCatalog? catalog = null)
    {
        var cat = catalog ?? HellForgeGameplayCatalog.Current;
        var optionalSet = cat.Artifacts
            .Where(a => a.Optional)
            .Select(a => a.Id.Trim())
            .ToHashSet(StringComparer.Ordinal);
        if (optionalSet.Count == 0) return [];

        var ordered = new List<string>(optionalSet.Count);
        foreach (var id in cat.Order)
        {
            var trimmed = id.Trim();
            if (optionalSet.Remove(trimmed))
                ordered.Add(trimmed);
        }
        if (optionalSet.Count > 0)
            ordered.AddRange(optionalSet.OrderBy(id => id, StringComparer.Ordinal));
        return ordered;
    }

    /// <summary>
    /// Computes a compact lowercase hex bitmask (up to 64 optional catalog mods) representing enabled optional catalog mods.
    /// When <paramref name="mods"/> is null or empty, computes the expected default mask for <paramref name="activeMode"/>.
    /// </summary>
    public static string ComputeOptionalMask(HellForgeMods? mods, string? activeMode = null, HellForgeGameplayCatalog? catalog = null)
    {
        var optionalIds = GetOptionalCatalogIds(catalog);
        if (optionalIds.Count == 0) return "0";

        int count = Math.Min(optionalIds.Count, 64);
        ulong bits = 0;

        if (mods is { Mods.Count: > 0 })
        {
            var enabledSet = mods.Mods
                .Where(m => m.Enabled)
                .Select(m => m.Id.Trim())
                .ToHashSet(StringComparer.Ordinal);

            for (int i = 0; i < count; i++)
            {
                if (enabledSet.Contains(optionalIds[i]))
                    bits |= 1UL << i;
            }
        }
        else
        {
            var normalizedMode = (activeMode ?? "clonedivers").Trim().ToLowerInvariant();
            if (normalizedMode is "clones" or "commandos") normalizedMode = "clonedivers";
            if (normalizedMode is not ("regular" or "clonedivers" or "empire")) normalizedMode = "clonedivers";

            var requiredCompanions = HellForgePreset.RequiredCompanionsForMode(normalizedMode);
            for (int i = 0; i < count; i++)
            {
                var id = optionalIds[i];
                bool enabled = HellForgePreset.AllModeCompanions.Contains(id)
                    ? requiredCompanions.Contains(id)
                    : true;
                if (enabled)
                    bits |= 1UL << i;
            }
        }

        return bits.ToString("x", CultureInfo.InvariantCulture);
    }

    /// <summary>Decodes a compact hex optional-mod bitmask back into catalog mod ID → enabled state.</summary>
    public static bool TryDecodeOptionalMask(string? hexMask, out Dictionary<string, bool> enabledByModId, HellForgeGameplayCatalog? catalog = null)
    {
        enabledByModId = new Dictionary<string, bool>(StringComparer.Ordinal);
        if (string.IsNullOrWhiteSpace(hexMask)) return false;

        var clean = hexMask.Trim();
        if (clean.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            clean = clean[2..];
        if (clean.Length is 0 or > 16 || !ulong.TryParse(clean, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var bits))
            return false;

        var optionalIds = GetOptionalCatalogIds(catalog);
        int count = Math.Min(optionalIds.Count, 64);
        for (int i = 0; i < count; i++)
            enabledByModId[optionalIds[i]] = ((bits >> i) & 1UL) != 0;

        return enabledByModId.Count > 0;
    }

    public sealed record SquadLoadoutSpec(
        string MatchHash,
        string OptionalMask,
        string Mode,
        string EnemySkin,
        string SquidSkin,
        string TheaterPreset,
        string DirectorMode,
        string EnemyMaskHex)
    {
        public bool DeltaSquad => string.Equals(Mode, "commandos", StringComparison.OrdinalIgnoreCase);
        public string LauncherMode => string.Equals(Mode, "commandos", StringComparison.OrdinalIgnoreCase) ? "clonedivers" : Mode;
    }

    static readonly Regex SafeLoadoutCodeRegex = new(
        @"^(cd29:([a-z0-9]{1,16}-[0-9a-f]{4}):([0-9a-f]{1,8}):([a-z]+)-([0-9a-f])-([a-z0-9-]+)-([a-z-]+)):([0-9a-f]{4})$",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    static readonly Regex ForbiddenDigits17Regex = new(@"(?<!\d)\d{17}(?!\d)", RegexOptions.CultureInvariant);

    /// <summary>
    /// Computes standard CRC-16/CCITT-FALSE (polynomial <c>0x1021</c>, init <c>0xFFFF</c>) across lowercase ASCII characters.
    /// </summary>
    internal static ushort ComputeLoadoutCrc16(ReadOnlySpan<char> payload)
    {
        ushort crc = 0xFFFF;
        foreach (char raw in payload)
        {
            byte b = (byte)(char.ToLowerInvariant(raw) & 0xFF);
            crc ^= (ushort)(b << 8);
            for (int bit = 0; bit < 8; bit++)
                crc = (crc & 0x8000) != 0 ? (ushort)((crc << 1) ^ 0x1021) : (ushort)(crc << 1);
        }
        return crc;
    }

    /// <summary>
    /// Encodes enemy faction roster flags (<c>droids</c>=bit0, <c>mixed-droids</c>=bit1, <c>covenant</c>=bit2, <c>mixed-covenant</c>=bit3)
    /// into a single lowercase hex nibble (<c>"0"</c>..<c>"f"</c>).
    /// </summary>
    public static string EncodeEnemyMask(string? enemySkin, string? squidSkin)
    {
        int bits = 0;
        var normEnemy = (enemySkin ?? "mixed-droids").Trim().ToLowerInvariant();
        if (normEnemy != "native-automatons")
        {
            bits |= 0x1;
            if (normEnemy == "mixed-droids")
                bits |= 0x2;
        }

        var normSquid = (squidSkin ?? "mixed-covenant").Trim().ToLowerInvariant();
        if (normSquid != "native-squids")
        {
            bits |= 0x4;
            if (normSquid == "mixed-covenant")
                bits |= 0x8;
        }

        return bits.ToString("x", CultureInfo.InvariantCulture);
    }

    public static bool TryDecodeEnemyMask(string? hexMask, out string enemySkin, out string squidSkin)
    {
        enemySkin = "mixed-droids";
        squidSkin = "mixed-covenant";
        if (string.IsNullOrWhiteSpace(hexMask)) return false;

        var clean = hexMask.Trim();
        if (clean.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            clean = clean[2..];
        if (clean.Length != 1 || !int.TryParse(clean, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out int bits) || bits is < 0 or > 0xF)
            return false;

        // Mixed-droids (bit 1) requires droids (bit 0); mixed-covenant (bit 3) requires covenant (bit 2).
        if ((bits & 0x3) == 0x2 || (bits & 0xC) == 0x8)
            return false;

        enemySkin = (bits & 0x3) switch
        {
            0x3 => "mixed-droids",
            0x1 => "all-droids",
            _ => "native-automatons"
        };
        squidSkin = (bits & 0xC) switch
        {
            0xC => "mixed-covenant",
            0x4 => "all-covenant",
            _ => "native-squids"
        };
        return true;
    }

    /// <summary>
    /// Encodes a deterministic, CRC-16-verified, zero-PII shareable squad loadout code:
    /// <c>cd29:&lt;match_hash&gt;:&lt;optional_mask&gt;:&lt;mode&gt;-&lt;enemy_hex&gt;-&lt;theater&gt;-&lt;director&gt;:&lt;crc16_hex4&gt;</c>.
    /// </summary>
    public static string EncodeSquadLoadoutCode(
        string? matchHash,
        string? optionalMask,
        string? mode,
        bool deltaSquad = false,
        string? enemySkin = "mixed-droids",
        string? squidSkin = "mixed-covenant",
        string? theaterPreset = "clone-wars",
        string? directorMode = HostMutatorConfig.DefaultDirectorMode)
    {
        var cleanHash = string.IsNullOrWhiteSpace(matchHash)
            ? Compute(HellForgeGameplayCatalog.Current)
            : matchHash.Trim().ToLowerInvariant();
        if (!Regex.IsMatch(cleanHash, @"^[a-z0-9]{1,16}-[0-9a-f]{4}$", RegexOptions.CultureInvariant))
            cleanHash = Compute(HellForgeGameplayCatalog.Current);

        var rawMode = (mode ?? "clonedivers").Trim().ToLowerInvariant();
        string canonicalMode = rawMode switch
        {
            "commandos" or "commando" or "delta" => "commandos",
            "clonedivers" or "clones" or "clone" => deltaSquad ? "commandos" : "clonedivers",
            "empire" or "empiredivers" => "empire",
            "regular" or "vanilla" or "helldivers" => "regular",
            _ => deltaSquad ? "commandos" : "clonedivers"
        };
        string modeCode = canonicalMode switch
        {
            "commandos" => "cmd",
            "empire" => "emp",
            "regular" => "reg",
            _ => "cln"
        };

        var cleanMask = string.IsNullOrWhiteSpace(optionalMask)
            ? ComputeOptionalMask(null, canonicalMode, HellForgeGameplayCatalog.Current)
            : optionalMask.Trim().ToLowerInvariant();
        if (cleanMask.StartsWith("0x", StringComparison.Ordinal))
            cleanMask = cleanMask[2..];
        if (!Regex.IsMatch(cleanMask, @"^[0-9a-f]{1,8}$", RegexOptions.CultureInvariant))
            cleanMask = ComputeOptionalMask(null, canonicalMode, HellForgeGameplayCatalog.Current);

        if (ulong.TryParse(cleanMask, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var normMaskVal))
            cleanMask = normMaskVal.ToString("x", CultureInfo.InvariantCulture);

        string enemyHex = canonicalMode == "regular"
            ? "0"
            : EncodeEnemyMask(enemySkin, squidSkin);

        var normTheater = (theaterPreset ?? "clone-wars").Trim().ToLowerInvariant();
        string theaterCode = normTheater switch
        {
            "standard" => "std",
            "level12-ultrakill" => "uk",
            _ => "cw"
        };

        var normDirector = SquadReportClient.NormalizeDirectorMode(directorMode);
        string directorCode = normDirector switch
        {
            HostMutatorConfig.CampaignArcDirectorMode => "arc",
            HostMutatorConfig.AdaptiveFrontlineDirectorMode => "frt",
            HostMutatorConfig.BehindEnemyLinesDirectorMode => "bel",
            _ => "std"
        };

        var body = $"cd29:{cleanHash}:{cleanMask}:{modeCode}-{enemyHex}-{theaterCode}-{directorCode}";
        ushort crc = ComputeLoadoutCrc16(body.AsSpan());
        return $"{body}:{crc:x4}";
    }

    public static bool TryDecodeSquadLoadoutCode(
        string? rawCode,
        out SquadLoadoutSpec spec,
        HellForgeGameplayCatalog? catalog = null)
    {
        spec = null!;
        if (string.IsNullOrWhiteSpace(rawCode)) return false;

        var trimmed = rawCode.Trim();
        if (trimmed.Length >= 2 && trimmed[0] == '`' && trimmed[^1] == '`')
            trimmed = trimmed[1..^1].Trim();

        if (trimmed.Length is < 21 or > 72 ||
            trimmed.IndexOfAny(['\r', '\n', '\t', ' ', '/', '\\', '<', '>', '@', '"', '\'']) >= 0 ||
            ForbiddenDigits17Regex.IsMatch(trimmed))
            return false;

        var match = SafeLoadoutCodeRegex.Match(trimmed);
        if (!match.Success) return false;

        var body = match.Groups[1].Value;
        var matchHash = match.Groups[2].Value.ToLowerInvariant();
        var optionalMask = match.Groups[3].Value.ToLowerInvariant();
        var modeToken = match.Groups[4].Value.ToLowerInvariant();
        var enemyHex = match.Groups[5].Value.ToLowerInvariant();
        var theaterToken = match.Groups[6].Value.ToLowerInvariant();
        var directorToken = match.Groups[7].Value.ToLowerInvariant();
        var crcHex = match.Groups[8].Value.ToLowerInvariant();

        if (!ushort.TryParse(crcHex, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out ushort providedCrc) ||
            ComputeLoadoutCrc16(body.AsSpan()) != providedCrc)
            return false;

        if (ForbiddenDigits17Regex.IsMatch(matchHash)) return false;
        if (!TryDecodeOptionalMask(optionalMask, out _, catalog)) return false;

        string? canonicalMode = modeToken switch
        {
            "cln" or "clonedivers" or "clones" => "clonedivers",
            "cmd" or "commandos" => "commandos",
            "emp" or "empire" => "empire",
            "reg" or "regular" => "regular",
            _ => null
        };
        if (canonicalMode == null) return false;

        if (!TryDecodeEnemyMask(enemyHex, out var enemySkin, out var squidSkin))
            return false;

        string? canonicalTheater = theaterToken switch
        {
            "std" or "standard" => "standard",
            "cw" or "clone-wars" => "clone-wars",
            "uk" or "level12-ultrakill" => "level12-ultrakill",
            _ => null
        };
        if (canonicalTheater == null) return false;

        string? canonicalDirector = directorToken switch
        {
            "std" or "standard" => HostMutatorConfig.DefaultDirectorMode,
            "arc" or "campaign-arc" => HostMutatorConfig.CampaignArcDirectorMode,
            "frt" or "af" or "adaptive-frontline" => HostMutatorConfig.AdaptiveFrontlineDirectorMode,
            "bel" or "behind-enemy-lines" => HostMutatorConfig.BehindEnemyLinesDirectorMode,
            _ => null
        };
        if (canonicalDirector == null) return false;

        // Normalize leading zeroes on optionalMask cleanly while preserving "0".
        if (ulong.TryParse(optionalMask, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var maskVal))
            optionalMask = maskVal.ToString("x", CultureInfo.InvariantCulture);

        spec = new SquadLoadoutSpec(
            MatchHash: matchHash,
            OptionalMask: optionalMask,
            Mode: canonicalMode,
            EnemySkin: enemySkin,
            SquidSkin: squidSkin,
            TheaterPreset: canonicalTheater,
            DirectorMode: canonicalDirector,
            EnemyMaskHex: EncodeEnemyMask(enemySkin, squidSkin));
        return true;
    }

    static string NormalizeVersion(string id, string? version, string? name)
    {
        // Bundled Vanilla Plus has no pinned version requirement in HellForgePreset.Required; normalize by ID
        // so catalog (version="") and runtime mod lists (e.g. version="0.2.0") produce identical hashes.
        if (id.Trim() == "skyeshade.vanilla-plus")
            return "bundled";

        if (!string.IsNullOrWhiteSpace(version))
            return version.Trim();

        return string.IsNullOrWhiteSpace(name) ? "" : name.Trim();
    }

    static string FormatCode(string prefix, IReadOnlyList<(string Id, string VersionToken)> sortedEntries,
        HellForgeGameplayCatalog catalog)
    {
        // Preserve prior labels in support reports and upgrade comparisons. The versions of the
        // Forge-bundled modules are bound by the pinned runtime. Custom versions do not inherit
        // the preset hash. An enabled preset with altered bytes is rejected by the launch gate.
        var match = Regex.Match(prefix, @"^r([0-9]+)", RegexOptions.CultureInvariant);
        bool v2 = match.Success && int.TryParse(match.Groups[1].Value, out var generation) && generation >= 23;
        var canonical = string.Join("\n", sortedEntries.Select(e =>
        {
            var id = $"{e.Id}@{e.VersionToken}";
            if (!v2) return id;
            var artifact = catalog.Artifacts.SingleOrDefault(a => a.Id == e.Id);
            var hash = artifact != null && NormalizeVersion(e.Id, artifact.Version, artifact.Name) == e.VersionToken
                ? artifact.ContentHash.ToLowerInvariant() : e.VersionToken;
            return $"{id}#{hash}";
        }));
        var digest = SHA256.HashData(Encoding.UTF8.GetBytes((v2 ? "clonedivers-squad-v2\n" : "clonedivers-squad-v1\n") + canonical));
        var hex4 = Convert.ToHexString(digest, 0, 2).ToLowerInvariant();
        return $"{prefix}-{hex4}";
    }
}

using System.Text;
using System.Text.Json;

namespace Clonedivers.Ui;

public enum ForgeHeroTone { Neutral, Ready, Action, Warning, Danger, Running }

public sealed record ForgeSquadMemberState(
    string Player,
    string Mode,
    string MatchHash,
    string OptionalMask,
    string DirectorMode,
    string LauncherVersion,
    string Status,
    string UpdatedUtc,
    bool IsSelf = false,
    string PresenceId = "",
    string TheaterPreset = "",
    string EnemyMask = "")
{
    public string SelectionKey => !string.IsNullOrWhiteSpace(PresenceId)
        ? PresenceId.Trim().ToLowerInvariant()
        : "player:" + Player.Trim().ToLowerInvariant();
}

public sealed record ForgeCockpitPrefs(
    string DirectorMode,
    bool LegoArcade,
    bool TacticalRadioComms,
    int TacticalRadioVolumePct = HostMutatorConfig.DefaultRadioVolumePct,
    int WalkerHudOpacityPct = HostMutatorConfig.DefaultWalkerHudOpacityPct,
    bool WalkerStartFirstPerson = false,
    int WalkerToggleVk = HostMutatorConfig.DefaultWalkerToggleVk,
    string DedicatedMeleeWeapon = ForgeDirectorConfig.DefaultMeleeWeapon);

public sealed record ForgeBattleDirectorOption(
    string Id,
    string Title,
    string Description);

public static class ForgeDirectorConfig
{
    public const string Standard = HostMutatorConfig.DefaultDirectorMode;
    public const string CampaignArc = HostMutatorConfig.CampaignArcDirectorMode;
    public const string AdaptiveFrontline = HostMutatorConfig.AdaptiveFrontlineDirectorMode;
    public const string BehindEnemyLines = HostMutatorConfig.BehindEnemyLinesDirectorMode;
    public const string MeleeSlotWeaponFileName = "melee-slot-weapon.txt";
    public const string DefaultMeleeWeapon = "saber";

    public static IReadOnlyList<(string Id, string Label)> MeleeWeapons { get; } =
    [
        ("saber", "Saber"),
        ("stun-lance", "Stun Lance"),
        ("stun-baton", "Stun Baton"),
        ("machete", "Machete"),
        ("hatchet", "Hatchet"),
        ("shovel", "Entrenchment Tool")
    ];

    public static IReadOnlyList<(int Pct, string Label)> RadioVolumePresets { get; } =
    [
        (50, "Quiet 50%"),
        (100, "Standard 100%"),
        (140, "Boosted 140%")
    ];

    public static IReadOnlyList<(int Pct, string Label)> WalkerOpacityPresets { get; } =
    [
        (45, "45%"),
        (70, "70%"),
        (90, "90%"),
        (100, "100%")
    ];

    public static IReadOnlyList<(int Vk, string Label)> WalkerToggleKeyPresets { get; } =
    [
        (0x75, "F6"),
        (0x76, "F7"),
        (0x78, "F9"),
        (0x05, "Mouse 4")
    ];

    public static int ClampRadioVolumePct(int pct) =>
        Math.Clamp(pct, HostMutatorConfig.MinRadioVolumePct, HostMutatorConfig.MaxRadioVolumePct);

    public static int ClampWalkerOpacityPct(int pct) =>
        Math.Clamp(pct, HostMutatorConfig.MinWalkerHudOpacityPct, HostMutatorConfig.MaxWalkerHudOpacityPct);

    public static int NormalizeWalkerToggleVk(int vk) =>
        HostMutatorConfig.IsValidWalkerToggleVk(vk) ? vk : HostMutatorConfig.DefaultWalkerToggleVk;

    public static string NormalizeMeleeWeapon(string? weaponId) =>
        (weaponId ?? "").Trim().ToLowerInvariant().Replace('_', '-').Replace(' ', '-') switch
        {
            "saber" or "cqc-2" => "saber",
            "stun-lance" or "cqc-19" => "stun-lance",
            "stun-baton" or "cqc-30" => "stun-baton",
            "machete" or "cqc-42" => "machete",
            "hatchet" or "combat-hatchet" or "cqc-5" => "hatchet",
            "shovel" or "entrenchment-tool" or "entrench-tool" or "cqc-72" => "shovel",
            _ => DefaultMeleeWeapon
        };

    public static string GetMeleeWeaponPath(string installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot))
            throw new ArgumentException("Install root is required.", nameof(installRoot));
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
        FileSafety.RejectLinkedAncestors(root);
        var mods = FileSafety.Child(root, "mods");
        return FileSafety.Child(mods, MeleeSlotWeaponFileName);
    }

    public static string WriteMeleeSlotWeapon(string installRoot, string? weaponId)
    {
        var normalized = NormalizeMeleeWeapon(weaponId);
        var path = GetMeleeWeaponPath(installRoot);
        FileSafety.WriteAtomic(path, Encoding.ASCII.GetBytes(normalized + "\n"));
        return normalized;
    }

    public static bool TryReadMeleeSlotWeapon(string? installRoot, out string weaponId)
    {
        weaponId = DefaultMeleeWeapon;
        if (string.IsNullOrWhiteSpace(installRoot)) return false;
        try
        {
            var path = GetMeleeWeaponPath(installRoot);
            if (!File.Exists(path)) return false;
            var bytes = FileSafety.ReadMetadata(path, 1024);
            var raw = Utf8NoBom.GetString(bytes.Span).Trim();
            if (string.IsNullOrWhiteSpace(raw)) return false;
            var firstLine = raw.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries)[0].Trim();
            weaponId = NormalizeMeleeWeapon(firstLine);
            return true;
        }
        catch
        {
            return false;
        }
    }

    static readonly UTF8Encoding Utf8NoBom = new(encoderShouldEmitUTF8Identifier: false, throwOnInvalidBytes: true);
    static readonly JsonSerializerOptions CompanionJsonOptions = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        PropertyNameCaseInsensitive = true,
        MaxDepth = 16
    };

    public static IReadOnlyList<ForgeBattleDirectorOption> Options { get; } =
    [
        new(Standard, "Standard", "Balanced D1–12 reinforcement pacing and standard theater spawns."),
        new(CampaignArc, "Campaign Arc", "3-act pacing: Recon patrols → Escalation → All-out Climax surge."),
        new(AdaptiveFrontline, "Adaptive Frontline", "Scales enemy pressure dynamically to squad momentum and casualties."),
        new(BehindEnemyLines, "Behind Enemy Lines", "Deep-strike encirclement (38–220 m) with minimal friendly SEAF relief.")
    ];

    public static string NormalizeMode(string? directorMode) =>
        SquadReportClient.NormalizeDirectorMode(directorMode);

    public static string GetDescription(string? directorMode)
    {
        var id = NormalizeMode(directorMode);
        foreach (var opt in Options)
        {
            if (string.Equals(opt.Id, id, StringComparison.Ordinal))
                return opt.Description;
        }
        return Options[0].Description;
    }

    public static HostMutatorOptions ApplyDirectorBudgets(HostMutatorOptions baseOptions, string? directorMode)
    {
        ArgumentNullException.ThrowIfNull(baseOptions);
        return HostMutatorConfig.ApplyDirectorPreset(baseOptions, NormalizeMode(directorMode), baseOptions.UpdatedUtc);
    }

    /// <summary>
    /// Validates and writes <c>clonedivers-host-options.json</c> via <see cref="HostMutatorConfig.Write(string, HostMutatorOptions, bool?)"/>
    /// in a single locked atomic pass, preserving corrupt-JSON protection and existing extension fields.
    /// </summary>
    public static HostMutatorOptions WriteHostOptions(
        string installRoot,
        HostMutatorOptions baseOptions,
        string? directorMode,
        bool? legoArcade = null,
        bool? tacticalRadioComms = null,
        int? tacticalRadioVolumePct = null,
        int? walkerHudOpacityPct = null,
        bool? walkerStartFirstPerson = null,
        int? walkerToggleVk = null)
    {
        var adjusted = ApplyDirectorBudgets(baseOptions, directorMode);
        if (tacticalRadioComms.HasValue)
            adjusted = adjusted with { TacticalRadioComms = tacticalRadioComms.Value };
        if (tacticalRadioVolumePct.HasValue)
            adjusted = adjusted with { TacticalRadioVolumePct = ClampRadioVolumePct(tacticalRadioVolumePct.Value) };
        if (walkerHudOpacityPct.HasValue)
            adjusted = adjusted with { WalkerHudOpacityPct = ClampWalkerOpacityPct(walkerHudOpacityPct.Value) };
        if (walkerStartFirstPerson.HasValue)
            adjusted = adjusted with { WalkerStartFirstPerson = walkerStartFirstPerson.Value };
        if (walkerToggleVk.HasValue)
            adjusted = adjusted with { WalkerToggleVk = NormalizeWalkerToggleVk(walkerToggleVk.Value) };
        HostMutatorConfig.Write(installRoot, adjusted, legoArcade);
        return adjusted;
    }

    public static bool TryReadFromHostOptions(string? installRoot, out string directorMode, out bool? legoArcade) =>
        TryReadFromHostOptions(installRoot, out directorMode, out legoArcade, out _);

    public static bool TryReadFromHostOptions(string? installRoot, out string directorMode, out bool? legoArcade, out bool tacticalRadioComms) =>
        TryReadFromHostOptions(installRoot, out directorMode, out legoArcade, out tacticalRadioComms, out _, out _, out _, out _);

    public static bool TryReadFromHostOptions(
        string? installRoot,
        out string directorMode,
        out bool? legoArcade,
        out bool tacticalRadioComms,
        out int? tacticalRadioVolumePct,
        out int? walkerHudOpacityPct,
        out bool? walkerStartFirstPerson,
        out int? walkerToggleVk)
    {
        directorMode = Standard;
        legoArcade = null;
        tacticalRadioComms = true;
        tacticalRadioVolumePct = null;
        walkerHudOpacityPct = null;
        walkerStartFirstPerson = null;
        walkerToggleVk = null;
        if (string.IsNullOrWhiteSpace(installRoot)) return false;
        try
        {
            var path = HostMutatorConfig.GetFilePath(installRoot);
            if (!File.Exists(path)) return false;
            var parsed = HostMutatorConfig.Read(installRoot);
            directorMode = NormalizeMode(parsed.DirectorMode);
            tacticalRadioComms = parsed.TacticalRadioComms;
            tacticalRadioVolumePct = parsed.TacticalRadioVolumePct;
            walkerHudOpacityPct = parsed.WalkerHudOpacityPct;
            walkerStartFirstPerson = parsed.WalkerStartFirstPerson;
            walkerToggleVk = parsed.WalkerToggleVk;
            if (parsed.Extra != null)
            {
                foreach (var (key, value) in parsed.Extra)
                {
                    if (string.Equals(key, "legoArcade", StringComparison.OrdinalIgnoreCase) &&
                        value.ValueKind is JsonValueKind.True or JsonValueKind.False)
                    {
                        legoArcade = value.GetBoolean();
                        break;
                    }
                }
            }
            return true;
        }
        catch
        {
            return false;
        }
    }

    public static string CompanionFilePath(string preferencesFilePath)
    {
        var full = Path.GetFullPath(preferencesFilePath);
        var dir = Path.GetDirectoryName(full) ?? "";
        var stem = Path.GetFileNameWithoutExtension(full);
        return Path.Combine(dir, stem + ".v27.json");
    }

    public static (string DirectorMode, bool LegoArcade, bool TacticalRadioComms) LoadCompanionPrefs(string preferencesFilePath)
    {
        var full = LoadCockpitPrefs(preferencesFilePath);
        return (full.DirectorMode, full.LegoArcade, full.TacticalRadioComms);
    }

    public static ForgeCockpitPrefs LoadCockpitPrefs(string preferencesFilePath)
    {
        try
        {
            var path = CompanionFilePath(preferencesFilePath);
            FileSafety.RejectLink(path);
            if (!File.Exists(path)) return new(Standard, false, true);
            var bytes = FileSafety.ReadMetadata(path, 16 * 1024);
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = 8 });
            if (doc.RootElement.ValueKind != JsonValueKind.Object) return new(Standard, false, true);
            string dir = Standard;
            bool lego = false;
            bool radio = true;
            int radioVol = HostMutatorConfig.DefaultRadioVolumePct;
            int walkerOpacity = HostMutatorConfig.DefaultWalkerHudOpacityPct;
            bool walker1P = false;
            int walkerVk = HostMutatorConfig.DefaultWalkerToggleVk;
            string melee = DefaultMeleeWeapon;
            if (doc.RootElement.TryGetProperty("directorMode", out var dEl) && dEl.ValueKind == JsonValueKind.String)
                dir = NormalizeMode(dEl.GetString());
            if (doc.RootElement.TryGetProperty("legoArcade", out var lEl) && lEl.ValueKind is JsonValueKind.True or JsonValueKind.False)
                lego = lEl.GetBoolean();
            if (doc.RootElement.TryGetProperty("tacticalRadioComms", out var rEl) && rEl.ValueKind is JsonValueKind.True or JsonValueKind.False)
                radio = rEl.GetBoolean();
            if (doc.RootElement.TryGetProperty("tacticalRadioVolumePct", out var rvEl) && rvEl.ValueKind == JsonValueKind.Number && rvEl.TryGetInt32(out var rv))
                radioVol = ClampRadioVolumePct(rv);
            if (doc.RootElement.TryGetProperty("walkerHudOpacityPct", out var woEl) && woEl.ValueKind == JsonValueKind.Number && woEl.TryGetInt32(out var wo))
                walkerOpacity = ClampWalkerOpacityPct(wo);
            if (doc.RootElement.TryGetProperty("walkerStartFirstPerson", out var w1El) && w1El.ValueKind is JsonValueKind.True or JsonValueKind.False)
                walker1P = w1El.GetBoolean();
            if (doc.RootElement.TryGetProperty("walkerToggleVk", out var wvEl) && wvEl.ValueKind == JsonValueKind.Number && wvEl.TryGetInt32(out var wv))
                walkerVk = NormalizeWalkerToggleVk(wv);
            if (doc.RootElement.TryGetProperty("dedicatedMeleeWeapon", out var mwEl) && mwEl.ValueKind == JsonValueKind.String)
                melee = NormalizeMeleeWeapon(mwEl.GetString());
            return new(dir, lego, radio, radioVol, walkerOpacity, walker1P, walkerVk, melee);
        }
        catch
        {
            return new(Standard, false, true);
        }
    }

    public static void SaveCompanionPrefs(string preferencesFilePath, string? directorMode, bool legoArcade, bool tacticalRadioComms = true)
    {
        var current = LoadCockpitPrefs(preferencesFilePath);
        SaveCockpitPrefs(preferencesFilePath, current with
        {
            DirectorMode = NormalizeMode(directorMode),
            LegoArcade = legoArcade,
            TacticalRadioComms = tacticalRadioComms
        });
    }

    public static void SaveCockpitPrefs(string preferencesFilePath, ForgeCockpitPrefs prefs)
    {
        var path = CompanionFilePath(preferencesFilePath);
        var dir = Path.GetDirectoryName(path)!;
        FileSafety.RejectLink(dir);
        FileSafety.RejectLink(path);
        Directory.CreateDirectory(dir);
        var payload = new
        {
            format = 1,
            directorMode = NormalizeMode(prefs.DirectorMode),
            legoArcade = prefs.LegoArcade,
            tacticalRadioComms = prefs.TacticalRadioComms,
            tacticalRadioVolumePct = ClampRadioVolumePct(prefs.TacticalRadioVolumePct),
            walkerHudOpacityPct = ClampWalkerOpacityPct(prefs.WalkerHudOpacityPct),
            walkerStartFirstPerson = prefs.WalkerStartFirstPerson,
            walkerToggleVk = NormalizeWalkerToggleVk(prefs.WalkerToggleVk),
            dedicatedMeleeWeapon = NormalizeMeleeWeapon(prefs.DedicatedMeleeWeapon)
        };
        var bytes = Utf8NoBom.GetBytes(JsonSerializer.Serialize(payload, CompanionJsonOptions));
        FileSafety.WriteAtomic(path, bytes);
    }

    public const string LegoArcadeStudBlasterModId = HellForgePreset.LegoArcadeStudBlaster;

    public static bool IsOptionalLegoArcadeOverlayMod(HellForgeMod mod) =>
        HellForgePreset.IsOptionalLegoArcadeOverlay(mod);
}

public static class ForgeSquadLobbyHelper
{
    public static string FormatModeDisplay(string? mode) =>
        (mode ?? "").Trim().ToLowerInvariant() switch
        {
            "empire" => "Empire",
            "commandos" => "Clones",
            "clonedivers" or "clones" => "Clones",
            "regular" => "Regular",
            _ => "Lobby"
        };

    public static string FormatStatusDisplay(string? status) =>
        string.Equals(status?.Trim(), "playing", StringComparison.OrdinalIgnoreCase) ? "Playing" : "In Lobby";

    public static string FormatMemberSummary(ForgeSquadMemberState member)
    {
        var hash = string.IsNullOrWhiteSpace(member.MatchHash) ? "—" : member.MatchHash;
        return $"{member.Player} · {FormatModeDisplay(member.Mode)} · {hash} · {FormatStatusDisplay(member.Status)}";
    }

    public static bool NeedsMatch(
        ForgeSquadMemberState member,
        string localMode,
        bool localDeltaSquad,
        string localMatchHash,
        string localOptionalMask,
        string localDirectorMode,
        string? localTheaterPreset = null,
        string? localEnemyMask = null)
    {
        if (member.IsSelf) return false;

        var normLocalMode = (localMode ?? "").Trim().ToLowerInvariant();
        var memberMode = (member.Mode ?? "").Trim().ToLowerInvariant();
        if (memberMode.Length > 0)
        {
            var expectedLocalMode = memberMode == "commandos" ? "clonedivers" : memberMode;
            if (!string.Equals(expectedLocalMode, normLocalMode, StringComparison.Ordinal))
                return true;
            if (memberMode == "commandos" && !localDeltaSquad)
                return true;
            if (memberMode == "clonedivers" && localDeltaSquad)
                return true;
        }

        if (!string.IsNullOrWhiteSpace(member.MatchHash) &&
            !string.IsNullOrWhiteSpace(localMatchHash) &&
            !string.Equals(member.MatchHash.Trim(), localMatchHash.Trim(), StringComparison.OrdinalIgnoreCase))
        {
            return true;
        }

        if (!string.IsNullOrWhiteSpace(member.DirectorMode) &&
            !string.Equals(
                ForgeDirectorConfig.NormalizeMode(member.DirectorMode),
                ForgeDirectorConfig.NormalizeMode(localDirectorMode),
                StringComparison.Ordinal))
        {
            return true;
        }

        if (!string.IsNullOrWhiteSpace(member.TheaterPreset) && !string.IsNullOrWhiteSpace(localTheaterPreset))
        {
            var hostTh = SquadReportClient.NormalizePresenceTheaterPreset(member.TheaterPreset);
            var localTh = SquadReportClient.NormalizePresenceTheaterPreset(localTheaterPreset);
            if (hostTh.Length > 0 && localTh.Length > 0 && !string.Equals(hostTh, localTh, StringComparison.Ordinal))
                return true;
        }

        if (!string.IsNullOrWhiteSpace(member.EnemyMask) && !string.IsNullOrWhiteSpace(localEnemyMask) &&
            !string.Equals(memberMode, "regular", StringComparison.Ordinal))
        {
            var hostEm = SquadReportClient.NormalizePresenceEnemyMask(member.EnemyMask);
            var localEm = SquadReportClient.NormalizePresenceEnemyMask(localEnemyMask);
            if (hostEm.Length > 0 && localEm.Length > 0 && !string.Equals(hostEm, localEm, StringComparison.Ordinal))
                return true;
        }

        if (SquadFingerprint.TryDecodeOptionalMask(member.OptionalMask, out var hostBits) &&
            SquadFingerprint.TryDecodeOptionalMask(localOptionalMask, out var localBits))
        {
            foreach (var (modId, hostOn) in hostBits)
            {
                if (HellForgePreset.AllModeCompanions.Contains(modId))
                    continue;
                if (localBits.TryGetValue(modId, out var localOn) && localOn != hostOn)
                    return true;
            }
        }

        return false;
    }

    public static bool MatchesSelectionKey(ForgeSquadMemberState member, string? key)
    {
        if (member == null || string.IsNullOrWhiteSpace(key)) return false;
        var trimmed = key.Trim();
        if (!string.IsNullOrWhiteSpace(member.PresenceId) &&
            string.Equals(member.PresenceId.Trim(), trimmed, StringComparison.OrdinalIgnoreCase))
            return true;
        if (string.Equals(member.SelectionKey, trimmed, StringComparison.OrdinalIgnoreCase))
            return true;
        return string.Equals(member.Player.Trim(), trimmed, StringComparison.OrdinalIgnoreCase);
    }

    public static bool SameLoadout(ForgeSquadMemberState a, ForgeSquadMemberState b)
    {
        if (a == null || b == null) return false;
        var modeA = (a.Mode ?? "").Trim().ToLowerInvariant();
        var modeB = (b.Mode ?? "").Trim().ToLowerInvariant();
        if (!string.Equals(modeA, modeB, StringComparison.Ordinal)) return false;
        if (!string.Equals((a.MatchHash ?? "").Trim(), (b.MatchHash ?? "").Trim(), StringComparison.OrdinalIgnoreCase))
            return false;
        if (!string.Equals(ForgeDirectorConfig.NormalizeMode(a.DirectorMode), ForgeDirectorConfig.NormalizeMode(b.DirectorMode), StringComparison.Ordinal))
            return false;
        var thA = SquadReportClient.NormalizePresenceTheaterPreset(a.TheaterPreset);
        var thB = SquadReportClient.NormalizePresenceTheaterPreset(b.TheaterPreset);
        if (thA.Length > 0 && thB.Length > 0 && !string.Equals(thA, thB, StringComparison.Ordinal))
            return false;
        var emA = SquadReportClient.NormalizePresenceEnemyMask(a.EnemyMask);
        var emB = SquadReportClient.NormalizePresenceEnemyMask(b.EnemyMask);
        if (emA.Length > 0 && emB.Length > 0 && !string.Equals(emA, emB, StringComparison.Ordinal))
            return false;
        if (SquadFingerprint.TryDecodeOptionalMask(a.OptionalMask, out var bitsA) &&
            SquadFingerprint.TryDecodeOptionalMask(b.OptionalMask, out var bitsB))
        {
            foreach (var (modId, onA) in bitsA)
            {
                if (HellForgePreset.AllModeCompanions.Contains(modId)) continue;
                if (bitsB.TryGetValue(modId, out var onB) && onA != onB) return false;
            }
        }
        return true;
    }

    public static ForgeSquadMemberState? ResolveHostCandidate(ForgeHomeState state, out bool isAmbiguous)
    {
        isAmbiguous = false;
        if (!state.SquadSharingEnabled || state.SquadLobby is not { Count: > 0 } members)
            return null;

        var peers = members.Where(m => !m.IsSelf).ToList();
        if (peers.Count == 0) return null;

        if (!string.IsNullOrWhiteSpace(state.SelectedSquadHostKey))
        {
            var matched = peers.Where(m => MatchesSelectionKey(m, state.SelectedSquadHostKey)).ToList();
            if (matched.Count == 1)
                return matched[0];
        }

        if (peers.Count == 1)
            return peers[0];

        var playing = peers.Where(m => string.Equals(m.Status, "playing", StringComparison.OrdinalIgnoreCase)).ToList();
        if (playing.Count == 1)
            return playing[0];

        var pool = playing.Count > 1 ? playing : peers;
        if (pool.All(m => SameLoadout(pool[0], m)))
            return pool[0];

        isAmbiguous = true;
        return null;
    }

    public static string? CycleNextHostKey(ForgeHomeState state)
    {
        if (!state.SquadSharingEnabled || state.SquadLobby is not { Count: > 0 } members)
            return null;
        var peers = members.Where(m => !m.IsSelf).ToList();
        if (peers.Count == 0) return null;
        var current = ResolveHostCandidate(state, out _);
        if (current == null) return peers[0].SelectionKey;
        int idx = peers.FindIndex(m => ReferenceEquals(m, current) || string.Equals(m.SelectionKey, current.SelectionKey, StringComparison.OrdinalIgnoreCase));
        int next = idx < 0 ? 0 : (idx + 1) % peers.Count;
        return peers[next].SelectionKey;
    }

    public static ForgeSquadMemberState? SelectMatchTarget(ForgeHomeState state)
    {
        var candidate = ResolveHostCandidate(state, out _);
        if (candidate == null) return null;
        var localEnemyMask = SquadFingerprint.EncodeEnemyMask(state.EnemySkin, state.SquidSkin);
        return NeedsMatch(candidate, state.Mode, state.DeltaSquad, state.SquadMatchHash, state.OptionalModMask, state.BattleDirectorMode, state.HostTheaterPreset, localEnemyMask)
            ? candidate
            : null;
    }

    public static IReadOnlyList<ForgeSquadMemberState> ToUiStates(
        IReadOnlyList<SquadLobbyMember> members,
        string? selfPlayerLabel,
        string? selfPresenceId = null)
    {
        if (members == null || members.Count == 0) return [];
        var trimmedSelf = string.IsNullOrWhiteSpace(selfPlayerLabel) ? null : selfPlayerLabel.Trim();
        var trimmedPid = string.IsNullOrWhiteSpace(selfPresenceId) ? null : selfPresenceId.Trim();
        var list = new List<ForgeSquadMemberState>(members.Count);
        foreach (var m in members)
        {
            bool isSelf;
            if (trimmedPid != null && !string.IsNullOrWhiteSpace(m.PresenceId))
            {
                isSelf = string.Equals(m.PresenceId.Trim(), trimmedPid, StringComparison.OrdinalIgnoreCase);
            }
            else
            {
                isSelf = trimmedSelf != null &&
                         !string.Equals(trimmedSelf, "Anonymous", StringComparison.OrdinalIgnoreCase) &&
                         string.Equals(m.Player.Trim(), trimmedSelf, StringComparison.OrdinalIgnoreCase);
            }
            list.Add(new ForgeSquadMemberState(
                Player: m.Player,
                Mode: m.Mode,
                MatchHash: m.MatchHash,
                OptionalMask: m.OptionalMask,
                DirectorMode: ForgeDirectorConfig.NormalizeMode(m.DirectorMode),
                LauncherVersion: m.LauncherVersion,
                Status: m.Status,
                UpdatedUtc: m.UpdatedUtc,
                IsSelf: isSelf,
                PresenceId: m.PresenceId ?? "",
                TheaterPreset: m.TheaterPreset ?? "",
                EnemyMask: m.EnemyMask ?? ""));
        }
        return list;
    }
}

public sealed record ForgeUpdateBannerState(
    string Version,
    string Message,
    string ActionLabel,
    bool IsFailed = false,
    bool IsRestartReady = false);

public sealed record ForgeStepDownBannerState(
    string Reason,
    string NextTierId,
    string NextTierDisplayName,
    string ActionLabel);

public sealed record ForgeSelfInstallBannerState(
    string Message,
    string ActionLabel);

public sealed record ForgeHomeState(
    string PlatformTag,
    string AppVersion,
    string Mode,
    string EnemySkin,
    bool DeltaSquad,
    bool Covenant,
    string Texture,
    bool AutoPerformanceTier,
    string PerformanceTier,
    HardwarePerformanceRecommendation Hardware,
    string HostChaosIntensity,
    string HostHeavySeaf,
    bool HostFasterCorpseCleanup,
    bool SoundEffectsEnabled,
    string SquadMatchHash,
    string HeaderBadgeText,
    ForgeHeroTone HeaderBadgeTone,
    string Headline,
    string Detail,
    string PrimaryActionLabel,
    bool PrimaryActionEnabled,
    ForgeHeroTone PrimaryActionTone,
    string? SecondaryActionLabel,
    bool ShowLocateMissing,
    bool IsBusy,
    bool IsSessionRunning,
    bool ControlsLocked,
    bool HasInstallation,
    string? InstallRoot,
    bool AccountImported,
    bool IsModeAppliedOnDisk,
    OperationProgress? Progress,
    ForgeUpdateBannerState? UpdateBanner,
    PackSizePreview SizePreview,
    string? ToastNotice = null,
    ForgeStepDownBannerState? StepDownBanner = null,
    ForgeSelfInstallBannerState? SelfInstallBanner = null,
    bool MinimizeToTray = false,
    string SquidSkin = "mixed-covenant",
    string HostTheaterPreset = "clone-wars",
    bool PlayWithoutAccountSync = false,
    string GalacticWar = "hellforge",
    long DiagnosticsRevision = 0,
    string BattleDirectorMode = ForgeDirectorConfig.Standard,
    bool LegoArcadeEnabled = false,
    string OptionalModMask = "",
    IReadOnlyList<ForgeSquadMemberState>? SquadLobby = null,
    bool SquadSharingEnabled = true,
    string? SelectedSquadHostKey = null,
    bool TacticalRadioComms = true,
    int TacticalRadioVolumePct = HostMutatorConfig.DefaultRadioVolumePct,
    int WalkerHudOpacityPct = HostMutatorConfig.DefaultWalkerHudOpacityPct,
    bool WalkerStartFirstPerson = false,
    int WalkerToggleVk = HostMutatorConfig.DefaultWalkerToggleVk,
    string DedicatedMeleeWeapon = ForgeDirectorConfig.DefaultMeleeWeapon,
    string SquadLoadoutCode = "")
{
    // Progress, notifications and local sound/tray preferences do not affect a report.
    internal ForgeDiagnosticsContext DiagnosticsContext => new(
        InstallRoot, HasInstallation, AccountImported, IsBusy, IsSessionRunning, ControlsLocked, IsModeAppliedOnDisk,
        Mode, EnemySkin, SquidSkin, DeltaSquad, Covenant, Texture, AutoPerformanceTier, PerformanceTier, SquadMatchHash,
        HostTheaterPreset, HostChaosIntensity, HostHeavySeaf, HostFasterCorpseCleanup, PlayWithoutAccountSync, DiagnosticsRevision,
        BattleDirectorMode, LegoArcadeEnabled, TacticalRadioComms);
}

internal readonly record struct ForgeDiagnosticsContext(
    string? Root, bool Installed, bool Imported, bool Busy, bool Running, bool Locked, bool ModeApplied,
    string Mode, string EnemySkin, string SquidSkin, bool DeltaSquad, bool Covenant, string Texture,
    bool AutoTier, string Tier, string Match, string Theater, string Chaos, string Heavy, bool CorpseCleanup,
    bool WithoutSync, long Revision, string DirectorMode = ForgeDirectorConfig.Standard, bool LegoArcade = false,
    bool TacticalRadio = true);

// Keep the account identity in the host. Only the revision crosses the UI boundary.
internal sealed class ForgeDiagnosticsTracker
{
    readonly record struct Inputs(string? Owner, bool? Captured, string? AccountSummary, HellForgeStatus? Status,
        string? Session, string? Issue, bool CheckingUpdates, string? UpdateMessage);
    Inputs? previous;
    long revision;

    public long Observe(string? owner, bool? captured, string? accountSummary, HellForgeStatus? status,
        string? session, string? issue, bool checkingUpdates, string? updateMessage)
    {
        var current = new Inputs(owner, captured, accountSummary, status, session, issue, checkingUpdates, updateMessage);
        if (previous != current)
        {
            previous = current;
            revision++;
        }
        return revision;
    }
}

public sealed record ForgeSetupState(
    int Step, // 1..4
    bool SteamReady,
    bool HasInstallation,
    bool ForgeUpgradeAvailable,
    bool GameCopyReady,
    bool PackReady,
    bool IsBusy,
    bool CanCancel,
    string InstallFolder,
    IReadOnlyList<LocalDriveOption> Drives,
    string? SelectedDriveRoot,
    string SpaceSummary,
    bool SpaceOk,
    AccountSyncSnapshot AccountSync,
    string SelectedModeSummary,
    string SelectedTexture,
    long PendingDownloadBytes,
    int PendingCachedFiles,
    string Headline,
    string Detail,
    string PrimaryActionLabel,
    bool PrimaryActionEnabled,
    bool ShowOfficialFallback,
    OperationProgress? Progress,
    string[]? QrRows,
    bool CanSkipAccountSync = false,
    bool SyncOnly = false,
    bool PendingSizeKnown = true);

public sealed record ForgeHealthItem(string Name, string Status, bool Healthy, bool Warning = false);

public sealed record ForgeDiagnosticsState(
    string? InstallRoot,
    string AppVersion,
    string AccountSummary,
    IReadOnlyList<ForgeHealthItem> HealthChecks,
    string RawReportText,
    string DiscordReportText,
    string DiskUsageSummary,
    bool CanOpenManager,
    bool CanSyncAccount,
    bool CanCheckUpdates,
    bool CanOpenSetup,
    bool CanCleanCache,
    bool CanVerifyAndRepair,
    bool IsCheckingUpdates,
    string? UpdateMessage,
    bool SoundEffectsEnabled,
    bool DiscordRpcEnabled,
    bool MinimizeToTray,
    string AfterActionReportText = "");

public sealed record ForgeConfirmRequest(
    string Title,
    string Body,
    string ConfirmLabel = "Continue",
    string CancelLabel = "Cancel",
    bool IsDanger = false);

// Hosts that persist quick settings can report a failed write without
// changing the effective session setting or exposing local paths to the UI.
internal interface IForgePreferenceFeedback
{
    event Action? PreferenceSaveFailed;

    static void Save(Action write, Action? failed)
    {
        try { write(); }
        catch (Exception) { failed?.Invoke(); }
    }
}

/// <summary>Platform bridge connecting the shared Avalonia shell to Windows or Linux HellForge engines.</summary>
public interface IForgeUiHost : IAsyncDisposable
{
    event Action? StateChanged;
    event Action<bool>? SetupVisibilityChanged;

    bool IsPreview { get; }
    bool SupportsEmbeddedSetup { get; }
    bool SupportsSelfUpdate { get; }

    ForgeHomeState GetHomeState();
    ForgeSetupState GetSetupState();
    Task<ForgeDiagnosticsState> GetDiagnosticsAsync(CancellationToken ct = default);

    void AttachUiCallbacks(
        Func<ForgeConfirmRequest, Task<bool>> confirmAsync,
        Func<string, Task<string?>> pickFolderAsync,
        Func<string, string, Task<string?>> saveFileAsync,
        Action<OperationProgress?>? taskbarProgress = null,
        Action? requestAttention = null);

    Task InitializeAsync();
    bool CanClose(out string? reason);

    // Home & Customize actions
    Task SelectModeAsync(string mode);
    Task UpdateCustomizationAsync(string enemySkin, bool deltaSquad, bool covenant, string texture, string? squidSkin = null);
    Task SetPerformanceTierAsync(string tierId);
    Task UpdateHostMutatorsAsync(string chaosIntensity, string heavySeaf, bool fasterCorpseCleanup, string? theaterPreset = null);
    Task SetBattleDirectorModeAsync(string directorMode) => Task.CompletedTask;
    Task SetLegoArcadeAsync(bool enabled) => Task.CompletedTask;
    Task SetTacticalRadioCommsAsync(bool enabled) => Task.CompletedTask;
    Task SetTacticalRadioVolumeAsync(int volumePct) => Task.CompletedTask;
    Task SetWalkerCockpitAsync(bool startFirstPerson, int hudOpacityPct, int toggleVk) => Task.CompletedTask;
    Task SetDedicatedMeleeWeaponAsync(string weaponId) => Task.CompletedTask;
    void PreviewTacticalRadioChime() { }
    Task MatchSquadHostAsync(ForgeSquadMemberState hostMember) => Task.CompletedTask;
    Task ApplySquadLoadoutCodeAsync(string? rawCode) => Task.CompletedTask;
    void NotifySquadCodeCopied(string code) { }
    Task SelectSquadHostAsync(string? hostKey) => Task.CompletedTask;
    Task RefreshSquadLobbyAsync() => Task.CompletedTask;
    Task SetGalacticWarAsync(string warMode);
    Task ApplyCustomizationNowAsync();
    Task TriggerPrimaryActionAsync();
    Task TriggerSecondaryActionAsync();
    Task TriggerUpdateBannerActionAsync();
    void DismissUpdateBanner();
    Task AcceptStepDownAsync();
    void DismissStepDownBanner();
    Task InstallSelfShortcutsAsync();
    void DismissSelfInstallBanner();
    Task<WhatsNewResult> FetchWhatsNewAsync(string? versionOrTag, CancellationToken ct = default);
    void ToggleSoundEffects();
    void OpenSteamLibrary();

    // Embedded guided setup actions (Windows; optional on Linux)
    Task EnterSetupAsync();
    void ExitSetup();
    void ReturnToSetupDriveSelection();
    void SelectSetupDrive(string driveRoot);
    Task BrowseSetupFolderAsync(bool existing);
    Task SetSetupTextureAsync(string texture);
    Task TriggerSetupPrimaryActionAsync();
    Task SkipSetupAccountSyncAsync();
    void CancelSetupWork();
    Task OpenOfficialSetupFallbackAsync();

    // Settings / Diagnostics actions
    Task LocateInstallAsync();
    void OpenInstallFolder();
    Task OpenManagerAsync();
    Task SyncAccountFromSettingsAsync();
    Task CheckUpdatesAsync();
    Task CleanCacheAsync();
    Task VerifyAndRepairAsync();
    void SetDiscordRpcEnabled(bool enabled);
    void SetMinimizeToTray(bool enabled);
    Task<string?> SaveSupportReportAsync();
    void ReportUnhandledUiException(Exception exception) { }
}

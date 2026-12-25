using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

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
    bool IsSelf = false);

public sealed record ForgeBattleDirectorOption(
    string Id,
    string Title,
    string Description);

public static class ForgeDirectorConfig
{
    public const string Standard = "standard";
    public const string CampaignArc = "campaign-arc";
    public const string AdaptiveFrontline = "adaptive-frontline";
    public const string BehindEnemyLines = "behind-enemy-lines";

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
        var dir = NormalizeMode(directorMode);
        bool isUltrakill = baseOptions.IsUltrakillTheater;
        bool isCloneWars = baseOptions.TheaterPreset is "clone-wars" or "galactic-civil-war";

        if (!isUltrakill)
        {
            return dir == BehindEnemyLines
                ? baseOptions with { SpawnRadiusMinM = 38, SpawnRadiusMaxM = 160, SeafWaveCeiling = 8 }
                : baseOptions;
        }

        return dir switch
        {
            CampaignArc => baseOptions with
            {
                TargetActiveUnits = isCloneWars ? 820 : 720,
                VirtualTheaterBudget = isCloneWars ? 2150 : 1800,
                SpawnRadiusMinM = 50,
                SpawnRadiusMaxM = 380,
                SeafWaveCeiling = isCloneWars ? 84 : 60,
                MapRadiusPermille = 920
            },
            BehindEnemyLines => baseOptions with
            {
                TargetActiveUnits = isCloneWars ? 680 : 600,
                VirtualTheaterBudget = isCloneWars ? 1400 : 1200,
                SpawnRadiusMinM = 38,
                SpawnRadiusMaxM = 220,
                SeafWaveCeiling = 8,
                MapRadiusPermille = 920
            },
            _ => baseOptions with
            {
                TargetActiveUnits = isCloneWars ? 820 : 720,
                VirtualTheaterBudget = isCloneWars ? 2050 : 1650,
                SpawnRadiusMinM = 55,
                SpawnRadiusMaxM = 365,
                SeafWaveCeiling = isCloneWars ? 78 : 54,
                MapRadiusPermille = 920
            }
        };
    }

    /// <summary>
    /// Validates and writes <c>clonedivers-host-options.json</c> via <see cref="HostMutatorConfig.Write(string, HostMutatorOptions)"/>
    /// (preserving corrupt-JSON protection and existing extension fields) and stamps <c>directorMode</c> (and optional <c>legoArcade</c>) atomically.
    /// </summary>
    public static HostMutatorOptions WriteHostOptions(
        string installRoot,
        HostMutatorOptions baseOptions,
        string? directorMode,
        bool? legoArcade = null)
    {
        var normalizedDirector = NormalizeMode(directorMode);
        var adjusted = ApplyDirectorBudgets(baseOptions, normalizedDirector);
        HostMutatorConfig.Write(installRoot, adjusted);

        var path = HostMutatorConfig.GetFilePath(installRoot);
        var rawBytes = FileSafety.ReadMetadata(path, 64 * 1024);
        var node = JsonNode.Parse(rawBytes.Span, documentOptions: new JsonDocumentOptions { MaxDepth = 16 }) as JsonObject
            ?? throw new InvalidDataException("Invalid host options JSON root.");
        node["directorMode"] = normalizedDirector;
        if (legoArcade.HasValue)
            node["legoArcade"] = legoArcade.Value;

        var stampedBytes = Utf8NoBom.GetBytes(node.ToJsonString(new JsonSerializerOptions { WriteIndented = true, MaxDepth = 16 }));
        if (stampedBytes.Length > 64 * 1024)
            throw new InvalidDataException("Host mutator options file is oversized.");
        FileSafety.WriteAtomic(path, stampedBytes);
        return adjusted;
    }

    public static bool TryReadFromHostOptions(string? installRoot, out string directorMode, out bool? legoArcade)
    {
        directorMode = Standard;
        legoArcade = null;
        if (string.IsNullOrWhiteSpace(installRoot)) return false;
        try
        {
            var path = HostMutatorConfig.GetFilePath(installRoot);
            if (!File.Exists(path)) return false;
            var bytes = FileSafety.ReadMetadata(path, 64 * 1024);
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = 16 });
            if (doc.RootElement.ValueKind != JsonValueKind.Object) return false;
            bool found = false;
            foreach (var prop in doc.RootElement.EnumerateObject())
            {
                if (string.Equals(prop.Name, "directorMode", StringComparison.OrdinalIgnoreCase) &&
                    prop.Value.ValueKind == JsonValueKind.String)
                {
                    directorMode = NormalizeMode(prop.Value.GetString());
                    found = true;
                }
                else if (string.Equals(prop.Name, "legoArcade", StringComparison.OrdinalIgnoreCase) &&
                         prop.Value.ValueKind is JsonValueKind.True or JsonValueKind.False)
                {
                    legoArcade = prop.Value.GetBoolean();
                    found = true;
                }
            }
            return found;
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

    public static (string DirectorMode, bool LegoArcade) LoadCompanionPrefs(string preferencesFilePath)
    {
        try
        {
            var path = CompanionFilePath(preferencesFilePath);
            FileSafety.RejectLink(path);
            if (!File.Exists(path)) return (Standard, false);
            var bytes = FileSafety.ReadMetadata(path, 16 * 1024);
            using var doc = JsonDocument.Parse(bytes, new JsonDocumentOptions { MaxDepth = 8 });
            if (doc.RootElement.ValueKind != JsonValueKind.Object) return (Standard, false);
            string dir = Standard;
            bool lego = false;
            if (doc.RootElement.TryGetProperty("directorMode", out var dEl) && dEl.ValueKind == JsonValueKind.String)
                dir = NormalizeMode(dEl.GetString());
            if (doc.RootElement.TryGetProperty("legoArcade", out var lEl) && lEl.ValueKind is JsonValueKind.True or JsonValueKind.False)
                lego = lEl.GetBoolean();
            return (dir, lego);
        }
        catch
        {
            return (Standard, false);
        }
    }

    public static void SaveCompanionPrefs(string preferencesFilePath, string? directorMode, bool legoArcade)
    {
        var path = CompanionFilePath(preferencesFilePath);
        var dir = Path.GetDirectoryName(path)!;
        FileSafety.RejectLink(dir);
        FileSafety.RejectLink(path);
        Directory.CreateDirectory(dir);
        var payload = new
        {
            format = 1,
            directorMode = NormalizeMode(directorMode),
            legoArcade
        };
        var bytes = Utf8NoBom.GetBytes(JsonSerializer.Serialize(payload, CompanionJsonOptions));
        FileSafety.WriteAtomic(path, bytes);
    }

    public static bool IsOptionalLegoArcadeOverlayMod(HellForgeMod mod)
    {
        ArgumentNullException.ThrowIfNull(mod);
        if (HellForgePack.IsStarWarsOverhaulMod(mod) || HellForgePreset.AllModeCompanions.Contains(mod.Id))
            return false;
        if (HellForgePreset.Required.Any(r => string.Equals(r.Id, mod.Id, StringComparison.Ordinal)))
            return false;
        var id = mod.Id ?? "";
        var name = mod.Name ?? "";
        return id.Contains("lego-arcade", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("lego_arcade", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("lego-stud", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("stud-blaster", StringComparison.OrdinalIgnoreCase) ||
               name.Contains("LEGO Arcade", StringComparison.OrdinalIgnoreCase) ||
               name.Contains("LEGO Star Wars Arcade", StringComparison.OrdinalIgnoreCase);
    }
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
        string localDirectorMode)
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

    public static ForgeSquadMemberState? SelectMatchTarget(ForgeHomeState state)
    {
        if (!state.SquadSharingEnabled || state.SquadLobby is not { Count: > 0 } members)
            return null;

        ForgeSquadMemberState? lobbyCandidate = null;
        foreach (var member in members)
        {
            if (member.IsSelf) continue;
            if (!NeedsMatch(member, state.Mode, state.DeltaSquad, state.SquadMatchHash, state.OptionalModMask, state.BattleDirectorMode))
                continue;
            if (string.Equals(member.Status, "playing", StringComparison.OrdinalIgnoreCase))
                return member;
            lobbyCandidate ??= member;
        }
        return lobbyCandidate;
    }

    public static IReadOnlyList<ForgeSquadMemberState> ToUiStates(IReadOnlyList<SquadLobbyMember> members, string? selfPlayerLabel)
    {
        if (members == null || members.Count == 0) return [];
        var trimmedSelf = string.IsNullOrWhiteSpace(selfPlayerLabel) ? null : selfPlayerLabel.Trim();
        var list = new List<ForgeSquadMemberState>(members.Count);
        foreach (var m in members)
        {
            bool isSelf = trimmedSelf != null &&
                          !string.Equals(trimmedSelf, "Anonymous", StringComparison.OrdinalIgnoreCase) &&
                          string.Equals(m.Player.Trim(), trimmedSelf, StringComparison.OrdinalIgnoreCase);
            list.Add(new ForgeSquadMemberState(
                Player: m.Player,
                Mode: m.Mode,
                MatchHash: m.MatchHash,
                OptionalMask: m.OptionalMask,
                DirectorMode: ForgeDirectorConfig.NormalizeMode(m.DirectorMode),
                LauncherVersion: m.LauncherVersion,
                Status: m.Status,
                UpdatedUtc: m.UpdatedUtc,
                IsSelf: isSelf));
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
    bool SquadSharingEnabled = true)
{
    // Progress, notifications and local sound/tray preferences do not affect a report.
    internal ForgeDiagnosticsContext DiagnosticsContext => new(
        InstallRoot, HasInstallation, AccountImported, IsBusy, IsSessionRunning, ControlsLocked, IsModeAppliedOnDisk,
        Mode, EnemySkin, SquidSkin, DeltaSquad, Covenant, Texture, AutoPerformanceTier, PerformanceTier, SquadMatchHash,
        HostTheaterPreset, HostChaosIntensity, HostHeavySeaf, HostFasterCorpseCleanup, PlayWithoutAccountSync, DiagnosticsRevision,
        BattleDirectorMode, LegoArcadeEnabled);
}

internal readonly record struct ForgeDiagnosticsContext(
    string? Root, bool Installed, bool Imported, bool Busy, bool Running, bool Locked, bool ModeApplied,
    string Mode, string EnemySkin, string SquidSkin, bool DeltaSquad, bool Covenant, string Texture,
    bool AutoTier, string Tier, string Match, string Theater, string Chaos, string Heavy, bool CorpseCleanup,
    bool WithoutSync, long Revision, string DirectorMode = ForgeDirectorConfig.Standard, bool LegoArcade = false);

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
    bool MinimizeToTray);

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
    Task MatchSquadHostAsync(ForgeSquadMemberState hostMember) => Task.CompletedTask;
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

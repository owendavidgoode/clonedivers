namespace Clonedivers.Ui;

public enum ForgeHeroTone { Neutral, Ready, Action, Warning, Danger, Running }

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
    long DiagnosticsRevision = 0)
{
    // Progress, notifications and local sound/tray preferences do not affect a report.
    internal ForgeDiagnosticsContext DiagnosticsContext => new(
        InstallRoot, HasInstallation, AccountImported, IsBusy, IsSessionRunning, ControlsLocked, IsModeAppliedOnDisk,
        Mode, EnemySkin, SquidSkin, DeltaSquad, Covenant, Texture, AutoPerformanceTier, PerformanceTier, SquadMatchHash,
        HostTheaterPreset, HostChaosIntensity, HostHeavySeaf, HostFasterCorpseCleanup, PlayWithoutAccountSync, DiagnosticsRevision);
}

internal readonly record struct ForgeDiagnosticsContext(
    string? Root, bool Installed, bool Imported, bool Busy, bool Running, bool Locked, bool ModeApplied,
    string Mode, string EnemySkin, string SquidSkin, bool DeltaSquad, bool Covenant, string Texture,
    bool AutoTier, string Tier, string Match, string Theater, string Chaos, string Heavy, bool CorpseCleanup,
    bool WithoutSync, long Revision);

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

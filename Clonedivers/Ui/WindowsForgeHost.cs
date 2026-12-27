using System.Diagnostics;
using System.Text;
using System.Text.Json;
using Avalonia.Threading;

namespace Clonedivers.Ui;

/// <summary>Production Windows HellForge controller backing the unified Avalonia launcher shell.</summary>
public sealed class WindowsForgeHost : IForgeUiHost, IForgePreferenceFeedback, ISessionReportSettings
{
    readonly HellForgePreferences preferences;
    readonly CancellationTokenSource lifetime = new();
    readonly DispatcherTimer homeTimer = new() { Interval = TimeSpan.FromSeconds(5) };
    readonly DispatcherTimer setupTimer = new() { Interval = TimeSpan.FromMilliseconds(1500) };
    readonly DiscordRpcClient discordRpc = new();
    readonly SquadReportClient squadReporter = new();
    readonly LauncherUiExceptionGuard uiExceptionGuard = new();
    readonly SessionMemoryTracker memoryTracker = new();
    readonly HardwarePerformanceRecommendation cachedHardware;
    string? pendingUpdatedToVersion;

    internal SquadReportClient SquadReporter { get => squadReporter; init => squadReporter = value; }

    Func<ForgeConfirmRequest, Task<bool>> confirmAsync = _ => Task.FromResult(false);
    Func<string, Task<string?>> pickFolderAsync = _ => Task.FromResult<string?>(null);
    Func<string, string, Task<string?>> saveFileAsync = (_, _) => Task.FromResult<string?>(null);
    Action<OperationProgress?>? taskbarProgress;
    Action? requestAttention;

    CancellationTokenSource? workCts;
    TaskCompletionSource? refreshCompletion;

    HellForgeStatus? lastStatus;
    HellForgeMods? lastMods;
    HellForgeClient.ModsSnapshot? lastModsRead;
    DateTime lastPartialSweepUtc;
    HellForgeAccountState? lastAccount;
    string? lastAccountFingerprint;
    string? lastAccountOwner;
    DateTime lastAccountReadUtc;
    bool accountReviewFailed;
    string? captureBlock;
    bool captureBlockUnreadable;
    bool warbondsPending;
    bool syncRequested;
    bool syncOnly;
    bool retryImport;
    SetupSyncAction displayedSyncAction;
    SetupSyncAction? homeCleanupAction;
    bool homeImportOnly;
    Task<HellForgeAccountState?>? setupAccountReview;
    AccountSyncPhase? syncPhase;
    internal Func<string, IProgress<HellForgeAccountSync.Update>, CancellationToken, Task> CaptureAccountAsync { get; set; } =
        HellForgeAccountSync.RunTrackedAsync;
    internal Func<string, CancellationToken, Task> CleanupAccountAsync { get; set; } = HellForgeAccountSync.CleanupAsync;
    bool installationMissing;
    bool working;
    bool refreshing;
    bool checkingUpdates;
    bool updateDeferred;
    bool updateFailed;
    bool updateDownloading;
    bool launcherReplaced;
    bool selfInstallEligible;
    bool selfInstallDismissed;
    bool sessionWasActive;
    bool gameProcessObserved;
    DateTimeOffset? sessionStartUtc;
    string? lastProcessedSessionKey;
    string? pendingEndedSessionId;
    double? pendingEndedDurationSec;
    CrashTriageResult? lastTriage;
    readonly ForgeDiagnosticsTracker diagnostics = new();
    AppRelease? launcherRelease;

    internal Func<bool> IsGameProcessRunning { get; set; } = Game.IsRunning;
    internal Func<IReadOnlyList<LocalDriveOption>> ReadSetupDrives { get; init; } = () => LocalDriveCatalog.EnumerateLocalDrives();
    internal Func<string, IProgress<ForgeSetupProgress>?, CancellationToken, Task> UpdateForgeAsync { get; set; } =
        (root, progress, ct) => HellForgeSetup.UpdateAsync(root, progress, ct);

    OperationProgress? activeProgress;
    string? lastError;
    string? failureDetail;
    string? operationFailure;
    string? toastNotice;
    string? updateMessage;
    readonly PackSizePreviewState sizePreview;
    PackSizePreview cachedSizePreview => sizePreview.Current;
    string battleDirectorMode = ForgeDirectorConfig.Standard;
    bool legoArcadeEnabled;
    bool tacticalRadioComms = true;
    int tacticalRadioVolumePct = HostMutatorConfig.DefaultRadioVolumePct;
    int walkerHudOpacityPct = HostMutatorConfig.DefaultWalkerHudOpacityPct;
    bool walkerStartFirstPerson;
    int walkerToggleVk = HostMutatorConfig.DefaultWalkerToggleVk;
    string dedicatedMeleeWeapon = ForgeDirectorConfig.DefaultMeleeWeapon;
    IReadOnlyList<ForgeSquadMemberState> squadLobby = [];
    string? selectedSquadHostKey;
    string? lastPresenceSignature;
    DateTime lastPresenceSentUtc;
    DateTime lastLobbyPollUtc;
    int lobbyPollInFlight;

    // Embedded 4-stage setup state
    bool inSetup;
    int setupStep = 1;
    bool setupBusy;
    bool setupCanCancel;
    bool setupGameReady;
    bool setupPackReady;
    string setupFolder;
    string? setupInstallRoot;
    string? setupTargetError;
    string? setupReviewError;
    Task<HellForgeStatus>? setupStatusRead;
    HellForgeSetup.SetupCapacity? setupCapacity, setupCacheOnly;
    IReadOnlyList<LocalDriveOption> setupDrives = [];
    string? setupSelectedDrive;
    HellForgePack.Plan? setupPendingPlan;
    string? setupDetail;
    OperationProgress? setupProgress;
    string[]? setupQrRows;
    bool setupPolling, setupPollAgain, setupPicking, setupReviewPending;
    long setupGeneration;
    bool disposed;

    public event Action? StateChanged;
    public event Action? PreferenceSaveFailed;
    public event Action<bool>? SetupVisibilityChanged;

    public bool IsPreview => false;
    public bool SupportsEmbeddedSetup => true;
    public bool SupportsSelfUpdate => true;

    public WindowsForgeHost(HellForgePreferences preferences, string? migrationNotice = null, string? updatedToVersion = null)
    {
        this.preferences = preferences;
        this.pendingUpdatedToVersion = string.IsNullOrWhiteSpace(updatedToVersion) ? null : updatedToVersion.Trim();
        this.preferences.Validate();

        cachedHardware = PerformanceTierAdvisor.ScanHardware();
        var previousTexture = this.preferences.Texture;
        if (this.preferences.AutoPerformanceTier)
        {
            this.preferences.Texture = PerformanceTierAdvisor.ResolvePackTexture(PerformanceTierAdvisor.Auto, cachedHardware);
            if (this.preferences.VramTierAdvisoryVersion < 1 &&
                string.Equals(previousTexture, "full", StringComparison.OrdinalIgnoreCase) &&
                !string.Equals(this.preferences.Texture, "full", StringComparison.OrdinalIgnoreCase))
            {
                var recTier = PerformanceTierAdvisor.GetTier(cachedHardware.RecommendedTierId, cachedHardware);
                migrationNotice ??= $"Auto selected {recTier.DisplayName} streamed textures ({cachedHardware.VramGb:0.#} GB VRAM / {cachedHardware.RamGb:0.#} GB RAM) to prevent Full (Ultra) VRAM and swap spillover.";
            }
            this.preferences.VramTierAdvisoryVersion = 1;
        }
        else if (this.preferences.VramTierAdvisoryVersion < 1)
        {
            if (string.Equals(this.preferences.Texture, "full", StringComparison.OrdinalIgnoreCase) &&
                PerformanceTierAdvisor.ShouldWarnAboutLegacyFullTier(cachedHardware, isLinux: false))
            {
                var (suggested, warning) = PerformanceTierAdvisor.BuildLegacyFullSpilloverAdvisory(cachedHardware);
                this.preferences.LastStepDownSuggestedTier = suggested;
                this.preferences.PendingStepDownReason = warning;
            }
            this.preferences.VramTierAdvisoryVersion = 1;
        }

        UiSoundEffects.Enabled = this.preferences.SoundEffectsEnabled;
        discordRpc.Enabled = this.preferences.DiscordRpcEnabled;
        selfInstallEligible = SelfInstallHelper.IsRunningFromDownloads(Environment.ProcessPath);
        var cockpitPrefs = ForgeDirectorConfig.LoadCockpitPrefs(HellForgePreferences.FilePath);
        battleDirectorMode = cockpitPrefs.DirectorMode;
        legoArcadeEnabled = cockpitPrefs.LegoArcade;
        tacticalRadioComms = cockpitPrefs.TacticalRadioComms;
        tacticalRadioVolumePct = cockpitPrefs.TacticalRadioVolumePct;
        walkerHudOpacityPct = cockpitPrefs.WalkerHudOpacityPct;
        walkerStartFirstPerson = cockpitPrefs.WalkerStartFirstPerson;
        walkerToggleVk = cockpitPrefs.WalkerToggleVk;
        dedicatedMeleeWeapon = cockpitPrefs.DedicatedMeleeWeapon;
        if (ForgeDirectorConfig.TryReadFromHostOptions(
                this.preferences.InstallRoot,
                out var diskDirector,
                out var diskLego,
                out var diskRadio,
                out var diskRadioVol,
                out var diskWalkerOp,
                out var diskWalker1P,
                out var diskWalkerVk))
        {
            battleDirectorMode = diskDirector;
            if (diskLego.HasValue) legoArcadeEnabled = diskLego.Value;
            tacticalRadioComms = diskRadio;
            if (diskRadioVol.HasValue) tacticalRadioVolumePct = ForgeDirectorConfig.ClampRadioVolumePct(diskRadioVol.Value);
            if (diskWalkerOp.HasValue) walkerHudOpacityPct = ForgeDirectorConfig.ClampWalkerOpacityPct(diskWalkerOp.Value);
            if (diskWalker1P.HasValue) walkerStartFirstPerson = diskWalker1P.Value;
            if (diskWalkerVk.HasValue) walkerToggleVk = ForgeDirectorConfig.NormalizeWalkerToggleVk(diskWalkerVk.Value);
        }
        if (ForgeDirectorConfig.TryReadMeleeSlotWeapon(this.preferences.InstallRoot, out var diskMelee))
            dedicatedMeleeWeapon = diskMelee;

        toastNotice = string.IsNullOrWhiteSpace(migrationNotice) ? null : migrationNotice;
        setupDrives = ReadSetupDrives();
        var recommended = setupDrives.FirstOrDefault(d => d.IsRecommended) ?? setupDrives.FirstOrDefault();
        setupSelectedDrive = recommended?.Root;
        setupFolder = preferences.InstallRoot ?? recommended?.SuggestedInstallPath ?? HellForgeSetup.SeparateDefaultRoot();
        sizePreview = new(new PackSizePreview(
            preferences.IsRegular, 0, 0, 0, 0, 0, 0, false,
            preferences.IsRegular ? "No pack download needed" : "Estimating size…",
            "Checking local cache…"));

        homeTimer.Tick += async (_, _) =>
        {
            if (inSetup) return;
            if (lastStatus?.Running == true && !gameProcessObserved && SyncGameProcessObserved())
            {
                homeTimer.Interval = TimeSpan.FromSeconds(5);
                taskbarProgress?.Invoke(null);
                Notify();
            }
            await RefreshAsync();
        };
        setupTimer.Tick += async (_, _) =>
        {
            if (!inSetup || setupBusy) return;
            if (setupStep == 1) setupDrives = ReadSetupDrives();
            await PollSetupAsync();
        };
    }

    public void AttachUiCallbacks(
        Func<ForgeConfirmRequest, Task<bool>> confirmAsync,
        Func<string, Task<string?>> pickFolderAsync,
        Func<string, string, Task<string?>> saveFileAsync,
        Action<OperationProgress?>? taskbarProgress = null,
        Action? requestAttention = null)
    {
        this.confirmAsync = confirmAsync;
        this.pickFolderAsync = pickFolderAsync;
        this.saveFileAsync = saveFileAsync;
        this.taskbarProgress = taskbarProgress;
        this.requestAttention = requestAttention;
    }

    string? startupPhase;
    public async Task InitializeAsync()
    {
        startupPhase = OperationProgress.Startup;
        Notify();
        try { await RefreshAsync(); }
        finally { startupPhase = null; if (!disposed) Notify(); }
        if (!disposed)
        {
            if (pendingUpdatedToVersion is { } ver)
            {
                pendingUpdatedToVersion = null;
                ReportLauncherOp("self_update", "ok", summary: $"Updated to v{ver}.");
            }
            homeTimer.Start();
            if (preferences.InstallRoot is { } root && !installationMissing && lastStatus?.Running != true)
                _ = ForgeDiskManager.AutoCleanStaleAsync(root, lifetime.Token);
            await CheckLauncherUpdateCoreAsync(interactive: false);
        }
    }

    // A launcher can miss the entire idle interval between sessions. Preserve
    // the previous identity through a blank poll, without making it available
    // as the End session target for a runner that did not report an identity.
    string? trackedRunFolder;
    internal void ApplySessionStatus(HellForgeStatus? status, bool launchAccepted = false)
    {
        var folder = status?.RunFolder;
        if (string.IsNullOrWhiteSpace(folder)) folder = null;
        bool changed = folder != null && trackedRunFolder != null &&
            !string.Equals(trackedRunFolder, folder, StringComparison.OrdinalIgnoreCase);
        if (launchAccepted || status == null || changed)
        {
            if (sessionWasActive && status?.Running != true && !launchAccepted)
                UpdateDiscordPresence(running: false);
            sessionWasActive = false;
            gameProcessObserved = false;
            sessionStartUtc = null;
            pendingEndedSessionId = null;
            pendingEndedDurationSec = null;
            lastTriage = null;
            memoryTracker.Reset();
        }
        if (launchAccepted || status == null || folder != null) trackedRunFolder = folder;
        lastStatus = status;
    }

    bool SyncGameProcessObserved()
    {
        if (lastStatus?.Running != true)
        {
            gameProcessObserved = false;
            return false;
        }
        if (!gameProcessObserved && (lastStatus.GameLaunched == true || IsGameProcessRunning()))
            gameProcessObserved = true;
        return gameProcessObserved;
    }

    bool IsPreWindowLaunching => lastStatus?.Running == true && !SyncGameProcessObserved();

    bool CanPlayWithoutSync =>
        preferences.PlayWithoutAccountSync &&
        preferences.InstallRoot is { } r &&
        !installationMissing && !accountReviewFailed &&
        HellForgeAccount.CanPlayWithoutSync(r) &&
        lastAccount is not { Captured: true, Imported: false };

    public bool CanClose(out string? reason)
    {
        if (working || setupBusy)
        {
            reason = "Wait for the current step to finish, or cancel the active download first.";
            return false;
        }
        if (IsPreWindowLaunching)
        {
            reason = "Helldivers 2 is still launching (usually 15–30 seconds). Wait for the game window, or click Cancel Launch first.";
            return false;
        }
        reason = null;
        return true;
    }

    static HellForgeClient CreateClient(string root, bool refresh = false) => new(HellForgeCommands.ValidateRoot(root, refresh), HellForgeForm.CreateCommands(root))
        { CreateAccount = HellForgeForm.CreateAccount };
    static HellForgeAccount CreateAccount(string root) => HellForgeForm.CreateAccount(root);
    void SavePrefs() => preferences.Save();
    void SaveCompanionPrefs() => ForgeDirectorConfig.SaveCockpitPrefs(
        HellForgePreferences.FilePath,
        new ForgeCockpitPrefs(
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk,
            dedicatedMeleeWeapon));
    void Notify() => StateChanged?.Invoke();

    string CurrentConcreteTier() => PerformanceTierAdvisor.NormalizeConcreteTier(
        preferences.AutoPerformanceTier ? PerformanceTierAdvisor.Auto : preferences.PerformanceTier,
        cachedHardware);

    string ComputeSquadMatchHash() =>
        lastMods is { Mods.Count: > 0 } m
            ? SquadFingerprint.Compute(m)
            : SquadFingerprint.Compute(HellForgeGameplayCatalog.Current);

    string ComputeOptionalModMask() =>
        SquadFingerprint.ComputeOptionalMask(lastMods, preferences.Mode, HellForgeGameplayCatalog.Current);

    string ComputeSquadLoadoutCode() =>
        SquadFingerprint.EncodeSquadLoadoutCode(
            matchHash: ComputeSquadMatchHash(),
            optionalMask: ComputeOptionalModMask(),
            mode: preferences.Mode,
            deltaSquad: preferences.DeltaSquad,
            enemySkin: preferences.EnemySkin,
            squidSkin: preferences.SquidSkin,
            theaterPreset: preferences.HostTheaterPreset,
            directorMode: battleDirectorMode);

    void UpdateDiscordPresence(bool running)
    {
        if (!running || !preferences.DiscordRpcEnabled)
        {
            discordRpc.ClearPresence();
            return;
        }
        var details = DiscordRpcClient.FormatPresenceDetails(preferences.Mode, preferences.DeltaSquad, battleDirectorMode, legoArcadeEnabled);
        int onlineCount = preferences.ShareSquadPresence ? squadLobby.Count(m => !m.IsSelf) + 1 : 0;
        var state = DiscordRpcClient.FormatPresenceState(ComputeSquadMatchHash(), onlineCount, isLinux: false);
        int partySize = onlineCount > 1 ? Math.Min(onlineCount, 4) : 0;
        discordRpc.SetPresence(state, details, ForgeTacticalCopy.DiscordPresenceImageKey(preferences.Mode), partySize, 4);
    }

    void TrySyncHostMutatorFile(string? installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || installationMissing || !Directory.Exists(installRoot)) return;
        var opts = ForgeDirectorConfig.WriteHostOptions(
            installRoot,
            preferences.ToHostMutatorOptions(),
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk);
        UltrakillRuntimeProfile.SyncEngineFiles(installRoot, opts.IsUltrakillTheater);
    }

    void TrySyncTacticalRadioOnly(string? installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || installationMissing || !Directory.Exists(installRoot)) return;
        ForgeDirectorConfig.WriteHostOptions(
            installRoot,
            preferences.ToHostMutatorOptions(),
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk);
    }

    string EnsureSavedPresenceId()
    {
        bool hadValid = SquadReportClient.IsValidPresenceId(preferences.PresenceId);
        var id = preferences.EnsurePresenceId();
        if (!hadValid)
        {
            try { SavePrefs(); } catch { }
        }
        return id;
    }

    SquadPresenceReport BuildCurrentPresenceReport(string? statusOverride = null)
    {
        var status = statusOverride ?? (lastStatus?.Running == true ? "playing" : "lobby");
        var modeToken = preferences.Mode == "clonedivers" && preferences.DeltaSquad ? "commandos" : preferences.Mode;
        var enemyMask = preferences.IsRegular ? "" : SquadFingerprint.EncodeEnemyMask(preferences.EnemySkin, preferences.SquidSkin);
        return new SquadPresenceReport(
            Player: preferences.PlayerLabel ?? "Anonymous",
            LauncherVersion: AppInfo.Version,
            Platform: "windows",
            Mode: modeToken,
            PerfTier: CurrentConcreteTier(),
            MatchHash: ComputeSquadMatchHash(),
            OptionalMask: ComputeOptionalModMask(),
            DirectorMode: battleDirectorMode,
            Status: status,
            PresenceId: EnsureSavedPresenceId(),
            TheaterPreset: preferences.HostTheaterPreset,
            EnemyMask: enemyMask);
    }

    void SyncSquadPresenceAndLobby(bool forcePresence = false, bool forceLobbyPoll = false, string? statusOverride = null)
    {
        if (disposed || !preferences.ShareSquadPresence)
        {
            if (!preferences.ShareSquadPresence && squadLobby.Count > 0)
                squadLobby = [];
            return;
        }
        if (squadReporter is not { } reporter) return;

        var report = BuildCurrentPresenceReport(statusOverride);
        var sig = $"{report.PresenceId}|{report.Player}|{report.Mode}|{report.MatchHash}|{report.OptionalMask}|{report.DirectorMode}|{report.TheaterPreset}|{report.EnemyMask}|{report.Status}";
        var now = DateTime.UtcNow;
        if (forcePresence || !string.Equals(sig, lastPresenceSignature, StringComparison.Ordinal) ||
            now - lastPresenceSentUtc >= TimeSpan.FromSeconds(60))
        {
            lastPresenceSignature = sig;
            lastPresenceSentUtc = now;
            reporter.ReportPresenceFireAndForget(report, () => preferences.ShareSquadPresence);
        }

        if (forceLobbyPoll || now - lastLobbyPollUtc >= TimeSpan.FromSeconds(15))
        {
            _ = PollSquadLobbyBackgroundAsync(reporter);
        }
    }

    async Task PollSquadLobbyBackgroundAsync(SquadReportClient reporter)
    {
        if (Interlocked.CompareExchange(ref lobbyPollInFlight, 1, 0) != 0) return;
        try
        {
            lastLobbyPollUtc = DateTime.UtcNow;
            var fetched = await reporter.FetchSquadLobbyAsync(lifetime.Token, () => !disposed && preferences.ShareSquadPresence);
            if (disposed || !preferences.ShareSquadPresence) return;
            var mapped = ForgeSquadLobbyHelper.ToUiStates(fetched, preferences.PlayerLabel, preferences.PresenceId)
                .Where(m => !m.IsSelf)
                .ToArray();
            if (!squadLobby.SequenceEqual(mapped))
            {
                squadLobby = mapped;
                if (lastStatus?.Running == true)
                    UpdateDiscordPresence(running: true);
                Notify();
            }
        }
        catch
        {
            // Never surface background lobby poll failures.
        }
        finally
        {
            Interlocked.Exchange(ref lobbyPollInFlight, 0);
        }
    }

    public async Task RefreshSquadLobbyAsync()
    {
        if (disposed || !preferences.ShareSquadPresence)
        {
            squadLobby = [];
            Notify();
            return;
        }
        if (squadReporter is not { } reporter) return;
        var report = BuildCurrentPresenceReport();
        lastPresenceSignature = $"{report.PresenceId}|{report.Player}|{report.Mode}|{report.MatchHash}|{report.OptionalMask}|{report.DirectorMode}|{report.TheaterPreset}|{report.EnemyMask}|{report.Status}";
        lastPresenceSentUtc = DateTime.UtcNow;
        await reporter.SendPresenceAsync(report, lifetime.Token, () => !disposed && preferences.ShareSquadPresence);
        lastLobbyPollUtc = DateTime.UtcNow;
        var fetched = await reporter.FetchSquadLobbyAsync(lifetime.Token, () => !disposed && preferences.ShareSquadPresence);
        if (disposed || !preferences.ShareSquadPresence) return;
        squadLobby = ForgeSquadLobbyHelper.ToUiStates(fetched, preferences.PlayerLabel, preferences.PresenceId)
            .Where(m => !m.IsSelf)
            .ToArray();
        Notify();
    }

    // Session history grows with each launch. Reading every result and the
    // final log tails must not block UI input during startup or after a quit.
    static Task<CrashTriageResult> ReadTriageAsync(string? root, HellForgeStatus? status, string tier, CancellationToken ct) =>
        Task.Run(() => CrashTriage.AnalyzeLastSession(root, status, tier), ct);

    async Task HandleSessionEndedAsync(string installRoot, HellForgeStatus status, CancellationToken ct)
    {
        memoryTracker.TrySample(force: true);
        double? durationSec = sessionStartUtc is { } started
            ? Math.Max(0d, (DateTimeOffset.UtcNow - started).TotalSeconds)
            : null;
        sessionWasActive = false;
        gameProcessObserved = false;
        homeTimer.Interval = TimeSpan.FromSeconds(5);
        taskbarProgress?.Invoke(null);
        sessionStartUtc = null;
        UpdateDiscordPresence(running: false);
        SyncSquadPresenceAndLobby(forcePresence: true, statusOverride: "lobby");

        var currentTier = CurrentConcreteTier();
        var triage = await ReadTriageAsync(installRoot, status, currentTier, ct);
        if (disposed || ct.IsCancellationRequested || installRoot != preferences.InstallRoot || sessionWasActive) return;
        // Give a writer finishing this exact run one short chance to release
        // the result before deciding whether we have a completion to report.
        if (triage.ResultLocked && !string.IsNullOrWhiteSpace(status.RunFolder))
        {
            await Task.Delay(150, ct);
            triage = await ReadTriageAsync(installRoot, status, currentTier, ct);
            if (disposed || ct.IsCancellationRequested || installRoot != preferences.InstallRoot || sessionWasActive) return;
        }
        lastTriage = triage;
        if (triage.ResultLocked)
        {
            pendingEndedSessionId = triage.SessionId;
            pendingEndedDurationSec = durationSec;
            return;
        }
        pendingEndedSessionId = null;
        pendingEndedDurationSec = null;
        CompleteSessionTriage(triage, currentTier, durationSec);
    }

    bool ISessionReportSettings.ShareSessionReports
    {
        get => preferences.ShareSessionReports;
        set
        {
            preferences.ShareSessionReports = value;
            IForgePreferenceFeedback.Save(SavePrefs, PreferenceSaveFailed);
            Notify();
        }
    }

    bool ISessionReportSettings.ShareSquadPresence
    {
        get => preferences.ShareSquadPresence;
        set
        {
            preferences.ShareSquadPresence = value;
            if (!value)
            {
                squadLobby = [];
                lastPresenceSignature = null;
            }
            else
            {
                EnsureSavedPresenceId();
                SyncSquadPresenceAndLobby(forcePresence: true, forceLobbyPoll: true);
            }
            IForgePreferenceFeedback.Save(SavePrefs, PreferenceSaveFailed);
            Notify();
        }
    }

    internal void CompleteSessionTriage(CrashTriageResult triage, string currentTier, double? durationSec)
    {
        if (!SquadReportClient.ShouldReportSessionCompletion(triage))
        {
            toastNotice = triage.Summary;
            return;
        }

        var sessionKey = $"{triage.SessionId ?? "none"}|{triage.CompletedUtc?.ToUnixTimeSeconds() ?? 0}|{triage.ExitCode ?? 0}";
        if (string.Equals(sessionKey, lastProcessedSessionKey, StringComparison.Ordinal))
            return;
        lastProcessedSessionKey = sessionKey;

        var opMetrics = SquadReportClient.ExtractSessionOperationMetrics(preferences.InstallRoot, triage);
        var effectiveDuration = durationSec ?? opMetrics.ObservedSeconds;
        var memPressure = memoryTracker.GetPressureSummary();

        if (triage.Kind == CrashKind.OutOfVram && triage.SuggestStepDown && triage.SuggestedTierId != null)
        {
            preferences.LastStepDownSuggestedTier = triage.SuggestedTierId;
            preferences.PendingStepDownReason = triage.Summary;
            preferences.PendingStepDownIsPacing = false;
            try { SavePrefs(); } catch { }
        }
        else if (effectiveDuration is { } durSec)
        {
            var pacingAdvice = PerformanceTierAdvisor.EvaluateSessionPacing(
                currentTierId: currentTier,
                avgFps: opMetrics.AvgFps,
                low1Fps: opMetrics.Low1Fps,
                peakSystemUsedRatio: memPressure.PeakSystemUsedRatio,
                swapDeltaGb: memPressure.SwapDeltaGb,
                durationSec: durSec,
                exitCode: triage.ExitCode ?? 0,
                hardware: cachedHardware);
            if (pacingAdvice.ShouldSuggestStepDown &&
                pacingAdvice.NextTierId != null &&
                !string.Equals(preferences.SnoozedPacingTier, currentTier, StringComparison.OrdinalIgnoreCase))
            {
                preferences.LastStepDownSuggestedTier = pacingAdvice.NextTierId;
                preferences.PendingStepDownReason = pacingAdvice.Reason;
                preferences.PendingStepDownIsPacing = true;
                try { SavePrefs(); } catch { }
            }
        }

        if (triage.Kind == CrashKind.HarmlessQuit)
        {
            toastNotice = triage.Summary;
        }
        else if (triage.Kind != CrashKind.Clean)
        {
            toastNotice = string.IsNullOrWhiteSpace(triage.RecommendedAction)
                ? triage.Summary
                : $"{triage.Summary} {triage.RecommendedAction}";
        }

        if (!preferences.ShareSessionReports) return;
        var report = new SquadSessionReport(
            Player: preferences.PlayerLabel ?? "Anonymous",
            LauncherVersion: AppInfo.Version,
            ExitCode: triage.ExitCode ?? 0,
            HostLabel: null,
            MatchHash: ComputeSquadMatchHash(),
            Mode: preferences.Mode,
            PerfTier: currentTier,
            Gpu: cachedHardware.GpuName,
            RamGb: cachedHardware.RamGb,
            DurationSec: effectiveDuration,
            AvgFps: opMetrics.AvgFps,
            Low1Fps: opMetrics.Low1Fps,
            StatusSummary: triage.Summary,
            DirectorMode: battleDirectorMode,
            MissionsStarted: opMetrics.MissionsStarted,
            MissionsCompleted: opMetrics.MissionsCompleted,
            SquadSize: opMetrics.SquadSize,
            FlightRecorderTag: opMetrics.FlightRecorderTag);
        squadReporter.ReportSessionCompletedFireAndForget(report, triage, () => preferences.ShareSessionReports);
    }

    internal void ReportLauncherOp(string operation, string outcome, string? errorClass = null, string? summary = null, double? durationSec = null)
    {
        if (!preferences.ShareSessionReports) return;
        var report = new SquadLauncherEventReport(
            Player: preferences.PlayerLabel ?? "Anonymous",
            LauncherVersion: AppInfo.Version,
            Platform: "windows",
            Operation: operation,
            Outcome: outcome,
            ErrorClass: errorClass,
            Summary: summary,
            Mode: preferences.Mode,
            PerfTier: CurrentConcreteTier(),
            MatchHash: ComputeSquadMatchHash(),
            Gpu: cachedHardware.GpuName,
            RamGb: cachedHardware.RamGb,
            DurationSec: durationSec);
        squadReporter.ReportLauncherEventFireAndForget(report, () => preferences.ShareSessionReports);
    }

    public void ReportUnhandledUiException(Exception exception)
    {
        if (uiExceptionGuard.TryPrepare(exception, preferences.ShareSessionReports, out var errClass, out var scrubbed))
            ReportLauncherOp("ui_exception", "failed", errClass, scrubbed);
    }

    // Progress<T> posts asynchronously. Finishing a job must retire both its
    // pending reports and any work already queued on the UI dispatcher.
    long homeProgressVersion, setupProgressVersion;

    long ProgressVersion(bool forSetup) =>
        forSetup ? Volatile.Read(ref setupProgressVersion) : Volatile.Read(ref homeProgressVersion);

    IProgress<T> ScopedProgress<T>(bool forSetup, Action<T> apply)
    {
        var version = ProgressVersion(forSetup);
        return new Progress<T>(value =>
        {
            if (!disposed && version == ProgressVersion(forSetup)) apply(value);
        });
    }

    void SetProgress(OperationProgress? p, bool forSetup = false)
    {
        if (p == null)
        {
            if (forSetup) Interlocked.Increment(ref setupProgressVersion);
            else Interlocked.Increment(ref homeProgressVersion);
        }
        var version = ProgressVersion(forSetup);
        void Apply()
        {
            if (disposed || version != ProgressVersion(forSetup)) return;
            if (forSetup)
            {
                setupProgress = p;
                setupCanCancel = p?.CanCancel == true;
                if (p?.QrRows != null)
                {
                    setupQrRows = p.QrRows;
                    requestAttention?.Invoke();
                }
            }
            else
            {
                activeProgress = p;
            }
            taskbarProgress?.Invoke(p);
            Notify();
        }
        if (Dispatcher.UIThread.CheckAccess()) Apply();
        else Dispatcher.UIThread.Post(Apply);
    }

    void ScheduleSizeEstimate(string? checkingMode = null)
    {
        var isRegular = preferences.IsRegular;
        var installRoot = inSetup ? setupInstallRoot : preferences.InstallRoot;
        var applied = IsSelectionAppliedOnDisk();
        HellForgePack.Selection? selection = null;
        if (!isRegular)
        {
            try { selection = preferences.Selection(); }
            catch { selection = null; }
        }
        var ver = sizePreview.Begin(installRoot, isRegular, selection, applied, checkingMode);
        Task.Run(() =>
        {
            PackSizePreview estimate;
            try
            {
                var cacheRoot = ForgeDiskManager.GetCacheRoot(installRoot);
                var folders = PackSizeEstimator.CollectSearchFolders(installRoot, cacheRoot, GameLocator.AutoDetect());
                estimate = PackSizeEstimator.EstimateMemoized(isRegular, selection, folders, applied, cacheRoot);
            }
            catch
            {
                estimate = new PackSizePreview(isRegular, 0, 0, 0, 0, 0, 0, applied,
                    isRegular ? "No pack download needed" : "Size checked on apply",
                    "Exact download size is verified before any files download.");
            }
            if (!disposed && sizePreview.Complete(ver, estimate)) Notify();
        });
    }

    bool IsSelectionAppliedOnDisk()
    {
        if (lastStatus == null || lastMods == null) return false;
        var ours = lastMods.Mods.Where(m => m.Enabled && HellForgePack.IsStarWarsOverhaulMod(m)).ToArray();
        if (preferences.IsRegular)
            return ours.Length == 0
                && HellForgePreset.ModeCompanionProblem(lastMods, "regular") == null
                && lastStatus.Multiplayer && lastStatus.LocalBackend;
        return preferences.AppliedSelection == preferences.SelectionKey
            && ours.Length == 1
            && ours[0].Id == HellForgePack.PackId(preferences.PackMode)
            && HellForgePreset.ModeCompanionProblem(lastMods, preferences.PackMode) == null
            && lastStatus.Multiplayer && lastStatus.LocalBackend;
    }

    bool NeedsGameplaySetup() =>
        lastMods != null &&
        HellForgePreset.Problem(lastMods, checkOrder: true) != null;
    bool NeedsModeSetup() => !IsSelectionAppliedOnDisk();


    static (string? Block, bool Unreadable) ReadCaptureBlock()
    {
        try { return (HellForgeForm.CaptureBlockCheck(), false); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return (e.ToString(), true); }
    }

    async Task RefreshAsync()
    {
        if (working || refreshing || disposed) return;
        refreshing = true;
        var completed = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        refreshCompletion = completed;
        var root = preferences.InstallRoot;
        try
        {
            if (root == null)
            {
                preferences.InstallRoot = HellForgeClient.Detect();
                root = preferences.InstallRoot;
                if (root != null) SavePrefs();
            }
            installationMissing = root != null && HellForgeForm.InstallationMissing(root);
            if (installationMissing)
            {
                ApplySessionStatus(null); lastMods = null; lastAccount = null;
                lastModsRead = null; lastAccountFingerprint = null;
                syncRequested = false; warbondsPending = false;
                sessionWasActive = false; gameProcessObserved = false;
                homeTimer.Interval = TimeSpan.FromSeconds(5);
                UpdateDiscordPresence(running: false);
                (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
            }
            if (installationMissing || root == null)
            {
                lastError = null;
                ScheduleSizeEstimate();
                SyncSquadPresenceAndLobby();
                return;
            }

            var client = CreateClient(root);
            // Completing a status read may scan the previous game's logs and
            // flush its exit receipt. Keep those operations off the UI thread.
            var refreshToken = lifetime.Token;
            var status = await Task.Run(() => client.StatusAsync(refreshToken), refreshToken);
            if (refreshToken.IsCancellationRequested || disposed) return;
            if (root != preferences.InstallRoot) return;
            var wasPreWindow = lastStatus?.Running == true && !gameProcessObserved;
            ApplySessionStatus(status);
            SyncGameProcessObserved();
            homeTimer.Interval = status.Running && !gameProcessObserved
                ? TimeSpan.FromMilliseconds(1500)
                : TimeSpan.FromSeconds(5);
            if (status.Running && !gameProcessObserved)
                taskbarProgress?.Invoke(new OperationProgress(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false));
            else if (wasPreWindow && activeProgress == null)
                taskbarProgress?.Invoke(null);

            if (status.Running)
            {
                if (!sessionWasActive)
                {
                    sessionWasActive = true;
                    pendingEndedSessionId = null;
                    pendingEndedDurationSec = null;
                    sessionStartUtc ??= DateTimeOffset.UtcNow;
                    memoryTracker.Reset();
                    memoryTracker.TrySample(force: true);
                    UpdateDiscordPresence(running: true);
                    SyncSquadPresenceAndLobby(forcePresence: true, statusOverride: "playing");
                }
                else
                {
                    memoryTracker.TrySample(force: false);
                }
            }
            else if (sessionWasActive)
            {
                await HandleSessionEndedAsync(root, status, refreshToken);
                if (refreshToken.IsCancellationRequested || disposed || root != preferences.InstallRoot || sessionWasActive) return;
            }
            else if (status.HasRun && (lastTriage == null ||
                lastTriage.ResultLocked && HellForgeStatus.RunId(status.RunFolder) is { } run &&
                string.Equals(run.ToString("N"), lastTriage.SessionId, StringComparison.OrdinalIgnoreCase)))
            {
                var currentTier = CurrentConcreteTier();
                var triage = await ReadTriageAsync(root, status, currentTier, refreshToken);
                if (refreshToken.IsCancellationRequested || disposed || root != preferences.InstallRoot || sessionWasActive) return;
                lastTriage = triage;
                if (!triage.ResultLocked && pendingEndedSessionId != null &&
                    string.Equals(pendingEndedSessionId, triage.SessionId, StringComparison.OrdinalIgnoreCase))
                {
                    var endedDuration = pendingEndedDurationSec;
                    pendingEndedSessionId = null;
                    pendingEndedDurationSec = null;
                    CompleteSessionTriage(triage, currentTier, endedDuration);
                }
            }

            if (startupPhase != null && !status.Running)
            {
                startupPhase = "Checking gameplay mods and your HD2 account…";
                Notify();
            }
            var previousRead = lastModsRead;
            var previousMods = lastMods;
            var modsRead = await client.PollModsAsync(
                ReferenceEquals(previousRead?.Value, previousMods) ? previousRead : null, status.Running, refreshToken);
            if (refreshToken.IsCancellationRequested || root != preferences.InstallRoot) return;

            // Recheck the installation and session after the file comparison
            // and before using account results, including transient errors.
            bool ReviewStale() => refreshToken.IsCancellationRequested || disposed || inSetup || working ||
                root != preferences.InstallRoot || lastStatus?.Running != false || Game.IsRunning();
            var canReview = !status.Running && !Game.IsRunning();
            if (canReview)
            {
                var sweep = DateTime.UtcNow - lastPartialSweepUtc > TimeSpan.FromMinutes(10);
                canReview = await client.CheckIdleForReviewAsync(sweep, refreshToken);
                if (canReview && sweep) lastPartialSweepUtc = DateTime.UtcNow;
                if (ReviewStale()) return;
            }
            var (block, blockUnreadable) = ReadCaptureBlock();
            HellForgeAccountState? account = lastAccount;
            if (canReview)
            {
                var accountHelper = CreateAccount(root);
                var owner = accountHelper.TryReviewOwner(HellForgeForm.ReviewUser());
                bool StillCurrent()
                {
                    if (ReviewStale()) return false;
                    if (owner == accountHelper.TryReviewOwner(HellForgeForm.ReviewUser())) return true;
                    lastAccount = null;
                    lastAccountFingerprint = lastAccountOwner = null;
                    warbondsPending = false;
                    throw new InvalidDataException("The active account or inventory changed during review. Refresh to verify the current account.");
                }
                if (owner == null || owner != lastAccountOwner)
                {
                    account = null;
                    lastAccount = null;
                    lastAccountFingerprint = null;
                    warbondsPending = false;
                }
                string? accountKey;
                try { accountKey = owner == null ? null : owner + "\n" + client.AccountFingerprint(); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { accountKey = null; }
                if (account == null || accountKey == null || accountKey != lastAccountFingerprint ||
                    DateTime.UtcNow < lastAccountReadUtc || DateTime.UtcNow - lastAccountReadUtc >= TimeSpan.FromMinutes(5))
                {
                    (var reviewedState, var reviewed, var reviewErr) = await HellForgeForm.ReviewAccountWithErrorAsync(accountHelper, refreshToken);
                    var transient = !reviewed && reviewErr != null &&
                        await Task.Run(() => HellForgeAccount.IsTransientReviewError(reviewErr, root), refreshToken);
                    if (!StillCurrent()) return;
                    if (transient && accountKey != null && owner == lastAccountOwner && lastAccount is { Imported: true })
                    {
                        account = lastAccount;
                        accountReviewFailed = false;
                        lastAccountFingerprint = null;
                        lastAccountReadUtc = DateTime.UtcNow;
                    }
                    else
                    {
                        account = reviewedState;
                        if (reviewed && account.Imported && block == null)
                        {
                            var outcome = await HellForgeForm.TryOpenWarbondsAction(client, lifetime.Token);
                            if (!StillCurrent()) return;
                            warbondsPending = outcome.Status == WarbondStatus.Deferred;
                            if (outcome.Status is WarbondStatus.Opened or WarbondStatus.Failed) toastNotice = outcome.Message;
                        }
                        else if (reviewed && !account.Imported) warbondsPending = false;
                        accountReviewFailed = !reviewed;
                        lastAccountOwner = reviewed ? owner : null;
                        lastAccountFingerprint = reviewed ? accountKey : null;
                        lastAccountReadUtc = DateTime.UtcNow;
                    }
                }
                else if (warbondsPending && account.Imported && block == null && !HellForgeWarbonds.ManagerWindowOpen())
                {
                    var outcome = await WarbondOutcome.ReviewAsync(async ct => await HellForgeForm.OpenWarbondsAction(client, ct), lifetime.Token);
                    if (!StillCurrent()) return;
                    warbondsPending = outcome.Status == WarbondStatus.Deferred;
                    if (!warbondsPending) toastNotice = outcome.Message;
                    if (outcome.Status == WarbondStatus.Opened) lastAccountFingerprint = null;
                }
            }
            if (root != preferences.InstallRoot) return;
            // Publish the list and its stamp together after every other
            // asynchronous check has accepted this refresh.
            if (refreshToken.IsCancellationRequested || !ReferenceEquals(lastModsRead, previousRead) ||
                !ReferenceEquals(lastMods, previousMods)) return;
            lastModsRead = modsRead;
            lastStatus = status; lastMods = modsRead.Value; lastAccount = account;
            captureBlock = block; captureBlockUnreadable = blockUnreadable;
            homeCleanupAction = null;
            lastError = null;
            ScheduleSizeEstimate();
            SyncSquadPresenceAndLobby();
        }
        catch (OperationCanceledException) when (lifetime.IsCancellationRequested) { }
        catch (Exception e)
        {
            if (!disposed && root == preferences.InstallRoot)
            {
                lastMods = null;
                lastModsRead = null;
                lastError = e.Message;
                failureDetail = e.ToString();
            }
        }
        finally
        {
            refreshing = false;
            completed.TrySetResult();
            if (!disposed) Notify();
        }

    }

    ForgeStepDownBannerState? ResolveStepDownBanner()
    {
        if (string.IsNullOrWhiteSpace(preferences.PendingStepDownReason) || preferences.IsRegular)
            return null;
        var current = CurrentConcreteTier();
        if (preferences.PendingStepDownIsPacing &&
            string.Equals(preferences.SnoozedPacingTier, current, StringComparison.OrdinalIgnoreCase))
            return null;
        var suggested = PerformanceTierAdvisor.ResolveStepDown(current, preferences.LastStepDownSuggestedTier);
        if (suggested == null) return null;

        var def = PerformanceTierAdvisor.GetTier(suggested, cachedHardware);
        return new ForgeStepDownBannerState(
            Reason: preferences.PendingStepDownReason!,
            NextTierId: def.Id,
            NextTierDisplayName: def.DisplayName,
            ActionLabel: $"Drop to {def.DisplayName}");
    }

    ForgeSelfInstallBannerState? ResolveSelfInstallBanner()
    {
        if (!selfInstallEligible || selfInstallDismissed) return null;
        return new ForgeSelfInstallBannerState(
            Message: "Running from Downloads — Pin Clonedivers to Start Menu & Desktop?",
            ActionLabel: "Install Shortcuts");
    }

    public ForgeHomeState GetHomeState()
    {
        ForgeUpdateBannerState? banner = null;
        if (launcherRelease != null && !updateDeferred && !working)
        {
            banner = launcherReplaced
                ? new ForgeUpdateBannerState(launcherRelease.Version, $"Clonedivers v{launcherRelease.Version} installed. Restart to switch to the new launcher.", "Restart Now", IsRestartReady: true)
                : updateFailed
                    ? new ForgeUpdateBannerState(launcherRelease.Version, $"Launcher update v{launcherRelease.Version} couldn't finish. Nothing was changed.", "Retry Update", IsFailed: true)
                    : new ForgeUpdateBannerState(launcherRelease.Version, $"Clonedivers v{launcherRelease.Version} is available ({Pack.FormatBytes(launcherRelease.Size)}). Game files and saves stay untouched.", "Update & Restart");
        }

        var (badgeText, badgeTone, headline, detail, ctaLabel, ctaEnabled, ctaTone, secondary) = ResolveHomePresentation();

        return new ForgeHomeState(
            PlatformTag: "HellForge · Windows",
            AppVersion: AppInfo.Version,
            Mode: preferences.Mode,
            EnemySkin: preferences.EnemySkin,
            DeltaSquad: preferences.DeltaSquad,
            Covenant: preferences.Covenant,
            Texture: preferences.Texture,
            AutoPerformanceTier: preferences.AutoPerformanceTier,
            PerformanceTier: preferences.PerformanceTier,
            Hardware: cachedHardware,
            HostChaosIntensity: preferences.HostChaosIntensity,
            HostHeavySeaf: preferences.HostHeavySeaf,
            HostFasterCorpseCleanup: preferences.HostFasterCorpseCleanup,
            SoundEffectsEnabled: preferences.SoundEffectsEnabled,
            SquadMatchHash: ComputeSquadMatchHash(),
            HeaderBadgeText: badgeText,
            HeaderBadgeTone: badgeTone,
            Headline: headline,
            Detail: detail,
            PrimaryActionLabel: ctaLabel,
            PrimaryActionEnabled: ctaEnabled,
            PrimaryActionTone: ctaTone,
            SecondaryActionLabel: secondary,
            ShowLocateMissing: installationMissing,
            IsBusy: working,
            IsSessionRunning: lastStatus?.Running == true,
            ControlsLocked: working || lastStatus?.Running == true,
            HasInstallation: preferences.InstallRoot != null && !installationMissing,
            InstallRoot: preferences.InstallRoot,
            AccountImported: lastAccount?.Imported == true,
            IsModeAppliedOnDisk: IsSelectionAppliedOnDisk(),
            Progress: activeProgress ?? (!working && IsPreWindowLaunching
                ? new OperationProgress(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false)
                : null),
            UpdateBanner: banner,
            SizePreview: cachedSizePreview,
            ToastNotice: toastNotice,
            StepDownBanner: ResolveStepDownBanner(),
            SelfInstallBanner: ResolveSelfInstallBanner(),
            MinimizeToTray: preferences.MinimizeToTray,
            SquidSkin: preferences.SquidSkin,
            HostTheaterPreset: preferences.HostTheaterPreset,
            PlayWithoutAccountSync: CanPlayWithoutSync,
            GalacticWar: lastStatus?.GalacticWar ?? preferences.GalacticWar ?? "hellforge",
            DiagnosticsRevision: diagnostics.Observe(lastAccountOwner, lastAccount?.Captured, lastAccount?.Message,
                lastStatus, lastTriage?.ResultLocked == true ? null : lastTriage?.SessionId,
                failureDetail ?? lastError ?? captureBlock, checkingUpdates, updateMessage),
            BattleDirectorMode: battleDirectorMode,
            LegoArcadeEnabled: legoArcadeEnabled,
            OptionalModMask: ComputeOptionalModMask(),
            SquadLobby: preferences.ShareSquadPresence ? squadLobby : [],
            SquadSharingEnabled: preferences.ShareSquadPresence,
            SelectedSquadHostKey: selectedSquadHostKey,
            TacticalRadioComms: tacticalRadioComms,
            TacticalRadioVolumePct: tacticalRadioVolumePct,
            WalkerHudOpacityPct: walkerHudOpacityPct,
            WalkerStartFirstPerson: walkerStartFirstPerson,
            WalkerToggleVk: walkerToggleVk,
            DedicatedMeleeWeapon: dedicatedMeleeWeapon,
            SquadLoadoutCode: ComputeSquadLoadoutCode());
    }

    (string Badge, ForgeHeroTone BadgeTone, string Headline, string Detail, string Cta, bool Enabled, ForgeHeroTone CtaTone, string? Secondary) ResolveHomePresentation()
    {
        if (working)
        {
            if (string.Equals(activeProgress?.Stage, ForgeTacticalCopy.LaunchingHeadline, StringComparison.Ordinal))
                return ("Launching…", ForgeHeroTone.Running, ForgeTacticalCopy.LaunchingHeadline,
                    ForgeTacticalCopy.LaunchingDetail, ForgeTacticalCopy.LaunchingPrimaryButton, false, ForgeHeroTone.Neutral, null);
            bool canCancel = activeProgress?.CanCancel == true;
            var pct = activeProgress?.Percent is { } p ? $" · {p}%" : "";
            return ("Working" + pct, ForgeHeroTone.Running, activeProgress?.Stage ?? "Working…",
                activeProgress?.SubStep ?? "Keep this launcher open while the current step finishes.",
                canCancel ? "CANCEL" : "WORKING…", canCancel, canCancel ? ForgeHeroTone.Danger : ForgeHeroTone.Neutral, null);
        }
        if (lastStatus?.Running == true)
        {
            if (!SyncGameProcessObserved())
                return ("Launching…", ForgeHeroTone.Running, ForgeTacticalCopy.LaunchingHeadline,
                    ForgeTacticalCopy.LaunchingDetail,
                    ForgeTacticalCopy.LaunchingPrimaryButton, false, ForgeHeroTone.Neutral, ForgeTacticalCopy.CancelLaunchButton);
            return ("Session Active", ForgeHeroTone.Running, ForgeTacticalCopy.RunningHeadline,
                ForgeTacticalCopy.RunningDetail,
                "END SESSION", true, ForgeHeroTone.Running, null);
        }
        if (IsGameProcessRunning())
            return ("Game Running", ForgeHeroTone.Warning, "Helldivers 2 is running",
                "Close Helldivers 2 before changing mods or starting a HellForge session.",
                "CLOSE GAME FIRST", false, ForgeHeroTone.Neutral, null);
        if (startupPhase != null)
            return ("Checking…", ForgeHeroTone.Neutral, "Checking HellForge…", startupPhase,
                "CHECKING…", false, ForgeHeroTone.Neutral, null);
        if (installationMissing)
            return ("Install Missing", ForgeHeroTone.Warning, "HellForge folder not found",
                "Locate your moved HellForge folder, or run Guided Setup to install fresh.",
                "RUN GUIDED SETUP", true, ForgeHeroTone.Action, "Locate Folder…");
        if (preferences.InstallRoot is { } upgRoot && HellForgeSetup.UpgradeProblem(upgRoot) != null)
            return ("Recovery Needed", ForgeHeroTone.Danger, "Restore previous HellForge",
                "An earlier Forge upgrade was interrupted. Restore the previous app before continuing.",
                "RECOVER FORGE UPGRADE", true, ForgeHeroTone.Action, null);
        if (lastStatus is { } old && HellForgeSetup.IsPrevious(old.Version))
            return ($"Forge {HellForgeSetup.PreviousShortLabel(old.Version)} → 0.5", ForgeHeroTone.Warning, "Upgrade HellForge to 0.5.0",
                "Upgrades Forge in place with automatic rollback backup. Your game copy, mods & account stay intact.",
                "UPGRADE HELLFORGE", true, ForgeHeroTone.Action, null);
        if (preferences.InstallRoot == null)
            return ("Setup Needed", ForgeHeroTone.Action, "Let's get you ready",
                "Guided setup installs HellForge, copies build 25480438, syncs your HD2 account, and installs your pack.",
                "START GUIDED SETUP", true, ForgeHeroTone.Action, "Use Existing Forge…");
        if (lastError != null)
            return ("Needs Attention", ForgeHeroTone.Danger, "Couldn't finish that step",
                operationFailure ?? HellForgeForm.FailureSummary(lastError),
                "RETRY", true, ForgeHeroTone.Action, lastError.Contains("HellForge programs are missing", StringComparison.OrdinalIgnoreCase) ? "Locate Folder…" : null);
        if (lastStatus == null)
            return ("Checking…", ForgeHeroTone.Neutral, "Checking HellForge…",
                OperationProgress.Startup,
                "CHECKING…", false, ForgeHeroTone.Neutral, null);
        if (!lastStatus.GameCopyReady || !lastStatus.RunnerReady)
            return ("Finish Setup", ForgeHeroTone.Action, "Finish HellForge setup",
                "Continue guided setup to copy or resume the supported Helldivers 2 build (25480438).",
                "CONTINUE GUIDED SETUP", true, ForgeHeroTone.Action, null);
        if (lastStatus.CompatibilityProblem != null)
            return ("Compatibility", ForgeHeroTone.Warning, "HellForge setup needs attention",
                lastStatus.CompatibilityProblem,
                "CONTINUE GUIDED SETUP", true, ForgeHeroTone.Action, null);
        if (lastStatus.RecoveryProblem is { } rec)
        {
            bool gp = rec.StartsWith("Gameplay", StringComparison.Ordinal);
            return ("Recovery Needed", ForgeHeroTone.Warning, gp ? "Recover gameplay preset" : "Recover previous appearance",
                "Restore the interrupted change cleanly before launching.",
                gp ? "RECOVER GAMEPLAY PRESET" : "RECOVER APPEARANCE", true, ForgeHeroTone.Action, null);
        }
        if (!HellForgeForm.SteamReadyCheck())
            return ("Steam Offline", ForgeHeroTone.Warning, "Sign in to Steam",
                "Open Steam and sign in with the account that owns Helldivers 2 before launching.",
                "OPEN STEAM", true, ForgeHeroTone.Action, null);
        if (captureBlock != null)
        {
            bool cleanup = !captureBlockUnreadable && AccountSyncTracker.CleanupPending(captureBlock);
            // The shell also reads Home state during click dispatch. Keep the rendered
            // choice until the next review publishes a new state.
            if (cleanup) homeCleanupAction ??= HellForgeAccountSync.CleanupAction(
                preferences.InstallRoot is { } root && HellForgeAccountSync.Available(root));
            bool manager = cleanup && homeCleanupAction == SetupSyncAction.ManagerCleanup;
            return ("Sync Pending", ForgeHeroTone.Warning, cleanup ? "Restore normal networking" : "Check account sync",
                captureBlockUnreadable ? "Couldn't read hosts file to verify cleanup. Check Settings → Diagnostics."
                    : manager ? AccountSyncTracker.ManagerCleanup
                    : cleanup ? "Approve administrator access to clean up the interrupted sync." : captureBlock,
                manager ? "OPEN HELLFORGE TO CLEAN UP" : cleanup ? "CLEAN UP SYNC" : "RETRY CHECK", true, ForgeHeroTone.Action, null);
        }
        if (lastMods?.Problems.Length > 0)
            return ("Mod Notice", ForgeHeroTone.Warning, "Review duplicate or custom mods",
                "HellForge flagged mod conflicts. Resolve them in HellForge's Mods page, then retry.",
                "OPEN HELLFORGE MODS", true, ForgeHeroTone.Action, null);

        // #32 True 1-Click UPDATE & LAUNCH when account is already imported (or Play Now, Sync Later is active)!
        bool accountReady = lastAccount?.Imported == true || CanPlayWithoutSync;
        homeImportOnly = lastAccount is { Captured: true, Imported: false };
        bool needsGameplay = NeedsGameplaySetup();
        if (accountReady && (needsGameplay || NeedsModeSetup()))
        {
            var modeName = preferences.IsRegular ? "Regular" : preferences.Mode == "empire" ? "EmpireDivers" : "Clonedivers";
            var headline = needsGameplay
                ? "Update mods & launch"
                : $"Switch to {modeName} & launch";
            var bytes = cachedSizePreview.DownloadBytes;
            var dlHint = bytes > 0
                ? $"Downloads ~{Pack.FormatBytes(bytes)} for {modeName}, applies your loadout, and launches automatically."
                : $"Verifies local files and launches {modeName}.";
            return ("Update & Launch", ForgeHeroTone.Action, headline, dlHint,
                bytes > 0 ? $"SET UP & LAUNCH ({Pack.FormatBytes(bytes)})" : "APPLY & LAUNCH", true, ForgeHeroTone.Action, null);
        }

        if (needsGameplay)
            return ("Mods Required", ForgeHeroTone.Action, "Install required gameplay mods",
                $"Installs the pinned {HellForgeGameplayCatalog.Pinned.Artifacts.Count}-mod gameplay preset, then starts HD2 account sync.",
                "INSTALL MODS & SYNC HD2", true, ForgeHeroTone.Action, null);
        if (NeedsModeSetup())
        {
            var modeName = preferences.IsRegular ? "Regular" : preferences.Mode == "empire" ? "EmpireDivers" : "Clones";
            var size = cachedSizePreview;
            var dlHint = preferences.IsRegular ? "Regular uses the original game visuals."
                : size.TotalFiles == 0 ? size.DetailText
                : size.DownloadBytes > 0 ? $"Requires ~{Pack.FormatBytes(size.DownloadBytes)} verified download."
                : "Local files will be verified before applying.";
            return ("Apply Loadout", ForgeHeroTone.Action, $"Apply {modeName} loadout",
                dlHint + " Then starts HD2 account sync.",
                "APPLY & SYNC HD2", true, ForgeHeroTone.Action, null);
        }
        if (!accountReady)
            return ("Sync Account", ForgeHeroTone.Action,
                homeImportOnly ? "Apply verified HD2 import" : "Sync your HD2 account",
                accountReviewFailed ? HellForgeForm.FailureSummary(lastAccount?.Message ?? "")
                    : "One-time guided sync brings your HD2 inventory into Forge (Forge progress stays local).",
                homeImportOnly ? "FINISH ACCOUNT SYNC" : "SYNC HD2 ACCOUNT", true, ForgeHeroTone.Action, null);

        var playLabel = "LAUNCH " + (preferences.IsRegular ? "REGULAR HELLFORGE" : preferences.Mode == "empire" ? "EMPIREDIVERS" : "CLONEDIVERS");
        var syncLaterSecondary = CanPlayWithoutSync && lastAccount?.Imported != true ? "Sync HD2 Warbonds" : null;

        // #11 Plain-English Crash Triage on Home
        if (lastTriage is { Kind: CrashKind.HarmlessQuit })
        {
            return ("Forge 0.5.0 · Ready", ForgeHeroTone.Ready, "Ready to play",
                CrashTriage.HarmlessQuitMessage, playLabel, true, ForgeHeroTone.Ready, syncLaterSecondary);
        }
        if (lastTriage != null && lastTriage.Kind is not (CrashKind.Clean or CrashKind.NoSession))
        {
            var msg = string.IsNullOrWhiteSpace(lastTriage.RecommendedAction)
                ? lastTriage.Summary
                : $"{lastTriage.Summary} {lastTriage.RecommendedAction}";
            return ("Last Run Notice", ForgeHeroTone.Warning,
                lastTriage.ResultLocked ? "Session result pending" : "Last session ended unexpectedly",
                msg, playLabel, true, ForgeHeroTone.Ready, syncLaterSecondary);
        }
        if (lastStatus.LastStatus is "failed" or "cleanup_failed" || lastStatus.LastFailure != null)
        {
            return ("Last Run Warning", ForgeHeroTone.Warning, "Last session exited unexpectedly",
                lastStatus.LastFailure != null ? HellForgeForm.FailureSummary(lastStatus.LastFailure) : "Review Settings → Diagnostics before launching again.",
                playLabel, true, ForgeHeroTone.Ready, syncLaterSecondary);
        }

        // #21 Crisp, understated faction-aware tactical ready line
        var readyDetail = lastStatus.LastNotice ?? ForgeTacticalCopy.ReadyDetail(preferences.Mode, firstLaunch: !lastStatus.HasRun, hostTheaterPreset: preferences.HostTheaterPreset);
        return ("Forge 0.5.0 · Ready", ForgeHeroTone.Ready, "Ready to play", readyDetail, playLabel, true, ForgeHeroTone.Ready, syncLaterSecondary);
    }

    public Task SelectModeAsync(string mode)
    {
        if (mode == preferences.Mode || working || lastStatus?.Running == true) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            toastNotice = null;
            preferences.Mode = mode;
            SavePrefs();
            TrySyncHostMutatorFile(preferences.InstallRoot);
            ScheduleSizeEstimate(mode);
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e) { toastNotice = "Couldn't save preferences: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
        return Task.CompletedTask;
    }

    public Task UpdateCustomizationAsync(string enemySkin, bool deltaSquad, bool covenant, string texture, string? squidSkin = null)
    {
        if (working || lastStatus?.Running == true) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            preferences.EnemySkin = enemySkin;
            preferences.DeltaSquad = deltaSquad;
            if (squidSkin != null) preferences.SquidSkin = squidSkin;
            else preferences.Covenant = covenant;
            if (!string.Equals(preferences.Texture, texture, StringComparison.OrdinalIgnoreCase))
            {
                preferences.Texture = texture;
                preferences.AutoPerformanceTier = false;
                preferences.PerformanceTier = PerformanceTierAdvisor.TierFromPackTexture(texture);
            }
            SavePrefs();
            ScheduleSizeEstimate();
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e) { toastNotice = "Couldn't save preferences: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetPerformanceTierAsync(string tierId)
    {
        if (working || lastStatus?.Running == true) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            preferences.ApplyPerformanceTier(tierId, cachedHardware);
            preferences.PendingStepDownReason = null;
            preferences.LastStepDownSuggestedTier = null;
            preferences.PendingStepDownIsPacing = false;
            if (!string.Equals(preferences.SnoozedPacingTier, CurrentConcreteTier(), StringComparison.OrdinalIgnoreCase))
                preferences.SnoozedPacingTier = null;
            SavePrefs();
            ScheduleSizeEstimate();
        }
        catch (Exception e) { toastNotice = "Couldn't update performance tier: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
        return Task.CompletedTask;
    }

    public async Task UpdateHostMutatorsAsync(string chaosIntensity, string heavySeaf, bool fasterCorpseCleanup, string? theaterPreset = null)
    {
        if (working || lastStatus?.Running == true) return;
        try
        {
            var prevUltrakill = HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity);
            preferences.HostChaosIntensity = chaosIntensity;
            preferences.HostHeavySeaf = heavySeaf;
            preferences.HostFasterCorpseCleanup = fasterCorpseCleanup;
            if (theaterPreset != null) preferences.HostTheaterPreset = theaterPreset;
            SavePrefs();
            TrySyncHostMutatorFile(preferences.InstallRoot);
            var nowUltrakill = HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity);
            if (prevUltrakill != nowUltrakill && preferences.InstallRoot is { } root && !installationMissing && !IsGameProcessRunning())
            {
                try
                {
                    var client = CreateClient(root);
                    await client.SyncUltrakillCompanionOptionsAsync(nowUltrakill, lifetime.Token);
                    lastModsRead = null;
                }
                catch { }
            }
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e) { toastNotice = "Couldn't update host rules: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
    }

    public Task SetBattleDirectorModeAsync(string directorMode)
    {
        if (working || disposed) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            battleDirectorMode = ForgeDirectorConfig.NormalizeMode(directorMode);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncTacticalRadioOnly(preferences.InstallRoot);
            if (lastStatus?.Running == true)
            {
                UpdateDiscordPresence(running: true);
                toastNotice = $"Battle Director set to {DiscordRpcClient.FormatDirectorLabel(battleDirectorMode)} — active host applies live within 2s.";
            }
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't update Battle Director: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetTacticalRadioCommsAsync(bool enabled)
    {
        if (working || disposed) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            tacticalRadioComms = enabled;
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncTacticalRadioOnly(preferences.InstallRoot);
            if (lastStatus?.Running == true)
                toastNotice = enabled
                    ? "Tactical Star Wars Radio & Holocomm enabled — applies live within 2s."
                    : "Tactical Star Wars Radio & Holocomm muted — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't update Tactical Star Wars Radio: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetTacticalRadioVolumeAsync(int volumePct)
    {
        if (working || disposed) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            tacticalRadioVolumePct = ForgeDirectorConfig.ClampRadioVolumePct(volumePct);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncTacticalRadioOnly(preferences.InstallRoot);
            if (lastStatus?.Running == true)
                toastNotice = $"Transceiver volume set to {tacticalRadioVolumePct}% — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't update transceiver volume: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetWalkerCockpitAsync(bool startFirstPerson, int hudOpacityPct, int toggleVk)
    {
        if (working || disposed) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            walkerStartFirstPerson = startFirstPerson;
            walkerHudOpacityPct = ForgeDirectorConfig.ClampWalkerOpacityPct(hudOpacityPct);
            walkerToggleVk = ForgeDirectorConfig.NormalizeWalkerToggleVk(toggleVk);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncTacticalRadioOnly(preferences.InstallRoot);
            if (lastStatus?.Running == true)
                toastNotice = $"Walker cockpit updated ({(walkerStartFirstPerson ? "1P Canopy" : "3P Default")} · {walkerHudOpacityPct}% visor) — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't update Walker cockpit: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetDedicatedMeleeWeaponAsync(string weaponId)
    {
        if (working || disposed) return Task.CompletedTask;
        try
        {
            operationFailure = null;
            dedicatedMeleeWeapon = ForgeDirectorConfig.NormalizeMeleeWeapon(weaponId);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            if (preferences.InstallRoot is { } root && !installationMissing && Directory.Exists(root))
            {
                ForgeDirectorConfig.WriteMeleeSlotWeapon(root, dedicatedMeleeWeapon);
                TrySyncTacticalRadioOnly(root);
            }
            if (lastStatus?.Running == true)
            {
                var label = ForgeDirectorConfig.MeleeWeapons.FirstOrDefault(w => w.Id == dedicatedMeleeWeapon).Label ?? dedicatedMeleeWeapon;
                toastNotice = $"Default dedicated melee set to {label} — applies on next mission drop or melee hot-reload.";
            }
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't update dedicated melee weapon: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public void PreviewTacticalRadioChime()
    {
        if (disposed) return;
        UiSoundEffects.PlayCommChimePreview(tacticalRadioVolumePct, preferences.Mode == "empire");
    }

    public void NotifySquadCodeCopied(string code)
    {
        if (disposed) return;
        toastNotice = $"Copied squad loadout code ({code}). Share in Discord or Steam chat — zero account or IP data included.";
        Notify();
    }

    public async Task ApplySquadLoadoutCodeAsync(string? rawCode)
    {
        if (working || lastStatus?.Running == true || disposed) return;
        if (!SquadFingerprint.TryDecodeSquadLoadoutCode(rawCode, out var spec))
        {
            toastNotice = "Invalid squad loadout code. Copy a cd29:... code from your squad host.";
            Notify();
            return;
        }

        var syntheticHost = new ForgeSquadMemberState(
            Player: "Squad Code",
            Mode: spec.Mode,
            MatchHash: spec.MatchHash,
            OptionalMask: spec.OptionalMask,
            DirectorMode: spec.DirectorMode,
            LauncherVersion: AppInfo.Version,
            Status: "lobby",
            UpdatedUtc: "",
            IsSelf: false,
            PresenceId: "",
            TheaterPreset: spec.TheaterPreset,
            EnemyMask: spec.LauncherMode == "regular" ? "" : spec.EnemyMaskHex);
        await MatchSquadHostAsync(syntheticHost);
    }

    public async Task SetLegoArcadeAsync(bool enabled)
    {
        if (working || lastStatus?.Running == true || disposed) return;
        try
        {
            operationFailure = null;
            legoArcadeEnabled = enabled;
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncTacticalRadioOnly(preferences.InstallRoot);
            if (preferences.InstallRoot is { } root && !installationMissing && !IsGameProcessRunning() &&
                lastMods is { Mods.Count: > 0 })
            {
                var validatedRoot = HellForgeCommands.ValidateRoot(root);
                var client = CreateClient(validatedRoot);
                var cmds = HellForgeForm.CreateCommands(validatedRoot);
                if (enabled && !lastMods.Mods.Any(ForgeDirectorConfig.IsOptionalLegoArcadeOverlayMod) &&
                    Directory.Exists(validatedRoot) && !SquadReportClient.SuppressDefaultUploadsForTests)
                {
                    var stageDir = Path.Combine(client.CacheRoot, "lego-arcade");
                    await HellForgeGameplayCatalog.StageAsync(stageDir, [HellForgePreset.LegoArcadeArtifact], null, lifetime.Token);
                    var stagedZip = FileSafety.Child(stageDir, HellForgePreset.LegoArcadeArtifact.FileName);
                    var hashJson = await cmds.RunAsync(["mod-hash", "--mod", stagedZip], lifetime.Token);
                    var contentHash = hashJson.TryGetProperty("hash", out var hEl) ? hEl.GetString() ?? "" : "";
                    if (!string.Equals(contentHash, HellForgePreset.LegoArcadeArtifact.ContentHash, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("LEGO Star Wars Arcade archive failed official content-hash verification.");
                    await cmds.RunAsync(["mod-add", "--file", stagedZip], lifetime.Token);
                    lastMods = await client.ModsAsync(lifetime.Token);
                    lastModsRead = null;
                }
                var overlays = lastMods.Mods.Where(m =>
                    (ForgeDirectorConfig.IsOptionalLegoArcadeOverlayMod(m) && m.Enabled != enabled) ||
                    (enabled && !m.Enabled && (m.Id == HellForgePreset.LegoCompactLeafWriter || m.Id == HellForgePreset.EmpireLegoYoda))).ToArray();
                if (overlays.Length > 0)
                {
                    foreach (var mod in overlays)
                        await cmds.RunAsync(["mod-switch", "--id", mod.Id, "--on", enabled ? "yes" : "no"], lifetime.Token);
                    lastMods = await client.ModsAsync(lifetime.Token);
                    lastModsRead = null;
                }
            }
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't toggle LEGO Star Wars Arcade: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
    }

    public Task SelectSquadHostAsync(string? hostKey)
    {
        if (disposed) return Task.CompletedTask;
        selectedSquadHostKey = string.IsNullOrWhiteSpace(hostKey) ? null : hostKey.Trim();
        Notify();
        return Task.CompletedTask;
    }

    public async Task MatchSquadHostAsync(ForgeSquadMemberState hostMember)
    {
        if (hostMember == null || working || lastStatus?.Running == true || disposed) return;
        bool promptPrepareNow = false;
        try
        {
            operationFailure = null;
            if (!string.Equals(hostMember.Player, "Squad Code", StringComparison.Ordinal))
                selectedSquadHostKey = hostMember.SelectionKey;

            Dictionary<string, bool>? desiredBits = null;
            if (!string.IsNullOrWhiteSpace(hostMember.OptionalMask))
            {
                if (!SquadFingerprint.TryDecodeOptionalMask(hostMember.OptionalMask, out desiredBits))
                    throw new InvalidDataException($"Host '{hostMember.Player}' reported an unsupported optional mod mask.");
            }

            var hostMode = (hostMember.Mode ?? "").Trim().ToLowerInvariant();
            if (hostMode == "commandos")
            {
                preferences.Mode = "clonedivers";
                preferences.DeltaSquad = true;
            }
            else if (hostMode == "clonedivers")
            {
                preferences.Mode = "clonedivers";
                preferences.DeltaSquad = false;
            }
            else if (hostMode is "empire" or "regular")
            {
                preferences.Mode = hostMode;
            }

            if (!string.IsNullOrWhiteSpace(hostMember.EnemyMask) && !preferences.IsRegular)
            {
                if (!SquadFingerprint.TryDecodeEnemyMask(hostMember.EnemyMask, out var hostEnemySkin, out var hostSquidSkin))
                    throw new InvalidDataException($"Host '{hostMember.Player}' reported an unsupported enemy faction mask.");
                preferences.EnemySkin = hostEnemySkin;
                preferences.SquidSkin = hostSquidSkin;
            }

            var normalizedTheater = SquadReportClient.NormalizePresenceTheaterPreset(hostMember.TheaterPreset);
            if (!string.IsNullOrEmpty(normalizedTheater))
                preferences.HostTheaterPreset = normalizedTheater;

            if (desiredBits != null && desiredBits.TryGetValue(HellForgePreset.LegoArcadeStudBlaster, out var hostLego))
                legoArcadeEnabled = hostLego;

            battleDirectorMode = ForgeDirectorConfig.NormalizeMode(hostMember.DirectorMode);
            SavePrefs();
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            TrySyncHostMutatorFile(preferences.InstallRoot);

            bool modsSynced = false;
            if (preferences.InstallRoot is { } root && !installationMissing && !IsGameProcessRunning())
            {
                var validatedRoot = HellForgeCommands.ValidateRoot(root);
                var client = CreateClient(validatedRoot);
                var mods = await client.ModsAsync(lifetime.Token);
                var activePackMode = preferences.IsRegular ? "regular" : preferences.PackMode;
                var requiredCompanions = HellForgePreset.RequiredCompanionsForMode(activePackMode);
                var cmds = HellForgeForm.CreateCommands(validatedRoot);
                bool switchedAny = false;

                if (desiredBits != null)
                {
                    foreach (var (modId, hostOn) in desiredBits)
                    {
                        bool targetOn = HellForgePreset.AllModeCompanions.Contains(modId)
                            ? requiredCompanions.Contains(modId)
                            : hostOn;
                        var installed = mods.Mods.FirstOrDefault(m => string.Equals(m.Id, modId, StringComparison.Ordinal));
                        if (installed == null)
                        {
                            if (targetOn && SquadFingerprint.IsCatalogGameplayArtifact(modId))
                                throw new InvalidOperationException($"Required host gameplay mod '{modId}' is not installed. Run Verify & Repair first.");
                            continue;
                        }
                        if (installed.Enabled != targetOn)
                        {
                            await cmds.RunAsync(["mod-switch", "--id", modId, "--on", targetOn ? "yes" : "no"], lifetime.Token);
                            switchedAny = true;
                        }
                    }
                }

                await client.SyncUltrakillCompanionOptionsAsync(
                    HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity),
                    lifetime.Token);

                lastMods = switchedAny ? await client.ModsAsync(lifetime.Token) : mods;
                lastModsRead = null;

                if (desiredBits != null)
                {
                    foreach (var (modId, hostOn) in desiredBits)
                    {
                        if (HellForgePreset.AllModeCompanions.Contains(modId) || !SquadFingerprint.IsCatalogGameplayArtifact(modId))
                            continue;
                        var verified = lastMods.Mods.FirstOrDefault(m => string.Equals(m.Id, modId, StringComparison.Ordinal));
                        if (verified == null || verified.Enabled != hostOn)
                            throw new InvalidOperationException($"HellForge did not confirm optional gameplay mod '{modId}' = {(hostOn ? "enabled" : "disabled")}.");
                    }
                }
                modsSynced = true;
            }

            ScheduleSizeEstimate(preferences.Mode);
            var localHash = ComputeSquadMatchHash();
            var hostHash = (hostMember.MatchHash ?? "").Trim();
            bool packNeedsApply = modsSynced && !preferences.IsRegular &&
                !string.Equals(preferences.SelectionKey, preferences.AppliedSelection, StringComparison.Ordinal);
            var packSuffix = packNeedsApply ? " Appearance pack needs apply before drop." : "";

            if (!modsSynced)
            {
                toastNotice = $"Saved {hostMember.Player}'s mode & Battle Director; finish Forge setup or close Helldivers 2 to sync gameplay mods.";
            }
            else if (hostHash.Length == 0)
            {
                toastNotice = $"Aligned mode, optional mods & Battle Director to {hostMember.Player}; local squad code is {localHash} (host did not report a squad code)." + packSuffix;
            }
            else if (!string.Equals(localHash, hostHash, StringComparison.OrdinalIgnoreCase))
            {
                toastNotice = $"Aligned mode, optional mods & Battle Director to {hostMember.Player}; squad code is {localHash} (host {hostHash}) — verify catalog/mod versions match." + packSuffix;
            }
            else
            {
                toastNotice = $"Matched {hostMember.Player}: {ForgeSquadLobbyHelper.FormatModeDisplay(preferences.Mode)} · {DiscordRpcClient.FormatDirectorLabel(battleDirectorMode)}." + packSuffix;
            }
            promptPrepareNow = packNeedsApply;
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't match squad host: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();

        if (promptPrepareNow && !working && lastStatus?.Running != true && !disposed)
        {
            var prepareNow = await confirmAsync(new ForgeConfirmRequest(
                "Prepare Matched Pack Now?",
                $"Your squad settings match {hostMember.Player}, but the {ForgeSquadLobbyHelper.FormatModeDisplay(preferences.Mode)} appearance pack on disk does not match your new faction or enemy roster yet.\n\nPrepare and verify the matched pack now before dropping?",
                "Prepare Pack Now",
                "Later"));
            if (prepareNow && !working && lastStatus?.Running != true && !disposed)
                await PrepareSelectedModeAsync();
        }
    }

    public async Task SetGalacticWarAsync(string warMode)
    {
        if (working || lastStatus?.Running == true) return;
        if (!HellForgeClient.IsValidWarMode(warMode)) return;
        try
        {
            operationFailure = null;
            preferences.GalacticWar = warMode;
            SavePrefs();
            if (preferences.InstallRoot is { } root && !installationMissing && !IsGameProcessRunning() &&
                lastStatus is { CompatibilityProblem: null, Running: false })
            {
                var client = CreateClient(root);
                await client.SetGalacticWarAsync(warMode, lifetime.Token);
                lastStatus = lastStatus with { GalacticWar = warMode };
            }
        }
        catch (Exception e) { toastNotice = "Couldn't update Galactic War mode: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
    }

    public async Task ApplyCustomizationNowAsync()
    {
        if (working || lastStatus?.Running == true || preferences.InstallRoot == null || installationMissing) return;
        await PrepareSelectedModeAsync();
    }

    public async Task AcceptStepDownAsync()
    {
        var banner = ResolveStepDownBanner();
        if (banner == null || working || lastStatus?.Running == true) return;
        try
        {
            preferences.ApplyPerformanceTier(banner.NextTierId, cachedHardware);
            preferences.PendingStepDownReason = null;
            preferences.LastStepDownSuggestedTier = null;
            preferences.PendingStepDownIsPacing = false;
            preferences.SnoozedPacingTier = null;
            SavePrefs();
            ScheduleSizeEstimate();
            toastNotice = $"Switched to {banner.NextTierDisplayName} performance preset.";
            Notify();
            if (preferences.InstallRoot != null && !installationMissing && !IsSelectionAppliedOnDisk())
                await PrepareSelectedModeAsync();
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't apply performance step-down: " + e.Message;
            Notify();
        }
    }

    public void DismissStepDownBanner()
    {
        if (preferences.PendingStepDownIsPacing)
            preferences.SnoozedPacingTier = CurrentConcreteTier();
        preferences.PendingStepDownReason = null;
        preferences.LastStepDownSuggestedTier = null;
        preferences.PendingStepDownIsPacing = false;
        try { SavePrefs(); } catch { }
        Notify();
    }

    public async Task InstallSelfShortcutsAsync()
    {
        if (Environment.ProcessPath is not { } exe || working) return;
        try
        {
            var res = await Task.Run(() => SelfInstallHelper.InstallToLocalAppDataAndCreateShortcuts(exe));
            selfInstallDismissed = true;
            UiSoundEffects.PlayCompletion();
            toastNotice = res.ShortcutsCreated
                ? "Clonedivers installed to LocalAppData and pinned to Start Menu & Desktop."
                : $"Copied Clonedivers to {res.InstalledExePath}.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't create shortcuts: " + e.Message;
        }
        Notify();
    }

    public void DismissSelfInstallBanner()
    {
        selfInstallDismissed = true;
        Notify();
    }

    public Task<WhatsNewResult> FetchWhatsNewAsync(string? versionOrTag, CancellationToken ct = default) =>
        WhatsNewFetcher.FetchAsync(versionOrTag, ct, isLinux: false);

    public void ToggleSoundEffects()
    {
        preferences.SoundEffectsEnabled = !preferences.SoundEffectsEnabled;
        UiSoundEffects.Enabled = preferences.SoundEffectsEnabled;
        IForgePreferenceFeedback.Save(SavePrefs, PreferenceSaveFailed);
        Notify();
    }

    public void SetDiscordRpcEnabled(bool enabled)
    {
        preferences.DiscordRpcEnabled = enabled;
        discordRpc.Enabled = enabled;
        UpdateDiscordPresence(running: lastStatus?.Running == true);
        IForgePreferenceFeedback.Save(SavePrefs, PreferenceSaveFailed);
        Notify();
    }

    public void SetMinimizeToTray(bool enabled)
    {
        preferences.MinimizeToTray = enabled;
        IForgePreferenceFeedback.Save(SavePrefs, PreferenceSaveFailed);
        Notify();
    }

    public async Task TriggerPrimaryActionAsync()
    {
        if (working)
        {
            if (activeProgress?.CanCancel == true) workCts?.Cancel();
            return;
        }
        if (lastStatus?.Running == true)
        {
            if (SyncGameProcessObserved()) await EndSessionAsync();
            return;
        }
        if (IsGameProcessRunning()) return;
        if (installationMissing || preferences.InstallRoot == null)
        {
            await EnterSetupAsync();
            return;
        }
        if (preferences.InstallRoot is { } upgRoot && HellForgeSetup.UpgradeProblem(upgRoot) != null)
        {
            await RunWorkAsync(async ct =>
            {
                SetProgress(new("Recovering previous HellForge", "Restoring backed-up application files…", IsIndeterminate: true, CanCancel: false));
                await HellForgeSetup.RecoverUpgradeAsync(upgRoot, ct);
                toastNotice = "Your previous HellForge application has been restored.";
            });
            return;
        }
        if (lastStatus is { } old && HellForgeSetup.IsPrevious(old.Version))
        {
            await UpgradeForgeAsync();
            return;
        }
        if (lastStatus is { GameCopyReady: false } or { RunnerReady: false } || lastStatus?.CompatibilityProblem != null)
        {
            await EnterSetupAsync();
            return;
        }
        if (lastError != null) { await RefreshAsync(); return; }
        if (lastStatus?.RecoveryProblem != null) { await PrepareSelectedModeAsync(); return; }
        if (!HellForgeForm.SteamReadyCheck())
        {
            ReportLauncherOp("launch", "blocked", "SteamNotReady", "Steam client is not signed in.");
            try { HellForgeForm.OpenSteamClient(); toastNotice = "Sign in to Steam, then click Launch here."; Notify(); }
            catch (Exception e) { toastNotice = e.Message; Notify(); }
            return;
        }
        if (captureBlock != null || homeCleanupAction != null)
        {
            bool cleaned = false;
            if (homeCleanupAction is not { } action || captureBlockUnreadable || !AccountSyncTracker.CleanupPending(captureBlock))
                await RefreshAsync();
            else await RunWorkAsync(async ct =>
            {
                var (block, unreadable) = ReadCaptureBlock();
                if (unreadable || !AccountSyncTracker.CleanupPending(block)) return;
                SetProgress(new("Restoring networking", "Checking sync cleanup…", IsIndeterminate: true));
                cleaned = await HellForgeAccountSync.CleanupOrOpenManagerAsync(preferences.InstallRoot!, action, ct, CleanupAccountAsync);
                if (cleaned)
                    toastNotice = "Account sync cleanup verified.";
            });
            if (cleaned && lastError == null && !accountReviewFailed && lastAccount is { Captured: true, Imported: false } &&
                lastStatus is { Running: false, GameCopyReady: true, RunnerReady: true, CompatibilityProblem: null, RecoveryProblem: null } &&
                captureBlock == null && !HellForgeWarbonds.ManagerWindowOpen() && !IsGameProcessRunning())
                await EnterSetupAsync(true, importOnly: true);
            return;
        }
        if (lastMods?.Problems.Length > 0)
        {
            ReportLauncherOp("launch", "blocked", "ModProblems", string.Join("; ", lastMods.Problems.Take(2)));
            await OpenManagerAsync();
            return;
        }
        // Preserve the rendered intent through both loadout work and the pending Home refresh.
        bool importOnly = homeImportOnly;
        if (NeedsGameplaySetup() || NeedsModeSetup())
        {
            if (lastAccount?.Imported == true || CanPlayWithoutSync)
                await PrepareAndLaunchAsync(cachedSizePreview.EstimatedDownloadBytes);
            else if (await PrepareSelectedModeAsync() && lastError == null && !accountReviewFailed &&
                lastAccount?.Imported != true && !CanPlayWithoutSync && captureBlock == null &&
                !NeedsGameplaySetup() && lastMods is { Problems.Length: 0 } && !NeedsModeSetup())
                await SyncAccountAsync(importOnly);
            return;
        }
        if (lastAccount?.Imported != true && !CanPlayWithoutSync)
        {
            await SyncAccountAsync(importOnly);
            return;
        }
        await LaunchGameAsync();
    }

    public async Task TriggerSecondaryActionAsync()
    {
        if (working) return;
        if (IsPreWindowLaunching)
        {
            await EndSessionAsync();
            return;
        }
        if (!installationMissing && preferences.InstallRoot != null && CanPlayWithoutSync && lastAccount?.Imported != true)
        {
            await SyncAccountFromSettingsAsync();
            return;
        }
        await LocateInstallAsync();
    }

    async Task RunWorkAsync(Func<CancellationToken, Task> action)
    {
        if (working || disposed) return;
        var pending = refreshCompletion?.Task ?? Task.CompletedTask;
        workCts = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        working = true;
        lastError = failureDetail = operationFailure = toastNotice = null;
        lastAccountFingerprint = null;
        Power.KeepAwake(true);
        SetProgress(new("Working…", "Please wait while this step finishes.", IsIndeterminate: true, CanCancel: false));
        try
        {
            await pending;
            await action(workCts.Token);
        }
        catch (OperationCanceledException)
        {
            toastNotice = "Operation cancelled. Verified files are saved so you can resume.";
        }
        catch (Exception e)
        {
            lastError = e.Message;
            failureDetail = e.ToString();
            operationFailure = HellForgeForm.FailureSummary(e.ToString());
            if (updateDownloading) updateFailed = true;
            toastNotice = operationFailure;
        }
        finally
        {
            Power.KeepAwake(false);
            working = false;
            updateDownloading = false;
            workCts?.Dispose();
            workCts = null;
            SetProgress(null);
            if (!disposed)
            {
                if (lastError == null) await RefreshAsync();
                Notify();
            }
        }
    }

    async Task UpgradeForgeAsync() => await RunWorkAsync(async ct =>
    {
        var started = Stopwatch.GetTimestamp();
        try
        {
            var speed = new SpeedTracker();
            var throttler = new ProgressThrottler(p => SetProgress(p));
            var report = ScopedProgress<ForgeSetupProgress>(forSetup: false, p =>
            {
                var (rate, eta) = p.Total > 0 ? speed.Update(p.Done, p.Total) : (null, null);
                throttler.Report(new(p.Message, null, 0, 0, p.Done, p.Total, rate, eta, IsIndeterminate: p.Total <= 0, CanCancel: p.CanCancel));
            });
            await UpdateForgeAsync(preferences.InstallRoot!, report, ct);
            var client = CreateClient(preferences.InstallRoot!);
            await InstallGameplayWithProgressAsync(client, p => SetProgress(p), ct);
            UiSoundEffects.PlayCompletion();
            requestAttention?.Invoke();
            toastNotice = "HellForge upgraded to 0.5.0 and verified.";
            ReportLauncherOp("forge_upgrade", "ok", summary: toastNotice, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("forge_upgrade", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
    });

    async Task InstallGameplayWithProgressAsync(HellForgeClient client, Action<OperationProgress> report, CancellationToken ct)
    {
        var throttler = new ProgressThrottler(report);
        report(new("Checking required gameplay mods", $"Verifying installed {HellForgeGameplayCatalog.Pinned.Artifacts.Count}-mod preset…", IsIndeterminate: true, CanCancel: true));
        var activeMode = preferences.IsRegular ? "regular" : preferences.PackMode;
        var missing = await client.MissingGameplayAsync(activeMode, ct);
        if (missing.Count > 0)
            await HellForgeGameplayCatalog.StageAsync(client.GameplayCache, missing, null, ct, null, throttler.AsProgress());
        await client.InstallGameplayAsync(client.GameplayCache, null, throttler.AsProgress(), ct, activeMode);
    }

    async Task<bool> PrepareSelectedModeAsync()
    {
        bool prepared = false;
        await RunWorkAsync(async ct =>
        {
            var recoveredOnly = await PrepareSelectedModeCoreAsync(ct);
            ct.ThrowIfCancellationRequested();
            UiSoundEffects.PlayCompletion();
            requestAttention?.Invoke();
            prepared = !recoveredOnly;
        });
        return prepared;
    }

    async Task PrepareAndLaunchAsync(long? previewBytes) => await RunWorkAsync(async ct =>
    {
        bool recoveredOnly = await PrepareSelectedModeCoreAsync(ct, previewBytes);
        if (recoveredOnly)
        {
            UiSoundEffects.PlayCompletion();
            return;
        }
        await LaunchGameCoreAsync(ct);
    });

    internal static bool ConfirmDownload(long? previewBytes, long actualBytes) =>
        actualBytes > 0 && (previewBytes == null || actualBytes > previewBytes && actualBytes >= 1L << 30);

    /// <summary>Returns true when this run only recovered an interrupted transaction (so caller stops before launching).</summary>
    async Task<bool> PrepareSelectedModeCoreAsync(CancellationToken ct, long? previewBytes = null, bool forSetup = false)
    {
        var started = Stopwatch.GetTimestamp();
        try
        {
            var root = (forSetup ? setupInstallRoot : preferences.InstallRoot)!;
            var client = CreateClient(root);
            void Report(OperationProgress p) => SetProgress(p, forSetup);
            if (client.InterruptedGameplayProblem() != null)
            {
                Report(new("Recovering gameplay preset", "Restoring previous gameplay mods…", IsIndeterminate: true, CanCancel: false));
                await client.RecoverGameplayAsync(ct);
                toastNotice = "Previous gameplay preset restored.";
                if (!forSetup) ReportLauncherOp("pack_apply", "recovered", summary: toastNotice, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
                return true;
            }
            if ((await client.StatusAsync(ct)).RecoveryProblem != null)
            {
                Report(new("Recovering previous appearance", "Restoring backed-up Star Wars pack…", IsIndeterminate: true, CanCancel: false));
                await Task.Run(() => client.RecoverInterruptedPackAsync(ct), ct);
                preferences.AppliedSelection = null; SavePrefs();
                toastNotice = "Previous appearance restored.";
                if (!forSetup) ReportLauncherOp("pack_apply", "recovered", summary: toastNotice, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
                return true;
            }

            await InstallGameplayWithProgressAsync(client, Report, ct);
            TrySyncHostMutatorFile(root);
            await client.SyncUltrakillCompanionOptionsAsync(HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity), ct);

            await ApplyAppearanceAsync(client, forSetup, previewBytes, ct);
            toastNotice = preferences.IsRegular ? "Regular HellForge is ready to play." : "Star Wars loadout installed and verified.";
            if (!forSetup) ReportLauncherOp("pack_apply", "ok", summary: toastNotice, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
            return false;
        }
        catch (Exception e) when (!forSetup && e is not OperationCanceledException)
        {
            ReportLauncherOp("pack_apply", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
    }

    async Task ApplyAppearanceAsync(HellForgeClient client, bool forSetup, long? previewBytes, CancellationToken ct)
    {
        var throttler = new ProgressThrottler(p => SetProgress(p, forSetup));
        if (preferences.IsRegular)
        {
            SetProgress(new("Applying Regular mode", "Disabling Star Wars packs while keeping gameplay mods…", IsIndeterminate: true), forSetup);
            await client.PrepareRegularAsync(ct);
            preferences.AppliedSelection = preferences.SelectionKey; SavePrefs();
            return;
        }
        var selection = preferences.Selection();
        SetProgress(new("Checking installed pack", "Verifying your selected loadout…", IsIndeterminate: true, CanCancel: true), forSetup);
        var bytes = new SyncProgress<(long Done, long Total)>(p =>
            throttler.Report(new("Checking installed pack", null, 0, 0, p.Done, p.Total, CanCancel: true)));
        if (await Task.Run(() => client.ActivateInstalledPackAsync(selection, ct, bytes), ct))
        {
            preferences.AppliedSelection = preferences.SelectionKey; SavePrefs();
            return;
        }
        HellForgePack.Plan? freshPlan = null;
        var prepared = await client.FindPreparedAsync(preferences.PreparedPack, selection,
            throttler.AsProgress(), ct);
        if (prepared == null)
        {
            var sources = CollectLocalSources(client);
            var output = Path.Combine(client.CacheRoot, "exports", preferences.PackMode + "-" + Guid.NewGuid().ToString("N"));
            var plan = await Task.Run(() => HellForgePack.PlanAsync(selection, output, sources, null, ct, throttler.AsProgress()), ct);
            var dlBytes = plan.Missing.Sum(f => f.Size);
            if (forSetup)
            {
                setupPendingPlan = plan;
                Notify();
            }
            if (ConfirmDownload(previewBytes, dlBytes))
            {
                requestAttention?.Invoke();
                var ok = await confirmAsync(new ForgeConfirmRequest(
                    "Download Star Wars Pack?",
                    $"Download {Pack.FormatBytes(dlBytes)} ({plan.Missing.Count} files) of verified Star Wars assets?\n\n{plan.Local.Count} local files will be reused. Downloads pause and resume safely.",
                    $"Download ({Pack.FormatBytes(dlBytes)})",
                    "Cancel"));
                if (!ok) throw new OperationCanceledException();
            }
            await client.EnsureExportAndInstallCapacityAsync(plan, ct);
            await Task.Run(() => HellForgePack.ExportAsync(plan, true, null, ct, null, throttler.AsProgress()), ct);
            freshPlan = plan;
            prepared = output;
        }
        preferences.PreparedPack = prepared; SavePrefs();
        try
        {
            await Task.Run(() => client.InstallPackAsync(prepared, selection, throttler.AsProgress(), ct), ct);
        }
        catch (Exception ex)
        {
            if (freshPlan != null)
            {
                HellForgePack.ReclaimFailedInstallExport(freshPlan, ex);
                if (!Directory.Exists(prepared)) { preferences.PreparedPack = null; SavePrefs(); }
            }
            throw;
        }
        preferences.AppliedSelection = preferences.SelectionKey; SavePrefs();
    }

    async Task LaunchGameAsync() => await RunWorkAsync(LaunchGameCoreAsync);

    async Task LaunchGameCoreAsync(CancellationToken ct)
    {
        var startedTime = Stopwatch.GetTimestamp();
        try
        {
            var client = CreateClient(preferences.InstallRoot!);
            TrySyncHostMutatorFile(preferences.InstallRoot);
            await client.SyncUltrakillCompanionOptionsAsync(HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity), ct);

            var (profile, starter) = lastAccount?.Imported != true && CanPlayWithoutSync
                ? await client.EnsureStarterOrImportedAccountAsync(ct)
                : (await HellForgeForm.EnsureAccountAction(client, ct), false);
            if (!starter && warbondsPending)
            {
                SetProgress(new("Unlocking owned Warbonds", null, IsIndeterminate: true, CanCancel: false));
                await HellForgeForm.OpenWarbondsAction(client, ct);
                warbondsPending = false;
            }
            else if (lastAccount?.Imported == true)
            {
                await HellForgeForm.TryOpenWarbondsAction(client, ct);
            }

            SetProgress(new("Verifying account & loadout", "Checking verified pack integrity…", IsIndeterminate: true, CanCancel: true));
            if (preferences.GalacticWar is { } war && HellForgeClient.IsValidWarMode(war) &&
                !string.Equals(lastStatus?.GalacticWar, war, StringComparison.Ordinal))
            {
                await client.SetGalacticWarAsync(war, ct);
            }
            System.Text.Json.JsonElement started;
            if (preferences.IsRegular)
            {
                SetProgress(new(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false));
                started = await Task.Run(() => client.PlayRegularAsync(ct, profile, starter), ct);
            }
            else
            {
                var speed = new SpeedTracker();
                var throttler = new ProgressThrottler(p => SetProgress(p));
                var bytes = new SyncProgress<(long Done, long Total)>(p =>
                {
                    var (rate, eta) = speed.Update(p.Done, p.Total);
                    throttler.Report(new("Verifying Star Wars files", "Fast layout verification before launch", 0, 0, p.Done, p.Total, rate, eta, CanCancel: true));
                });
                var statusReport = new SyncProgress<string>(msg =>
                {
                    if (msg.StartsWith("Starting HellForge", StringComparison.OrdinalIgnoreCase))
                        SetProgress(new(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false));
                    else
                        SetProgress(new(msg, null, IsIndeterminate: true, CanCancel: false));
                });
                started = await Task.Run(() => client.PlayAsync(preferences.Selection(), ct, profile, statusReport, bytes, starter: starter), ct);
            }

            var launchedNow = IsGameProcessRunning();
            ApplySessionStatus(lastStatus != null ? lastStatus with { Running = true, GameLaunched = launchedNow ? true : null,
                RunFolder = HellForgeClient.StartedRun(started) } : null, launchAccepted: true);
            gameProcessObserved = launchedNow;
            homeTimer.Interval = launchedNow ? TimeSpan.FromSeconds(5) : TimeSpan.FromMilliseconds(1500);
            sessionWasActive = true;
            sessionStartUtc = DateTimeOffset.UtcNow;
            UpdateDiscordPresence(running: true);
            SyncSquadPresenceAndLobby(forcePresence: true, statusOverride: "playing");
            toastNotice = null;
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("launch", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(startedTime).TotalSeconds);
            throw;
        }
    }

    // Capture the displayed session before waiting for an in-flight refresh.
    Task EndSessionAsync() => EndSessionAsync(lastStatus?.RunFolder);
    Task EndSessionAsync(string? displayedRun) => RunWorkAsync(async ct =>
    {
        var root = preferences.InstallRoot!;
        bool cancellingLaunch = lastStatus?.Running == true && !gameProcessObserved;
        SetProgress(new(cancellingLaunch ? "Cancelling launch…" : "Ending HellForge session",
            cancellingLaunch ? "Stopping staging and completing sandbox cleanup…" : "Closing game and completing sandbox cleanup…",
            IsIndeterminate: true, CanCancel: false));
        var client = CreateClient(root);
        var afterStatus = await client.EndSessionAndReadAsync(displayedRun, ct);
        if (disposed || ct.IsCancellationRequested || root != preferences.InstallRoot) return;
        await HandleSessionEndedAsync(root, afterStatus, ct);
        if (disposed || ct.IsCancellationRequested || root != preferences.InstallRoot) return;
        if (lastTriage is { Kind: CrashKind.Clean })
            toastNotice = cancellingLaunch
                ? "Launch cancelled and HellForge cleanup is complete."
                : "Session ended and HellForge cleanup is complete.";
    });

    public async Task CleanCacheAsync()
    {
        if (working || preferences.InstallRoot == null || installationMissing || lastStatus?.Running == true)
            return;
        await RunWorkAsync(async ct =>
        {
            var root = preferences.InstallRoot;
            if (string.IsNullOrWhiteSpace(root) || installationMissing || lastStatus?.Running == true)
                return;
            SetProgress(new("Cleaning Forge cache", "Reclaiming disk space from stale cache and completed backups…", IsIndeterminate: true, CanCancel: false));
            try
            {
                var freed = await ForgeDiskManager.CleanSafeFilesAsync(root, ct);
                var msg = freed > 0
                    ? $"Reclaimed {Pack.FormatBytes(freed)} of stale cache and completed backups."
                    : "Cache is already clean — nothing needed removal.";
                updateMessage = msg;
                toastNotice = msg;
                ScheduleSizeEstimate();
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                updateMessage = "Cache cleanup failed: " + e.Message;
                toastNotice = updateMessage;
                ReportLauncherOp("cache_clean", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                throw;
            }
        });
    }

    public async Task VerifyAndRepairAsync()
    {
        if (working || preferences.InstallRoot == null || installationMissing || lastStatus?.Running == true)
            return;
        await RunWorkAsync(async ct =>
        {
            var started = Stopwatch.GetTimestamp();
            try
            {
                var throttler = new ProgressThrottler(p => SetProgress(p));
                var report = await ForgeVerifier.VerifyAndRepairAsync(preferences.InstallRoot!, preferences, throttler.AsProgress(), ct);
                SavePrefs();
                UiSoundEffects.PlayCompletion();
                requestAttention?.Invoke();
                toastNotice = report.Summary;
                updateMessage = report.Summary;
                if (!report.Healthy)
                {
                    lastError = report.Summary;
                    operationFailure = report.Summary;
                    ReportLauncherOp("verify_repair", "failed", "VerifyUnhealthy", report.Summary, Stopwatch.GetElapsedTime(started).TotalSeconds);
                }
                else
                {
                    ReportLauncherOp("verify_repair", "ok", summary: report.Summary, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
                }
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("verify_repair", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
                throw;
            }
        });
    }

    internal static async Task RequireUpdateIdleCoreAsync(
        string? installRoot,
        Func<bool> gameRunning,
        Func<string?> captureBlockCheck,
        Func<string, bool> installMissing,
        Func<string, bool> programsMissing,
        Func<string, CancellationToken, Task<bool>> sessionRunningAsync,
        CancellationToken ct)
    {
        if (gameRunning() || captureBlockCheck() != null)
            throw new InvalidOperationException("Finish the game or account sync before replacing the launcher.");
        if (installRoot != null && !installMissing(installRoot) && !programsMissing(installRoot) && await sessionRunningAsync(installRoot, ct))
            throw new InvalidOperationException("End the Forge session before replacing the launcher.");
    }

    Task RequireUpdateIdleAsync(CancellationToken ct) => RequireUpdateIdleCoreAsync(
        preferences.InstallRoot,
        Game.IsRunning,
        HellForgeForm.CaptureBlockCheck,
        HellForgeForm.InstallationMissing,
        HellForgeForm.ProgramsMissing,
        async (root, token) => (await CreateClient(root).StatusAsync(token)).Running,
        ct);

    public async Task TriggerUpdateBannerActionAsync()
    {
        if (launcherRelease == null || working) return;
        await RunWorkAsync(async ct =>
        {
            var started = Stopwatch.GetTimestamp();
            try
            {
                var app = launcherRelease;
                if (!ForgeLauncherUpdate.IsOffer(app, AppInfo.Version))
                    throw new InvalidDataException("A verified Forge update is required.");
                await RequireUpdateIdleAsync(ct);
                if (launcherReplaced) { RestartUpdatedLauncher(app!); return; }

                var ok = await confirmAsync(new ForgeConfirmRequest(
                    $"Update Clonedivers to v{app!.Version}?",
                    $"Downloads {Pack.FormatBytes(app.Size)} and restarts the launcher. Your game copy, mods, and account data stay untouched.",
                    "Update & Restart",
                    "Not Now"));
                if (!ok) return;

                updateDownloading = true; updateFailed = false;
                var exe = Environment.ProcessPath ?? throw new IOException("Could not locate launcher executable.");
                var paths = SelfUpdate.Paths(exe);
                SelfUpdate.ProbeWritable(paths.update);
                var speed = new SpeedTracker();
                var throttler = new ProgressThrottler(p => SetProgress(p));
                var progress = new SyncProgress<(long done, long total)>(p =>
                {
                    var (rate, eta) = speed.Update(p.done, p.total);
                    throttler.Report(new($"Downloading Clonedivers v{app.Version}", null, 0, 0, p.done, p.total, rate, eta, CanCancel: true));
                });
                await Pack.DownloadAsync(new PackFile { Url = app.Url, Size = app.Size, Sha256 = app.Sha256 }, paths.update, progress, ct);
                if (new FileInfo(paths.update).Length != app.Size || !string.Equals(await Pack.Sha256Async(paths.update, ct), app.Sha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Launcher update failed SHA-256 verification; nothing was replaced.");
                SetProgress(new("Installing launcher update", "Swapping verified executable and restarting…", IsIndeterminate: true, CanCancel: false));
                await RequireUpdateIdleAsync(ct);
                ForgeLauncherUpdate.PreservePrevious(exe);
                ct.ThrowIfCancellationRequested();
                await Task.Run(() => SelfUpdate.Swap(paths.exe, paths.update, paths.old, TimeSpan.FromSeconds(30)), ct);
                launcherReplaced = true;
                RestartUpdatedLauncher(app);
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("self_update", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
                throw;
            }
        });
    }

    internal void PrepareForUpdatedLauncherExit()
    {
        try { ForgeShellWindow.DisposeApplicationTrayIcons(); } catch { }
        try { discordRpc.Dispose(); } catch { }
    }

    void RestartUpdatedLauncher(AppRelease app)
    {
        var exe = Environment.ProcessPath ?? throw new IOException("Could not locate launcher executable.");
        StartVerifiedUpdate(exe, app, Process.Start, () =>
        {
            PrepareForUpdatedLauncherExit();
            Program.ReleaseSingleInstance();
        });
        Environment.Exit(0);
    }

    internal static void StartVerifiedUpdate(string exe, AppRelease app, Func<ProcessStartInfo, Process?> start, Action release)
    {
        if (!ForgeLauncherUpdate.IsOffer(app, AppInfo.Version) || !Path.IsPathFullyQualified(exe) ||
            !string.Equals(Path.GetExtension(exe), ".exe", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("A verified Forge executable is required.");
        FileSafety.RejectLink(exe);
        // Deny writes and replacement through CreateProcess, including on Restart Now retries.
        using var image = File.Open(exe, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (image.Length != app.Size || !string.Equals(Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(image)),
                app.Sha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The installed launcher no longer matches the verified update.");
        var info = new ProcessStartInfo(exe) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(exe)! };
        info.ArgumentList.Add("--updated");
        info.ArgumentList.Add(app.Version);
        using var child = start(info) ?? throw new IOException("Could not start the updated launcher.");
        release();
    }

    public void DismissUpdateBanner() { updateDeferred = true; updateFailed = false; Notify(); }

    public void OpenSteamLibrary()
    {
        try { Process.Start(new ProcessStartInfo("steam://nav/games/details/553850") { UseShellExecute = true }); }
        catch (Exception e) { toastNotice = HellForgeForm.FailureSummary(e.ToString()); Notify(); }
    }

    // ── Embedded 4-Stage Guided Setup ────────────────────────────────────────

    public Task EnterSetupAsync() => EnterSetupAsync(false);

    // A path alone cannot distinguish a return to the same installation.
    void AdvanceSetup()
    {
        setupGeneration++;
        displayedSyncAction = SetupSyncAction.Check;
        homeCleanupAction = null;
        setupPicking = setupPollAgain = setupReviewPending = false;
    }

    bool OwnsSetup(long generation, string? root) =>
        !disposed && inSetup && generation == setupGeneration && setupInstallRoot == root;

    bool CurrentSetup(long generation, string? root) =>
        !setupBusy && OwnsSetup(generation, root);

    void ClearSetupTarget()
    {
        setupStep = 1;
        setupInstallRoot = setupTargetError = setupReviewError = null;
        setupCapacity = setupCacheOnly = null;
        ApplySessionStatus(null);
        accountReviewFailed = false;
        setupGameReady = setupPackReady = syncRequested = retryImport = false;
        setupPendingPlan = null;
        setupDetail = null;
        setupQrRows = null;
        lastAccount = null;
        lastAccountOwner = lastAccountFingerprint = null;
        warbondsPending = false;
    }

    void SelectSetupTarget(string folder, string? drive, bool? existing = null)
    {
        ClearSetupTarget();
        setupFolder = folder;
        setupSelectedDrive = drive;
        setupReviewPending = ValidateDisplayedTarget(existing ?? File.Exists(Path.Combine(folder, "hellforge-install.json")));
    }

    bool ValidateDisplayedTarget(bool? existing = null)
    {
        if (setupTargetError != null) return false;
        try
        {
            if (existing ?? setupInstallRoot != null)
            {
                var root = HellForgeCommands.ValidateRoot(setupFolder, refresh: true);
                if (setupInstallRoot != null && !string.Equals(root, Path.TrimEndingDirectorySeparator(setupInstallRoot), StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("The Forge folder changed. Select the installation again.");
                setupInstallRoot = setupFolder = root;
            }
            else HellForgeSetup.RequireNewTarget(setupFolder);
            return true;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException or System.Security.SecurityException)
        {
            ClearSetupTarget();
            setupTargetError = e.Message;
            return false;
        }
    }

    void UseSetupInstallation(string root)
    {
        if (!string.Equals(root, preferences.InstallRoot, StringComparison.OrdinalIgnoreCase))
        {
            var reviewed = lastStatus;
            ApplySessionStatus(null);
            if (string.Equals(reviewed?.Root, root, StringComparison.OrdinalIgnoreCase)) ApplySessionStatus(reviewed);
            lastMods = null;
            lastModsRead = null;
        }
        preferences.InstallRoot = root;
        installationMissing = false;
        SavePrefs();
        ScheduleSizeEstimate();
    }

    async Task EnterSetupAsync(bool accountOnly, bool importOnly = false)
    {
        if (working || setupBusy || disposed) return;
        toastNotice = null;
        AdvanceSetup();
        syncOnly = accountOnly;
        setupDrives = syncOnly ? [] : ReadSetupDrives();
        setupTargetError = setupReviewError = null;
        setupCapacity = setupCacheOnly = null;
        var separate = lastStatus?.CompatibilityProblem != null && !HellForgeSetup.MatchesPreviousRuntime(lastStatus) &&
            (!HellForgeSetup.SupportsVersion(lastStatus.Version) || lastStatus.Engine != HellForgeRelease.Engine || lastStatus.ModSdk != HellForgeRelease.Sdk);
        setupInstallRoot = installationMissing || separate ? null : preferences.InstallRoot;
        bool choosing;
        if (setupInstallRoot != null)
        {
            setupFolder = setupInstallRoot;
            setupSelectedDrive = Path.GetPathRoot(setupInstallRoot);
            choosing = !ValidateDisplayedTarget();
            if (choosing && syncOnly)
            {
                syncOnly = false;
                toastNotice = setupTargetError;
                Notify();
                return;
            }
            setupReviewPending = !choosing && !string.Equals(lastStatus?.Root, setupInstallRoot, StringComparison.OrdinalIgnoreCase);
        }
        else
        {
            choosing = true;
            var rec = setupDrives.FirstOrDefault(d => d.IsRecommended) ?? setupDrives.FirstOrDefault();
            SelectSetupTarget(rec?.SuggestedInstallPath ?? HellForgeSetup.SeparateDefaultRoot(), rec?.Root, separate ? false : null);
        }
        setupPendingPlan = null;
        setupQrRows = null;
        setupDetail = null;
        setupPackReady = false;
        setupGameReady = setupInstallRoot != null &&
            lastStatus is { GameCopyReady: true, RunnerReady: true, Running: false, CompatibilityProblem: null } &&
            string.Equals(lastStatus.Root, setupInstallRoot, StringComparison.OrdinalIgnoreCase);
        (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
        bool setupAccountReady = captureBlock == null && (lastAccount?.Imported == true || CanPlayWithoutSync);
        setupStep = syncOnly ? 3 : (choosing ? 1 : !setupGameReady ? 2 : !setupAccountReady ? 3 : 4);
        inSetup = true;
        ScheduleSizeEstimate();
        SetupVisibilityChanged?.Invoke(true);
        setupTimer.Start();
        if (syncOnly) await RunSetupStep3ActionAsync(importOnly ? SetupSyncAction.Import : SetupSyncAction.DirectSync, importOnly);
        else await RequestSetupPollAsync();
        Notify();
    }

    public void ExitSetup()
    {
        if (setupBusy) return;
        AdvanceSetup();
        syncRequested = false;
        inSetup = syncOnly = retryImport = false;
        setupTimer.Stop();
        SetupVisibilityChanged?.Invoke(false);
        _ = RefreshAsync();
    }

    public void ReturnToSetupDriveSelection()
    {
        if (!inSetup || syncOnly || disposed || setupBusy || setupPicking || setupGameReady || setupStep != 2) return;
        AdvanceSetup();
        var live = ReadSetupDrives();
        if (live.Count > 0 && (setupDrives.Count == 0 || setupDrives.All(d => live.Any(l => string.Equals(l.Root, d.Root, StringComparison.OrdinalIgnoreCase)))))
            setupDrives = live;
        setupStep = 1;
        setupQrRows = null;
        setupDetail = null;
        setupReviewPending = setupCapacity == null;
        Notify();
        if (setupReviewPending) _ = RequestSetupPollAsync();
    }

    public void SelectSetupDrive(string driveRoot)
    {
        if (!inSetup || disposed || setupBusy) return;
        var match = setupDrives.FirstOrDefault(d => string.Equals(d.Root, driveRoot, StringComparison.OrdinalIgnoreCase));
        if (match == null) return;
        AdvanceSetup();
        SelectSetupTarget(match.SuggestedInstallPath, match.Root);
        Notify();
        if (setupTargetError == null) _ = RequestSetupPollAsync();
    }

    public async Task BrowseSetupFolderAsync(bool existing)
    {
        if (!inSetup || disposed || setupBusy) return;
        AdvanceSetup();
        var generation = setupGeneration;
        var root = setupInstallRoot;
        setupPicking = true;
        try
        {
            var picked = await pickFolderAsync(existing ? "Choose your existing HellForge folder" : "Choose a drive or parent folder for HellForge");
            if (!CurrentSetup(generation, root) || string.IsNullOrWhiteSpace(picked)) return;
            var validated = existing ? HellForgeCommands.ValidateRoot(picked, refresh: true) : HellForgeSetup.RequireNewTarget(Path.Combine(picked, "HellForge"));
            ClearSetupTarget();
            setupFolder = validated;
            setupSelectedDrive = Path.GetPathRoot(validated);
            setupInstallRoot = existing ? validated : null;
            if (existing) UseSetupInstallation(validated);
        }
        catch (OperationCanceledException) { }
        catch (Exception e) { if (generation == setupGeneration && !disposed) setupDetail = e.Message; }
        finally
        {
            if (generation == setupGeneration && !disposed)
            {
                setupPicking = false;
                setupReviewPending = setupTargetError == null;
                Notify();
                await RequestSetupPollAsync();
            }
        }
    }

    public Task SetSetupTextureAsync(string texture)
    {
        if (setupBusy || setupPackReady || preferences.Texture == texture) return Task.CompletedTask;
        preferences.Texture = texture;
        preferences.AutoPerformanceTier = false;
        preferences.PerformanceTier = PerformanceTierAdvisor.TierFromPackTexture(texture);
        SavePrefs();
        setupPendingPlan = null;
        setupDetail = null;
        Notify();
        ScheduleSizeEstimate();
        return Task.CompletedTask;
    }

    public void CancelSetupWork()
    {
        if (setupBusy && setupCanCancel) workCts?.Cancel();
    }

    public async Task OpenOfficialSetupFallbackAsync()
    {
        if (setupInstallRoot == null) return;
        try { HellForgeForm.OpenManager(setupInstallRoot); }
        catch (Exception e) { setupDetail = e.Message; Notify(); }
        await Task.CompletedTask;
    }

    string? SetupAccountBlock(bool gameRunning)
    {
        if (captureBlock != null || syncPhase != null) return null;
        if (gameRunning || lastStatus?.Running == true) return "Close Helldivers 2 before continuing account setup.";
        if (setupReviewError != null) return setupReviewError;
        if (lastStatus == null || !string.Equals(lastStatus.Root, setupInstallRoot, StringComparison.OrdinalIgnoreCase))
            return "Check the selected Forge installation before continuing account setup.";
        if (!lastStatus.RunnerReady) return "Repair the Forge session runner before continuing account setup.";
        if (!lastStatus.GameCopyReady) return "Finish the Forge game copy before continuing account setup.";
        return lastStatus.RecoveryProblem ?? lastStatus.CompatibilityProblem ??
            (accountReviewFailed && !retryImport ? lastAccount?.Message : null);
    }

    (long? Free, string Summary, string? Error) SetupSpace()
    {
        var drive = setupSelectedDrive ?? Path.GetPathRoot(setupFolder) ?? "Drive";
        var free = syncOnly ? null : HellForgeSetup.AvailableDriveBytes(setupFolder);
        if (setupCacheOnly?.Check(drive, free) is { Error: not null } cache)
            return (free, cache.Summary, cache.Error);
        var (summary, error) = setupCapacity?.Check(drive, free) ??
            (setupTargetError == null ? $"Checking space on {drive}…" : "Choose a valid folder", null);
        return (free, summary, error);
    }

    public ForgeSetupState GetSetupState()
    {
        var steamReady = syncOnly || HellForgeForm.SteamReadyCheck();
        var (freeBytes, spaceSummary, spaceError) = SetupSpace();
        bool spaceOk = spaceError == null;
        var drives = setupDrives.Select(d => string.Equals(d.Root, setupSelectedDrive, StringComparison.OrdinalIgnoreCase)
            ? d with { FreeBytes = freeBytes ?? d.FreeBytes, MeetsBudget = setupCapacity == null ? d.MeetsBudget : spaceOk }
            : d).ToArray();

        bool directSync = setupInstallRoot != null && HellForgeAccountSync.Available(setupInstallRoot);
        bool gameRunning = syncPhase == null && (lastStatus?.Running == true || IsGameProcessRunning());
        var accountBlock = setupStep == 3 && !setupBusy ? SetupAccountBlock(gameRunning) : null;
        // A promoted capture can be awaiting import before the next successful account review.
        bool showRetry = retryImport && !setupBusy && captureBlock == null;
        var syncSnap = AccountSyncTracker.Evaluate(
            managerOpen: !showRetry && syncPhase == null && HellForgeWarbonds.ManagerWindowOpen(),
            captureBlock: captureBlock,
            captureBlockUnreadable: captureBlockUnreadable,
            gameRunning: gameRunning,
            accountCaptured: showRetry || lastAccount?.Captured == true,
            accountImported: !showRetry && lastAccount?.Imported == true,
            syncRequested: syncRequested,
            directSync: directSync,
            activePhase: syncPhase, syncOnly: syncOnly);

        var modeDesc = preferences.IsRegular
            ? $"Regular Helldivers 2 + {HellForgeGameplayCatalog.Pinned.Artifacts.Count}-mod gameplay preset"
            : $"{(preferences.Mode == "empire" ? "EmpireDivers" : preferences.DeltaSquad ? "Clonedivers (Delta Squad)" : "Clonedivers")} · Build {HellForgePack.SupportedBuild}";

        string headline, detail, cta;
        bool ctaEnabled = !setupBusy;
        bool sizeKnown = setupPendingPlan != null || cachedSizePreview.IsRegular || cachedSizePreview.TotalFiles > 0;
        if (setupStep == 1)
        {
            headline = "Step 1 of 4 · Space & Steam";
            ctaEnabled &= !steamReady || spaceOk;
            detail = setupTargetError ?? spaceError ?? setupDetail ?? "Choose a local folder outside Steam and OneDrive. Setup counts files it can reuse.";
            cta = !steamReady ? "OPEN STEAM & SIGN IN"
                : setupInstallRoot == null ? "INSTALL FORGE & COPY GAME"
                : lastStatus != null && HellForgeSetup.IsPrevious(lastStatus.Version) ? "UPGRADE HELLFORGE TO 0.5.0"
                : setupGameReady ? "CONTINUE TO ACCOUNT SYNC" : "CONTINUE GAME COPY";
        }
        else if (setupStep == 2)
        {
            headline = "Step 2 of 4 · Install Forge & Game Copy";
            detail = (!setupBusy ? spaceError : null) ?? setupDetail ?? (setupQrRows != null
                ? "Scan the QR code below with the Steam mobile app to approve downloading build 25480438."
                : setupBusy ? "Installing HellForge and preparing the separate build 25480438 game copy."
                : "Continue setup to verify the saved files and prepare the game copy.");
            cta = setupBusy ? "INSTALLING…" : setupGameReady ? "CONTINUE TO ACCOUNT SYNC" : "RETRY GAME SETUP";
        }
        else if (setupStep == 3)
        {
            headline = (syncOnly ? "" : "Step 3 of 4 · ") + syncSnap.Headline;
            detail = setupDetail ?? syncSnap.Detail;
            if (setupDetail == null && !syncOnly && !setupBusy && !retryImport && captureBlock == null)
                detail += !sizeKnown
                    ? " Setup then checks local files and downloads missing assets."
                    : cachedSizePreview.DownloadBytes > 0
                        ? $" Setup then downloads ~{Pack.FormatBytes(cachedSizePreview.DownloadBytes)} and applies the pack."
                        : " Setup then verifies local files and downloads missing assets.";
            cta = showRetry ? "RETRY IMPORT" : syncSnap.PrimaryActionLabel;
            if (showRetry)
            {
                headline = "Finish importing your HD2 account";
                if (accountReviewFailed) detail = lastAccount?.Message ?? detail;
            }
            ctaEnabled = !setupBusy && (captureBlock == null || captureBlockUnreadable || syncSnap.NeedsCleanupAction);
            if (accountBlock != null)
            {
                detail = accountBlock;
                cta = gameRunning ? "CLOSE HD2 TO CONTINUE" : "RETRY ACCOUNT CHECK";
                ctaEnabled = !gameRunning;
            }
        }
        else
        {
            headline = "Step 4 of 4 · Gameplay & Star Wars Pack";
            detail = setupDetail ?? (setupBusy ? "Applying your loadout. Setup returns to Home when verification finishes."
                : setupPendingPlan is { Missing.Count: > 0 } plan
                    ? $"Ready to download {Pack.FormatBytes(plan.Missing.Sum(f => f.Size))} ({plan.Local.Count} local files reused)."
                    : "Choose your preferred texture quality, then click below to prepare your loadout.");
            cta = setupBusy ? "APPLYING LOADOUT…"
                : setupPendingPlan is { Missing.Count: > 0 } p ? $"DOWNLOAD PACK ({Pack.FormatBytes(p.Missing.Sum(f => f.Size))})"
                : "INSTALL MODS & FINISH";
        }

        bool canSkipSync = !syncOnly && !retryImport && !accountReviewFailed && accountBlock == null &&
            setupStep == 3 && !setupBusy && !setupReviewPending && !setupPicking && captureBlock == null &&
            lastAccount is not { Captured: true } && setupInstallRoot != null && HellForgeAccount.CanPlayWithoutSync(setupInstallRoot);

        bool enabled = ctaEnabled && setupTargetError == null && !setupReviewPending && !setupPicking;
        displayedSyncAction = setupStep != 3 || !enabled || accountBlock != null || captureBlockUnreadable ? SetupSyncAction.Check
            : syncSnap.NeedsCleanupAction ? HellForgeAccountSync.CleanupAction(directSync)
            : retryImport ? SetupSyncAction.Import
            : syncSnap.Phase switch
            {
                AccountSyncPhase.NotStarted or AccountSyncPhase.OpenHellForge =>
                    directSync ? SetupSyncAction.Capture : SetupSyncAction.OpenManager,
                AccountSyncPhase.ReadyToImport or AccountSyncPhase.CloseHellForge => SetupSyncAction.Import,
                _ => SetupSyncAction.Check
            };
        return new ForgeSetupState(
            Step: setupStep,
            SteamReady: steamReady,
            HasInstallation: setupInstallRoot != null,
            ForgeUpgradeAvailable: setupInstallRoot != null && lastStatus != null && HellForgeSetup.IsPrevious(lastStatus.Version),
            GameCopyReady: setupGameReady,
            PackReady: setupPackReady,
            IsBusy: setupBusy,
            CanCancel: setupCanCancel,
            InstallFolder: setupFolder,
            Drives: drives,
            SelectedDriveRoot: setupSelectedDrive,
            SpaceSummary: spaceSummary,
            SpaceOk: spaceOk,
            AccountSync: syncSnap,
            SelectedModeSummary: modeDesc,
            SelectedTexture: preferences.Texture,
            PendingDownloadBytes: setupPendingPlan?.Missing.Sum(f => f.Size) ?? cachedSizePreview.DownloadBytes,
            PendingCachedFiles: setupPendingPlan?.Local.Count ?? cachedSizePreview.CachedFiles,
            Headline: headline,
            Detail: detail,
            PrimaryActionLabel: cta,
            PrimaryActionEnabled: enabled,
            ShowOfficialFallback: setupStep <= 2 && setupInstallRoot != null,
            Progress: setupProgress,
            QrRows: setupQrRows,
            CanSkipAccountSync: canSkipSync, SyncOnly: syncOnly,
            PendingSizeKnown: sizeKnown);
    }

    Task RequestSetupPollAsync()
    {
        if (!setupPolling) return PollSetupAsync();
        setupPollAgain = true;
        return Task.CompletedTask;
    }

    async Task PollSetupAsync()
    {
        if (!inSetup || setupBusy || setupPicking || setupPolling || disposed) return;
        setupPolling = true;
        try
        {
            do
            {
                setupPollAgain = false;
                await ReviewSetupTargetAsync(setupGeneration, setupInstallRoot);
            } while (setupPollAgain && inSetup && !setupBusy && !setupPicking && !disposed);
        }
        finally
        {
            setupPolling = false;
            if (!disposed && inSetup) Notify();
        }
    }

    async Task<HellForgeAccountState?> ReviewSetupAccountAsync(long generation, string root, CancellationToken ct)
    {
        var account = CreateAccount(root);
        var user = HellForgeForm.ReviewUser();
        var owner = await Task.Run(() => account.TryReviewOwner(user), ct);
        var (review, reviewed, error) = await HellForgeForm.ReviewAccountWithErrorAsync(account, ct);
        if (!reviewed && (retryImport || error is JsonException or InvalidDataException) &&
            await HellForgeAccount.UnusableCaptureAfterFailureAsync(root) is { } unusable)
            (review, reviewed) = (unusable, true);
        ct.ThrowIfCancellationRequested();
        if (!OwnsSetup(generation, root)) return null;
        var currentOwner = await Task.Run(() => account.TryReviewOwner(user), ct);
        if (!OwnsSetup(generation, root)) return null;
        if (user == HellForgeForm.ReviewUser() && owner == currentOwner)
        {
            if (reviewed && error != null && !retryImport) setupDetail = review.Message;
            accountReviewFailed = !reviewed;
            return review;
        }
        lastAccount = null;
        lastAccountOwner = lastAccountFingerprint = null;
        warbondsPending = syncRequested = false;
        return null;
    }

    void ApplySetupStatus(HellForgeStatus? status, string? error = null)
    {
        setupReviewError = error;
        ApplySessionStatus(status);
        setupGameReady = status is { GameCopyReady: true, RunnerReady: true, Running: false, CompatibilityProblem: null };
    }

    async Task ReviewSetupTargetAsync(long generation, string? root)
    {
        try
        {
            if (setupTargetError != null) return;
            if (root == null)
            {
                if (setupCapacity == null && setupStep <= 2)
                {
                    var capacity = await HellForgeSetup.MeasureCapacityAsync(setupFolder, HellForgeSetup.SetupPhase.Install, lifetime.Token);
                    if (CurrentSetup(generation, root)) setupCapacity = capacity;
                }
                return;
            }
            setupStatusRead = CreateClient(root).StatusAsync(lifetime.Token);
            var status = await setupStatusRead;
            if (!CurrentSetup(generation, root)) return;
            ApplySetupStatus(status);
            if (setupStep <= 2 && (setupCapacity == null || setupCapacity.Cache == null && (setupCapacity.TargetBytes == 0) != status.GameCopyReady))
            {
                var phase = status.GameCopyReady ? HellForgeSetup.SetupPhase.Ready : HellForgeSetup.SetupPhase.GameCopy;
                var capacity = await HellForgeSetup.MeasureCapacityAsync(root, phase, lifetime.Token);
                if (!CurrentSetup(generation, root)) return;
                setupCapacity = capacity;
            }
            var block = ReadCaptureBlock();
            if (setupStep != 3 || !setupGameReady || block.Block != null || IsGameProcessRunning() || status.Running)
            {
                (captureBlock, captureBlockUnreadable) = block;
                return;
            }

            setupAccountReview = ReviewSetupAccountAsync(generation, root, lifetime.Token);
            var review = await setupAccountReview;
            if (review == null || !CurrentSetup(generation, root)) return;
            (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
            if (captureBlock != null || IsGameProcessRunning() || lastStatus != status) return;
            ApplySetupAccountReview(review, reviewed: !accountReviewFailed);
            if (retryImport) return;
            if (setupStep == 3 && review.Imported && !syncOnly)
                await FinishSetupAccountAsync();
            else if ((!syncOnly || syncRequested) && review is { Captured: true, Imported: false } &&
                !HellForgeWarbonds.ManagerWindowOpen())
                await RunSetupStep3ActionAsync(SetupSyncAction.Import, importOnly: true);
        }
        catch (OperationCanceledException) { }
        catch (Exception e)
        {
            if (!CurrentSetup(generation, root)) return;
            if (setupStep == 3) ApplySetupStatus(null, e.Message);
            else if (setupReviewPending) setupDetail = e.Message;
        }
        finally
        {
            if (generation == setupGeneration) setupReviewPending = false;
        }
    }

    public async Task TriggerSetupPrimaryActionAsync()
    {
        if (!inSetup || disposed || setupBusy || setupReviewPending || setupPicking) return;
        var syncAction = displayedSyncAction;
        AdvanceSetup();
        if (setupStep <= 2 && !ValidateDisplayedTarget()) { Notify(); return; }
        if (setupStep == 1)
        {
            if (!HellForgeForm.SteamReadyCheck())
            {
                try { HellForgeForm.OpenSteamClient(); setupDetail = "Sign in to Steam, then click Continue here."; }
                catch (Exception e) { setupDetail = e.Message; }
                Notify();
                return;
            }
            if (SetupSpace().Error != null) { Notify(); return; }
            if (setupInstallRoot != null && !string.Equals(setupInstallRoot, preferences.InstallRoot, StringComparison.OrdinalIgnoreCase))
                UseSetupInstallation(setupInstallRoot);
            setupStep = setupGameReady ? 3 : 2;
            setupDetail = null;
            Notify();
            if (setupStep == 2) await RunSetupStep2Async();
            else await RequestSetupPollAsync();
            return;
        }
        if (setupStep == 2)
        {
            if (setupGameReady) { setupStep = 3; setupDetail = null; Notify(); await RequestSetupPollAsync(); }
            else await RunSetupStep2Async();
            return;
        }
        if (setupStep == 3)
        {
            if (syncAction == SetupSyncAction.Check) await RequestSetupPollAsync();
            else await RunSetupStep3ActionAsync(syncAction);
            return;
        }
        await RunSetupStep4Async();
    }

    public async Task SkipSetupAccountSyncAsync()
    {
        if (!inSetup || syncOnly || disposed || setupBusy || setupPicking || setupReviewPending || setupStep != 3 || setupInstallRoot == null || captureBlock != null || lastAccount is { Captured: true })
            return;
        (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
        if (retryImport || accountReviewFailed || captureBlock != null || SetupAccountBlock(IsGameProcessRunning()) != null ||
            !HellForgeAccount.CanPlayWithoutSync(setupInstallRoot)) { Notify(); return; }
        var root = setupInstallRoot;
        AdvanceSetup();
        setupBusy = true;
        setupDetail = null;
        Notify();
        try
        {
            if (setupAccountReview is { IsCompleted: false } pending) await pending;
            var client = await PrepareSetupProfileAsync(root);
            if (client == null) return;
            await client.RequireAccountProfileAsync(lifetime.Token);
            lifetime.Token.ThrowIfCancellationRequested();
            HellForgeCommands.ValidateRoot(root, refresh: true);
            (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
            if (captureBlock != null || SetupAccountBlock(IsGameProcessRunning()) != null || !HellForgeAccount.CanPlayWithoutSync(root)) return;
            var previous = preferences.PlayWithoutAccountSync;
            preferences.PlayWithoutAccountSync = true;
            try { SavePrefs(); }
            catch (Exception e)
            {
                preferences.PlayWithoutAccountSync = previous;
                setupDetail = "Couldn't save preferences: " + e.Message;
                return;
            }
        }
        catch (Exception e) { setupDetail = e.Message; ReportLauncherOp("setup_account", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); return; }
        finally { setupBusy = false; Notify(); }
        ReportLauncherOp("setup_account", "ok", summary: "Starter profile enabled (account sync skipped).");
        await FinishSetupAccountAsync();
    }

    async Task<HellForgeClient?> PrepareSetupProfileAsync(string root, HellForgeClient? client = null)
    {
        HellForgeStatus status;
        try
        {
            client ??= CreateClient(root, refresh: true);
            status = await client.StatusAsync(lifetime.Token);
            lifetime.Token.ThrowIfCancellationRequested();
            HellForgeCommands.ValidateRoot(root, refresh: true);
        }
        catch (Exception e) { ApplySetupStatus(null, e.Message); return null; }
        ApplySetupStatus(status);
        (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
        if (captureBlock != null || SetupAccountBlock(IsGameProcessRunning()) != null) return null;
        HellForgeSetup.EnsureFreshProfileDirectory(root, status);
        return client;
    }

    async Task RunSetupStep2Async()
    {
        var started = Stopwatch.GetTimestamp();
        setupBusy = true;
        setupDetail = null;
        var reviewedCapacity = setupCapacity;
        setupCapacity = setupCacheOnly = null;
        Power.KeepAwake(true);
        workCts = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        Notify();
        try
        {
            var generation = setupGeneration;
            // Retiring the poll generation does not stop its CLI process.
            if (setupStatusRead is { IsCompleted: false } pending)
            {
                var target = setupInstallRoot;
                var current = await pending;
                workCts.Token.ThrowIfCancellationRequested();
                if (!OwnsSetup(generation, target) || !ValidateDisplayedTarget()) return;
                if (string.Equals(current.Root, target, StringComparison.OrdinalIgnoreCase)) ApplySessionStatus(current);
            }
            var speed = new SpeedTracker();
            var throttler = new ProgressThrottler(p => SetProgress(p, forSetup: true));
            var report = ScopedProgress<ForgeSetupProgress>(forSetup: true, p =>
            {
                if (p.Message == "Signed in.") setupQrRows = null;
                var (rate, eta) = p.Total > 100 ? speed.Update(p.Done, p.Total) : (null, null);
                throttler.Report(new(
                    Stage: p.QrRows != null ? "Approve Steam Guard QR" : p.Message,
                    SubStep: p.QrRows != null ? "Scan the QR code in your Steam mobile app" : null,
                    BytesDone: p.Total > 100 ? p.Done : 0,
                    BytesTotal: p.Total > 100 ? p.Total : 0,
                    ItemIndex: p.Total == 100 ? (int)p.Done : 0,
                    ItemCount: p.Total == 100 ? 100 : 0,
                    BytesPerSecond: rate,
                    Eta: eta,
                    IsIndeterminate: p.Total <= 0,
                    CanCancel: p.CanCancel,
                    QrRows: p.QrRows));
            });

            if (setupInstallRoot == null)
            {
                setupInstallRoot = await HellForgeSetup.InstallAsync(setupFolder, report, workCts.Token);
                UseSetupInstallation(setupInstallRoot);
            }
            else
            {
                var status = lastStatus != null && string.Equals(lastStatus.Root, setupInstallRoot, StringComparison.OrdinalIgnoreCase)
                    ? lastStatus : await CreateClient(setupInstallRoot).StatusAsync(workCts.Token);
                if (status.Running || IsGameProcessRunning()) throw new InvalidOperationException("End the game session before continuing setup.");
                if (HellForgeSetup.IsPrevious(status.Version))
                    await UpdateForgeAsync(setupInstallRoot, report, workCts.Token);
            }

            var setupStatus = await HellForgeSetup.PrepareGameAsync(setupInstallRoot!, report, workCts.Token, client: CreateClient(setupInstallRoot!));
            var root = setupInstallRoot!;
            var ct = workCts.Token;
            ct.ThrowIfCancellationRequested();
            if (!OwnsSetup(generation, root)) return;
            ApplySetupStatus(setupStatus);
            if (setupGameReady)
            {
                setupQrRows = null;
                (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
                var reviewed = captureBlock == null && !IsGameProcessRunning()
                    ? await ReviewSetupAccountAsync(generation, root, ct) : null;
                if (!OwnsSetup(generation, root)) return;
                (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
                lastAccount = reviewed;
                setupStep = reviewed?.Imported == true && captureBlock == null && !IsGameProcessRunning() ? 4 : 3;
                setupDetail = null;
                UiSoundEffects.PlayCompletion();
                requestAttention?.Invoke();
                ReportLauncherOp("setup_install", "ok", summary: "HellForge and build 25480438 game copy ready.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
            }
        }
        catch (OperationCanceledException)
        {
            setupDetail = "Download paused. Click Retry to resume saved files.";
        }
        catch (HellForgeSetup.SetupSpaceException e)
        {
            (setupCapacity, setupCacheOnly) = e.Requirements(reviewedCapacity);
            ReportLauncherOp("setup_install", "failed", "SetupSpace", SetupSpace().Error ?? e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        catch (Exception e)
        {
            setupDetail = e.Message;
            ReportLauncherOp("setup_install", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        finally
        {
            Power.KeepAwake(false);
            setupBusy = false;
            setupCanCancel = false;
            setupQrRows = null;
            workCts?.Dispose();
            workCts = null;
            SetProgress(null, forSetup: true);
        }
        if (setupStep == 4 && !disposed) await RunSetupStep4Async();
        else if (setupStep == 3 && !disposed && captureBlock == null && lastAccount is { Captured: true, Imported: false })
            await RunSetupStep3ActionAsync(SetupSyncAction.Import, importOnly: true);
    }

    void ApplySetupAccountReview(HellForgeAccountState state, bool reviewed = true)
    {
        lastAccount = state;
        accountReviewFailed = !reviewed;
        // An unsuccessful preview alone cannot retire the retry.
        if (!retryImport || !reviewed || state.Captured) return;
        retryImport = syncRequested = warbondsPending = false;
        lastAccountOwner = lastAccountFingerprint = null;
        setupDetail = null;
    }

    async Task RunSetupStep3ActionAsync(SetupSyncAction action, bool importOnly = false)
    {
        if (!inSetup || disposed || setupStep != 3 || setupInstallRoot is not { } root || setupBusy) return;
        var started = Stopwatch.GetTimestamp();
        var opName = syncOnly ? "account_sync" : "setup_account";
        WarbondOutcome? warbonds = null;
        if (action == SetupSyncAction.DirectSync && captureBlock != null)
            action = !captureBlockUnreadable && AccountSyncTracker.CleanupPending(captureBlock)
                ? HellForgeAccountSync.CleanupAction(HellForgeAccountSync.Available(root)) : SetupSyncAction.Check;
        setupBusy = true;
        setupDetail = null;
        Notify();
        try { if (!await CompleteAccountStepAsync()) return; }
        catch (Exception e)
        {
            SetProgress(null, forSetup: true);
            setupDetail = e.Message;
            if (e is not OperationCanceledException)
                ReportLauncherOp(opName, "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
            if (retryImport && e is not OperationCanceledException &&
                await HellForgeAccount.UnusableCaptureAfterFailureAsync(root) is { } unusable)
                ApplySetupAccountReview(unusable);
            return;
        }
        finally
        {
            (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
            setupBusy = false;
            syncPhase = null;
            SetProgress(null, forSetup: true);
        }
        ReportLauncherOp(opName, "ok", summary: "HD2 account imported.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        if (!disposed && captureBlock == null) await FinishSetupAccountAsync(warbonds);

        async Task<bool> CompleteAccountStepAsync()
        {
            // The click retired the poll generation, but its verifier may still hold a read lease.
            if (setupAccountReview is { IsCompleted: false } pending) await pending;
            lifetime.Token.ThrowIfCancellationRequested();
            (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
            if (action == SetupSyncAction.Check) return false;
            if (captureBlock != null || action is SetupSyncAction.ManagerCleanup or SetupSyncAction.ElevatedCleanup)
            {
                if (action == SetupSyncAction.Import || captureBlockUnreadable) return false;
                if (captureBlock != null)
                {
                    if (!AccountSyncTracker.CleanupPending(captureBlock)) return false;
                    if (action == SetupSyncAction.DirectSync)
                        action = HellForgeAccountSync.CleanupAction(HellForgeAccountSync.Available(root));
                    if (action is SetupSyncAction.OpenManager or SetupSyncAction.Capture)
                    {
                        if (HellForgeAccountSync.Available(root)) return false;
                        action = SetupSyncAction.ManagerCleanup;
                    }
                    setupDetail = action == SetupSyncAction.ElevatedCleanup && HellForgeAccountSync.Available(root)
                        ? "Approve administrator access to restore networking." : AccountSyncTracker.ManagerCleanup;
                    Notify();
                    if (!await HellForgeAccountSync.CleanupOrOpenManagerAsync(root, action, lifetime.Token, CleanupAccountAsync))
                    {
                        setupDetail = null;
                        syncRequested = true;
                        return false;
                    }
                }
                setupDetail = "Networking restored. Sync again if you need a new capture.";
                ApplySetupAccountReview(await CreateAccount(root).ReadAsync(lifetime.Token, forSync: true));
                syncRequested = lastAccount is { Captured: true, Imported: false };
                (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
                importOnly = true;
            }
            if (SetupAccountBlock(IsGameProcessRunning()) != null) return false;
            if (importOnly)
            {
                if (captureBlock != null || !setupGameReady || lastStatus is not { RecoveryProblem: null, Running: false }) return false;
                if (IsGameProcessRunning() || HellForgeWarbonds.ManagerWindowOpen())
                {
                    setupDetail = AccountSyncTracker.CloseForImport;
                    return false;
                }
                if (lastAccount?.Imported == true) return !syncOnly;
                if (lastAccount?.Captured != true) return false;
            }
            syncRequested = false;
            var client = CreateClient(root, refresh: true);
            var ct = lifetime.Token;
            (HellForgeAccountState State, string? Owner, string? Fingerprint) review = default;
            if (!retryImport && action is (SetupSyncAction.DirectSync or SetupSyncAction.Capture or SetupSyncAction.OpenManager)
                && lastAccount is not { Captured: true, Imported: false })
            {
                // Settings may run between polls, just after the manager sealed a capture.
                var account = CreateAccount(root);
                var user = HellForgeForm.ReviewUser();
                var unchanged = lastAccount?.Imported == true && lastAccountFingerprint != null &&
                    await Task.Run(() => account.TryReviewOwner(user) is { } owner &&
                        owner + "\n" + client.AccountFingerprint() == lastAccountFingerprint, ct);
                if (!unchanged) ApplySetupAccountReview(await account.ReviewBeforeCaptureAsync(ct));
                (captureBlock, captureBlockUnreadable) = ReadCaptureBlock();
                if (captureBlock != null || SetupAccountBlock(IsGameProcessRunning()) != null) return false;
                if (lastAccount?.Imported == true && !syncOnly) return true;
            }
            if (retryImport)
            {
                SetProgress(new("Checking previous import", "Verifying the saved receipt and account…", IsIndeterminate: true), forSetup: true);
                review = await client.ReviewAfterImportAsync(CreateAccount(root), HellForgeForm.ReviewUser, ct);
                ApplySetupAccountReview(review.State);
                if (!review.State.Captured) return false;
            }
            else if (lastAccount is not { Captured: true, Imported: false })
            {
                if (action == SetupSyncAction.Import) return false;
                if (await PrepareSetupProfileAsync(root, client) == null) return false;
                if (action == SetupSyncAction.OpenManager || !HellForgeAccountSync.Available(root))
                {
                    await client.RequireAccountProfileAsync(lifetime.Token);
                    await CreateAccount(root).PrepareForCaptureAsync(lifetime.Token);
                    HellForgeForm.OpenManager(root);
                    syncRequested = true;
                    setupDetail = HellForgeForm.SyncInstructions;
                    return false;
                }
                if (action is not (SetupSyncAction.Capture or SetupSyncAction.DirectSync)) return false;
                syncPhase = AccountSyncPhase.OpenHellForge;
                SetProgress(new("Account sync", "Checking HellForge and preparing secure capture…", IsIndeterminate: true), forSetup: true);
                await CaptureAccountAsync(root, ScopedProgress<HellForgeAccountSync.Update>(true, update =>
                {
                    syncPhase = update.Phase;
                    setupDetail = update.Detail;
                    SetProgress(new("Account sync", update.Detail, update.FileIndex, update.FileCount,
                        IsIndeterminate: update.FileCount == 0), forSetup: true);
                }), lifetime.Token);
            }
            bool alreadyImported = retryImport && lastAccount?.Imported == true;
            retryImport = true;
            SetProgress(null, forSetup: true);
            syncPhase = AccountSyncPhase.ReadyToImport;
            setupDetail = "Keep the launcher open while we check your account and Warbonds.";
            client.ImportProgress = ScopedProgress<OperationProgress>(true, p =>
            {
                setupDetail = p.SubStep;
                SetProgress(p, forSetup: true);
            });
            SetProgress(new("Importing verified HD2 account", SubStep: setupDetail, IsIndeterminate: true, CanCancel: false), forSetup: true);
            if (!alreadyImported) review = await Task.Run(async () =>
            {
                warbonds = await HellForgeForm.ImportAccountAction(client, ct);
                return await client.ReviewAfterImportAsync(CreateAccount(root), HellForgeForm.ReviewUser, ct, warbonds);
            }, ct);
            if (review.State == null) throw new InvalidOperationException("Verify the account again.");
            ApplySetupAccountReview(review.State);
            if (!review.State.Captured) return false;
            if (!review.State.Imported) throw new InvalidOperationException(review.State.Message);
            lastAccountOwner = review.Owner;
            lastAccountFingerprint = review.Fingerprint == null ? null : review.Owner + "\n" + review.Fingerprint;
            lastAccountReadUtc = DateTime.UtcNow;
            accountReviewFailed = false;
            warbondsPending = alreadyImported || warbonds?.Status == WarbondStatus.Deferred;
            return true;
        }
    }

    async Task FinishSetupAccountAsync(WarbondOutcome? warbonds = null)
    {
        retryImport = false;
        syncRequested = false;
        setupDetail = null;
        if (syncOnly || warbonds != null)
            toastNotice = warbonds == null ? "HD2 account synced." : "HD2 account synced. " + warbonds.Message;
        if (syncOnly)
        {
            UiSoundEffects.PlayCompletion();
            ExitSetup();
            return;
        }
        setupStep = 4;
        await RunSetupStep4Async();
    }

    async Task RunSetupStep4Async()
    {
        if (setupInstallRoot == null || setupBusy) return;
        var started = Stopwatch.GetTimestamp();
        setupBusy = true;
        setupDetail = null;
        Power.KeepAwake(true);
        workCts = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        Notify();
        try
        {
            var previewBytes = setupPendingPlan?.Missing.Sum(f => f.Size)
                ?? (cachedSizePreview.IsRegular ? 0L : cachedSizePreview.EstimatedDownloadBytes);
            // One recovery each for gameplay and appearance, followed by normal preparation.
            int recoveries = 0;
            while (await PrepareSelectedModeCoreAsync(workCts.Token, forSetup: true, previewBytes: previewBytes))
            {
                workCts.Token.ThrowIfCancellationRequested();
                if (++recoveries > 2) throw new InvalidOperationException("Setup could not finish recovery. Check the recovered files before continuing.");
            }
            setupPendingPlan = null;
            setupPackReady = true;
            UiSoundEffects.PlayCompletion();
            requestAttention?.Invoke();
            ReportLauncherOp("setup_pack", recoveries > 0 ? "recovered" : "ok", summary: "Setup loadout installed and verified.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        catch (OperationCanceledException)
        {
            setupDetail = setupPendingPlan is { Missing.Count: > 0 }
                ? "Download paused. Click Download Pack to resume."
                : "Setup paused. Click Install Mods & Finish to resume.";
        }
        catch (Exception e)
        {
            setupDetail = e.Message;
            ReportLauncherOp("setup_pack", "failed", SquadReportClient.ClassifyLauncherError(e), HellForgeForm.FailureSummary(e.ToString()), Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        finally
        {
            Power.KeepAwake(false);
            setupBusy = false;
            setupCanCancel = false;
            workCts?.Dispose();
            workCts = null;
            SetProgress(null, forSetup: true);
            if (setupPackReady && !disposed)
            {
                lastModsRead = null;
                toastNotice = "Setup complete. Your loadout is ready to launch.";
                ExitSetup();
            }
        }
    }


    static List<string> CollectLocalSources(HellForgeClient client)
    {
        var sources = new List<string>();
        var gameDir = GameLocator.AutoDetect();
        if (gameDir != null)
            foreach (var name in new[] { "mods_download", "mods_old", "mods_off", "data" })
            {
                var path = Path.Combine(gameDir, name);
                if (Directory.Exists(path)) sources.Add(path);
            }
        var mods = Path.Combine(client.Root, "mods");
        if (Directory.Exists(mods)) sources.Add(mods);
        return sources;
    }

    // ── Settings & Diagnostics ───────────────────────────────────────────────

    public async Task<ForgeDiagnosticsState> GetDiagnosticsAsync(CancellationToken ct = default)
    {
        var context = GetHomeState().DiagnosticsContext;
        var installRoot = preferences.InstallRoot;
        bool hasInstall = installRoot != null && !installationMissing;
        var disk = hasInstall
            ? await Task.Run(() => ForgeDiskManager.Analyze(installRoot), ct)
            : new ForgeDiskAnalysis(0, 0, 0, 0, 0, 0, 0);

        ct.ThrowIfCancellationRequested();
        if (context != GetHomeState().DiagnosticsContext)
            throw new InvalidOperationException("Settings changed while the disk report was loading.");
        var triage = lastTriage;
        if (triage == null && hasInstall)
        {
            triage = await ReadTriageAsync(installRoot, lastStatus, CurrentConcreteTier(), ct);
            ct.ThrowIfCancellationRequested();
            if (context != GetHomeState().DiagnosticsContext)
                throw new InvalidOperationException("Settings changed while the session report was loading.");
            triage = lastTriage ?? triage;
        }
        var matchHash = ComputeSquadMatchHash();
        var reportInput = new DiscordReportInput(
            AppVersion: AppInfo.Version,
            Platform: "Windows",
            GameBuild: HellForgePack.SupportedBuild,
            SquadMatchCode: matchHash,
            Mode: preferences.Mode,
            EnemySkin: preferences.EnemySkin,
            Covenant: preferences.Covenant,
            DeltaSquad: preferences.DeltaSquad,
            PerformanceTier: preferences.AutoPerformanceTier ? PerformanceTierAdvisor.Auto : preferences.PerformanceTier,
            PackTexture: preferences.Texture,
            Hardware: cachedHardware,
            InstallRoot: installRoot,
            Triage: triage,
            RedactUserPaths: true,
            SquidSkin: preferences.SquidSkin,
            HostTheaterPreset: preferences.HostTheaterPreset);
        var discordReport = DiscordReportFormatter.Format(reportInput);
        var afterActionReport = DiscordReportFormatter.FormatAfterActionReport(reportInput, battleDirectorMode, legoArcadeEnabled);

        var health = new List<ForgeHealthItem>
        {
            new("HellForge", lastStatus?.Version ?? (installationMissing ? "Missing" : "Not installed"),
                Healthy: lastStatus != null && HellForgeSetup.SupportsVersion(lastStatus.Version) && lastStatus.CompatibilityProblem == null,
                Warning: lastStatus == null),
            new("Game Copy", lastStatus?.GameCopyReady == true ? $"Build {lastStatus.Build}" : "Not ready",
                Healthy: lastStatus?.GameCopyReady == true && lastStatus.Build == HellForgePack.SupportedBuild,
                Warning: lastStatus == null),
            new("Gameplay Preset", lastMods == null ? "Unknown" : NeedsGameplaySetup() ? "Needs install" : $"{HellForgeGameplayCatalog.Current.Artifacts.Count}/{HellForgeGameplayCatalog.Current.Artifacts.Count} ({matchHash})",
                Healthy: lastMods != null && !NeedsGameplaySetup(),
                Warning: lastMods == null),
            new("Account Sync", lastAccount?.Imported == true ? "Imported" : lastAccount?.Captured == true ? "Captured" : CanPlayWithoutSync ? "Starter (Sync optional)" : "Not synced",
                Healthy: lastAccount?.Imported == true || CanPlayWithoutSync,
                Warning: lastAccount?.Imported != true && !CanPlayWithoutSync),
            new("Steam", HellForgeForm.SteamReadyCheck() ? "Signed in" : "Not signed in",
                Healthy: HellForgeForm.SteamReadyCheck(),
                Warning: !HellForgeForm.SteamReadyCheck())
        };

        var sb = new StringBuilder();
        sb.AppendLine($"Launcher: Clonedivers v{AppInfo.Version} (Windows Avalonia)");
        sb.AppendLine($"Squad Match: {matchHash}");
        sb.AppendLine($"Installation: {installRoot ?? "Not selected"}");
        sb.AppendLine($"Disk Usage: {ForgeTacticalCopy.FormatDiskUsageSummary(disk, hasInstall)}");
        sb.AppendLine($"Selected Mode: {preferences.Mode} · EnemySkin={preferences.EnemySkin} · SquidSkin={preferences.SquidSkin} · Delta={preferences.DeltaSquad} · PerfTier={preferences.PerformanceTier} · Texture={preferences.Texture}");
        sb.AppendLine($"Host Rules: Theater={preferences.HostTheaterPreset} · Director={battleDirectorMode} · Chaos={preferences.HostChaosIntensity} · HeavySeaf={preferences.HostHeavySeaf} · FasterCorpseCleanup={preferences.HostFasterCorpseCleanup} · LegoArcade={legoArcadeEnabled} · TacticalRadio={tacticalRadioComms} ({tacticalRadioVolumePct}%) · Walker={(walkerStartFirstPerson ? "1P" : "3P")}/{walkerHudOpacityPct}%/0x{walkerToggleVk:X2} · Melee={dedicatedMeleeWeapon}");
        var swapPart = cachedHardware.SwapGb > 0 ? $", {cachedHardware.SwapGb:0.#} GB Pagefile" : "";
        sb.AppendLine($"Hardware: {cachedHardware.GpuName} ({cachedHardware.VramGb:0.#} GB VRAM, {cachedHardware.RamGb:0.#} GB RAM{swapPart})");
        sb.AppendLine($"Memory Telemetry: {memoryTracker.FormatSummaryLine()}");
        sb.AppendLine($"Account: {lastAccount?.Message ?? "Not checked"}");
        sb.AppendLine($"Capture Block: {captureBlock ?? "none"}");
        sb.AppendLine($"Launcher Diagnostic: {failureDetail ?? lastError ?? "none"}");
        if (lastStatus != null)
            sb.AppendLine($"Status: HF={lastStatus.Version} Engine={lastStatus.Engine} SDK={lastStatus.ModSdk} Build={lastStatus.Build} Copy={lastStatus.GameCopyReady} Runner={lastStatus.RunnerReady} Running={lastStatus.Running} Coop={lastStatus.Multiplayer} LocalBackend={lastStatus.LocalBackend} LastStatus={lastStatus.LastStatus ?? "none"} LastFailure={lastStatus.LastFailure ?? "none"}");
        if (lastMods != null)
            sb.AppendLine($"Mods ({lastMods.Mods.Count}): problems={lastMods.Problems.Length} hosting={lastMods.HostingProblem ?? "ok"}");

        bool idleInstall = !working && hasInstall && lastStatus?.Running != true;

        return new ForgeDiagnosticsState(
            InstallRoot: installRoot,
            AppVersion: AppInfo.Version,
            AccountSummary: lastAccount?.Message ?? "One-way HD2 → Forge account import. Forge rewards save locally.",
            HealthChecks: health,
            RawReportText: string.Join(Environment.NewLine, sb.ToString().ReplaceLineEndings("\n").Split('\n')
                .Select(line => SquadReportClient.ScrubDiagnosticText(line, 2000, keepUrl: true))),
            DiscordReportText: discordReport,
            DiskUsageSummary: ForgeTacticalCopy.FormatDiskUsageSummary(disk, hasInstall),
            CanOpenManager: !working && hasInstall,
            CanSyncAccount: idleInstall,
            CanCheckUpdates: !working && !checkingUpdates,
            CanOpenSetup: !working && lastStatus?.Running != true,
            CanCleanCache: idleInstall,
            CanVerifyAndRepair: idleInstall,
            IsCheckingUpdates: checkingUpdates,
            UpdateMessage: updateMessage,
            SoundEffectsEnabled: preferences.SoundEffectsEnabled,
            DiscordRpcEnabled: preferences.DiscordRpcEnabled,
            MinimizeToTray: preferences.MinimizeToTray,
            AfterActionReportText: afterActionReport);
    }

    public async Task LocateInstallAsync()
    {
        if (working) return;
        var picked = await pickFolderAsync("Choose the HellForge folder containing HellForge.exe");
        if (string.IsNullOrWhiteSpace(picked)) return;
        try
        {
            preferences.InstallRoot = HellForgeCommands.ValidateRoot(picked);
            SavePrefs();
            installationMissing = false;
            ApplySessionStatus(null); lastMods = null; lastModsRead = null; lastAccount = null; lastError = null;
            Notify();
            await RefreshAsync();
        }
        catch (Exception e) { toastNotice = e.Message; Notify(); }
    }

    public void OpenInstallFolder()
    {
        if (string.IsNullOrWhiteSpace(preferences.InstallRoot) || !Directory.Exists(preferences.InstallRoot)) return;
        try { Process.Start(new ProcessStartInfo(preferences.InstallRoot) { UseShellExecute = true }); } catch { }
    }

    public Task OpenManagerAsync()
    {
        if (string.IsNullOrWhiteSpace(preferences.InstallRoot)) return Task.CompletedTask;
        try { HellForgeForm.OpenManager(preferences.InstallRoot); }
        catch (Exception e) { toastNotice = e.Message; Notify(); }
        return Task.CompletedTask;
    }

    public Task SyncAccountFromSettingsAsync() => SyncAccountAsync(importOnly: false);

    async Task SyncAccountAsync(bool importOnly)
    {
        if (working || inSetup || disposed) return;
        if (refreshCompletion != null) await refreshCompletion.Task;
        if (working || inSetup || disposed || IsGameProcessRunning() || lastStatus?.Running == true) return;
        var root = preferences.InstallRoot;
        if (root != null)
        {
            try
            {
                if (HellForgeSetup.UpgradeProblem(root) != null)
                {
                    toastNotice = "Recover your interrupted HellForge upgrade before syncing your account.";
                    Notify();
                    return;
                }
                if (!installationMissing && !string.Equals(lastStatus?.Root, root, StringComparison.OrdinalIgnoreCase))
                {
                    var status = await CreateClient(root).StatusAsync(lifetime.Token);
                    if (working || inSetup || disposed || root != preferences.InstallRoot) return;
                    ApplySessionStatus(status);
                    if (status.Running || IsGameProcessRunning()) return;
                }
            }
            catch (Exception e) { toastNotice = "Couldn't check HellForge before sync: " + e.Message; Notify(); return; }
        }
        if (lastStatus?.RecoveryProblem != null)
        {
            toastNotice = "Recover your interrupted pack change before syncing your account.";
            Notify();
            return;
        }
        await EnterSetupAsync(!installationMissing && root != null &&
            lastStatus is { GameCopyReady: true, RunnerReady: true, CompatibilityProblem: null }, importOnly);
    }

    public Task CheckUpdatesAsync() => CheckLauncherUpdateCoreAsync(interactive: true);

    async Task CheckLauncherUpdateCoreAsync(bool interactive)
    {
        if (checkingUpdates || working || disposed) return;
        if (!interactive && HellForgePreferences.CustomPreferencesPath() != null &&
            Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_SKIP_UPDATE_CHECK") == "1")
            return;
        checkingUpdates = true;
        Notify();
        try
        {
            launcherRelease = await ForgeLauncherUpdate.CheckAsync(AppInfo.Version, lifetime.Token);
            if (disposed) return;
            updateDeferred = false;
            updateMessage = launcherRelease == null
                ? $"Up to date (v{AppInfo.Version})"
                : $"Clonedivers v{launcherRelease.Version} is available.";
        }
        catch (OperationCanceledException) when (lifetime.IsCancellationRequested) { }
        catch (Exception e)
        {
            if (interactive)
            {
                var summary = HellForgeForm.FailureSummary(e.ToString());
                updateMessage = "Update check failed: " + summary;
                ReportLauncherOp("self_update", "failed", SquadReportClient.ClassifyLauncherError(e), summary);
            }
        }
        finally
        {
            checkingUpdates = false;
            if (!disposed) Notify();
        }
    }

    public async Task<string?> SaveSupportReportAsync()
    {
        var context = GetHomeState().DiagnosticsContext;
        var diag = await GetDiagnosticsAsync();
        var suggested = $"clonedivers-support-{DateTime.Now:yyyyMMdd-HHmmss}.txt";
        var path = await saveFileAsync("Save Clonedivers support report", suggested);
        if (string.IsNullOrWhiteSpace(path)) return null;
        if (context != GetHomeState().DiagnosticsContext)
            throw new InvalidOperationException("Settings changed. Review the current report before saving.");
        await File.WriteAllTextAsync(path, diag.RawReportText);
        return path;
    }

    public async ValueTask DisposeAsync()
    {
        if (disposed) return;
        disposed = true;
        homeTimer.Stop();
        setupTimer.Stop();
        Power.KeepAwake(false);
        await discordRpc.DisposeAsync();
        lifetime.Cancel();
        lifetime.Dispose();
    }
}

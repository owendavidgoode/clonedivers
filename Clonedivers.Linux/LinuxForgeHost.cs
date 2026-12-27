using System.Diagnostics;
using System.Text;
using Avalonia.Threading;
using Clonedivers.Ui;

namespace Clonedivers;

/// <summary>Linux HellForge controller backing the shared unified Avalonia launcher shell.</summary>
internal sealed class LinuxForgeHost : IForgeUiHost, IForgePreferenceFeedback, ISessionReportSettings
{
    readonly LinuxForgePreferences preferences;
    readonly string resources;
    readonly bool preview;
    readonly string previewState = "ready";
    readonly CancellationTokenSource lifetime = new();
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromSeconds(5) };
    readonly ForgeOperations operations = new();
    readonly ForgeSyncHandoff syncHandoff = new();
    readonly DiscordRpcClient discordRpc = new();
    readonly SquadReportClient squadReporter = new();
    readonly LauncherUiExceptionGuard uiExceptionGuard = new();
    readonly SessionMemoryTracker memoryTracker = new();
    readonly HardwarePerformanceRecommendation cachedHardware;

    internal SquadReportClient SquadReporter { get => squadReporter; init => squadReporter = value; }

    CancellationTokenSource? workCts;
    LinuxForgePlayer? player;
    ForgeAction primaryAction;
    ForgeAction retryAction = ForgeAction.Setup;
    bool requestedSetup;
    bool checkingUpdates;
    bool updateDeferred;
    bool updateFailed;
    bool disposed;
    bool sessionWasActive;
    Guid? trackedRunId;
    bool gameProcessObserved;
    DateTimeOffset? sessionStartUtc;
    string? lastProcessedSessionKey;
    CrashTriageResult? lastTriage;
    readonly ForgeDiagnosticsTracker diagnostics = new();
    LauncherUpdateStatus? launcherUpdate;
    OperationProgress? activeProgress;
    string? failureDetail;
    string? reportPath;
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

    internal Func<bool> IsGameProcessRunning { get; set; } = Game.IsRunning;

    Func<ForgeConfirmRequest, Task<bool>> confirmAsync = _ => Task.FromResult(false);
    Func<string, Task<string?>> pickFolderAsync = _ => Task.FromResult<string?>(null);
    Action<OperationProgress?>? taskbarProgress;
    Action? requestAttention;

    public event Action? StateChanged;
    public event Action? PreferenceSaveFailed;
    public event Action<bool>? SetupVisibilityChanged;

    public bool IsPreview => preview;
    public bool SupportsEmbeddedSetup => false;
    public bool SupportsSelfUpdate => false;
    internal string? RenderOutput { get; }
    internal string PreviewName => previewState + "-" + preferences.Mode;
    internal double PreviewWidth { get; } = 900;
    internal double PreviewHeight { get; } = 680;

    internal LinuxForgeHost(string[] args, LinuxForgePreferences? preferencesOverride = null)
    {
        preview = args.Contains("--forge-preview", StringComparer.Ordinal);
        preferences = preferencesOverride ?? (preview ? new() : LinuxForgePreferences.Load());
        resources = Path.Combine(AppContext.BaseDirectory, "forge");

        cachedHardware = preview
            ? PerformanceTierAdvisor.Recommend("AMD Radeon RX 7800 XT", 16.0, 32.0, swapGb: 8.0, isLinux: true)
            : PerformanceTierAdvisor.ScanHardware();

        if (!preview)
        {
            var previousTexture = preferences.Texture;
            if (preferences.AutoPerformanceTier)
            {
                preferences.Texture = PerformanceTierAdvisor.ResolvePackTexture(PerformanceTierAdvisor.Auto, cachedHardware);
                if (preferences.VramTierAdvisoryVersion < 1 &&
                    string.Equals(previousTexture, "full", StringComparison.OrdinalIgnoreCase) &&
                    !string.Equals(preferences.Texture, "full", StringComparison.OrdinalIgnoreCase))
                {
                    var recTier = PerformanceTierAdvisor.GetTier(cachedHardware.RecommendedTierId, cachedHardware);
                    toastNotice = $"Auto selected {recTier.DisplayName} streamed textures ({cachedHardware.VramGb:0.#} GB VRAM / {cachedHardware.RamGb:0.#} GB RAM) to prevent Full (Ultra) VRAM/GTT and swap spillover.";
                }
                preferences.VramTierAdvisoryVersion = 1;
            }
            else if (preferences.VramTierAdvisoryVersion < 1)
            {
                if (string.Equals(preferences.Texture, "full", StringComparison.OrdinalIgnoreCase) &&
                    PerformanceTierAdvisor.ShouldWarnAboutLegacyFullTier(cachedHardware, isLinux: true))
                {
                    var (suggested, warning) = PerformanceTierAdvisor.BuildLegacyFullSpilloverAdvisory(cachedHardware);
                    preferences.LastStepDownSuggestedTier = suggested;
                    preferences.PendingStepDownReason = warning;
                }
                preferences.VramTierAdvisoryVersion = 1;
            }
        }

        UiSoundEffects.Enabled = !preview && preferences.SoundEffectsEnabled;
        discordRpc.Enabled = !preview && preferences.DiscordRpcEnabled;
        if (!preview)
        {
            var cockpitPrefs = ForgeDirectorConfig.LoadCockpitPrefs(LinuxForgePreferences.PathName);
            battleDirectorMode = cockpitPrefs.DirectorMode;
            legoArcadeEnabled = cockpitPrefs.LegoArcade;
            tacticalRadioComms = cockpitPrefs.TacticalRadioComms;
            tacticalRadioVolumePct = cockpitPrefs.TacticalRadioVolumePct;
            walkerHudOpacityPct = cockpitPrefs.WalkerHudOpacityPct;
            walkerStartFirstPerson = cockpitPrefs.WalkerStartFirstPerson;
            walkerToggleVk = cockpitPrefs.WalkerToggleVk;
            dedicatedMeleeWeapon = cockpitPrefs.DedicatedMeleeWeapon;
            if (ForgeDirectorConfig.TryReadFromHostOptions(
                    preferences.InstallRoot,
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
            if (ForgeDirectorConfig.TryReadMeleeSlotWeapon(preferences.InstallRoot, out var diskMelee))
                dedicatedMeleeWeapon = diskMelee;
        }

        for (var i = 0; i < args.Length; i++)
        {
            switch (args[i])
            {
                case "--forge": case "--gui": break;
                case "--forge-root": preferences.InstallRoot = NextValue(args, ref i); break;
                case "--forge-resources": resources = NextValue(args, ref i); break;
                case "--forge-preview": previewState = NextValue(args, ref i); break;
                case "--forge-render":
                    if (!preview) throw new ArgumentException("Rendering requires preview mode.");
                    RenderOutput = Path.GetFullPath(NextValue(args, ref i));
                    break;
                case "--forge-preview-mode":
                    if (!preview) throw new ArgumentException("Preview modes require preview mode.");
                    preferences.Mode = NextValue(args, ref i);
                    preferences.Validate();
                    break;
                case "--forge-preview-size":
                    if (!preview) throw new ArgumentException("Preview sizes require preview mode.");
                    var dims = NextValue(args, ref i).Split('x');
                    if (dims.Length != 2 || !int.TryParse(dims[0], out var w) || !int.TryParse(dims[1], out var h) || w is < 700 or > 2400 || h is < 600 or > 2000)
                        throw new ArgumentException("Invalid preview size.");
                    PreviewWidth = w; PreviewHeight = h;
                    break;
                default:
                    throw new ArgumentException("Unknown Forge desktop option: " + args[i]);
            }
        }
        if (preview && previewState is not ("ready" or "details" or "launching" or "running" or "setup" or "error" or "sync" or "installing" or "disconnected" or "recovery" or "update-available" or "update-checking" or "update-failed"))
            throw new ArgumentException("Unknown preview state.");

        sizePreview = new(new PackSizePreview(
            preferences.Mode == "regular", 0, 0, 0, 0, 0, 0, preview && previewState == "ready",
            preferences.Mode == "regular" ? "No pack download needed" : (preview ? "Ready · Active" : "Estimating size…"),
            preferences.Mode == "regular" ? "Original HD2 appearance with required Forge gameplay mods." : "Checking local cache…"));

        timer.Tick += async (_, _) =>
        {
            if (!disposed && !preview && player is { Disconnected: false })
            {
                if (player.SessionActive && !gameProcessObserved && SyncGameProcessObserved(true, player.State?.Status))
                {
                    timer.Interval = TimeSpan.FromSeconds(5);
                    taskbarProgress?.Invoke(null);
                    Notify();
                }
                await operations.PollAsync(
                    () => RefreshPlayerAsync(background: true),
                    () => !disposed && ForgeWindowFlow.NeedsForegroundRefresh(requestedSetup, player),
                    action => _ = RunOpAsync(_ => action()),
                    () => RefreshPlayerAsync(background: false),
                    Notify);
            }
        };
    }

    static string NextValue(string[] args, ref int i) => ++i < args.Length ? args[i] : throw new ArgumentException("Missing option value.");
    void Notify() => StateChanged?.Invoke();

    string CurrentConcreteTier() => PerformanceTierAdvisor.NormalizeConcreteTier(
        preferences.AutoPerformanceTier ? PerformanceTierAdvisor.Auto : preferences.PerformanceTier,
        cachedHardware);

    string ComputeSquadMatchHash() =>
        player?.State?.Mods is { Mods.Count: > 0 } m
            ? SquadFingerprint.Compute(m)
            : SquadFingerprint.Compute(HellForgeGameplayCatalog.Current);

    string ComputeOptionalModMask() =>
        SquadFingerprint.ComputeOptionalMask(player?.State?.Mods, pendingMode ?? preferences.Mode, HellForgeGameplayCatalog.Current);

    string ComputeSquadLoadoutCode() =>
        SquadFingerprint.EncodeSquadLoadoutCode(
            matchHash: ComputeSquadMatchHash(),
            optionalMask: ComputeOptionalModMask(),
            mode: pendingMode ?? preferences.Mode,
            deltaSquad: preferences.DeltaSquad,
            enemySkin: preferences.EnemySkin,
            squidSkin: preferences.SquidSkin,
            theaterPreset: preferences.HostTheaterPreset,
            directorMode: battleDirectorMode);

    void SetProgress(OperationProgress? p)
    {
        void Apply()
        {
            if (disposed) return;
            activeProgress = p;
            taskbarProgress?.Invoke(p);
            Notify();
        }
        if (Dispatcher.UIThread.CheckAccess()) Apply();
        else Dispatcher.UIThread.Post(Apply);
    }

    void UpdateDiscordPresence(bool running)
    {
        if (preview) return;
        if (!running || !preferences.DiscordRpcEnabled)
        {
            discordRpc.ClearPresence();
            return;
        }
        var details = DiscordRpcClient.FormatPresenceDetails(preferences.Mode, preferences.DeltaSquad, battleDirectorMode, legoArcadeEnabled);
        int onlineCount = preferences.ShareSquadPresence ? squadLobby.Count(m => !m.IsSelf) + 1 : 0;
        var state = DiscordRpcClient.FormatPresenceState(ComputeSquadMatchHash(), onlineCount, isLinux: true);
        int partySize = onlineCount > 1 ? Math.Min(onlineCount, 4) : 0;
        discordRpc.SetPresence(state, details, ForgeTacticalCopy.DiscordPresenceImageKey(preferences.Mode), partySize, 4);
    }

    void SaveCompanionPrefs() => ForgeDirectorConfig.SaveCockpitPrefs(
        LinuxForgePreferences.PathName,
        new ForgeCockpitPrefs(
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk,
            dedicatedMeleeWeapon));

    void SyncTacticalRadioOnly()
    {
        if (preview) return;
        var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        if (string.IsNullOrWhiteSpace(root) || !Directory.Exists(root)) return;
        ForgeDirectorConfig.WriteHostOptions(
            root,
            preferences.ToHostMutatorOptions(),
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk);
    }

    void SyncHostMutatorFile(bool requireInstall = false)
    {
        if (preview) return;
        var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        if (!requireInstall && string.IsNullOrWhiteSpace(root)) return;
        PersistHostOptions(
            root,
            preferences.ToHostMutatorOptions(),
            battleDirectorMode,
            legoArcadeEnabled,
            tacticalRadioComms,
            tacticalRadioVolumePct,
            walkerHudOpacityPct,
            walkerStartFirstPerson,
            walkerToggleVk);
    }

    internal static void PersistHostOptions(
        string? root,
        HostMutatorOptions options,
        string? directorMode = null,
        bool? legoArcade = null,
        bool? tacticalRadioComms = null,
        int? tacticalRadioVolumePct = null,
        int? walkerHudOpacityPct = null,
        bool? walkerStartFirstPerson = null,
        int? walkerToggleVk = null)
    {
        if (!Directory.Exists(root)) throw new DirectoryNotFoundException("Cannot save host rules. Check the Forge installation folder.");
        bool hasCompanion = directorMode != null || legoArcade != null || tacticalRadioComms != null ||
            tacticalRadioVolumePct != null || walkerHudOpacityPct != null || walkerStartFirstPerson != null || walkerToggleVk != null;
        var adjusted = !hasCompanion
            ? options
            : ForgeDirectorConfig.WriteHostOptions(
                root,
                options,
                directorMode,
                legoArcade,
                tacticalRadioComms,
                tacticalRadioVolumePct,
                walkerHudOpacityPct,
                walkerStartFirstPerson,
                walkerToggleVk);
        if (!hasCompanion)
            HostMutatorConfig.Write(root, options);
        UltrakillRuntimeProfile.SyncEngineFiles(root, adjusted.IsUltrakillTheater);
    }

    string EnsureSavedPresenceId()
    {
        bool hadValid = SquadReportClient.IsValidPresenceId(preferences.PresenceId);
        var id = preferences.EnsurePresenceId();
        if (!hadValid && !preview)
        {
            try { preferences.Save(); } catch { }
        }
        return id;
    }

    SquadPresenceReport BuildCurrentPresenceReport(string? statusOverride = null)
    {
        var status = statusOverride ?? (player?.SessionActive == true ? "playing" : "lobby");
        var currentMode = pendingMode ?? preferences.Mode;
        var modeToken = currentMode == "clonedivers" && preferences.DeltaSquad ? "commandos" : currentMode;
        var enemyMask = currentMode == "regular" ? "" : SquadFingerprint.EncodeEnemyMask(preferences.EnemySkin, preferences.SquidSkin);
        return new SquadPresenceReport(
            Player: preferences.PlayerLabel ?? "Anonymous",
            LauncherVersion: AppInfo.Version,
            Platform: "linux",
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
        if (preview || disposed || !preferences.ShareSquadPresence)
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
            reporter.ReportPresenceFireAndForget(report, () => !preview && preferences.ShareSquadPresence);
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
            var fetched = await reporter.FetchSquadLobbyAsync(lifetime.Token, () => !preview && !disposed && preferences.ShareSquadPresence);
            if (preview || disposed || !preferences.ShareSquadPresence) return;
            var mapped = ForgeSquadLobbyHelper.ToUiStates(fetched, preferences.PlayerLabel, preferences.PresenceId)
                .Where(m => !m.IsSelf)
                .ToArray();
            if (!squadLobby.SequenceEqual(mapped))
            {
                squadLobby = mapped;
                if (player?.SessionActive == true)
                    UpdateDiscordPresence(running: true);
                Notify();
            }
        }
        catch { }
        finally
        {
            Interlocked.Exchange(ref lobbyPollInFlight, 0);
        }
    }

    public async Task RefreshSquadLobbyAsync()
    {
        if (preview || disposed || !preferences.ShareSquadPresence)
        {
            squadLobby = [];
            Notify();
            return;
        }
        if (squadReporter is not { } reporter) return;
        var report = BuildCurrentPresenceReport();
        lastPresenceSignature = $"{report.PresenceId}|{report.Player}|{report.Mode}|{report.MatchHash}|{report.OptionalMask}|{report.DirectorMode}|{report.TheaterPreset}|{report.EnemyMask}|{report.Status}";
        lastPresenceSentUtc = DateTime.UtcNow;
        await reporter.SendPresenceAsync(report, lifetime.Token, () => !preview && !disposed && preferences.ShareSquadPresence);
        lastLobbyPollUtc = DateTime.UtcNow;
        var fetched = await reporter.FetchSquadLobbyAsync(lifetime.Token, () => !preview && !disposed && preferences.ShareSquadPresence);
        if (preview || disposed || !preferences.ShareSquadPresence) return;
        squadLobby = ForgeSquadLobbyHelper.ToUiStates(fetched, preferences.PlayerLabel, preferences.PresenceId)
            .Where(m => !m.IsSelf)
            .ToArray();
        Notify();
    }

    bool SyncGameProcessObserved(bool active, HellForgeStatus? status)
    {
        if (!active)
        {
            gameProcessObserved = false;
            return false;
        }
        if (!gameProcessObserved && (status?.GameLaunched == true || IsGameProcessRunning()))
            gameProcessObserved = true;
        return gameProcessObserved;
    }

    void ResetSessionObservation()
    {
        sessionWasActive = false;
        trackedRunId = null;
        sessionStartUtc = null;
        gameProcessObserved = false;
        lastTriage = null;
        memoryTracker.Reset();
    }

    void ObserveRunningSession(bool fresh = false)
    {
        // Another launcher may start a run between status polls. Older bridges
        // can omit the ID, so retain the last known one until a definite change.
        var state = player!.State;
        var runId = state?.ActiveRunId;
        bool starting = fresh || !sessionWasActive ||
            (trackedRunId.HasValue && runId.HasValue && trackedRunId != runId);
        if (starting)
        {
            ResetSessionObservation();
            sessionWasActive = true;
            sessionStartUtc = DateTimeOffset.UtcNow;
        }
        trackedRunId ??= runId;
        var wasPreWindow = !gameProcessObserved;
        SyncGameProcessObserved(true, state?.Status);
        timer.Interval = !gameProcessObserved ? TimeSpan.FromMilliseconds(1500) : TimeSpan.FromSeconds(5);
        if (!gameProcessObserved)
            taskbarProgress?.Invoke(new OperationProgress(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false));
        else if (wasPreWindow && activeProgress == null)
            taskbarProgress?.Invoke(null);
        memoryTracker.TrySample(force: starting);
        if (starting)
        {
            UpdateDiscordPresence(running: true);
            SyncSquadPresenceAndLobby(forcePresence: true, statusOverride: "playing");
        }
    }

    async Task HandleSessionEndedAsync(string? installRoot, HellForgeStatus? status)
    {
        if (!preview)
        {
            memoryTracker.TrySample(force: true);
            LinuxSupport.Record("session-memory", memoryTracker.FormatSummaryLine());
        }
        double? durationSec = sessionStartUtc is { } started
            ? Math.Max(0d, (DateTimeOffset.UtcNow - started).TotalSeconds)
            : null;
        sessionWasActive = false;
        trackedRunId = null;
        gameProcessObserved = false;
        timer.Interval = TimeSpan.FromSeconds(5);
        taskbarProgress?.Invoke(null);
        sessionStartUtc = null;
        UpdateDiscordPresence(running: false);
        SyncSquadPresenceAndLobby(forcePresence: true, statusOverride: "lobby");

        var currentTier = CurrentConcreteTier();
        var triage = await Task.Run(() => CrashTriage.AnalyzeLastSession(installRoot, status, currentTier));
        if (disposed || sessionWasActive) return;
        lastTriage = triage;
        CompleteSessionTriage(triage, currentTier, durationSec);
    }

    bool ISessionReportSettings.ShareSessionReports
    {
        get => preferences.ShareSessionReports;
        set
        {
            preferences.ShareSessionReports = value;
            if (!preview) IForgePreferenceFeedback.Save(() => preferences.Save(), PreferenceSaveFailed);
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
            else if (!preview)
            {
                EnsureSavedPresenceId();
                SyncSquadPresenceAndLobby(forcePresence: true, forceLobbyPoll: true);
            }
            if (!preview) IForgePreferenceFeedback.Save(() => preferences.Save(), PreferenceSaveFailed);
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

        var installRoot = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        var opMetrics = SquadReportClient.ExtractSessionOperationMetrics(installRoot, triage);
        var effectiveDuration = durationSec ?? opMetrics.ObservedSeconds;
        var memPressure = memoryTracker.GetPressureSummary();

        if (triage.Kind == CrashKind.OutOfVram && triage.SuggestStepDown && triage.SuggestedTierId != null)
        {
            preferences.LastStepDownSuggestedTier = triage.SuggestedTierId;
            preferences.PendingStepDownReason = triage.Summary;
            preferences.PendingStepDownIsPacing = false;
            if (!preview) { try { preferences.Save(); } catch { } }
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
                if (!preview) { try { preferences.Save(); } catch { } }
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

        if (!preview && preferences.ShareSessionReports)
        {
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
    }

    internal void ReportLauncherOp(string operation, string outcome, string? errorClass = null, string? summary = null, double? durationSec = null)
    {
        if (preview || !preferences.ShareSessionReports) return;
        var report = new SquadLauncherEventReport(
            Player: preferences.PlayerLabel ?? "Anonymous",
            LauncherVersion: AppInfo.Version,
            Platform: "linux",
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
        if (!preview && uiExceptionGuard.TryPrepare(exception, preferences.ShareSessionReports, out var errClass, out var scrubbed))
            ReportLauncherOp("ui_exception", "failed", errClass, scrubbed);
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
        this.taskbarProgress = taskbarProgress;
        this.requestAttention = requestAttention;
    }

    public async Task InitializeAsync()
    {
        if (preview) { ScheduleSizeEstimate(); return; }
        await RunOpAsync(async ct =>
        {
            SetProgress(new(OperationProgress.Startup, IsIndeterminate: true));
            preferences.InstallRoot = await Task.Run(() => LinuxForgeBootstrap.StartupRoot(preferences.InstallRoot), ct);
            if (preferences.InstallRoot != null) await ConnectAsync(ct);
            else ScheduleSizeEstimate();
        }, preserveNotice: true); // Keep the initial hardware recommendation visible.
        if (disposed) return;
        if (player != null)
        {
            var root = player.ResolvedInstallRoot ?? preferences.InstallRoot;
            if (root != null && !player.SessionActive)
                _ = ForgeDiskManager.AutoCleanStaleAsync(root, lifetime.Token);
        }
        timer.Start();
        SyncSquadPresenceAndLobby(forcePresence: true, forceLobbyPoll: true);
        await CheckUpdatesCoreAsync(interactive: false);
    }

    public bool CanClose(out string? reason)
    {
        if (preview) { reason = null; return true; }
        if (player?.SessionActive == true && !SyncGameProcessObserved(true, player.State?.Status))
        {
            reason = player.OwnsSession
                ? "Helldivers 2 is still launching (usually 15–30 seconds). Wait for the game window, or click Cancel Launch first."
                : "Helldivers 2 is still launching in another Forge window (usually 15–30 seconds). Wait for the game window before closing.";
            return false;
        }
        if (operations.Busy || player?.SessionActive == true)
        {
            reason = "Finish the current operation and end the active Forge session before closing.";
            return false;
        }
        reason = null;
        return true;
    }

    void ScheduleSizeEstimate(string? checkingMode = null)
    {
        var isRegular = preferences.Mode == "regular";
        var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        if (preview)
        {
            sizePreview.Complete(sizePreview.Begin(root, isRegular, null, true), isRegular
                ? new PackSizePreview(true, 0, 0, 0, 0, 0, 0, true, "Active · No download", "Original HD2 visuals with required Forge gameplay mods.")
                : new PackSizePreview(false, 10_920_000_000, 10_920_000_000, 0, 378, 378, 0, true, "Ready · Active", "All 378 files found locally; switching needs no download."));
            Notify();
            return;
        }
        HellForgePack.Selection? selection = null;
        if (!isRegular)
        {
            try { selection = preferences.PackSelection(); }
            catch { selection = null; }
        }
        var applied = player?.CanLaunch == true;
        var ver = sizePreview.Begin(root, isRegular, selection, applied, checkingMode);
        Task.Run(() =>
        {
            PackSizePreview est;
            try
            {
                var cache = ForgeDiskManager.GetCacheRoot(root);
                var folders = PackSizeEstimator.CollectSearchFolders(root, cache);
                est = PackSizeEstimator.EstimateMemoized(isRegular, selection, folders, applied, cache);
            }
            catch
            {
                est = new PackSizePreview(isRegular, 0, 0, 0, 0, 0, 0, applied,
                    isRegular ? "No pack download needed" : "Size checked on apply",
                    "Exact download size is verified before any files download.");
            }
            if (!disposed && sizePreview.Complete(ver, est)) Notify();
        });
    }

    async Task RunOpAsync(Func<CancellationToken, Task> action, bool preserveNotice = false)
    {
        if (disposed || operations.Busy || preview) return;
        if (!preserveNotice) toastNotice = null;
        failureDetail = null;
        workCts = CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);
        try
        {
            var token = workCts.Token;
            await operations.RunAsync(async () =>
            {
                try { await action(token); }
                catch (OperationCanceledException) when (token.IsCancellationRequested && !disposed)
                {
                    toastNotice = "Operation cancelled. Verified downloads are kept for retry.";
                }
            }, Notify);
        }
        finally
        {
            workCts?.Dispose();
            workCts = null;
            SetProgress(null);
        }
    }

    ForgeStepDownBannerState? ResolveStepDownBanner()
    {
        if (preview || string.IsNullOrWhiteSpace(preferences.PendingStepDownReason) || preferences.Mode == "regular")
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

    public ForgeHomeState GetHomeState()
    {
        var active = preview ? previewState is "running" or "launching" : player?.SessionActive == true;
        var lost = preview ? previewState == "disconnected" : player?.Disconnected == true;
        var working = operations.Busy || (preview && previewState == "installing");
        var version = !updateDeferred ? launcherUpdate?.Available?.Version : null;
        if (preview && previewState is "update-available" or "update-failed") version = "1.0.0";

        var viewState = player?.State;
        if (preview && previewState is "sync" or "recovery")
        {
            viewState = new(new("/home/player/forge/pfx/drive_c/HellForge", "0.5.0-beta", "25480438", true, true, false, true, true, null, null,
                RecoveryProblem: previewState == "recovery" ? "Gameplay installation interrupted" : null),
                false, "", new(false, false, ""), null);
        }

        var ownsActiveSession = preview ? active : player?.OwnsSession == true;
        var isPreWindowLaunch = !working && active && !lost &&
            (preview ? previewState == "launching" : !SyncGameProcessObserved(active, viewState?.Status));

        var view = ForgePresentation.Resolve(
            viewState,
            connected: preview ? previewState != "setup" : player != null,
            disconnected: lost,
            active: active,
            ownsSession: ownsActiveSession,
            canLaunch: preview ? previewState is "ready" or "details" : player?.CanLaunch == true,
            busy: working,
            error: operations.Error ?? player?.Error ?? (preview && previewState == "error" ? "HttpRequestException: 504 /internal/diagnostic" : null),
            updateVersion: null,
            updateFailed: false,
            syncing: player?.RequestedAccountSync == true,
            retryAction: player == null ? retryAction : ForgeAction.Refresh,
            connectionFailure: retryAction == ForgeAction.Connect ? operations.Failure : null);

        primaryAction = isPreWindowLaunch ? ForgeAction.None : view.Action;

        bool isLaunchingWork = working && string.Equals(activeProgress?.Stage, ForgeTacticalCopy.LaunchingHeadline, StringComparison.Ordinal);
        bool canCancel = working && activeProgress?.CanCancel == true;
        bool isUpdateAndLaunch = !working && view.Action == ForgeAction.Prepare &&
                                 viewState?.Account?.Imported == true &&
                                 viewState?.Status.RecoveryProblem == null;

        var ctaTone = working
            ? (canCancel ? ForgeHeroTone.Danger : ForgeHeroTone.Neutral)
            : isPreWindowLaunch
                ? ForgeHeroTone.Neutral
                : view.Action switch
                {
                    ForgeAction.Launch => ForgeHeroTone.Ready,
                    ForgeAction.EndSession => ForgeHeroTone.Running,
                    ForgeAction.None => ForgeHeroTone.Neutral,
                    _ => ForgeHeroTone.Action
                };

        var pctSuffix = working && activeProgress?.Percent is { } pct ? $" · {pct}%" : "";
        var badgeText = isLaunchingWork || isPreWindowLaunch ? "Launching…"
            : working ? "Working" + pctSuffix
            : active ? "Session Active"
            : lost ? "Disconnected"
            : isUpdateAndLaunch ? "Update & Launch"
            : view.Action == ForgeAction.Launch ? "Forge 0.5.0 · Ready"
            : view.Action == ForgeAction.Setup ? "Setup Needed"
            : "Action Needed";

        var badgeTone = working || active ? ForgeHeroTone.Running
            : lost || operations.Error != null ? ForgeHeroTone.Danger
            : view.Action == ForgeAction.Launch ? ForgeHeroTone.Ready
            : ForgeHeroTone.Warning;

        var headline = view.Headline;
        var detail = view.Detail;
        if (isLaunchingWork || isPreWindowLaunch)
        {
            headline = ForgeTacticalCopy.LaunchingHeadline;
            detail = ForgeTacticalCopy.LaunchingDetail;
        }
        else if (active && !lost)
        {
            headline = ForgeTacticalCopy.RunningHeadline;
            if (ownsActiveSession)
                detail = ForgeTacticalCopy.RunningDetail;
        }
        else if (isUpdateAndLaunch)
        {
            var modeName = preferences.Mode == "regular" ? "Regular" : preferences.Mode == "empire" ? "EmpireDivers" : "Clonedivers";
            headline = $"Switch to {modeName} & launch";
            detail = preferences.Mode != "regular" && cachedSizePreview.DownloadBytes > 0
                ? $"Downloads ~{Pack.FormatBytes(cachedSizePreview.DownloadBytes)}, applies your loadout, and launches automatically."
                : "Applies your selected loadout and launches Helldivers 2 in one click.";
        }
        else if (view.Action == ForgeAction.Launch && viewState?.Status.LastFailure == null && viewState?.Status.LastNotice == null)
        {
            if (lastTriage is { Kind: CrashKind.HarmlessQuit })
                detail = CrashTriage.HarmlessQuitMessage;
            else if (lastTriage != null && lastTriage.Kind is not (CrashKind.Clean or CrashKind.NoSession))
                detail = string.IsNullOrWhiteSpace(lastTriage.RecommendedAction) ? lastTriage.Summary : $"{lastTriage.Summary} {lastTriage.RecommendedAction}";
            else
                detail = ForgeTacticalCopy.ReadyDetail(preferences.Mode, hostTheaterPreset: preferences.HostTheaterPreset);
        }

        var ctaLabel = isLaunchingWork || isPreWindowLaunch ? ForgeTacticalCopy.LaunchingPrimaryButton
            : working
                ? (canCancel ? "CANCEL" : "WORKING…")
                : isUpdateAndLaunch ? "UPDATE & LAUNCH"
                : view.Action == ForgeAction.Launch
                    ? "LAUNCH " + (preferences.Mode == "regular" ? "REGULAR HELLFORGE" : preferences.Mode == "empire" ? "EMPIREDIVERS" : "CLONEDIVERS")
                    : view.Button.ToUpperInvariant();

        ForgeUpdateBannerState? banner = null;
        if (version != null && !active && !working)
        {
            banner = new ForgeUpdateBannerState(
                version,
                updateFailed || (preview && previewState == "update-failed")
                    ? $"Couldn't open Clonedivers v{version} release page."
                    : $"Clonedivers v{version} for Linux is ready on GitHub.",
                "View Release",
                IsFailed: updateFailed || (preview && previewState == "update-failed"));
        }

        var prog = pendingMode != null && working
            ? new OperationProgress(OperationProgress.CheckingLoadout(pendingMode), IsIndeterminate: true)
            : activeProgress ?? (preview && previewState == "installing"
            ? new OperationProgress("Downloading Star Wars pack", "9ba626afa44a3aa3.patch_0", 142, 378, 5_798_205_849, 10_952_166_604, 44_354_764, TimeSpan.FromSeconds(116), CanCancel: true)
            : isPreWindowLaunch
                ? new OperationProgress(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false)
                : working
                    ? new OperationProgress("Working…", "Keep this launcher open while the current step finishes.", IsIndeterminate: true)
                    : null);

        var secondaryLabel = isPreWindowLaunch && ownsActiveSession
            ? ForgeTacticalCopy.CancelLaunchButton
            : !working && !active && player?.RequestedAccountSync == true ? "Stop waiting for sync"
            : !working && player == null && !preview ? "Locate Existing…" : null;

        return new ForgeHomeState(
            PlatformTag: "HellForge · Linux",
            AppVersion: AppInfo.Version,
            Mode: pendingMode ?? preferences.Mode,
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
            PrimaryActionEnabled: working ? canCancel : !isPreWindowLaunch && view.Action != ForgeAction.None,
            PrimaryActionTone: ctaTone,
            SecondaryActionLabel: secondaryLabel,
            ShowLocateMissing: false,
            IsBusy: working,
            IsSessionRunning: active,
            ControlsLocked: working || active,
            HasInstallation: player != null || !string.IsNullOrWhiteSpace(preferences.InstallRoot),
            InstallRoot: player?.ResolvedInstallRoot ?? preferences.InstallRoot,
            AccountImported: viewState?.Account?.Imported == true,
            IsModeAppliedOnDisk: pendingMode == null && view.Action == ForgeAction.Launch,
            Progress: prog,
            UpdateBanner: banner,
            SizePreview: cachedSizePreview,
            ToastNotice: toastNotice,
            StepDownBanner: ResolveStepDownBanner(),
            SelfInstallBanner: null,
            MinimizeToTray: preferences.MinimizeToTray,
            SquidSkin: preferences.SquidSkin,
            HostTheaterPreset: preferences.HostTheaterPreset,
            PlayWithoutAccountSync: preferences.PlayWithoutAccountSync && player?.CanLaunch == true && viewState?.Account?.Imported == false,
            GalacticWar: viewState?.Status.GalacticWar ?? preferences.GalacticWar ?? "hellforge",
            DiagnosticsRevision: diagnostics.Observe(null, viewState?.Account?.Captured, viewState?.Account?.Message,
                viewState?.Status, lastTriage?.SessionId, operations.FailureDetail ?? failureDetail ?? operations.Error ?? player?.Error,
                checkingUpdates, updateMessage),
            BattleDirectorMode: battleDirectorMode,
            LegoArcadeEnabled: legoArcadeEnabled,
            OptionalModMask: ComputeOptionalModMask(),
            SquadLobby: !preview && preferences.ShareSquadPresence ? squadLobby : [],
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

    public ForgeSetupState GetSetupState() => throw new NotSupportedException("Linux uses native official setup.");

    string? pendingMode;

    public async Task SelectModeAsync(string mode)
    {
        if (preview || operations.Busy || player?.SessionActive == true || mode == preferences.Mode) return;
        pendingMode = mode;
        try
        {
            await RunOpAsync(async ct =>
            {
                try
                {
                    preferences.Mode = mode;
                    preferences.Save();
                    SyncHostMutatorFile();
                    if (player != null) await player.ApplySelectionAsync(ct);
                    ScheduleSizeEstimate(mode);
                    SyncSquadPresenceAndLobby(forcePresence: true);
                }
                catch (Exception e) when (e is not OperationCanceledException)
                {
                    ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                    throw;
                }
            });
        }
        finally { pendingMode = null; Notify(); }
    }

    public async Task UpdateCustomizationAsync(string enemySkin, bool deltaSquad, bool covenant, string texture, string? squidSkin = null)
    {
        if (preview || operations.Busy || player?.SessionActive == true) return;
        await RunOpAsync(async ct =>
        {
            try
            {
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
                preferences.Save();
                if (player != null) await player.ApplySelectionAsync(ct);
                ScheduleSizeEstimate();
                SyncSquadPresenceAndLobby(forcePresence: true);
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                throw;
            }
        });
    }

    public async Task SetPerformanceTierAsync(string tierId)
    {
        if (preview || operations.Busy || player?.SessionActive == true) return;
        await RunOpAsync(async ct =>
        {
            try
            {
                preferences.ApplyPerformanceTier(tierId, cachedHardware);
                preferences.PendingStepDownReason = null;
                preferences.LastStepDownSuggestedTier = null;
                preferences.PendingStepDownIsPacing = false;
                if (!string.Equals(preferences.SnoozedPacingTier, CurrentConcreteTier(), StringComparison.OrdinalIgnoreCase))
                    preferences.SnoozedPacingTier = null;
                preferences.Save();
                if (player != null) await player.ApplySelectionAsync(ct);
                ScheduleSizeEstimate();
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                throw;
            }
        });
    }

    public async Task UpdateHostMutatorsAsync(string chaosIntensity, string heavySeaf, bool fasterCorpseCleanup, string? theaterPreset = null)
    {
        if (preview || operations.Busy || player?.SessionActive == true) return;
        try
        {
            var prevUltrakill = HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity);
            var prevTheater = preferences.HostTheaterPreset;
            preferences.HostChaosIntensity = chaosIntensity;
            preferences.HostHeavySeaf = heavySeaf;
            preferences.HostFasterCorpseCleanup = fasterCorpseCleanup;
            if (theaterPreset != null) preferences.HostTheaterPreset = theaterPreset;
            preferences.Save();
            SyncHostMutatorFile();
            var nowUltrakill = HostMutatorConfig.IsUltrakillTheater(preferences.HostTheaterPreset, preferences.HostChaosIntensity);
            if ((prevUltrakill != nowUltrakill || (theaterPreset != null && !string.Equals(prevTheater, preferences.HostTheaterPreset, StringComparison.Ordinal))) && player != null)
            {
                await RunOpAsync(async ct =>
                {
                    try { await player.ApplySelectionAsync(ct); }
                    catch (Exception e) when (e is not OperationCanceledException)
                    {
                        ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                        throw;
                    }
                });
            }
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e) { toastNotice = "Couldn't save host rules: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
    }

    public Task SetBattleDirectorModeAsync(string directorMode)
    {
        if (preview || operations.Busy || disposed) return Task.CompletedTask;
        try
        {
            battleDirectorMode = ForgeDirectorConfig.NormalizeMode(directorMode);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            SyncTacticalRadioOnly();
            if (player?.SessionActive == true)
            {
                UpdateDiscordPresence(running: true);
                toastNotice = $"Battle Director set to {DiscordRpcClient.FormatDirectorLabel(battleDirectorMode)} — active host applies live within 2s.";
            }
            SyncSquadPresenceAndLobby(forcePresence: true);
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't save Battle Director: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetTacticalRadioCommsAsync(bool enabled)
    {
        if (preview || operations.Busy || disposed) return Task.CompletedTask;
        try
        {
            tacticalRadioComms = enabled;
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            SyncTacticalRadioOnly();
            if (player?.SessionActive == true)
                toastNotice = enabled
                    ? "Tactical Star Wars Radio & Holocomm enabled — applies live within 2s."
                    : "Tactical Star Wars Radio & Holocomm muted — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't save Tactical Star Wars Radio: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetTacticalRadioVolumeAsync(int volumePct)
    {
        if (preview || operations.Busy || disposed) return Task.CompletedTask;
        try
        {
            tacticalRadioVolumePct = ForgeDirectorConfig.ClampRadioVolumePct(volumePct);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            SyncTacticalRadioOnly();
            if (player?.SessionActive == true)
                toastNotice = $"Transceiver volume set to {tacticalRadioVolumePct}% — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't save transceiver volume: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetWalkerCockpitAsync(bool startFirstPerson, int hudOpacityPct, int toggleVk)
    {
        if (preview || operations.Busy || disposed) return Task.CompletedTask;
        try
        {
            walkerStartFirstPerson = startFirstPerson;
            walkerHudOpacityPct = ForgeDirectorConfig.ClampWalkerOpacityPct(hudOpacityPct);
            walkerToggleVk = ForgeDirectorConfig.NormalizeWalkerToggleVk(toggleVk);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            SyncTacticalRadioOnly();
            if (player?.SessionActive == true)
                toastNotice = $"Walker cockpit updated ({(walkerStartFirstPerson ? "1P Canopy" : "3P Default")} · {walkerHudOpacityPct}% visor) — applies live within 2s.";
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't save Walker cockpit: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public Task SetDedicatedMeleeWeaponAsync(string weaponId)
    {
        if (preview || operations.Busy || disposed) return Task.CompletedTask;
        try
        {
            dedicatedMeleeWeapon = ForgeDirectorConfig.NormalizeMeleeWeapon(weaponId);
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
            if (!string.IsNullOrWhiteSpace(root) && Directory.Exists(root))
            {
                ForgeDirectorConfig.WriteMeleeSlotWeapon(root, dedicatedMeleeWeapon);
                SyncTacticalRadioOnly();
            }
            if (player?.SessionActive == true)
            {
                var label = ForgeDirectorConfig.MeleeWeapons.FirstOrDefault(w => w.Id == dedicatedMeleeWeapon).Label ?? dedicatedMeleeWeapon;
                toastNotice = $"Default dedicated melee set to {label} — applies on next mission drop or melee hot-reload.";
            }
        }
        catch (Exception e)
        {
            toastNotice = "Couldn't save dedicated melee weapon: " + e.Message;
            ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
        }
        Notify();
        return Task.CompletedTask;
    }

    public void PreviewTacticalRadioChime()
    {
        if (preview || disposed) return;
        UiSoundEffects.PlayCommChimePreview(tacticalRadioVolumePct, (pendingMode ?? preferences.Mode) == "empire");
    }

    public void NotifySquadCodeCopied(string code)
    {
        if (preview || disposed) return;
        toastNotice = $"Copied squad loadout code ({code}). Share in Discord or Steam chat — zero account or IP data included.";
        Notify();
    }

    public async Task ApplySquadLoadoutCodeAsync(string? rawCode)
    {
        if (preview || operations.Busy || player?.SessionActive == true || disposed) return;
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
        if (preview || operations.Busy || player?.SessionActive == true || disposed) return;
        try
        {
            legoArcadeEnabled = enabled;
            IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
            SyncTacticalRadioOnly();
            if (player != null)
            {
                await RunOpAsync(async ct =>
                {
                    try { await player.SyncLegoArcadeOverlaysAsync(enabled, ct); }
                    catch (Exception e) when (e is not OperationCanceledException)
                    {
                        ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                        throw;
                    }
                });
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
        if (hostMember == null || preview || operations.Busy || player?.SessionActive == true || disposed) return;
        await RunOpAsync(async ct =>
        {
            try
            {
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

                if (!string.IsNullOrWhiteSpace(hostMember.EnemyMask) && preferences.Mode != "regular")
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
                preferences.Save();
                IForgePreferenceFeedback.Save(SaveCompanionPrefs, PreferenceSaveFailed);
                SyncHostMutatorFile();

                bool modsSynced = false;
                if (player != null)
                {
                    await player.ApplySelectionAsync(ct);
                    if (desiredBits != null)
                    {
                        var activePackMode = preferences.Mode == "regular"
                            ? "regular"
                            : preferences.Mode == "empire" ? "empire" : preferences.DeltaSquad ? "commandos" : "clonedivers";
                        await player.SyncOptionalMaskAsync(desiredBits, activePackMode, ct);
                    }
                    modsSynced = true;
                }

                ScheduleSizeEstimate(preferences.Mode);
                var localHash = ComputeSquadMatchHash();
                var hostHash = (hostMember.MatchHash ?? "").Trim();
                bool packNeedsApply = modsSynced && preferences.Mode != "regular" && player != null && !player.CanLaunch;
                var packSuffix = packNeedsApply ? " Appearance pack needs apply before drop." : "";

                if (!modsSynced)
                {
                    toastNotice = $"Saved {hostMember.Player}'s mode & Battle Director; connect Forge to sync gameplay mods.";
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
                SyncSquadPresenceAndLobby(forcePresence: true);

                if (packNeedsApply && !disposed)
                {
                    Notify();
                    var prepareNow = await confirmAsync(new ForgeConfirmRequest(
                        "Prepare Matched Pack Now?",
                        $"Your squad settings match {hostMember.Player}, but the {ForgeSquadLobbyHelper.FormatModeDisplay(preferences.Mode)} appearance pack on disk does not match your new faction or enemy roster yet.\n\nPrepare and verify the matched pack now before dropping?",
                        "Prepare Pack Now",
                        "Later"));
                    if (prepareNow && !disposed && await PrepareAsync(ct))
                    {
                        UiSoundEffects.PlayCompletion();
                        requestAttention?.Invoke();
                    }
                }
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                throw;
            }
        }, preserveNotice: true);
        Notify();
    }

    public async Task SetGalacticWarAsync(string warMode)
    {
        if (preview || operations.Busy || player?.SessionActive == true) return;
        if (warMode is not ("hellforge" or "open" or "live" or "custom" or "frozen")) return;
        try
        {
            preferences.GalacticWar = warMode;
            preferences.Save();
            if (player != null)
            {
                await RunOpAsync(async ct =>
                {
                    try { await player.SetGalacticWarAsync(warMode, ct); }
                    catch (Exception e) when (e is not OperationCanceledException)
                    {
                        ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
                        throw;
                    }
                });
            }
        }
        catch (Exception e) { toastNotice = "Couldn't update Galactic War mode: " + e.Message; ReportLauncherOp("mode_switch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message); }
        Notify();
    }

    public async Task ApplyCustomizationNowAsync()
    {
        if (preview || operations.Busy || player == null || player.SessionActive) return;
        await RunOpAsync(async ct =>
        {
            if (await PrepareAsync(ct))
            {
                UiSoundEffects.PlayCompletion();
                requestAttention?.Invoke();
            }
        });
    }

    public async Task AcceptStepDownAsync()
    {
        var banner = ResolveStepDownBanner();
        if (banner == null || preview || operations.Busy || player?.SessionActive == true) return;
        preferences.SnoozedPacingTier = null;
        await SetPerformanceTierAsync(banner.NextTierId);
        toastNotice = $"Switched to {banner.NextTierDisplayName} performance preset.";
        Notify();
        if (player != null && !player.CanLaunch)
            await ApplyCustomizationNowAsync();
    }

    public void DismissStepDownBanner()
    {
        if (preferences.PendingStepDownIsPacing)
            preferences.SnoozedPacingTier = CurrentConcreteTier();
        preferences.PendingStepDownReason = null;
        preferences.LastStepDownSuggestedTier = null;
        preferences.PendingStepDownIsPacing = false;
        if (!preview) { try { preferences.Save(); } catch { } }
        Notify();
    }

    public Task InstallSelfShortcutsAsync() => Task.CompletedTask;
    public void DismissSelfInstallBanner() { }

    internal HttpClient? ReleaseNotesClient { get; init; }
    public Task<WhatsNewResult> FetchWhatsNewAsync(string? versionOrTag, CancellationToken ct = default)
    {
        if (launcherUpdate?.Available is { Tag: { Length: > 0 } tag } offer && offer.Version == versionOrTag)
            versionOrTag = tag;
        return WhatsNewFetcher.FetchAsync(versionOrTag, ct, ReleaseNotesClient, isLinux: true);
    }

    public void ToggleSoundEffects()
    {
        preferences.SoundEffectsEnabled = !preferences.SoundEffectsEnabled;
        if (!preview)
        {
            UiSoundEffects.Enabled = preferences.SoundEffectsEnabled;
            IForgePreferenceFeedback.Save(() => preferences.Save(), PreferenceSaveFailed);
        }
        Notify();
    }

    public void SetDiscordRpcEnabled(bool enabled)
    {
        preferences.DiscordRpcEnabled = enabled;
        discordRpc.Enabled = !preview && enabled;
        UpdateDiscordPresence(running: player?.SessionActive == true);
        if (!preview) IForgePreferenceFeedback.Save(() => preferences.Save(), PreferenceSaveFailed);
        Notify();
    }

    public void SetMinimizeToTray(bool enabled)
    {
        preferences.MinimizeToTray = enabled;
        if (!preview) IForgePreferenceFeedback.Save(() => preferences.Save(), PreferenceSaveFailed);
        Notify();
    }

    public async Task TriggerPrimaryActionAsync()
    {
        if (preview) return;
        if (operations.Busy)
        {
            if (activeProgress?.CanCancel == true) workCts?.Cancel();
            return;
        }
        var action = primaryAction;
        bool autoLaunchAfterPrepare = action == ForgeAction.Prepare &&
                                      player?.State?.Account?.Imported == true &&
                                      player?.State?.Status.RecoveryProblem == null;
        retryAction = action is ForgeAction.Setup or ForgeAction.Connect ? action : ForgeAction.Refresh;
        await RunOpAsync(async ct =>
        {
            switch (action)
            {
                case ForgeAction.Setup: await SetupAsync(ct); break;
                case ForgeAction.Connect: await ConnectAsync(ct); break;
                case ForgeAction.EndSession:
                    await EndSessionAsync(ct);
                    break;
                case ForgeAction.Launch:
                    await LaunchCoreAsync(ct);
                    break;
                case ForgeAction.Manager: await player!.OpenManagerAsync(ct); break;
                case ForgeAction.Prepare:
                    var preparedOk = await PrepareAsync(ct);
                    if (preparedOk && autoLaunchAfterPrepare && player?.CanLaunch == true)
                        await LaunchCoreAsync(ct);
                    else if (preparedOk)
                    {
                        UiSoundEffects.PlayCompletion();
                        requestAttention?.Invoke();
                    }
                    break;
                case ForgeAction.Import:
                case ForgeAction.Sync: await FinishAccountAsync(ct, action); break;
                case ForgeAction.Refresh:
                    if (player == null) await ConnectAsync(ct);
                    else await RefreshPlayerAsync(background: false);
                    break;
            }
        });
    }

    async Task LaunchCoreAsync(CancellationToken ct)
    {
        if (player == null) return;
        var started = Stopwatch.GetTimestamp();
        try
        {
            if (!preview && !string.IsNullOrWhiteSpace(player.ResolvedInstallRoot) &&
                player.State?.Status.Running != true && !IsGameProcessRunning() &&
                LinuxStaleSessionGuard.HasCrashedIncompleteSession(player.ResolvedInstallRoot))
            {
                var preCleaned = LinuxStaleSessionGuard.CleanupStaleOrphans(player.ResolvedInstallRoot);
                if (preCleaned.Count > 0)
                    LinuxSupport.Record("stale-session-cleanup", $"Cleaned {preCleaned.Count} post-crash orphaned session wrapper(s) before launch: {string.Join(", ", preCleaned)}");
            }
            SyncHostMutatorFile(requireInstall: true);
            SetProgress(new(ForgeTacticalCopy.LaunchingHeadline, ForgeTacticalCopy.LaunchingDetail, IsIndeterminate: true, CanCancel: false));
            await player.LaunchAsync(ct);
            ObserveRunningSession(fresh: true);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("launch", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
    }

    async Task EndSessionAsync(CancellationToken ct, bool cancelledLaunch = false)
    {
        await player!.EndSessionAsync(ct);
        if (player.SessionActive)
        {
            // Stop succeeded for our run, but the refreshed status belongs
            // to a new one. Do not attribute a completion to the active run.
            ObserveRunningSession(fresh: true);
            toastNotice = "Another Forge session is active.";
            return;
        }
        await HandleSessionEndedAsync(player.ResolvedInstallRoot ?? preferences.InstallRoot, player.State?.Status);
        if (cancelledLaunch) toastNotice = "Launch cancelled and Forge cleanup is complete.";
    }

    public async Task TriggerSecondaryActionAsync()
    {
        if (preview || operations.Busy) return;
        if (player is { SessionActive: true, OwnsSession: true } && !SyncGameProcessObserved(true, player.State?.Status))
        {
            await RunOpAsync(async ct =>
            {
                SetProgress(new("Cancelling launch…", "Stopping staging and completing sandbox cleanup…", IsIndeterminate: true, CanCancel: false));
                await EndSessionAsync(ct, cancelledLaunch: true);
            });
            return;
        }
        if (player is { RequestedAccountSync: true, SessionActive: false })
        {
            player.ResumeAccountSync(null);
            toastNotice = "Stopped waiting for sync. Finish any active capture and cleanup in HellForge.";
            Notify();
            return;
        }
        await LocateInstallAsync();
    }

    public Task TriggerUpdateBannerActionAsync()
    {
        if (launcherUpdate == null || preview) return Task.CompletedTask;
        try { LauncherUpdates.OpenRelease(launcherUpdate); updateFailed = false; updateDeferred = true; }
        catch (Exception ex) { updateFailed = true; failureDetail = ex.ToString(); ReportLauncherOp("self_update", "failed", SquadReportClient.ClassifyLauncherError(ex), ex.Message); }
        Notify();
        return Task.CompletedTask;
    }

    public void DismissUpdateBanner() { updateDeferred = true; updateFailed = false; Notify(); }

    public void OpenSteamLibrary()
    {
        if (preview) return;
        try
        {
            var game = GameLocator.NormalizeGameDir(Settings.Load().GamePath) ?? GameLocator.AutoDetect()
                ?? throw new InvalidOperationException("Open your usual Steam client manually. No installed HD2 library was found.");
            toastNotice = "Opened HD2 library in " + LinuxPlatform.OpenGameLibrary(game) + ".";
        }
        catch (Exception e) { toastNotice = e.Message; }
        Notify();
    }

    Task ConnectAsync(CancellationToken ct) => ConnectCoreAsync(ct, reportFailure: true);

    async Task ConnectCoreAsync(CancellationToken ct, bool reportFailure)
    {
        retryAction = ForgeAction.Connect;
        if (player is { Disconnected: true }) { var lost = player; player = null; await syncHandoff.ReleaseAsync(lost); }
        if (player != null) throw new InvalidOperationException("Close this launcher before switching its active Forge installation.");
        SetProgress(new("Connecting to HellForge", "Starting isolated Linux namespace bridge…", IsIndeterminate: true));
        try
        {
            await syncHandoff.ConnectAsync(() => LinuxForgePlayer.ConnectAsync(preferences, resources, ct), p => player = p, ct);
        }
        catch (Exception e) when (reportFailure && e is not OperationCanceledException)
        {
            ReportLauncherOp("bridge_connect", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message);
            throw;
        }
        if (player?.SessionActive == true)
            ObserveRunningSession(fresh: true);
        else
        {
            ResetSessionObservation();
            timer.Interval = TimeSpan.FromSeconds(5);
            UpdateDiscordPresence(running: false);
            if (player?.State?.Status is { HasRun: true } st)
            {
                var root = player.ResolvedInstallRoot ?? preferences.InstallRoot;
                var tier = CurrentConcreteTier();
                lastTriage = await Task.Run(() => CrashTriage.AnalyzeLastSession(root, st, tier), ct);
            }
        }
        ScheduleSizeEstimate();
    }

    async Task SetupAsync(CancellationToken ct)
    {
        var started = Stopwatch.GetTimestamp();
        try
        {
            if (player?.SessionActive == true) throw new InvalidOperationException("End the Forge session before setup.");
            if (player != null) { var existing = player; player = null; await syncHandoff.ReleaseAsync(existing); }
            var throttler = new ProgressThrottler(p => SetProgress(p));
            var result = await LinuxForgeBootstrap.InstallAsync(preferences.InstallRoot, null, throttler.AsProgress(), ct);
            preferences.InstallRoot = result;
            preferences.Save();
            await ConnectCoreAsync(ct, reportFailure: false);
            ReportLauncherOp("setup_install", "ok", summary: "Linux Forge bootstrap and namespace bridge ready.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("setup_install", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
        requestedSetup = true;
        if (ForgeWindowFlow.ShouldPrepareAfterSetup(requestedSetup, player)) { requestedSetup = false; _ = await PrepareAsync(ct); }
    }

    async Task RunTrackedImportAsync(CancellationToken ct)
    {
        if (player == null) return;
        var started = Stopwatch.GetTimestamp();
        try
        {
            await player.ImportAsync(ct, SetProgress);
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("account_sync", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
        toastNotice = player.State?.Account?.Message;
        if (player.State?.Account?.Imported == true)
        {
            UiSoundEffects.PlayCompletion();
            ReportLauncherOp("account_sync", "ok", summary: "HD2 account imported.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
        else
        {
            ReportLauncherOp("account_sync", "failed", "AccountImportIncomplete", toastNotice ?? "Account import did not finish.", Stopwatch.GetElapsedTime(started).TotalSeconds);
        }
    }

    async Task RefreshPlayerAsync(bool background)
    {
        if (player == null) return;
        // The poll just verified the capture. Import rechecks the live session,
        // owner and seal at the bridge, then refreshes the resulting player state.
        if (!background && player.NeedsAccountImport)
        {
            await RunTrackedImportAsync(lifetime.Token);
        }
        else
        {
            await player.RefreshAsync(lifetime.Token, preserveError: background, allowImport: false);
            if (!background && player.NeedsAccountImport)
                await RunTrackedImportAsync(lifetime.Token);
        }
        if (player.SessionActive)
            ObserveRunningSession();
        else if (sessionWasActive)
        {
            await HandleSessionEndedAsync(player.ResolvedInstallRoot ?? preferences.InstallRoot, player.State?.Status);
        }

        if (!background && ForgeWindowFlow.ShouldPrepareAfterSetup(requestedSetup, player))
        {
            requestedSetup = false;
            _ = await PrepareAsync(lifetime.Token);
        }
        SyncSquadPresenceAndLobby();
    }

    async Task FinishAccountAsync(CancellationToken ct, ForgeAction action = ForgeAction.Prepare, bool explicitResync = false)
    {
        if (player == null) return;
        ct.ThrowIfCancellationRequested();
        // Home and Settings can be a poll behind. Preparation already ends with a status read.
        var waiting = player.RequestedAccountSync;
        if (action == ForgeAction.Sync && (waiting || player.State?.Account is not { Captured: true, Imported: false }))
            await player.RefreshAsync(ct, allowImport: false);
        ct.ThrowIfCancellationRequested();
        if (player.SessionActive || IsGameProcessRunning())
            throw new InvalidOperationException(AccountSyncTracker.CloseForImport);
        if (player.State?.Account is { Captured: true, Imported: false })
        {
            await RunTrackedImportAsync(ct);
        }
        else if (waiting)
        {
            // A status read can also finish the outstanding request. Don't start another one.
            toastNotice = player.RequestedAccountSync ? ForgePresentation.SyncInstructions : player.State?.Account?.Message;
        }
        else if (action != ForgeAction.Import && (explicitResync || player.State?.Account?.Imported != true))
        {
            SetProgress(new("Starting HD2 sync", "Selecting your Forge profile and opening Account sync…", IsIndeterminate: true));
            await player.BeginAccountSyncAsync(ct);
            toastNotice = ForgePresentation.SyncInstructions;
        }
    }

    /// <summary>Deterministic Linux loadout preparation (QA Bugfix #2: files, GB, MB/s, ETA, ProgressThrottler + SpeedTracker).</summary>
    async Task<bool> PrepareAsync(CancellationToken ct)
    {
        if (player == null) return false;
        var started = Stopwatch.GetTimestamp();
        string packSummary;
        try
        {
            if (player.State?.Status.RecoveryProblem != null)
            {
                SetProgress(new("Recovering previous setup", "Restoring interrupted transaction…", IsIndeterminate: true, CanCancel: false));
                if (player.State.Status.RecoveryProblem.StartsWith("Gameplay", StringComparison.Ordinal))
                    await player.RecoverGameplayAsync(ct);
                else
                    await player.RecoverAppearanceAsync(ct);
                ReportLauncherOp("pack_apply", "recovered", summary: "Recovered interrupted transaction.", durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
                return false;
            }

            var throttler = new ProgressThrottler(p => SetProgress(p));
            SyncHostMutatorFile();
            await player.InstallGameplayAsync(null, ct, throttler.AsProgress());
            SyncHostMutatorFile();

            if (preferences.Mode == "regular")
            {
                await player.PrepareAppearanceAsync(null, false, null, ct, throttler.AsProgress());
                packSummary = "Regular HellForge is ready to play.";
            }
            else if (await player.ActivateInstalledAsync(ct, SetProgress))
            {
                if (ct.IsCancellationRequested)
                {
                    toastNotice = "Mode applied. The rest of setup was cancelled.";
                    ScheduleSizeEstimate();
                    return false;
                }
                packSummary = "Activated installed Star Wars pack.";
            }
            else
            {
                var plan = await player.PlanAppearanceAsync(null, ct, throttler.AsProgress());
                if (plan.Missing.Count > 0)
                {
                    var bytes = plan.Missing.Sum(f => f.Size);
                    requestAttention?.Invoke();
                    var ok = await confirmAsync(new ForgeConfirmRequest(
                        "Download Star Wars Pack?",
                        $"Download {Pack.FormatBytes(bytes)} ({plan.Missing.Count} files) of verified appearance assets? {plan.Local.Count} local files will be reused.",
                        $"Download ({Pack.FormatBytes(bytes)})",
                        "Cancel"));
                    if (!ok) return false;
                }
                await player.PrepareAppearanceAsync(plan, true, null, ct, throttler.AsProgress());
                packSummary = "Star Wars loadout installed and verified.";
            }
        }
        catch (Exception e) when (e is not OperationCanceledException)
        {
            ReportLauncherOp("pack_apply", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
            throw;
        }
        ReportLauncherOp("pack_apply", "ok", summary: packSummary, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
        await FinishAccountAsync(ct);
        ScheduleSizeEstimate();
        return !ct.IsCancellationRequested;
    }

    public async Task CleanCacheAsync()
    {
        var initialRoot = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        if (preview || operations.Busy || string.IsNullOrWhiteSpace(initialRoot) || player?.SessionActive == true)
            return;
        await RunOpAsync(async ct =>
        {
            var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
            if (string.IsNullOrWhiteSpace(root) || player?.SessionActive == true)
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
        if (preview || operations.Busy || player == null || player.SessionActive)
            return;
        await RunOpAsync(async ct =>
        {
            var started = Stopwatch.GetTimestamp();
            try
            {
                var throttler = new ProgressThrottler(p => SetProgress(p));
                throttler.Report(new("Verifying Forge installation", "Checking HellForge 0.5.0-beta & build 25480438…", 1, 5, CanCancel: true));
                await player.RefreshAsync(ct);

                if (player.State?.Status.RecoveryProblem != null)
                {
                    if (player.State.Status.RecoveryProblem.StartsWith("Gameplay", StringComparison.Ordinal))
                        await player.RecoverGameplayAsync(ct);
                    else
                        await player.RecoverAppearanceAsync(ct);
                }

                var presetTag = SquadFingerprint.ExtractCatalogPrefix();
                throttler.Report(new("Verifying gameplay preset", $"Checking {HellForgeGameplayCatalog.Current.Artifacts.Count}-mod {presetTag} hashes and load order…", 2, 5, CanCancel: true));
                await player.InstallGameplayAsync(null, ct, throttler.AsProgress());
                SyncHostMutatorFile();

                throttler.Report(new("Verifying active pack", preferences.Mode == "regular" ? "Checking Regular configuration…" : "Checking Star Wars pack integrity…", 3, 5, CanCancel: true));
                if (preferences.Mode == "regular")
                {
                    await player.PrepareAppearanceAsync(null, false, null, ct, throttler.AsProgress());
                }
                else
                {
                    var plan = await player.PlanAppearanceAsync(null, ct, throttler.AsProgress());
                    await player.PrepareAppearanceAsync(plan, true, null, ct, throttler.AsProgress());
                }

                var root = player.ResolvedInstallRoot ?? preferences.InstallRoot;
                throttler.Report(new("Cleaning stale caches", "Reclaiming disk space from old backups and partial files…", 5, 5, CanCancel: false));
                var freed = await ForgeDiskManager.CleanSafeFilesAsync(root, ct);

                UiSoundEffects.PlayCompletion();
                requestAttention?.Invoke();
                var summary = freed > 0
                    ? $"Verified Forge, {presetTag} gameplay preset, and active pack; freed {Pack.FormatBytes(freed)}."
                    : $"All checks passed — Forge, {presetTag} gameplay preset, and active pack are healthy.";
                toastNotice = summary;
                updateMessage = summary;
                ScheduleSizeEstimate();
                ReportLauncherOp("verify_repair", "ok", summary: summary, durationSec: Stopwatch.GetElapsedTime(started).TotalSeconds);
            }
            catch (Exception e) when (e is not OperationCanceledException)
            {
                ReportLauncherOp("verify_repair", "failed", SquadReportClient.ClassifyLauncherError(e), e.Message, Stopwatch.GetElapsedTime(started).TotalSeconds);
                throw;
            }
        });
    }

    public Task EnterSetupAsync() => Task.CompletedTask;
    public void ExitSetup() => SetupVisibilityChanged?.Invoke(false);
    public void ReturnToSetupDriveSelection() { }
    public void SelectSetupDrive(string driveRoot) { }
    public Task BrowseSetupFolderAsync(bool existing) => Task.CompletedTask;
    public Task SetSetupTextureAsync(string texture) => Task.CompletedTask;
    public Task TriggerSetupPrimaryActionAsync() => Task.CompletedTask;
    public Task SkipSetupAccountSyncAsync() => Task.CompletedTask;
    public void CancelSetupWork() { }
    public Task OpenOfficialSetupFallbackAsync() => Task.CompletedTask;

    public async Task LocateInstallAsync()
    {
        if (preview || operations.Busy || player != null) return;
        var picked = await pickFolderAsync("Separate HellForge installation inside the prefix C: drive");
        if (string.IsNullOrWhiteSpace(picked)) return;
        preferences.InstallRoot = picked;
        if (LinuxForgeBootstrap.ExistingRoot(picked) != null) preferences.Save();
        await RunOpAsync(ConnectAsync);
    }

    public void OpenInstallFolder()
    {
        var root = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        if (string.IsNullOrWhiteSpace(root) || !Directory.Exists(root)) return;
        try { Process.Start(new ProcessStartInfo("xdg-open", root) { UseShellExecute = false }); } catch { }
    }

    public async Task OpenManagerAsync()
    {
        if (preview || operations.Busy) return;
        await RunOpAsync(async ct =>
        {
            if (player != null) await player.OpenManagerAsync(ct);
            else await SetupAsync(ct);
        });
    }

    public async Task SyncAccountFromSettingsAsync()
    {
        if (preview || operations.Busy || player == null) return;
        await RunOpAsync(ct => FinishAccountAsync(ct, ForgeAction.Sync, explicitResync: true));
    }

    public Task CheckUpdatesAsync() => CheckUpdatesCoreAsync(interactive: true);

    async Task CheckUpdatesCoreAsync(bool interactive)
    {
        if (preview || checkingUpdates || operations.Busy || disposed) return;
        checkingUpdates = true;
        Notify();
        try
        {
            launcherUpdate = await new LauncherUpdates().CheckAsync(lifetime.Token, force: interactive);
            if (disposed) return;
            if (interactive)
            {
                updateDeferred = false;
                updateFailed = false;
                updateMessage = launcherUpdate.Available == null
                    ? (launcherUpdate.CheckSucceeded ? $"Up to date (v{AppInfo.Version})" : "Couldn't check updates right now.")
                    : $"Launcher v{launcherUpdate.Available.Version} is available.";
            }
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) { if (interactive) { failureDetail = ex.ToString(); updateMessage = "Update check failed."; ReportLauncherOp("self_update", "failed", SquadReportClient.ClassifyLauncherError(ex), ex.Message); } }
        finally { checkingUpdates = false; if (!disposed) Notify(); }
    }

    public async Task<ForgeDiagnosticsState> GetDiagnosticsAsync(CancellationToken ct = default)
    {
        var context = GetHomeState().DiagnosticsContext;
        var st = player?.State?.Status;
        var installRoot = player?.ResolvedInstallRoot ?? preferences.InstallRoot;
        bool hasInstall = !preview && !string.IsNullOrWhiteSpace(installRoot) && Directory.Exists(installRoot);
        var disk = preview
            ? new ForgeDiskAnalysis(75_161_927_680, 10_952_166_604, 891_289_600, 419_430_400, 12_582_912, 87_437_397_196, 891_289_600)
            : hasInstall
                ? await Task.Run(() => ForgeDiskManager.Analyze(installRoot), ct)
                : new ForgeDiskAnalysis(0, 0, 0, 0, 0, 0, 0);

        ct.ThrowIfCancellationRequested();
        if (context != GetHomeState().DiagnosticsContext)
            throw new InvalidOperationException("Settings changed while the disk report was loading.");
        var matchHash = ComputeSquadMatchHash();
        var tier = CurrentConcreteTier();
        var triage = lastTriage ?? (hasInstall ? await Task.Run(() => CrashTriage.AnalyzeLastSession(installRoot, st, tier), ct) : null);
        if (context != GetHomeState().DiagnosticsContext)
            throw new InvalidOperationException("Settings changed while the session report was loading.");
        var reportInput = new DiscordReportInput(
            AppVersion: AppInfo.Version,
            Platform: "Linux",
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
            new("HellForge", st?.Version ?? (player == null ? "Not connected" : "Connected"), Healthy: st != null && st.CompatibilityProblem == null, Warning: st == null),
            new("Game Copy", st?.GameCopyReady == true ? $"Build {st.Build}" : "Not ready", Healthy: st?.GameCopyReady == true, Warning: st == null),
            new("Squad Match", matchHash, Healthy: true),
            new("Account Sync", player?.State?.Account?.Imported == true ? "Imported" : "Not synced", Healthy: player?.State?.Account?.Imported == true, Warning: player?.State?.Account?.Imported != true)
        };

        var diskSummary = ForgeTacticalCopy.FormatDiskUsageSummary(disk, preview || hasInstall);
        var sb = new StringBuilder();
        sb.AppendLine($"Launcher: Clonedivers Forge Linux v{AppInfo.Version}");
        sb.AppendLine($"Squad Match: {matchHash}");
        sb.AppendLine($"Installation: {installRoot ?? "Not connected"}");
        sb.AppendLine($"Disk Usage: {diskSummary}");
        sb.AppendLine($"Mode: {preferences.Mode} · EnemySkin={preferences.EnemySkin} · SquidSkin={preferences.SquidSkin} · Delta={preferences.DeltaSquad} · PerfTier={preferences.PerformanceTier} · Texture={preferences.Texture}");
        sb.AppendLine($"Host Rules: Theater={preferences.HostTheaterPreset} · Director={battleDirectorMode} · Chaos={preferences.HostChaosIntensity} · HeavySeaf={preferences.HostHeavySeaf} · FasterCorpseCleanup={preferences.HostFasterCorpseCleanup} · LegoArcade={legoArcadeEnabled} · TacticalRadio={tacticalRadioComms} ({tacticalRadioVolumePct}%) · Walker={(walkerStartFirstPerson ? "1P" : "3P")}/{walkerHudOpacityPct}%/0x{walkerToggleVk:X2} · Melee={dedicatedMeleeWeapon}");
        var swapPart = cachedHardware.SwapGb > 0 ? $", {cachedHardware.SwapGb:0.#} GB Swap" : "";
        sb.AppendLine($"Hardware: {cachedHardware.GpuName} ({cachedHardware.VramGb:0.#} GB VRAM, {cachedHardware.RamGb:0.#} GB RAM{swapPart})");
        if (!preview) sb.AppendLine($"Memory Telemetry: {memoryTracker.FormatSummaryLine()}");
        sb.AppendLine($"Diagnostics: {operations.FailureDetail ?? failureDetail ?? operations.Error ?? player?.Error ?? st?.LastFailure ?? st?.LastNotice ?? player?.State?.Detail ?? "none"}");
        if (reportPath != null) sb.AppendLine("Support report saved: " + reportPath);

        bool idleConnected = !preview && !operations.Busy && player != null && player.SessionActive != true;

        return new ForgeDiagnosticsState(
            InstallRoot: installRoot,
            AppVersion: AppInfo.Version,
            AccountSummary: player?.State?.Account?.Message ?? "One-way account import: HD2 → Forge. Forge rewards stay local.",
            HealthChecks: health,
            RawReportText: sb.ToString(),
            DiscordReportText: discordReport,
            DiskUsageSummary: diskSummary,
            CanOpenManager: !preview && !operations.Busy && player?.SessionActive != true,
            CanSyncAccount: idleConnected,
            CanCheckUpdates: !preview && !operations.Busy && !checkingUpdates,
            CanOpenSetup: false,
            CanCleanCache: !preview && !operations.Busy && hasInstall && player?.SessionActive != true,
            CanVerifyAndRepair: idleConnected,
            IsCheckingUpdates: checkingUpdates,
            UpdateMessage: updateMessage,
            SoundEffectsEnabled: preferences.SoundEffectsEnabled,
            DiscordRpcEnabled: preferences.DiscordRpcEnabled,
            MinimizeToTray: preferences.MinimizeToTray,
            AfterActionReportText: afterActionReport);
    }

    public Task<string?> SaveSupportReportAsync()
    {
        if (preview) return Task.FromResult<string?>(null);
        var memory = memoryTracker.ExportReport();
        var output = LinuxSupport.SaveReport(null, new Settings(), forge: new LinuxSupport.ForgeReport(
            preferences.InstallRoot, preferences.Mode, player?.State,
            operations.FailureDetail ?? failureDetail ?? operations.Error ?? player?.Error,
            memory.Summary) { MemoryHistory = memory.History });
        reportPath = output;
        Notify();
        return Task.FromResult<string?>(output);
    }

    public async ValueTask DisposeAsync()
    {
        if (disposed) return;
        disposed = true;
        timer.Stop();
        await operations.StopPollingAsync();
        try { await discordRpc.DisposeAsync(); }
        finally
        {
            try { if (player != null) await player.DisposeAsync(); }
            finally
            {
                using (lifetime) lifetime.Cancel();
            }
        }
    }
}

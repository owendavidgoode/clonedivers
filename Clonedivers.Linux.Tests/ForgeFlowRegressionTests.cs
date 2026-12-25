using System.Reflection;
using System.Text.Json;
using Clonedivers;

internal static class ForgeFlowRegressionTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        check(ForgePresentation.SyncInstructions.Contains("Leave Apply import and auto-apply off"), "Linux sync instructions warn against both official import options");
        var wasRunning = Game.IsRunningCheck;
        try
        {
            Game.IsRunningCheck = () => false;
            var progress = new List<OperationProgress>();
            var staged = new Connection { Account = new(true, false, "Sealed") };
            await using (var importing = new LinuxForgePlayer(staged, new()))
                await importing.ImportAsync(default, progress.Add);
            check(progress.Select(p => p.ItemIndex).SequenceEqual(new[] { 1, 2 }) &&
                progress.All(p => p.ItemCount == 2 && p.Percent == null) && staged.StatusReads == 1 && staged.Imports == 1,
                "Linux shows the import and confirmation phases without synthetic percentages or additional bridge requests");
            var connection = new Connection();
            var player = new LinuxForgePlayer(connection, new());
            progress.Clear();
            check(!await player.ActivateInstalledAsync(default, progress.Add) &&
                progress.Single() is { Stage: "Checking installed pack", IsIndeterminate: true, CanCancel: false } && connection.ModeWrites == 1,
                "installed check starts immediately and reports no fictitious percent or extra selection");
            await CommittedActivationAsync(root, check);
            await SessionReportOptOutAsync(root, check);
            await player.RefreshAsync(); await player.BeginAccountSyncAsync(); await player.RefreshAsync();
            check(player.RequestedAccountSync && ForgePresentation.Resolve(player.State, connected: true, syncing: player.RequestedAccountSync).Action == ForgeAction.Refresh,
                "a requested sync waits while no verified capture is available");
            Game.IsRunningCheck = () => true;
            connection.Account = new(true, false, "Your HD2 capture is ready."); await player.RefreshAsync();
            check(player.RequestedAccountSync && connection.Imports == 0, "a captured account waits for HD2 to close before launcher import");
            connection.Account = new(false, false, "This character already has an official Forge import. Sync a fresh HD2 capture before linking it to Clonedivers; its earned Forge progress will be kept and an old capture will not be replayed.");
            Game.IsRunningCheck = () => false; await player.RefreshAsync();
            var refusal = ForgePresentation.Resolve(player.State, connected: true, syncing: player.RequestedAccountSync);
            check(!player.RequestedAccountSync && connection.Imports == 0, "native import followed by fresh-capture refusal leaves the Linux waiting state");
            check(refusal.Action == ForgeAction.Sync && refusal.Detail == connection.Account.Message, "fresh-capture refusal is visible and offers reopening account sync");
            await player.BeginAccountSyncAsync();
            check(player.RequestedAccountSync && connection.Managers == 2 && connection.Selections == 2, "retry sync reopens the official manager with the account selected");
            await player.RefreshAsync();
            check(player.RequestedAccountSync && connection.Imports == 0, "idle refresh between retry and capture keeps the pending request despite the old refusal");
            Game.IsRunningCheck = () => true; await player.RefreshAsync(); Game.IsRunningCheck = () => false;
            connection.Account = new(true, false, "Fresh capture ready.");
            var reads = connection.StatusReads;
            progress.Clear();
            await player.RefreshAsync(allowImport: true, progress: progress.Add);
            check(progress.Select(p => p.Stage).SequenceEqual(new[] { "Importing HD2 account", "Checking saved progress" }) &&
                progress.Select(p => p.ItemIndex).SequenceEqual(new[] { 1, 2 }) && connection.StatusReads == reads + 2,
                "foreground Check Account Sync discovers a seal and reports both phases with only discovery and confirmation reads");
            check(!player.RequestedAccountSync && player.State?.Account?.Imported == true && connection.Imports == 1,
                "fresh capture after refusal completes exactly one launcher import and leaves waiting");
            await player.RefreshAsync();
            check(connection.Imports == 1, "idle refresh does not repeat an already completed requested import");

            await player.LaunchAsync(); connection.FailCleanup = true;
            var failed = false;
            try { await player.EndSessionAsync(); } catch (ForgeCommandException) { failed = true; }
            check(failed && player.Error?.Contains("sandboxCopyBackError") == true, "End session retains the bridge cleanup failure");
            check(!player.OwnsSession && !player.SessionActive && !player.CanLaunch, "failed cleanup after stopped game releases the close guard without enabling play");
            await player.RefreshAsync();
            var failure = ForgePresentation.Resolve(player.State, connected: true, canLaunch: player.CanLaunch);
            check(failure.Headline == "Last session needs attention" && failure.Detail == connection.LastFailure && failure.Action == ForgeAction.Launch,
                "idle refresh keeps last failure visible while allowing retry when Forge reports ready");
            var unready = ForgePresentation.Resolve(player.State! with { Status = player.State!.Status with { GameCopyReady = false } }, connected: true);
            check(unready.Headline == "Finish Forge setup" && unready.Action == ForgeAction.Manager,
                "an old cleanup failure keeps unfinished game setup actionable");
            connection.LastFailure = null; connection.LastNotice = "The last exit matches HellForge's documented quit-time crash."; await player.RefreshAsync();
            var notice = ForgePresentation.Resolve(player.State, connected: true, canLaunch: player.CanLaunch);
            check(notice.Action == ForgeAction.Launch && notice.Detail == connection.LastNotice, "last session notice remains visible with the ready Launch action");
            connection.FailCleanup = false;
            await player.LaunchAsync();
            var original = connection.ActiveRunId;
            check(player.OwnsSession && original.HasValue, "the launching client keeps its own session");
            connection.ActiveRunId = null;
            await player.RefreshAsync();
            check(player.OwnsSession, "temporary missing run identity leaves cleanup available");
            connection.ActiveRunId = Guid.NewGuid();
            await player.RefreshAsync();
            check(!player.OwnsSession && player.SessionActive,
                "the Linux frontend relinquishes a replacement session without waiting for idle");
            connection.ActiveRunId = original;
            await player.RefreshAsync();
            check(!player.OwnsSession, "a returning stale status cannot reclaim an unrelated session");
            connection.Running = false;
            await player.RefreshAsync();
            await player.DisposeAsync();

            await ImportedAccountExplicitResync(check);
            await SettingsSyncBetweenPolls(check);
            await HomeImportDuringPoll(check);
            await VerifyRunHandoff(check);
        }
        finally { Game.IsRunningCheck = wasRunning; }
    }

    static async Task SessionReportOptOutAsync(string root, Action<bool, string> check)
    {
        var path = Path.Combine(root, "session-sharing.json");
        await File.WriteAllTextAsync(path, """{"Format":1,"DiscordRpcEnabled":false}""");
        var prefs = LinuxForgePreferences.Load(path);
        check(prefs.ShareSessionReports, "Linux keeps session sharing on for existing preferences without the setting");
        prefs.ShareSessionReports = false;
        prefs.Save(path);
        await using var host = new LinuxForgeHost(["--forge"], LinuxForgePreferences.Load(path));
        // Prove that the host never enters the uploader, even before background dispatch.
        typeof(LinuxForgeHost).GetField("squadReporter", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(host, null);
        var crash = new CrashTriageResult(CrashKind.UnexpectedCrash, 1, "Local crash advice", null, false, null, true, ["error: fixture"]);
        host.CompleteSessionTriage(crash, "high", 10d);
        check(!((Clonedivers.Ui.ISessionReportSettings)host).ShareSessionReports && host.GetHomeState().ToastNotice == crash.Summary,
            "Linux persists opt-out and retains crash advice without dispatching session or crash requests");
    }

    static async Task CommittedActivationAsync(string root, Action<bool, string> check)
    {
        var install = Path.Combine(root, "activation", "pfx", "drive_c", "Forge");
        Directory.CreateDirectory(Path.Combine(install, "mods"));
        var prefs = new LinuxForgePreferences { Mode = "empire", InstallRoot = install, DiscordRpcEnabled = false, SoundEffectsEnabled = false };
        var connection = new Connection { ActivationGate = new(TaskCreationOptions.RunContinuationsAsynchronously), Account = new(true, true, "Imported") };
        var player = new LinuxForgePlayer(connection, prefs);
        await using var host = new LinuxForgeHost(["--forge"], prefs);
        const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
        typeof(LinuxForgeHost).GetField("player", fields)!.SetValue(host, player);
        using var cancellation = new CancellationTokenSource();
        var progress = new List<OperationProgress>();
        var heartbeat = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var pending = player.ActivateInstalledAsync(cancellation.Token, p =>
        {
            progress.Add(p);
            if (progress.Count == 2) heartbeat.SetResult();
        });
        await heartbeat.Task.WaitAsync(TimeSpan.FromSeconds(10));
        cancellation.Cancel();
        connection.ActivationGate.SetResult(true);
        check(await pending && connection.StatusReads == 1 && player.CanLaunch && progress.All(p => !p.CanCancel),
            "installed activation stays non-cancellable through the heartbeat and refreshes a late commit");
        try { await player.ActivateInstalledAsync(cancellation.Token); throw new Exception("FAIL: cancelled activation started"); }
        catch (OperationCanceledException) { }
        check(connection.ModeWrites == 1 && connection.StatusReads == 1, "cancellation before dispatch prevents another installed switch");

        connection.OnActivate = () =>
        {
            connection.Account = new(true, false, "Fresh capture");
            player.ResumeAccountSync(new(false, false, install));
            ((CancellationTokenSource)typeof(LinuxForgeHost).GetField("workCts", fields)!.GetValue(host)!).Cancel();
        };
        await host.ApplyCustomizationNowAsync();
        var notice = host.GetHomeState().ToastNotice;
        check(notice?.StartsWith("Mode applied") == true && connection.Imports == 0 && player.NeedsAccountImport,
            $"a late cancellation acknowledges the applied mode and leaves account import pending (notice={notice}, imports={connection.Imports})");
    }

    static async Task HomeImportDuringPoll(Action<bool, string> check)
    {
        var prefs = new LinuxForgePreferences { DiscordRpcEnabled = false };
        var connection = new Connection { Account = new(true, false, "Verified capture") };
        var player = new LinuxForgePlayer(connection, prefs);
        await player.RefreshAsync();
        await using var host = new LinuxForgeHost(["--forge"], prefs);
        const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
        typeof(LinuxForgeHost).GetField("player", fields)!.SetValue(host, player);
        var operations = (ForgeOperations)typeof(LinuxForgeHost).GetField("operations", fields)!.GetValue(host)!;
        check(host.GetHomeState().PrimaryActionLabel == "FINISH ACCOUNT SYNC", "Linux Home offers import only");
        int updates = 0;
        host.StateChanged += () => updates++;
        await host.SelectModeAsync(prefs.Mode);
        check(updates == 0 && connection.StatusReads == 1 && connection.ModeWrites == 0,
            "reselecting the active Linux card skips work, bridge selection and status");
        check(ForgePresentation.FailureSummary(AccountSyncTracker.ImportBusy) == AccountSyncTracker.ImportBusy &&
            ForgePresentation.FailureSummary(AccountSyncTracker.CleanupBusy) == AccountSyncTracker.CleanupBusy,
            "Linux preserves specific capture and cleanup recovery guidance from the bridge");
        connection.StatusGate = new(TaskCreationOptions.RunContinuationsAsynchronously);
        var poll = operations.RefreshAsync(() => player.RefreshAsync(allowImport: false), () => { });
        var click = host.TriggerPrimaryActionAsync();
        check(!poll.IsCompleted && !click.IsCompleted, "Linux import click waits for background status");
        connection.Account = new(false, false, "Missing capture");
        connection.StatusGate.SetResult();
        await Task.WhenAll(poll, click);
        check(connection.Imports == 0 && connection.Managers == 0 && connection.Selections == 0 &&
            !player.RequestedAccountSync && host.GetHomeState().PrimaryActionLabel == "SYNC ACCOUNT",
            "Linux Home requires a new click to open sync after losing the seal");
        connection.Account = new(true, false, "Verified capture");
        await player.RefreshAsync();
        _ = host.GetHomeState();
        await host.TriggerPrimaryActionAsync();
        check(connection.Imports == 1 && connection.Managers == 0, "Linux Home still imports a verified capture once");

        connection.Account = new(false, false, "Missing capture");
        await player.RefreshAsync();
        check(host.GetHomeState().PrimaryActionLabel == "SYNC ACCOUNT", "Home offers sync before the new seal arrives");
        var reads = connection.StatusReads;
        connection.Account = new(true, false, "Sealed between Home polls");
        await host.TriggerPrimaryActionAsync();
        check(connection.StatusReads == reads + 2 && connection.Imports == 2 && connection.Managers == 0 &&
            connection.Selections == 0 && player.CanLaunch, "Home discovers and confirms a new capture without reopening HellForge");

        connection.OnSelect = () => ((CancellationTokenSource)typeof(LinuxForgeHost).GetField("workCts", fields)!.GetValue(host)!).Cancel();
        await host.SyncAccountFromSettingsAsync();
        check(host.GetHomeState().ToastNotice?.StartsWith("Operation cancelled") == true, "cancelled sync reports cancellation");
        connection.StatusGate = new(TaskCreationOptions.RunContinuationsAsynchronously);
        var next = host.OpenManagerAsync();
        check(!next.IsCompleted && host.GetHomeState().ToastNotice == null, "a new operation clears cancellation before status completes");
        connection.StatusGate.SetResult();
        await next;
        check(connection.Managers == 1 && player.CanLaunch && host.GetHomeState().ToastNotice == null,
            "a successful operation without a success toast leaves no stale cancellation");
    }

    static async Task SettingsSyncBetweenPolls(Action<bool, string> check)
    {
        var prefs = new LinuxForgePreferences { DiscordRpcEnabled = false };
        var connection = new Connection();
        var player = new LinuxForgePlayer(connection, prefs);
        await player.RefreshAsync();
        await using var host = new LinuxForgeHost(["--forge"], prefs);
        typeof(LinuxForgeHost).GetField("player", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(host, player);
        for (int attempt = 1; attempt <= 2; attempt++)
        {
            var scenario = attempt == 1 ? "first sync" : "resync";
            await host.SyncAccountFromSettingsAsync();
            check(player.RequestedAccountSync && connection.Managers == attempt, $"Settings starts one request for {scenario}");
            var reads = connection.StatusReads;
            connection.Account = new(true, false, "Sealed since the last poll");
            await host.SyncAccountFromSettingsAsync();
            check(player.CanLaunch && !player.RequestedAccountSync && connection.Imports == attempt &&
                connection.Selections == attempt && connection.Managers == attempt && connection.StatusReads == reads + 2 &&
                host.GetHomeState().ToastNotice == connection.Account.Message,
                $"Settings checks and confirms a pending capture in one click without reopening the manager during {scenario}");
        }
        connection.Account = new(false, false, "Missing capture");
        await player.RefreshAsync();
        await host.SyncAccountFromSettingsAsync();
        connection.Account = new(true, true, "Import completed elsewhere");
        await host.SyncAccountFromSettingsAsync();
        check(player.CanLaunch && connection.Managers == 3 && connection.Imports == 2 &&
            host.GetHomeState().ToastNotice == connection.Account.Message,
            "a receipt completing an outstanding request does not start another resync");
    }

    static async Task ImportedAccountExplicitResync(Action<bool, string> check)
    {
        var prefs = new LinuxForgePreferences { DiscordRpcEnabled = false };
        var connection = new Connection { Account = new(true, true, "Imported") };
        var player = new LinuxForgePlayer(connection, prefs);
        await player.RefreshAsync();
        await using var host = new LinuxForgeHost(["--forge"], prefs);
        var field = typeof(LinuxForgeHost).GetField("player", BindingFlags.Instance | BindingFlags.NonPublic)!;
        field.SetValue(host, player);
        await host.SyncAccountFromSettingsAsync();
        await player.RefreshAsync(allowImport: false);
        await host.SyncAccountFromSettingsAsync();
        check(connection.Selections == 1 && connection.Managers == 1 && player.RequestedAccountSync &&
            !player.CanLaunch && connection.Imports == 0, "Settings resync waits through the old imported status without reopening HellForge");
        var handoff = new ForgeSyncHandoff();
        await handoff.ReleaseAsync(player);
        player = await handoff.ConnectAsync(() => Task.FromResult(new LinuxForgePlayer(connection, prefs)),
            next => field.SetValue(host, next), default);
        check(player.RequestedAccountSync && connection.Imports == 0, "reconnecting with the old receipt keeps explicit resync pending");
        connection.Account = new(true, false, "Fresh verified capture");
        await player.RefreshAsync(allowImport: false);
        check(player.NeedsAccountImport && connection.Imports == 0, "background review only schedules the fresh import");
        var reads = connection.StatusReads;
        var foreground = (Task)typeof(LinuxForgeHost).GetMethod("RefreshPlayerAsync", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(host, [false])!;
        await foreground;
        check(connection.StatusReads == reads + 1 && connection.Imports == 1,
            "Linux poll sync budget: foreground escalation imports once and requests only post-import status");
        check(host.GetHomeState().ToastNotice == "Opened 1 owned Warbonds.", "the import outcome replaces stale sync instructions on the Linux home screen");
        await player.RefreshAsync();
        check(connection.Imports == 1 && !player.RequestedAccountSync && player.CanLaunch, "explicit resync imports exactly once and restores Launch");
        await host.SyncAccountFromSettingsAsync();
        connection.StatusGate = new(TaskCreationOptions.RunContinuationsAsynchronously);
        var poll = (Task)typeof(LinuxForgeHost).GetMethod("RefreshPlayerAsync", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(host, [true])!;
        check(!poll.IsCompleted, "resync status is outstanding before cancellation");
        await host.TriggerSecondaryActionAsync();
        connection.StatusGate.SetResult();
        await poll;
        check(host.GetHomeState().ToastNotice?.StartsWith("Stopped waiting for sync") == true,
            "a late poll with the old receipt preserves the Stop waiting notice");
        check(!player.RequestedAccountSync && player.CanLaunch && connection.Imports == 1, "stop waiting leaves the previous import intact");
        await host.SyncAccountFromSettingsAsync();
        connection.Account = new(true, false, "Another verified capture");
        await player.RefreshAsync(allowImport: false);
        _ = host.GetHomeState();
        await host.TriggerPrimaryActionAsync();
        check(player.CanLaunch && connection.Imports == 2 && !player.RequestedAccountSync,
            "manual Linux sync completion also imports exactly once");
        var opened = connection.Managers;
        connection.Account = new(true, false, "Sealed between polls");
        await host.SyncAccountFromSettingsAsync();
        check(connection.Managers == opened && connection.Imports == 3 && player.CanLaunch,
            "Settings imports a capture sealed since the last poll instead of reopening the manager");
        var work = typeof(LinuxForgeHost).GetField("workCts", BindingFlags.Instance | BindingFlags.NonPublic)!;
        connection.OnSelect = () => ((CancellationTokenSource)work.GetValue(host)!).Cancel();
        await host.SyncAccountFromSettingsAsync();
        check(!player.RequestedAccountSync && connection.Managers == opened && work.GetValue(host) == null &&
            host.GetHomeState() is { IsBusy: false, PrimaryActionEnabled: true } cancelled &&
            cancelled.ToastNotice?.StartsWith("Operation cancelled") == true,
            "cancellation during profile selection prevents manager handoff and frees the UI for retry");
        connection.OnSelect = null;
        await host.SyncAccountFromSettingsAsync();
        check(host.GetHomeState().ToastNotice == ForgePresentation.SyncInstructions, "retry replaces the cancellation notice");
        connection.Account = new(true, false, "Sealed during a mode change");
        await player.ApplySelectionAsync();
        check(connection.Managers == opened + 1 && connection.Imports == 3 && player.NeedsAccountImport,
            "immediate retry starts a new request and selection leaves import to foreground sync");
        await host.TriggerSecondaryActionAsync();
        await player.RefreshAsync();
        check(connection.Imports == 3 && !player.RequestedAccountSync,
            "Stop waiting after mode selection prevents the next refresh importing in the background");
    }

    static async Task VerifyRunHandoff(Action<bool, string> check)
    {
        var prefs = new LinuxForgePreferences { DiscordRpcEnabled = false, InstallRoot = null };
        var connection = new Connection { Account = new(true, true, "Imported") };
        var player = new LinuxForgePlayer(connection, prefs);
        await using var host = new LinuxForgeHost(["--forge"], prefs) { IsGameProcessRunning = () => true };
        const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
        FieldInfo Field(string name) => typeof(LinuxForgeHost).GetField(name, fields)!;
        Task Poll() => (Task)typeof(LinuxForgeHost).GetMethod("RefreshPlayerAsync", fields)!.Invoke(host, [true])!;
        Field("player").SetValue(host, player);
        await player.LaunchAsync();
        await Poll();

        var memory = (SessionMemoryTracker)Field("memoryTracker").GetValue(host)!;
        var earlier = DateTimeOffset.UtcNow.AddMinutes(-7);
        Field("sessionStartUtc").SetValue(host, earlier);
        memory.Ingest(new(earlier, new(1, 1, 0, 0, 0, 0), [new(123, "helldivers2", 1, 1, long.MaxValue, 0)]));
        host.IsGameProcessRunning = () => false;
        connection.ActiveRunId = null;
        await Poll();
        check(player.OwnsSession && (bool)Field("gameProcessObserved").GetValue(host)! &&
              memory.PeakGamePrivateBytes == long.MaxValue && Equals(Field("sessionStartUtc").GetValue(host), earlier),
              "a missing run ID preserves Linux launch observation, start time and memory history");
        connection.ActiveRunId = Guid.NewGuid();
        await Poll();
        check(!player.OwnsSession && player.SessionActive && !host.CanClose(out var reason) &&
              reason?.Contains("another Forge window") == true,
              "a new unowned run between polls starts in the pre-window state");
        check(memory.PeakGamePrivateBytes != long.MaxValue && memory.SampleCount == 1 &&
              Field("sessionStartUtc").GetValue(host) is DateTimeOffset start && start > earlier,
              "a replacement run gets fresh memory and duration even after an unknown run ID");

        connection.Running = false;
        await player.RefreshAsync();
        await player.LaunchAsync();
        await Poll();
        Field("gameProcessObserved").SetValue(host, false);
        connection.ReplaceAfterStop = true;
        await host.TriggerSecondaryActionAsync();
        check(player.SessionActive && !player.OwnsSession && connection.Stops == 1 &&
              (bool)Field("sessionWasActive").GetValue(host)! && Field("lastTriage").GetValue(host) == null &&
              Field("sessionStartUtc").GetValue(host) is DateTimeOffset && memory.SampleCount == 1,
              "a new run in the stop response is observed without reporting it as ended or stopping it");
    }

    sealed class Connection : IForgeConnection
    {
        internal ForgeAccountView Account = new(false, false, "Sync your account.");
        internal bool Running, FailCleanup, ReplaceAfterStop;
        internal int Stops;
        internal Guid? ActiveRunId;
        internal int Imports, Managers, Selections, StatusReads, ModeWrites;
        internal string? LastFailure, LastNotice;
        internal TaskCompletionSource? StatusGate;
        internal TaskCompletionSource<bool>? ActivationGate;
        internal Action? OnSelect, OnActivate;
        public async Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            object result = new { fixture = true };
            switch (args[0])
            {
                case "player-status":
                    StatusReads++;
                    if (StatusGate != null) await StatusGate.Task;
                    result = new {
                        status = new HellForgeStatus("/fixture", "0.5.0-beta", "25480438", true, true, Running, true, true, "observed", LastFailure, LastNotice),
                        ready = Account.Imported && !Running, detail = "Fixture ready", account = Account, mods = (object?)null,
                        activeRunId = Running ? ActiveRunId : null
                    }; break;
                case "select-mode": ModeWrites++; break;
                case "gameplay-status": result = Array.Empty<GameplayArtifact>(); break;
                case "activate-pack": OnActivate?.Invoke(); result = new { activated = ActivationGate != null && await ActivationGate.Task }; break;
                case "select-account": Selections++; OnSelect?.Invoke(); break;
                case "open-manager": Managers++; break;
                case "account-import": Imports++; Account = new(true, true, "Opened 1 owned Warbonds."); break;
                case "play":
                    Running = true;
                    ActiveRunId = Guid.NewGuid();
                    result = new { @event = "started", run = $@"C:\HellForge\logs\sessions\{ActiveRunId:N}" }; break;
                case "stop":
                    Stops++;
                    Running = ReplaceAfterStop;
                    if (ReplaceAfterStop) ActiveRunId = Guid.NewGuid();
                    if (FailCleanup) { LastFailure = "sandboxCopyBackError: fixture copy-back failed"; throw new ForgeCommandException(LastFailure); }
                    result = new { @event = "ended" }; break;
            }
            return JsonSerializer.SerializeToElement(result);
        }
        public ValueTask DisposeAsync() => ValueTask.CompletedTask;
    }
}

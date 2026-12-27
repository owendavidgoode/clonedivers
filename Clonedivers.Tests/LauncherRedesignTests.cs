using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Avalonia;
using Avalonia.LogicalTree;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class LauncherRedesignTests
{
    internal static void CheckSelectionHints(string area, HellForgePack.Selection selection, Action<bool, string> check)
    {
        var tiers = PerformanceTierAdvisor.Tiers;
        for (int current = 0; current < tiers.Count; current++)
        for (int suggested = 0; suggested < tiers.Count; suggested++)
        {
            string? target = PerformanceTierAdvisor.ResolveStepDown(tiers[current].Id, tiers[suggested].Id);
            check(target == (suggested > current ? tiers[suggested].Id : null),
                $"tier advisory from {tiers[current].Id} only offers a lower preset ({tiers[suggested].Id})");
        }
        check(PerformanceTierAdvisor.ResolveStepDown("high", null) == "balanced",
            "an older advisory with no explicit target uses the next lower tier");

        var regular = PackSizeEstimator.Estimate(true, null, []);
        var unavailable = PackSizeEstimator.EstimateMemoized(false, null, []);
        check(regular.IsRegular && !unavailable.IsRegular && unavailable.BadgeText == "Size checked on apply",
            "unavailable pack details never imply a Regular loadout");
        var assets = Directory.CreateDirectory(Path.Combine(area, "offline-bundle", "appearance-assets"));
        var folders = PackSizeEstimator.CollectSearchFolders(null, null, baseDirectory: assets.Parent!.FullName);
        check(folders.SequenceEqual(new[] { assets.FullName }), "pack estimate sees the planner's adjacent assets");

        var state = new PackSizePreviewState(regular);
        var first = state.Begin(area, false, selection, false, "clonedivers");
        check(state.Current.BadgeText == "Checking Clones loadout…", "switching modes immediately shows the selected loadout check");
        check(state.Current.EstimatedDownloadBytes == null && WindowsForgeHost.ConfirmDownload(state.Current.EstimatedDownloadBytes, 50),
            "a pending estimate requires confirmation even for a small download");
        check(!state.Current.IsRegular && state.Current.TotalFiles == 0,
            "leaving Regular clears its no-download badge before the directory scan");
        var estimate = PackSizeEstimator.Estimate(false, selection, []);
        check(state.Complete(first, estimate) && state.Current.DownloadBytes > 0,
            "the completed estimate can be displayed");
        check(state.Current.EstimatedDownloadBytes == estimate.DownloadBytes,
            "a completed estimate supplies the advertised amount for confirmation");
        var poll = state.Begin(area, false, selection, false);
        check(state.Current == estimate, "same-loadout polling retains the completed estimate");
        var option = selection with { Options = new() { ["droids"] = true } };
        var changed = state.Begin(area, false, option, false);
        check(!state.Complete(poll, estimate) && state.Current.TotalFiles == 0,
            "a stale response cannot overwrite a changed selection");
        check(state.Complete(changed, estimate), "the newest estimate publishes");
        state.Begin(area, false, option with { Texture = "reduced512" }, false);
        check(state.Current.TotalFiles == 0, "changing texture invalidates the displayed amount");
        var slow = state.Begin(area, false, selection, false);
        var newer = state.Begin(area, false, selection, false);
        check(state.Complete(slow, estimate) && state.Current == estimate,
            "a slow scan can publish when a poll for the same selection is pending");
        check(state.Complete(newer, unavailable) && !state.Complete(newer, estimate) && state.Current == unavailable,
            "a completed ticket cannot publish twice");
        var earlier = state.Begin(area, false, selection, false);
        var later = state.Begin(area, false, selection, false);
        check(state.Complete(later, estimate) && !state.Complete(earlier, unavailable) && state.Current == estimate,
            "out-of-order replies cannot replace a fresher result");
        var priorVisit = state.Begin(area, false, selection, false);
        state.Begin(area, false, option, false);
        state.Begin(area, false, selection, false);
        check(!state.Complete(priorVisit, estimate) && state.Current.TotalFiles == 0,
            "returning to a loadout cannot revive an old ticket");
        state.Begin(area, true, null, true);
        check(state.Current.IsRegular && state.Current.IsAppliedOnDisk, "switching back to Regular is immediate");
    }



    internal static async Task Run(string area, Action<bool, string> check)
    {
        Console.WriteLine("Launcher redesign: OperationProgress, SpeedTracker, Throttler, Drives, AccountSyncTracker, PackSizeEstimator, Recovery Pruning");
        await AccountSyncTests.Run(area, check);

        // 1. OperationProgress metrics & formatting
        var p = new OperationProgress("Downloading Star Wars pack", "file.patch_0", 142, 378, 5_368_709_120, 10_737_418_240, 50 * 1024 * 1024, TimeSpan.FromSeconds(105));
        check(p.Percent == 50, "OperationProgress computes exact 50% fraction");
        var metrics = p.FormatMetrics();
        check(metrics.Contains("142/378") && metrics.Contains("50%") && metrics.Contains("50.0 MB/s") && metrics.Contains("~1m 45s left"),
            "OperationProgress FormatMetrics includes item count, bytes, percent, MB/s and ETA");
        check(OperationProgress.FormatEta(TimeSpan.FromSeconds(4)) == "< 10s left", "short ETA formats as < 10s left");
        check(OperationProgress.FormatEta(TimeSpan.FromMinutes(75)) == "~1h 15m left", "multi-hour ETA formats as ~1h 15m left");

        // 2. SpeedTracker EWMA, stall decay, and backwards reset
        var now = TimeSpan.Zero;
        var tracker = new SpeedTracker(() => now, alpha: 0.5, minSampleInterval: TimeSpan.FromMilliseconds(200));
        var (r0, e0) = tracker.Update(0, 100_000_000);
        check(r0 == null && e0 == null, "SpeedTracker initializes without bogus instant speed");
        now = TimeSpan.FromSeconds(1);
        var (r1, e1) = tracker.Update(10_000_000, 100_000_000);
        check(r1 is > 9_900_000 and < 10_100_000 && e1 is { TotalSeconds: > 8.5 and < 9.5 },
            "SpeedTracker reports accurate 10 MB/s rate and ~9s ETA after 1s");
        now = TimeSpan.FromSeconds(2);
        var (r2, _) = tracker.Update(20_000_000, 100_000_000);
        check(r2 is > 9_900_000 and < 10_100_000, "SpeedTracker maintains smooth rate across constant throughput");
        // Backwards byte jump (new download stage) resets cleanly without negative ETA
        now = TimeSpan.FromSeconds(3);
        var (rReset, eReset) = tracker.Update(1_000, 50_000_000);
        check(rReset == null && eReset == null, "SpeedTracker resets cleanly on backwards byte jump");

        // 3. ProgressThrottler 100ms coalescing + immediate important transitions
        var emitted = new List<OperationProgress>();
        var tClock = TimeSpan.Zero;
        var throttler = new ProgressThrottler(emitted.Add, TimeSpan.FromMilliseconds(100), () => tClock);
        throttler.Report(new("Stage A", null, 0, 0, 10, 100, CanCancel: true));
        tClock = TimeSpan.FromMilliseconds(20);
        throttler.Report(new("Stage A", null, 0, 0, 20, 100, CanCancel: true)); // suppressed (<100ms)
        tClock = TimeSpan.FromMilliseconds(50);
        throttler.Report(new("Stage A", null, 0, 0, 30, 100, CanCancel: false)); // important: CanCancel changed!
        tClock = TimeSpan.FromMilliseconds(60);
        throttler.Report(new("Stage B", null, 0, 0, 30, 100, CanCancel: false)); // important: Stage changed!
        tClock = TimeSpan.FromMilliseconds(70);
        throttler.Report(new("Stage B", null, 0, 0, 100, 100, CanCancel: false)); // important: reached 100%!
        tClock = TimeSpan.FromMilliseconds(200);
        throttler.Report(new("Stage B", null, 0, 0, 100, 100, CanCancel: false)); // elapsed >= 100ms
        check(emitted.Count == 5 && emitted[0].BytesDone == 10 && emitted[1].CanCancel == false && emitted[2].Stage == "Stage B" && emitted[3].BytesDone == 100,
            "ProgressThrottler coalesces rapid ticks while emitting stage, cancel and completion transitions immediately");

        // 4. LocalDriveCatalog recommends largest drive meeting 70 GB budget
        var drives = LocalDriveCatalog.BuildOptions(
            [
                (@"C:\", "OS", 42L << 30, 512L << 30),
                (@"D:\", "Games", 420L << 30, 1000L << 30),
                (@"E:\", "Archive", 150L << 30, 500L << 30)
            ],
            LocalDriveCatalog.DefaultBudgetBytes,
            @"C:\Users\Player",
            isWindows: true);
        check(drives.Count == 3 && drives[0].Root == @"D:\" && drives[0].IsRecommended && drives[0].MeetsBudget && drives[0].SuggestedInstallPath == @"D:\HellForge",
            "LocalDriveCatalog recommends largest fixed drive meeting 70 GB budget outside system drive");
        check(drives[2].Root == @"C:\" && !drives[2].MeetsBudget && drives[2].SuggestedInstallPath == @"C:\Users\Player\HellForge",
            "LocalDriveCatalog flags under-budget C: drive and suggests user-profile folder");

        // 5. AccountSyncTracker live 5-step transitions (active step never marked Completed!)
        var s0 = AccountSyncTracker.Evaluate(false, null, false, false, false, false, false);
        check(s0.Phase == AccountSyncPhase.NotStarted && s0.Steps.All(x => !x.Completed) && s0.Steps[0].Active,
            "AccountSyncTracker NotStarted highlights step 1 with 0 completed");
        var s2 = AccountSyncTracker.Evaluate(true, "Account sync is still running.", false, true, false, false, true);
        check(s2.Phase == AccountSyncPhase.LaunchHd2AndPassTitle && s2.Steps[0].Completed && !s2.Steps[1].Completed && s2.Steps[1].Active,
            "AccountSyncTracker LaunchHd2AndPassTitle marks step 1 complete and step 2 active (not yet complete)");
        var s3 = AccountSyncTracker.Evaluate(true, "Account sync cleanup is pending.", false, false, false, false, true);
        check(s3.Phase == AccountSyncPhase.WaitingForCleanup && s3.NeedsCleanupAction && s3.Steps[1].Completed && !s3.Steps[2].Completed && s3.Steps[2].Active,
            "AccountSyncTracker detects cleanup-pending hosts redirect on step 3");
        var s4 = AccountSyncTracker.Evaluate(true, null, false, false, true, false, true);
        check(s4.Phase == AccountSyncPhase.CloseHellForge && s4.Steps[2].Completed && !s4.Steps[3].Completed && s4.Steps[3].Active,
            "AccountSyncTracker prompts to close HellForge once capture is ready on step 4");
        var s5 = AccountSyncTracker.Evaluate(false, null, false, false, true, false, true);
        check(s5.Phase == AccountSyncPhase.ReadyToImport && s5.Steps[3].Completed && !s5.Steps[4].Completed && s5.Steps[4].Active,
            "AccountSyncTracker activates step 5 ReadyToImport once HellForge closes");
        var s6 = AccountSyncTracker.Evaluate(false, null, false, false, true, true, false);
        check(s6.Phase == AccountSyncPhase.Imported && s6.Steps.All(x => x.Completed),
            "AccountSyncTracker marks all 5 steps completed once account is imported");

        // 6. PackSizeEstimator fast pre-click estimation
        var estDir = Path.Combine(area, "size-est");
        Directory.CreateDirectory(estDir);
        var b0 = Encoding.UTF8.GetBytes("alpha-pack-file-0123456789");
        var b1 = Encoding.UTF8.GetBytes("beta-pack-file-0123456789-extra-payload");
        File.WriteAllBytes(Path.Combine(estDir, "cached.patch_0"), b0);
        var sel = new HellForgePack.Selection("clonedivers", "full", "test", HellForgePack.SupportedBuild, new string('a', 64), new(),
        [
            new PackFile { Name = "cached.patch_0", Size = b0.Length, Sha256 = Convert.ToHexString(SHA256.HashData(b0)).ToLowerInvariant(), Url = "https://github.com/owendavidgoode/clonedivers/releases/download/t/a" },
            new PackFile { Name = "missing.patch_1", Size = b1.Length, Sha256 = Convert.ToHexString(SHA256.HashData(b1)).ToLowerInvariant(), Url = "https://github.com/owendavidgoode/clonedivers/releases/download/t/b" }
        ]);
        CheckSelectionHints(area, sel, check);
        var partialEst = PackSizeEstimator.Estimate(false, sel, [estDir], false);
        check(partialEst.CachedFiles == 1 && partialEst.DownloadFiles == 1 && partialEst.DownloadBytes == b1.Length && partialEst.CachedBytes == b0.Length,
            "PackSizeEstimator detects locally cached file and reports exact remaining download bytes");
        var regEst = PackSizeEstimator.Estimate(true, null, [estDir], true);
        check(regEst.IsRegular && regEst.DownloadBytes == 0, "PackSizeEstimator reports zero download for Regular mode");

        // 7. HellForgePack.PlanAsync emits rich OperationProgress
        var planOut = Path.Combine(area, "plan-out");
        var planProgress = new List<OperationProgress>();
        var plan = await HellForgePack.PlanAsync(sel, planOut, [estDir], null, default, new SyncProgress<OperationProgress>(planProgress.Add));
        check(plan.Local.Count == 1 && plan.Missing.Count == 1 && planProgress.Any(x => x.Stage == "Scanning local cache") && planProgress.Any(x => x.Stage == "Verifying cached files" && x.ItemCount == 2),
            "HellForgePack.PlanAsync emits structured scanning and verification OperationProgress");

        var diagnosticsTracker = new ForgeDiagnosticsTracker();
        var firstRevision = diagnosticsTracker.Observe("fixture-a", true, "ready", null, "same", null, false, null);
        check(diagnosticsTracker.Observe("fixture-a", true, "ready", null, "same", null, false, null) == firstRevision,
            "identical diagnostics polls retain the active revision");
        var nextRevision = diagnosticsTracker.Observe("fixture-b", true, "ready", null, "same", null, false, null);
        check(nextRevision != firstRevision, "owners with identical account captions are distinct");
        var closedRevision = diagnosticsTracker.Observe("fixture-b", true, "ready", null, "new", null, false, null);
        check(closedRevision != nextRevision, "a new session invalidates previous support details");
        check(diagnosticsTracker.Observe("fixture-a", true, "ready", null, "same", null, false, null) > closedRevision,
            "returning to the first owner does not reuse a stale response");

        // 8. PreviewForgeHost covers all 17 presets cleanly without throwing
        check(PreviewForgeHost.AllPresets.Length == 17, "PreviewForgeHost defines all 17 Milestone 1 visual QA presets");
        foreach (var preset in PreviewForgeHost.AllPresets)
        {
            var host = new PreviewForgeHost(preset);
            var home = host.GetHomeState();
            var setup = host.GetSetupState();
            var diag = await host.GetDiagnosticsAsync();
            var current = home.DiagnosticsContext;
            check((home with { SoundEffectsEnabled = !home.SoundEffectsEnabled, MinimizeToTray = !home.MinimizeToTray }).DiagnosticsContext == current &&
                  (home with { AccountImported = !home.AccountImported }).DiagnosticsContext != current &&
                  (home with { IsSessionRunning = !home.IsSessionRunning }).DiagnosticsContext != current &&
                  (home with { InstallRoot = "another-root" }).DiagnosticsContext != current &&
                  (home with { Mode = "different" }).DiagnosticsContext != current &&
                  (home with { DiagnosticsRevision = home.DiagnosticsRevision + 1 }).DiagnosticsContext != current,
                $"Settings context tracks installation, account and session changes in {preset} without sound/tray churn");
            check(!string.IsNullOrWhiteSpace(home.Headline) &&
                  !string.IsNullOrWhiteSpace(setup.Headline) &&
                  diag.HealthChecks.Count > 0 &&
                  diag.HealthChecks.Single(h => h.Name == "Gameplay Preset").Status.StartsWith("19/19 (", StringComparison.Ordinal) &&
                  System.Text.RegularExpressions.Regex.IsMatch(home.SquadMatchHash, @"^r34-[0-9a-f]{4}$") &&
                  !string.IsNullOrWhiteSpace(diag.DiscordReportText) &&
                  !string.IsNullOrWhiteSpace(diag.DiskUsageSummary),
                $"PreviewForgeHost preset '{preset}' produces complete Home/Setup/Diagnostics state with 19/19 r34 match hash and Discord report");
        }

        var stepDownHome = new PreviewForgeHost("home-stepdown").GetHomeState();
        check(stepDownHome.StepDownBanner is { NextTierId: "high", ActionLabel: "Drop to High" },
            "PreviewForgeHost 'home-stepdown' exposes 1-click Step-Down banner");

        var resumeHome = new PreviewForgeHost("home-resume").GetHomeState();
        check(resumeHome.PrimaryActionLabel == "UPDATE & LAUNCH" &&
              resumeHome.SizePreview.BadgeText.StartsWith("Resume:", StringComparison.Ordinal) &&
              resumeHome.SelfInstallBanner is { ActionLabel: "Install Shortcuts" },
            "PreviewForgeHost 'home-resume' exposes UPDATE & LAUNCH CTA, Resume download pill, and Self-Install shortcuts banner");

        // 10. Version bump & cross-platform WindowIcon extraction (Deliverables 1 & 4)
        check(AppInfo.Version == "2.9.0",
            "AppInfo.Version resolves cleanly");
        using (var icoRes = typeof(ForgeTheme).Assembly.GetManifestResourceStream("Clonedivers.Icon.ico"))
        {
            check(icoRes != null, "Clonedivers.Icon.ico is embedded in assembly resources");
            using var ms = new MemoryStream();
            icoRes!.CopyTo(ms);
            bool extracted = ForgeTheme.TryExtractLargestPngFromIco(ms.ToArray(), out var pngSlice);
            check(extracted && pngSlice.Length > 4000 && pngSlice[0] == 0x89 && pngSlice[1] == 0x50 && pngSlice[2] == 0x4E && pngSlice[3] == 0x47,
                "ForgeTheme.TryExtractLargestPngFromIco extracts crisp 256x256 PNG slice for X11/Wayland/TrayIcon");
        }

        // 11. #25 Resumable partial download badge in PackSizeEstimator
        var resumeCacheRoot = Path.Combine(area, "Clonedivers-HellForge-cache");
        var dlDir = Path.Combine(resumeCacheRoot, "appearance-downloads");
        Directory.CreateDirectory(dlDir);
        var b1Sha = Convert.ToHexString(SHA256.HashData(b1)).ToLowerInvariant();
        File.WriteAllBytes(Path.Combine(dlDir, b1Sha + ".partial"), b1[..(b1.Length / 2)]);
        var resumableEst = PackSizeEstimator.Estimate(false, sel, [estDir], false, resumeCacheRoot);
        check(resumableEst.BadgeText.StartsWith("Resume:", StringComparison.Ordinal) &&
              resumableEst.BadgeText.Contains("left", StringComparison.Ordinal) &&
              resumableEst.BadgeText.Contains("saved", StringComparison.Ordinal) &&
              resumableEst.DownloadBytes < b1.Length,
            "PackSizeEstimator.Estimate detects partial download in appearance-downloads and formats 'Resume: X left (Y saved)' pill");

        // 12. #21 Tactical Ready copy & #1/#10 Loadout summary formatting
        check(ForgeTacticalCopy.ReadyDetail("clonedivers") == "Venator in orbit · D1–11 ready · Steam co-op enabled" &&
              ForgeTacticalCopy.ReadyDetail("empire") == "Imperial garrison online · D1–11 ready · Steam co-op enabled" &&
              ForgeTacticalCopy.ReadyDetail("regular") == "Super Earth command online · D1–11 ready · Steam co-op enabled",
            "ForgeTacticalCopy.ReadyDetail returns crisp faction-aware tactical ready lines");

        var demoHw = new HardwarePerformanceRecommendation("NVIDIA GeForce RTX 5090", 32.0, 64.0, "ultra", "reason");
        check(ForgeTacticalCopy.FormatLoadoutSummary("clonedivers", "mixed-droids", true, true, true, "auto", demoHw) == "Full Star Wars Mix · Auto (Ultra)",
            "ForgeTacticalCopy.FormatLoadoutSummary formats default mix as 'Full Star Wars Mix · Auto (Ultra)'");
        check(ForgeTacticalCopy.FormatLoadoutSummary("clonedivers", "all-droids", true, true, false, "low-512", demoHw, "total-war", "standard", true) ==
              "All CIS Droids · Delta Squad · Covenant · Low VRAM (512px) · Chaos: Total War",
            "ForgeTacticalCopy.FormatLoadoutSummary surfaces custom enemy skin, manual tier, and host mutator note");
        check(ForgeTacticalCopy.FormatHardwareDetectionLine(demoHw) == "Detected NVIDIA GeForce RTX 5090 (32 GB) · Auto → Ultra",
            "ForgeTacticalCopy.FormatHardwareDetectionLine formats concise GPU + Auto tier summary");

        // 13. Headless Avalonia ForgeShellWindow keyboard shortcuts (QA Bugfix #3), WindowIcon & error toast (QA Bugfix #4)
        RunDesktopFixture(keep => CheckWindows(area, check, keep));
    }

    // Avalonia's background ServerCompositor.Render thread briefly wraps commits in
    // Dispatcher.UIThread.DisableProcessing(); wait out transient render-thread suspension
    // while still failing on any same-thread or stuck suspension.
    internal static void FlushDispatcher()
    {
        var dispatcher = Avalonia.Threading.Dispatcher.UIThread;
        var deadline = Environment.TickCount64 + 250;
        while (true)
        {
            try
            {
                dispatcher.RunJobs();
                return;
            }
            catch (InvalidOperationException ex) when (
                Environment.TickCount64 < deadline &&
                ex.Message.Contains("dispatcher processing is suspended", StringComparison.Ordinal))
            {
                Thread.Sleep(1);
            }
        }
    }

    // SetupWithoutStarting has no desktop lifetime to close test windows or stop
    // the dispatcher. Keep its entire lifetime on one STA, off the worker pool.
    internal static void RunDesktopFixture(Func<Func<ForgeShellWindow, ForgeShellWindow>, Task> exercise)
    {
        Exception? failure = null;
        var ui = new Thread(() =>
        {
            try
            {
                Avalonia.AppBuilder.Configure<ForgeAvaloniaApp>().UsePlatformDetect().SetupWithoutStarting();
                var dispatcher = Avalonia.Threading.Dispatcher.UIThread;
                var windows = new Stack<ForgeShellWindow>();
                int pending = 0;
                bool stopped = false;
                dispatcher.ShutdownFinished += (_, _) => stopped = true;
                try
                {
                    Avalonia.Threading.AvaloniaSynchronizationContext.InstallIfNeeded();
                    var task = exercise(window =>
                    {
                        dispatcher.VerifyAccess();
                        windows.Push(window);
                        pending++;
                        window.Closed += (_, _) => pending--;
                        return window;
                    });
                    // Pump only the test dispatcher until async UI checks finish.
                    while (!task.IsCompleted)
                    {
                        FlushDispatcher();
                        Thread.Sleep(5);
                    }
                    task.GetAwaiter().GetResult();
                }
                finally
                {
                    try
                    {
                        while (windows.TryPop(out var window)) window.Close();
                        FlushDispatcher();
                    }
                    finally { dispatcher.InvokeShutdown(); }
                }
                if (pending != 0 || !stopped)
                    throw new InvalidOperationException($"Launcher UI cleanup incomplete: pending={pending}, stopped={stopped}");
                Console.WriteLine("Launcher test windows closed and dispatcher stopped.");
            }
            catch (Exception ex) { failure = ex; }
        }) { Name = "Launcher test UI", IsBackground = true };
        ui.SetApartmentState(ApartmentState.STA);
        ui.Start();
        if (!ui.Join(TimeSpan.FromMinutes(2)))
            throw new TimeoutException("Launcher test UI did not finish and shut down.");
        if (failure != null) throw new InvalidOperationException("Launcher test UI failed.", failure);
    }

    internal static async Task CheckWindows(string area, Action<bool, string> check,
        Func<ForgeShellWindow, ForgeShellWindow> keep)
    {
        await ForgeUpgradeRoutingTests.Run(area, check);
        await ForgeClarityTests.SyncProgressTests(area, check, keep);
        AccessibilityIntegrationTests.Keyboard(check);
        await V29FeaturesTests.TestUiCockpitOfflineCodesAndPacingSnoozeAsync(Path.Combine(area, "v29-ui"), check, keep);
        var uiHost = new PreviewForgeHost("customize");
        ForgeConfirmRequest? seenReq = null;
        Func<ForgeConfirmRequest, Task<bool>>? capturedConfirm = null;
        var shellWin = keep(new ForgeShellWindow(uiHost, "customize"));
        check(shellWin.Icon != null, "ForgeShellWindow sets explicit cross-platform WindowIcon");
        check(!shellWin.IsAdvancedExpanded, "ForgeShellWindow Customize drawer keeps Advanced section collapsed by default");

        // Test unhandled UI exception amber toast
        shellWin.ShowUnhandledErrorToast(new InvalidOperationException("Simulated UI fault"));
        check(shellWin.IsErrorToastVisible && shellWin.ErrorToastMessage.Contains("Simulated UI fault", StringComparison.Ordinal),
            "ForgeShellWindow.ShowUnhandledErrorToast displays visible amber error toast");

        // Open Customize + Settings + WhatsNew + Confirm and verify Escape closes topmost first, and Enter confirms Confirm dialog!
        _ = seenReq; _ = capturedConfirm;
        var openCustomizeField = typeof(ForgeShellWindow).GetField("showingCustomize", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;
        var openSettingsField = typeof(ForgeShellWindow).GetField("showingSettings", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;
        var openWhatsNewField = typeof(ForgeShellWindow).GetField("showingWhatsNew", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;
        var showConfirmMethod = typeof(ForgeShellWindow).GetMethod("ShowConfirmOverlayAsync", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;

        openCustomizeField.SetValue(shellWin, true);
        openSettingsField.SetValue(shellWin, true);
        openWhatsNewField.SetValue(shellWin, true);
        var refreshMethod = typeof(ForgeShellWindow).GetMethod("RefreshAll", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;
        refreshMethod.Invoke(shellWin, null);

        // Confirm dialog Enter -> true
        var confirmTask1 = (Task<bool>)showConfirmMethod.Invoke(shellWin, [new ForgeConfirmRequest("Test?", "Confirm body")])!;
        // ShowConfirmOverlayAsync posts at default priority. Queue behind that post
        // and let RunDesktopFixture pump, without recursively draining the dispatcher.
        var dispatcher = Avalonia.Threading.Dispatcher.UIThread;
        await dispatcher.InvokeAsync(() => { });
        check(shellWin.IsConfirmOpen, "ShowConfirmOverlayAsync opens confirm overlay");
        check(shellWin.HandleShortcutKey(Avalonia.Input.Key.Enter) && await confirmTask1 && !shellWin.IsConfirmOpen,
            "Pressing Enter when Confirm dialog is open confirms and closes it");

        bool EnterEvent(bool up = false)
        {
            var key = new Avalonia.Input.KeyEventArgs
            {
                RoutedEvent = up ? Avalonia.Input.InputElement.KeyUpEvent : Avalonia.Input.InputElement.KeyDownEvent,
                Key = Avalonia.Input.Key.Enter
            };
            shellWin.RaiseEvent(key);
            return key.Handled;
        }
        EnterEvent();
        var held = (Task<bool>)showConfirmMethod.Invoke(shellWin, [new ForgeConfirmRequest("Download?", "Body")])!;
        await dispatcher.InvokeAsync(() => { });
        check(EnterEvent() && shellWin.IsConfirmOpen && !held.IsCompleted,
            "holding the opener key cannot accept a newly focused confirmation");
        EnterEvent(up: true);
        check(EnterEvent() && held.IsCompletedSuccessfully && await held && !shellWin.IsConfirmOpen,
            "a fresh Enter press accepts the confirmation");
        check(EnterEvent(), "confirmation repeat cannot activate the restored opener");
        EnterEvent(up: true);
        check(!EnterEvent() && !EnterEvent(), "outside confirmations Enter repeats still reach controls");
        EnterEvent(up: true);

        // Confirm dialog Escape -> false, leaving WhatsNew/Settings/Customize open underneath
        var confirmTask2 = (Task<bool>)showConfirmMethod.Invoke(shellWin, [new ForgeConfirmRequest("Cancel Test?", "Body")])!;
        await dispatcher.InvokeAsync(() => { });
        check(shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape) && !(await confirmTask2) && !shellWin.IsConfirmOpen && shellWin.IsWhatsNewOpen,
            "Pressing Escape cancels Confirm dialog first while keeping lower overlays open");

        // Next Escape closes WhatsNew
        check(shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape) && !shellWin.IsWhatsNewOpen && shellWin.IsSettingsOpen,
            "Pressing Escape closes What's New dialog next");

        // Next Escape closes Settings
        check(shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape) && !shellWin.IsSettingsOpen && shellWin.IsCustomizeOpen,
            "Pressing Escape closes Settings modal next");

        // Next Escape closes Customize drawer
        check(shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape) && !shellWin.IsCustomizeOpen,
            "Pressing Escape closes Customize drawer last");

        // Escape with no overlays open returns false
        check(!shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape),
            "Pressing Escape with no overlays open is a safe no-op");

        // In an unshown window the buttons have no visual route to the window.
        // Exercise the shell tunnel first, then send unhandled Enter to the button.
        Avalonia.Controls.Button DrawerButton(string field) => (Avalonia.Controls.Button)typeof(ForgeShellWindow)
            .GetField(field, System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.GetValue(shellWin)!;
        void Press(Avalonia.Controls.Button button)
        {
            if (!EnterEvent())
                button.RaiseEvent(new Avalonia.Input.KeyEventArgs
                    { RoutedEvent = Avalonia.Input.InputElement.KeyDownEvent, Key = Avalonia.Input.Key.Enter });
        }
        var openDrawer = DrawerButton("customizeOpenButton");
        var closeDrawer = DrawerButton("customizeCloseButton");
        Press(openDrawer);
        check(shellWin.IsCustomizeOpen, "Enter opens Customize");
        Press(closeDrawer);
        check(shellWin.IsCustomizeOpen, "holding Enter through drawer opening does not press Close");
        EnterEvent(up: true);

        // Start the dismissal case with an open drawer even if the preceding check failed.
        if (!shellWin.IsCustomizeOpen)
            openDrawer.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
        Press(closeDrawer);
        check(!shellWin.IsCustomizeOpen, "a fresh Enter closes Customize");
        Press(openDrawer);
        check(!shellWin.IsCustomizeOpen, "holding Enter through drawer dismissal does not reopen Customize");
        EnterEvent(up: true);
        if (shellWin.IsCustomizeOpen) shellWin.HandleShortcutKey(Avalonia.Input.Key.Escape);

        // 14. H4 regression: MinimizeToTray preference loads immediately on startup via ForgeHomeState without opening Settings!
        var trayHost = new PreviewForgeHost("home-clones");
        trayHost.SetMinimizeToTray(true);
        check(trayHost.GetHomeState().MinimizeToTray, "PreviewForgeHost exposes MinimizeToTray in ForgeHomeState (H4)");
        var winPrefs = new HellForgePreferences { MinimizeToTray = true };
        await using (var winHost = new WindowsForgeHost(winPrefs))
        {
            check(winHost.GetHomeState().MinimizeToTray, "WindowsForgeHost populates ForgeHomeState.MinimizeToTray from saved preferences on startup (H4)");
            var saved = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
            try
            {
                var file = Path.Combine(area, "report-toggle.json");
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", file);
                var settings = keep(new ForgeShellWindow(winHost));
                var toggle = settings.GetLogicalDescendants().OfType<Avalonia.Controls.CheckBox>()
                    .Single(c => c.Content?.ToString() == "Share session and crash reports");
                check(toggle.IsChecked == true && settings.GetLogicalDescendants().OfType<Avalonia.Controls.TextBlock>()
                      .Any(label => label.Text?.Contains("clonedivers-telemetry.goodecraft.com") == true),
                      "Forge settings show the enabled report toggle and disclose the destination");
                toggle.IsChecked = false;
                check(!winPrefs.ShareSessionReports && !HellForgePreferences.Load(file).ShareSessionReports,
                      "the shared settings checkbox turns off automatic reporting immediately and on the next start");
            }
            finally { Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", saved); }
        }
        var trayField = typeof(ForgeShellWindow).GetField("minimizeToTrayActive", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!;
        var startupTrayWin = keep(new ForgeShellWindow(trayHost));
        check((bool)trayField.GetValue(startupTrayWin)!,
            "ForgeShellWindow initializes minimizeToTrayActive=true from ForgeHomeState on startup without opening Settings (H4)");

        await Milestone2Tests.RunHeadlessUiChecksAsync(area, check);
        UltrakillPerfTests.RunHeadlessUiChecks(check);

        var candidate = Path.GetFullPath(Path.Combine(area, "restart-fixture.exe"));
        File.WriteAllBytes(candidate, [1, 2, 3]);
        var update = new AppRelease { Channel = "forge", Version = "99.1.0", Size = 3,
            Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(candidate))),
            Signature = "hTlNS+OD8k2akofyIOmK9RREi4n5xhBnvkJzD05Ywr/8e8e5xHMQM0VXhwO780R9LrsrJTi9JGQhwpHCE++kXw==" };
        update.Url = update.PinnedUrl;
        int attempts = 0, releases = 0;
        try
        {
            WindowsForgeHost.StartVerifiedUpdate(candidate, update, info =>
            {
                attempts++;
                check(!info.UseShellExecute && info.FileName == candidate && info.ArgumentList.SequenceEqual(new[] { "--updated", update.Version }),
                    "verified restart invokes the pinned executable directly");
                throw new IOException("failed restart");
            }, () => releases++);
        }
        catch (IOException e) when (e.Message == "failed restart") { }
        check(attempts == 1 && releases == 0, "failed restart preserves single-instance guard and integrations");
        File.WriteAllBytes(candidate, [3, 2, 1]);
        try { WindowsForgeHost.StartVerifiedUpdate(candidate, update, _ => { attempts++; return null; }, () => releases++); }
        catch (InvalidDataException) { }
        check(attempts == 1 && releases == 0, "restart refuses same-length replacement before starting");

        // 15. M5 regression: DisposeTrayIcon / PrepareForUpdatedLauncherExit detaches TrayIcon from Application.Current, and Closing completes even if host.DisposeAsync() throws!
        if (Avalonia.Application.Current is { } app)
        {
            var testTrayIcon = new Avalonia.Controls.TrayIcon { ToolTipText = "M5 Test" };
            Avalonia.Controls.TrayIcon.SetIcons(app, new Avalonia.Controls.TrayIcons { testTrayIcon });
            check(Avalonia.Controls.TrayIcon.GetIcons(app)?.Count == 1, "Test TrayIcon attached to Application.Current");
            await using var exitHost = new WindowsForgeHost(new HellForgePreferences());
            exitHost.PrepareForUpdatedLauncherExit();
            check(Avalonia.Controls.TrayIcon.GetIcons(app) == null,
                "PrepareForUpdatedLauncherExit detaches and disposes Application.Current TrayIcons before Environment.Exit (M5)");
        }

        var throwingHost = new ThrowingDisposeHost();
        var closingWin = keep(new ForgeShellWindow(throwingHost));
        if (Avalonia.Application.Current is { } app2)
            Avalonia.Controls.TrayIcon.SetIcons(app2, new Avalonia.Controls.TrayIcons { new Avalonia.Controls.TrayIcon { ToolTipText = "Closing Test" } });
        bool firstCancelled = false, finalCloseInvoked = false;
        var closeTask = closingWin.HandleClosingCoreAsync(
            () => firstCancelled = true,
            () => finalCloseInvoked = true);
        while (!closeTask.IsCompleted)
        {
            FlushDispatcher();
            Thread.Sleep(5);
        }
        await closeTask;
        bool reentrantCancelled = false, reentrantClose = false;
        await closingWin.HandleClosingCoreAsync(
            () => reentrantCancelled = true,
            () => reentrantClose = true);
        check(firstCancelled && throwingHost.DisposeCalled && finalCloseInvoked && !reentrantCancelled && !reentrantClose &&
              (Avalonia.Application.Current == null || Avalonia.Controls.TrayIcon.GetIcons(Avalonia.Application.Current) == null),
            "ForgeShellWindow.Closing completes Close() in finally and detaches TrayIcon even when host.DisposeAsync() throws (M5)");

        // 9. WindowsForgeHost.RequireUpdateIdleCoreAsync enforces game, capture-block, AND active Forge session guards (H1)
        bool blockedSession = false;
        try
        {
            await WindowsForgeHost.RequireUpdateIdleCoreAsync(
                @"D:\HellForge", () => false, () => null, _ => false, _ => false, (_, _) => Task.FromResult(true), default);
        }
        catch (InvalidOperationException ex) { blockedSession = ex.Message.Contains("Forge session", StringComparison.OrdinalIgnoreCase); }
        check(blockedSession, "RequireUpdateIdleCoreAsync refuses self-update while a Forge session is running");

        bool blockedGame = false;
        try
        {
            await WindowsForgeHost.RequireUpdateIdleCoreAsync(
                @"D:\HellForge", () => true, () => null, _ => false, _ => false, (_, _) => Task.FromResult(false), default);
        }
        catch (InvalidOperationException) { blockedGame = true; }
        check(blockedGame, "RequireUpdateIdleCoreAsync refuses self-update while HD2 is running");

        bool blockedCapture = false;
        try
        {
            await WindowsForgeHost.RequireUpdateIdleCoreAsync(
                @"D:\HellForge", () => false, () => "Capture running", _ => false, _ => false, (_, _) => Task.FromResult(false), default);
        }
        catch (InvalidOperationException) { blockedCapture = true; }
        check(blockedCapture, "RequireUpdateIdleCoreAsync refuses self-update during active account sync capture");

        await WindowsForgeHost.RequireUpdateIdleCoreAsync(
            @"D:\HellForge", () => false, () => null, _ => false, _ => false, (_, _) => Task.FromResult(false), default);
        check(true, "RequireUpdateIdleCoreAsync allows self-update when game, capture, and Forge session are all idle");

        // 16. Step 2 blocked state exposes drive-switch escape hatch, explicit CTA hover classes, and clean Step 3 error detail
        var step2Prefs = new HellForgePreferences { InstallRoot = Path.Combine(Path.GetTempPath(), "clonedivers-step2-test-" + Guid.NewGuid().ToString("N"), "HellForge"), DiscordRpcEnabled = false };
        Directory.CreateDirectory(Path.Combine(step2Prefs.InstallRoot!, "app", "cli"));
        File.WriteAllText(Path.Combine(step2Prefs.InstallRoot!, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        File.WriteAllText(Path.Combine(step2Prefs.InstallRoot!, "HellForge.exe"), "fixture");
        File.WriteAllText(Path.Combine(step2Prefs.InstallRoot!, "app", "cli", "HellForge.Cli.exe"), "fixture");
        var origSteamReady = HellForgeForm.SteamReadyCheck;
        try
        {
            HellForgeForm.SteamReadyCheck = () => true;
            const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Static;
            await using var step2Host = new WindowsForgeHost(step2Prefs) { IsGameProcessRunning = () => false };
            typeof(WindowsForgeHost).GetField("inSetup", flags)!.SetValue(step2Host, true);
            typeof(WindowsForgeHost).GetField("setupInstallRoot", flags)!.SetValue(step2Host, step2Prefs.InstallRoot);
            typeof(WindowsForgeHost).GetField("setupFolder", flags)!.SetValue(step2Host, step2Prefs.InstallRoot);
            typeof(WindowsForgeHost).GetField("setupStep", flags)!.SetValue(step2Host, 2);
            typeof(WindowsForgeHost).GetField("setupGameReady", flags)!.SetValue(step2Host, false);
            typeof(WindowsForgeHost).GetField("setupDetail", flags)!.SetValue(step2Host,
                @"Drive B:\ needs 47.8 GB free for the 70 GB Forge setup budget; 47.0 GB available. Free 824 MB more, then continue. Downloaded files are kept for resume.");
            typeof(WindowsForgeHost).GetField("setupDrives", flags)!.SetValue(step2Host, (IReadOnlyList<LocalDriveOption>)
            [
                new(@"B:\", "Games", 47L << 30, 500L << 30, false, step2Prefs.InstallRoot!, IsRecommended: false),
                new(@"D:\", "Fast NVMe", 420L << 30, 2000L << 30, true, Path.Combine(Path.GetDirectoryName(step2Prefs.InstallRoot!)!, "NewD", "HellForge"), IsRecommended: true)
            ]);

            var step2Win = keep(new ForgeShellWindow(step2Host, "setup"));
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", flags)!.Invoke(step2Win, [step2Host.GetSetupState()]);
            var setupPrimary = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("setupPrimaryButton", flags)!.GetValue(step2Win)!;
            var changeDriveBtn = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("setupChangeDriveButton", flags)!.GetValue(step2Win)!;
            check(setupPrimary.Classes.Contains("cta-amber") && !setupPrimary.Classes.Contains("cta-empire"),
                "Step 2 RETRY GAME SETUP button carries explicit cta-amber hover/pressed class instead of default dark FluentTheme hover");
            check(changeDriveBtn.IsVisible && changeDriveBtn.IsEnabled,
                "Step 2 non-busy incomplete game copy exposes 'Choose a different drive or folder' escape hatch");

            if (Environment.GetEnvironmentVariable("CLONEDIVERS_STEP2_PREVIEW_DIR") is { Length: > 0 } previewDir)
            {
                await step2Win.RenderSnapshotAsync(previewDir, "step2-retry-drive-switch", [1.0, 1.5]);
            }

            changeDriveBtn.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
            FlushDispatcher();
            check(step2Host.GetSetupState().Step == 1,
                "Clicking 'Choose a different drive or folder' on Step 2 returns to Step 1 drive picker");
            var picker = step2Host.GetSetupState();
            var low = picker.Drives.Single(d => d.Root == @"B:\") with { IsRecommended = true, MeetsBudget = false };
            var shortfall = @"Free 824 MB more on B:\";
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", flags)!.Invoke(step2Win,
                [picker with { Drives = [low], SelectedDriveRoot = low.Root, SpaceSummary = shortfall, SpaceOk = false }]);
            var cards = (System.Collections.IDictionary)typeof(ForgeShellWindow).GetField("setupDriveCards", flags)!.GetValue(step2Win)!;
            var name = Avalonia.Automation.AutomationProperties.GetName((Avalonia.Controls.Border)cards[low.Root]!);
            check(name?.Contains(shortfall) == true && !name.Contains("RECOMMENDED"),
                "The selected drive card shows the shortfall even on the recommended drive");
            step2Host.SelectSetupDrive(@"D:\");
            check(step2Host.GetSetupState().SelectedDriveRoot == @"D:\" && !step2Host.GetSetupState().HasInstallation,
                "Returning from Step 2 to Step 1 allows selecting another drive for a fresh install");
            step2Host.SelectSetupDrive(@"B:\");
            check(step2Host.GetSetupState().SelectedDriveRoot == @"B:\" && step2Host.GetSetupState().HasInstallation &&
                  step2Host.GetSetupState().PrimaryActionLabel == "CONTINUE GAME COPY",
                "Re-selecting the original drive reconnects the unpacked HellForge installation instead of requiring a fresh 70 GB target");

            typeof(WindowsForgeHost).GetField("setupStep", flags)!.SetValue(step2Host, 3);
            typeof(WindowsForgeHost).GetField("setupDetail", flags)!.SetValue(step2Host, "Administrator access was cancelled. Click again to retry.");
            check(!step2Host.GetSetupState().Detail.Contains("Setup then ", StringComparison.Ordinal),
                "Step 3 error detail is not suffixed with 'Setup then downloads...'");
        }
        finally
        {
            HellForgeForm.SteamReadyCheck = origSteamReady;
            var parent = Path.GetDirectoryName(step2Prefs.InstallRoot!);
            if (parent != null && Directory.Exists(parent)) Directory.Delete(parent, recursive: true);
        }

        await RunV27SquadLobbyAndDirectorTestsAsync(area, check, keep);
    }

    sealed class ThrowingDisposeHost : IForgeUiHost
    {
        readonly PreviewForgeHost inner = new("home-clones");
        public bool DisposeCalled { get; private set; }
        public event Action? StateChanged { add => inner.StateChanged += value; remove => inner.StateChanged -= value; }
        public event Action<bool>? SetupVisibilityChanged { add => inner.SetupVisibilityChanged += value; remove => inner.SetupVisibilityChanged -= value; }
        public bool IsPreview => false;
        public bool SupportsEmbeddedSetup => false;
        public bool SupportsSelfUpdate => false;
        public ForgeHomeState GetHomeState() => inner.GetHomeState();
        public ForgeSetupState GetSetupState() => inner.GetSetupState();
        public Task<ForgeDiagnosticsState> GetDiagnosticsAsync(CancellationToken ct = default) => inner.GetDiagnosticsAsync(ct);
        public void AttachUiCallbacks(Func<ForgeConfirmRequest, Task<bool>> confirmAsync, Func<string, Task<string?>> pickFolderAsync, Func<string, string, Task<string?>> saveFileAsync, Action<OperationProgress?>? taskbarProgress = null, Action? requestAttention = null) =>
            inner.AttachUiCallbacks(confirmAsync, pickFolderAsync, saveFileAsync, taskbarProgress, requestAttention);
        public Task InitializeAsync() => Task.CompletedTask;
        public bool CanClose(out string? reason) { reason = null; return true; }
        public Task SelectModeAsync(string mode) => Task.CompletedTask;
        public Task UpdateCustomizationAsync(string enemySkin, bool deltaSquad, bool covenant, string texture, string? squidSkin = null) => Task.CompletedTask;
        public Task SetPerformanceTierAsync(string tierId) => Task.CompletedTask;
        public Task UpdateHostMutatorsAsync(string chaosIntensity, string heavySeaf, bool fasterCorpseCleanup, string? theaterPreset = null) => Task.CompletedTask;
        public Task SetGalacticWarAsync(string warMode) => Task.CompletedTask;
        public Task ApplyCustomizationNowAsync() => Task.CompletedTask;
        public Task TriggerPrimaryActionAsync() => Task.CompletedTask;
        public Task TriggerSecondaryActionAsync() => Task.CompletedTask;
        public Task TriggerUpdateBannerActionAsync() => Task.CompletedTask;
        public void DismissUpdateBanner() { }
        public Task AcceptStepDownAsync() => Task.CompletedTask;
        public void DismissStepDownBanner() { }
        public Task InstallSelfShortcutsAsync() => Task.CompletedTask;
        public void DismissSelfInstallBanner() { }
        public Task<WhatsNewResult> FetchWhatsNewAsync(string? versionOrTag, CancellationToken ct = default) => inner.FetchWhatsNewAsync(versionOrTag, ct);
        public void ToggleSoundEffects() { }
        public void OpenSteamLibrary() { }
        public Task EnterSetupAsync() => Task.CompletedTask;
        public void ExitSetup() { }
        public void ReturnToSetupDriveSelection() { }
        public void SelectSetupDrive(string driveRoot) { }
        public Task BrowseSetupFolderAsync(bool existing) => Task.CompletedTask;
        public Task SetSetupTextureAsync(string texture) => Task.CompletedTask;
        public Task TriggerSetupPrimaryActionAsync() => Task.CompletedTask;
        public Task SkipSetupAccountSyncAsync() => Task.CompletedTask;
        public void CancelSetupWork() { }
        public Task OpenOfficialSetupFallbackAsync() => Task.CompletedTask;
        public Task LocateInstallAsync() => Task.CompletedTask;
        public void OpenInstallFolder() { }
        public Task OpenManagerAsync() => Task.CompletedTask;
        public Task SyncAccountFromSettingsAsync() => Task.CompletedTask;
        public Task CheckUpdatesAsync() => Task.CompletedTask;
        public Task CleanCacheAsync() => Task.CompletedTask;
        public Task VerifyAndRepairAsync() => Task.CompletedTask;
        public void SetDiscordRpcEnabled(bool enabled) { }
        public void SetMinimizeToTray(bool enabled) => inner.SetMinimizeToTray(enabled);
        public Task<string?> SaveSupportReportAsync() => Task.FromResult<string?>(null);
        public async ValueTask DisposeAsync()
        {
            await Task.Run(() =>
            {
                DisposeCalled = true;
                throw new IOException("Simulated host disposal failure");
            });
        }
    }

    static async Task RunV27SquadLobbyAndDirectorTestsAsync(
        string area,
        Action<bool, string> check,
        Func<ForgeShellWindow, ForgeShellWindow> keep)
    {
        // 17. Task #1: Discord Rich Presence activity payload enrichment (DefaultAppId kept empty until portal ID supplied)
        check(DiscordRpcClient.DefaultAppId == "", "DiscordRpcClient.DefaultAppId remains empty with zero invented placeholder ID");
        var rpcDetails = DiscordRpcClient.FormatPresenceDetails("clonedivers", deltaSquad: true, directorMode: "campaign-arc", legoArcade: true);
        var rpcState = DiscordRpcClient.FormatPresenceState("r31-85d9", onlineSquadCount: 3, isLinux: false);
        check(rpcDetails == "Playing Clonedivers — Republic Commandos (HellForge) · Campaign Arc · LEGO Arcade",
            "DiscordRpcClient.FormatPresenceDetails includes mode, Delta Squad, Battle Director, and LEGO Arcade");
        check(rpcState == $"Squad r31-85d9 · 3/4 Online · Build {HellForgePack.SupportedBuild}",
            "DiscordRpcClient.FormatPresenceState includes Squad Match Hash, active online party count, and game build");

        var activityJson = DiscordRpcClient.BuildSetActivityPayload(
            pid: 4242,
            startUnixSeconds: 1700000000,
            state: rpcState,
            details: rpcDetails,
            largeImageKey: "clone-helmet",
            nonce: "v27nonce",
            partySize: 3,
            partyMax: 4);
        using (var rpcDoc = JsonDocument.Parse(activityJson))
        {
            var root = rpcDoc.RootElement;
            var act = root.GetProperty("args").GetProperty("activity");
            var partyArr = act.GetProperty("party").GetProperty("size");
            check(root.GetProperty("cmd").GetString() == "SET_ACTIVITY" &&
                  act.GetProperty("state").GetString() == rpcState &&
                  act.GetProperty("details").GetString() == rpcDetails &&
                  act.GetProperty("assets").GetProperty("large_image").GetString() == "clone-helmet" &&
                  partyArr[0].GetInt32() == 3 && partyArr[1].GetInt32() == 4,
                "DiscordRpcClient.BuildSetActivityPayload serializes enriched SET_ACTIVITY JSON with assets and party size");
        }

        // 18. Task #3a: SquadFingerprint optional catalog mod compact hex mask encode & decode
        var optIds = SquadFingerprint.GetOptionalCatalogIds();
        check(optIds.Count == 11 &&
              optIds.Contains(HellForgePreset.ChaosInvasions) &&
              optIds.Contains(HellForgePreset.DoubledStratagems),
            "SquadFingerprint.GetOptionalCatalogIds enumerates all 11 r31 optional catalog mods deterministically");
        check(SquadFingerprint.ComputeOptionalMask(null, "empire") == "7ff" &&
              SquadFingerprint.ComputeOptionalMask(null, "clonedivers") == "7f7" &&
              SquadFingerprint.ComputeOptionalMask(null, "regular") == "701",
            "SquadFingerprint.ComputeOptionalMask computes deterministic mode-aware hex masks");

        int chaosBitIndex = -1;
        for (int i = 0; i < optIds.Count; i++)
        {
            if (optIds[i] == HellForgePreset.ChaosInvasions) { chaosBitIndex = i; break; }
        }
        ulong maskWithoutChaos = 0x7ffUL & ~(1UL << chaosBitIndex);
        var maskWithoutChaosHex = maskWithoutChaos.ToString("x", System.Globalization.CultureInfo.InvariantCulture);
        check(SquadFingerprint.TryDecodeOptionalMask(maskWithoutChaosHex, out var decodedBits) &&
              !decodedBits[HellForgePreset.ChaosInvasions] &&
              decodedBits[HellForgePreset.DoubledStratagems],
            "SquadFingerprint.TryDecodeOptionalMask decodes disabled chaos-invasions bit accurately");

        var syntheticMods = new HellForgeMods(
            optIds.Select(id => new HellForgeMod(id, id, decodedBits[id], "", [], "1.0.0")).ToList(),
            [],
            null);
        check(SquadFingerprint.ComputeOptionalMask(syntheticMods, "empire") == maskWithoutChaosHex,
            "SquadFingerprint.ComputeOptionalMask round-trips decoded optional mod toggles back to identical hex");

        // 19. Task #3b: SquadReportClient /presence & /squad/lobby sanitization, opt-out, and test suppression
        var seenRequests = new List<(HttpMethod Method, string Path, string Body)>();
        using var mockHttp = new HttpClient(new StubLobbyHttpHandler(async req =>
        {
            var body = req.Content != null ? await req.Content.ReadAsStringAsync() : "";
            seenRequests.Add((req.Method, req.RequestUri!.AbsolutePath, body));
            if (req.Method == HttpMethod.Post && req.RequestUri.AbsolutePath == "/presence")
                return new HttpResponseMessage(System.Net.HttpStatusCode.OK)
                {
                    Content = new StringContent("""{"ok":true,"updated_utc":"2026-12-25T18:30:00Z"}""", Encoding.UTF8, "application/json")
                };
            if (req.Method == HttpMethod.Get && req.RequestUri.AbsolutePath == "/squad/lobby")
                return new HttpResponseMessage(System.Net.HttpStatusCode.OK)
                {
                    Content = new StringContent($$"""
                    {
                      "squad": [
                        {
                          "player": "Owen",
                          "mode": "empire",
                          "match_hash": "r31-1234",
                          "optional_mask": "{{maskWithoutChaosHex}}",
                          "director_mode": "behind-enemy-lines",
                          "launcher_version": "2.6.1",
                          "status": "playing",
                          "updated_utc": "2026-12-25T18:30:00Z"
                        },
                        {
                          "player": "C:\\Users\\LeakedPath",
                          "mode": "empire",
                          "match_hash": "r31-1234",
                          "optional_mask": "7ff",
                          "director_mode": "standard",
                          "launcher_version": "2.6.1",
                          "status": "lobby",
                          "updated_utc": "2026-12-25T18:29:00Z"
                        }
                      ]
                    }
                    """, Encoding.UTF8, "application/json")
                };
            return new HttpResponseMessage(System.Net.HttpStatusCode.NotFound);
        }));

        var client = new SquadReportClient(mockHttp, "https://telemetry.test");
        check(!await client.SendPresenceAsync(new SquadPresenceReport("Cody", "2.6.1", "windows"), sharingEnabled: () => false) &&
              (await client.FetchSquadLobbyAsync(sharingEnabled: () => false)).Count == 0 &&
              seenRequests.Count == 0,
            "SquadReportClient dispatches zero network traffic when sharingEnabled is false");

        var prevSuppress = SquadReportClient.SuppressDefaultUploadsForTests;
        try
        {
            SquadReportClient.SuppressDefaultUploadsForTests = true;
            var defaultClient = new SquadReportClient();
            check(!await defaultClient.SendPresenceAsync(new SquadPresenceReport("Cody", "2.6.1", "windows")) &&
                  (await defaultClient.FetchSquadLobbyAsync()).Count == 0,
                "SquadReportClient default HttpClient honors SuppressDefaultUploadsForTests on both /presence and /squad/lobby");
        }
        finally
        {
            SquadReportClient.SuppressDefaultUploadsForTests = prevSuppress;
        }

        var scrubbedPresence = SquadReportClient.SanitizePresenceReport(new SquadPresenceReport(
            Player: @"C:\Users\SecretName",
            LauncherVersion: "2.6.1",
            Platform: "WINDOWS",
            Mode: "Clones",
            PerfTier: "high",
            MatchHash: "R31-85D9",
            OptionalMask: "0x7F7",
            DirectorMode: "Campaign-Arc",
            Status: "PLAYING"));
        check(scrubbedPresence.Player == "Anonymous" &&
              scrubbedPresence.Mode == "clonedivers" &&
              scrubbedPresence.MatchHash == "r31-85d9" &&
              scrubbedPresence.OptionalMask == "7f7" &&
              scrubbedPresence.DirectorMode == "campaign-arc" &&
              scrubbedPresence.Status == "playing",
            "SquadReportClient.SanitizePresenceReport scrubs local paths in player label and normalizes tokens");

        var lobbyRows = await client.FetchSquadLobbyAsync(sharingEnabled: () => true);
        check(lobbyRows.Count == 1 && lobbyRows[0].Player == "Owen" && lobbyRows[0].DirectorMode == "behind-enemy-lines",
            "SquadReportClient.FetchSquadLobbyAsync parses active squadmates and drops malformed path-bearing player rows");

        // 20. Tasks #3 & #4/#5b: Live Squad Lobby UI, 1-Click Match Host, Battle Director 2s live writes, and LEGO Arcade toggle
        var v27Area = Path.Combine(area, "v27-lobby-director-" + Guid.NewGuid().ToString("N"));
        var fakeRoot = Path.Combine(v27Area, "HellForge");
        Directory.CreateDirectory(Path.Combine(fakeRoot, "app", "cli"));
        Directory.CreateDirectory(Path.Combine(fakeRoot, "mods"));
        File.WriteAllText(Path.Combine(fakeRoot, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        File.WriteAllText(Path.Combine(fakeRoot, "HellForge.exe"), "fixture");
        File.WriteAllText(Path.Combine(fakeRoot, "app", "cli", "HellForge.Cli.exe"), "fixture");

        var savedPrefsEnv = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        var origCreateCommands = HellForgeForm.CreateCommands;
        var switchedCommands = new List<string>();
        var currentModEnabled = optIds.ToDictionary(id => id, _ => true, StringComparer.Ordinal);
        currentModEnabled["local.lego-stud-arcade"] = false;

        try
        {
            var prefsFile = Path.Combine(v27Area, "prefs", "hellforge.json");
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefsFile);

            HellForgeForm.CreateCommands = _ => new StubHellForgeCommands((args, _) =>
            {
                var cmd = args.FirstOrDefault() ?? "";
                if (cmd == "mod-switch")
                {
                    var idIdx = args.ToList().IndexOf("--id");
                    var onIdx = args.ToList().IndexOf("--on");
                    if (idIdx >= 0 && onIdx >= 0)
                    {
                        var modId = args[idIdx + 1];
                        var isOn = args[onIdx + 1] == "yes";
                        currentModEnabled[modId] = isOn;
                        switchedCommands.Add($"{modId}={isOn}");
                    }
                    return JsonDocument.Parse("""{"ok":true}""").RootElement.Clone();
                }
                if (cmd == "mods")
                {
                    var modsJson = JsonSerializer.Serialize(new
                    {
                        mods = currentModEnabled.Select(kv => new
                        {
                            id = kv.Key,
                            name = kv.Key == "local.lego-stud-arcade" ? "LEGO Star Wars Arcade" : kv.Key,
                            version = "1.0.0",
                            enabled = kv.Value,
                            folder = Path.Combine(fakeRoot, "mods", kv.Key),
                            tags = new[] { "client" }
                        }).ToArray(),
                        problems = Array.Empty<string>()
                    });
                    return JsonDocument.Parse(modsJson).RootElement.Clone();
                }
                return JsonDocument.Parse("""{"ok":true}""").RootElement.Clone();
            });

            // ShareSquadPresence defaults to false (opt-in only!) even when ShareSessionReports is true
            var defaultPrefs = new HellForgePreferences { InstallRoot = fakeRoot, Mode = "clonedivers", PlayerLabel = "Cody", DiscordRpcEnabled = false, ShareSessionReports = true };
            check(!defaultPrefs.ShareSquadPresence, "ShareSquadPresence defaults to false so upgrading users never broadcast live presence without opting in");
            seenRequests.Clear();
            await using (var optOutHost = new WindowsForgeHost(defaultPrefs) { SquadReporter = client, IsGameProcessRunning = () => false })
            {
                await optOutHost.RefreshSquadLobbyAsync();
                check(seenRequests.Count == 0 && !optOutHost.GetHomeState().SquadSharingEnabled,
                    "RefreshSquadLobbyAsync sends zero /presence or /squad/lobby requests while ShareSquadPresence is false");
            }

            // Anonymous self-identification via opaque PresenceId + conflict-free target host resolution
            var anonStates = ForgeSquadLobbyHelper.ToUiStates(
                [
                    new SquadLobbyMember("Anonymous", "clonedivers", "r32-946c", "7ff", "standard", "2.7.0", "lobby", "2026-12-25T20:00:00Z", "0123456789abcdef"),
                    new SquadLobbyMember("Anonymous", "empire", "r32-946c", "7ff", "campaign-arc", "2.7.0", "playing", "2026-12-25T20:01:00Z", "fedcba9876543210")
                ],
                selfPlayerLabel: null,
                selfPresenceId: "0123456789abcdef");
            check(anonStates.Count == 2 && anonStates[0].IsSelf && !anonStates[1].IsSelf,
                "ToUiStates identifies Anonymous self strictly by opaque PresenceId without hiding other Anonymous peers");

            // ResolveHostCandidate must NOT skip an already-matching active playing host to pick a mismatched lobby stranger,
            // and must mark multiple conflicting playing hosts ambiguous until explicitly selected!
            var basePreview = new PreviewForgeHost("home-empire").GetHomeState();
            var matchedPlayingPlusMismatchedLobby = basePreview with
            {
                SquadLobby =
                [
                    new("Owen", "empire", basePreview.SquadMatchHash, basePreview.OptionalModMask, basePreview.BattleDirectorMode, "2.7.0", "playing", "2026-12-25T20:00:00Z", false, "label:owen"),
                    new("Stranger", "clonedivers", basePreview.SquadMatchHash, "5f7", "behind-enemy-lines", "2.7.0", "lobby", "2026-12-25T20:00:00Z", false, "label:stranger")
                ]
            };
            check(ForgeSquadLobbyHelper.ResolveHostCandidate(matchedPlayingPlusMismatchedLobby, out var ambig1)?.Player == "Owen" &&
                  !ambig1 && ForgeSquadLobbyHelper.SelectMatchTarget(matchedPlayingPlusMismatchedLobby) == null,
                "SelectMatchTarget stays SYNCED with an already-matching playing host instead of switching to a mismatched lobby player");

            var twoConflictingPlaying = basePreview with
            {
                SquadLobby =
                [
                    new("Owen", "empire", basePreview.SquadMatchHash, basePreview.OptionalModMask, "campaign-arc", "2.7.0", "playing", "2026-12-25T20:00:00Z", false, "label:owen"),
                    new("Stranger", "clonedivers", basePreview.SquadMatchHash, "5f7", "behind-enemy-lines", "2.7.0", "playing", "2026-12-25T20:00:00Z", false, "label:stranger")
                ]
            };
            check(ForgeSquadLobbyHelper.ResolveHostCandidate(twoConflictingPlaying, out var ambig2) == null && ambig2 &&
                  ForgeSquadLobbyHelper.ResolveHostCandidate(twoConflictingPlaying with { SelectedSquadHostKey = "label:stranger" }, out var ambig3)?.Player == "Stranger" && !ambig3,
                "Conflicting playing hosts require explicit host selection rather than auto-picking an unrelated player");

            var prefs = new HellForgePreferences
            {
                InstallRoot = fakeRoot,
                Mode = "clonedivers",
                PlayerLabel = "Cody",
                DiscordRpcEnabled = false,
                ShareSessionReports = true,
                ShareSquadPresence = true
            };
            prefs.Save(prefsFile);

            seenRequests.Clear();
            await using var host = new WindowsForgeHost(prefs)
            {
                SquadReporter = client,
                IsGameProcessRunning = () => false
            };

            const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
            var initialMods = new HellForgeMods(
                currentModEnabled.Select(kv => new HellForgeMod(
                    kv.Key,
                    kv.Key == "local.lego-stud-arcade" ? "LEGO Star Wars Arcade" : kv.Key,
                    kv.Value,
                    Path.Combine(fakeRoot, "mods", kv.Key),
                    ["client"],
                    "1.0.0")).ToList(),
                [],
                null);
            typeof(WindowsForgeHost).GetField("lastMods", flags)!.SetValue(host, initialMods);

            // Battle Director writes clonedivers-host-options.json immediately across all 4 modes (even mid-session!)
            var activeSessionStatus = new HellForgeStatus(fakeRoot, "0.5.0-beta", "25480438", true, true, Running: true, true, true, null, null);
            typeof(WindowsForgeHost).GetField("lastStatus", flags)!.SetValue(host, activeSessionStatus);
            foreach (var dirMode in new[] { "campaign-arc", "adaptive-frontline", "behind-enemy-lines", "standard" })
            {
                await host.SetBattleDirectorModeAsync(dirMode);
                var hostJsonText = await File.ReadAllTextAsync(HostMutatorConfig.GetFilePath(fakeRoot));
                using var doc = JsonDocument.Parse(hostJsonText);
                check(doc.RootElement.GetProperty("directorMode").GetString() == dirMode &&
                      host.GetHomeState().BattleDirectorMode == dirMode,
                    $"SetBattleDirectorModeAsync('{dirMode}') writes directorMode immediately to clonedivers-host-options.json even mid-mission");
            }
            // Verify subsequent UpdateHostMutatorsAsync preserves directorMode via HostMutatorConfig.Read Extra round-trip!
            await host.SetBattleDirectorModeAsync("campaign-arc");
            typeof(WindowsForgeHost).GetField("lastStatus", flags)!.SetValue(host, activeSessionStatus with { Running = false });
            await host.UpdateHostMutatorsAsync("total-war", "constant", true, "clone-wars");
            check(ForgeDirectorConfig.TryReadFromHostOptions(fakeRoot, out var preservedDir, out _) &&
                  preservedDir == "campaign-arc",
                "clonedivers-host-options.json preserves directorMode across UpdateHostMutatorsAsync writes");

            // LEGO Star Wars Arcade toggle switches optional LEGO overlay mod & persists
            await host.SetLegoArcadeAsync(true);
            check(host.GetHomeState().LegoArcadeEnabled &&
                  switchedCommands.Contains("local.lego-stud-arcade=True") &&
                  ForgeDirectorConfig.TryReadFromHostOptions(fakeRoot, out _, out var diskLego) && diskLego == true,
                "SetLegoArcadeAsync enables opt-in LEGO Star Wars Arcade overlay mod and stamps host options");

            // Tactical Star Wars Radio & Holocomm toggle writes live to clonedivers-host-options.json even mid-session
            check(host.GetHomeState().TacticalRadioComms, "TacticalRadioComms defaults to true");
            typeof(WindowsForgeHost).GetField("lastStatus", flags)!.SetValue(host, activeSessionStatus);
            await host.SetTacticalRadioCommsAsync(false);
            check(!host.GetHomeState().TacticalRadioComms &&
                  !HostMutatorConfig.Read(fakeRoot).TacticalRadioComms &&
                  ForgeDirectorConfig.TryReadFromHostOptions(fakeRoot, out _, out _, out var diskRadioOff) && !diskRadioOff &&
                  host.GetHomeState().ToastNotice is { } radioToast && radioToast.Contains("muted", StringComparison.OrdinalIgnoreCase),
                "SetTacticalRadioCommsAsync(false) hot-reloads tacticalRadioComms=false to clonedivers-host-options.json mid-session");
            await host.SetTacticalRadioCommsAsync(true);
            typeof(WindowsForgeHost).GetField("lastStatus", flags)!.SetValue(host, activeSessionStatus with { Running = false });
            check(host.GetHomeState().TacticalRadioComms && HostMutatorConfig.Read(fakeRoot).TacticalRadioComms,
                "SetTacticalRadioCommsAsync(true) restores tacticalRadioComms=true");

            // Post-Op After-Action Report extraction & formatting
            var aarRunId = "0123456789abcdef0123456789abcdef";
            var aarStamp = DateTimeOffset.Parse("2026-12-26T18:30:00Z");
            var aarSessionDir = Path.Combine(fakeRoot, "logs", "sessions", aarRunId);
            Directory.CreateDirectory(aarSessionDir);
            await File.WriteAllTextAsync(Path.Combine(aarSessionDir, "result.json"), """
                {
                  "completedUtc": "2026-12-26T18:30:00Z",
                  "observedSeconds": 1440,
                  "squadSize": 3,
                  "backendRequests": [
                    { "method": "POST", "path": "/Operation/Mission/Start", "status": 200 },
                    { "method": "POST", "path": "/Operation/Mission/end", "status": 200 },
                    { "method": "POST", "path": "/Operation/Mission/Start", "status": 200 },
                    { "method": "POST", "path": "/lobby/29f6b613-c036-4679-bff8-49ab76389d36/member", "status": 200 }
                  ]
                }
                """);
            var aarTriage = new CrashTriageResult(
                CrashKind.Clean, 0, "Last session exited cleanly.", null, false, null, false,
                ["00:12:00 clean-exit flight_recorder: trig=host_drop(peers=2,world=1) ignored tail C:\\Users\\Secret"],
                SessionId: aarRunId,
                CompletedUtc: aarStamp);
            var extractedOp = SquadReportClient.ExtractSessionOperationMetrics(fakeRoot, aarTriage);
            check(extractedOp.MissionsStarted == 2 && extractedOp.MissionsCompleted == 1 &&
                  extractedOp.SquadSize == 3 && extractedOp.ObservedSeconds == 1440 &&
                  extractedOp.FlightRecorderTag == "trig=host_drop(peers=2,world=1)" &&
                  SquadReportClient.SanitizeFlightRecorderTag("trig=76561198000000000") == null,
                "ExtractSessionOperationMetrics parses mission tallies, squad size, observedSeconds, and privacy-scrubbed flight_recorder tag");
            var aarCard = DiscordReportFormatter.FormatAfterActionReport(
                new DiscordReportInput("2.9.0", "Windows", "25480438", "r34-dc5a", "empire", "mixed-droids", true, false, "ultra", "full", null, fakeRoot, aarTriage),
                directorMode: "campaign-arc", legoArcade: true);
            check(aarCard.Contains("Imperial High Command · After-Action Report", StringComparison.Ordinal) &&
                  aarCard.Contains("1/2 missions completed", StringComparison.Ordinal) &&
                  aarCard.Contains("3-Trooper Squad", StringComparison.Ordinal) &&
                  aarCard.Contains("`trig=host_drop(peers=2,world=1)`", StringComparison.Ordinal) &&
                  !aarCard.Contains("Secret", StringComparison.Ordinal),
                "FormatAfterActionReport generates Star Wars faction Discord After-Action Report card with zero user path leaks");

            // Poll Live Squad Lobby & mount ForgeShellWindow to verify SQUAD ONLINE bar + 1-Click Match Host
            await host.RefreshSquadLobbyAsync();
            check(seenRequests.Any(r => r.Method == HttpMethod.Post && r.Path == "/presence") &&
                  seenRequests.Any(r => r.Method == HttpMethod.Get && r.Path == "/squad/lobby"),
                "RefreshSquadLobbyAsync sends POST /presence and polls GET /squad/lobby when sharing is enabled");

            var win = keep(new ForgeShellWindow(host));
            FlushDispatcher();
            var squadBar = (Avalonia.Controls.Border)typeof(ForgeShellWindow).GetField("squadLobbyStrip", flags)!.GetValue(win)!;
            var squadText = (Avalonia.Controls.TextBlock)typeof(ForgeShellWindow).GetField("squadLobbyMembersText", flags)!.GetValue(win)!;
            var matchBtn = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("squadMatchHostButton", flags)!.GetValue(win)!;
            check(squadBar.IsVisible &&
                  squadText.Text == "Owen · Empire · r31-1234 · Playing" &&
                  matchBtn.IsVisible && matchBtn.IsEnabled,
                "ForgeShellWindow renders SQUAD ONLINE bar with 'Owen · Empire · r31-1234 · Playing' and active Match Host button");

            // Click 1-Click Match Host -> aligns Mode ('empire'), Battle Director ('behind-enemy-lines'), and optional mod mask (disables chaos-invasions)!
            switchedCommands.Clear();
            matchBtn.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
            var waitDeadline = Environment.TickCount64 + 3000;
            while (host.GetHomeState().Mode != "empire" && Environment.TickCount64 < waitDeadline)
            {
                FlushDispatcher();
                await Task.Delay(10);
            }
            FlushDispatcher();

            var afterMatch = host.GetHomeState();
            check(afterMatch.Mode == "empire" &&
                  afterMatch.BattleDirectorMode == "behind-enemy-lines" &&
                  switchedCommands.Contains($"{HellForgePreset.ChaosInvasions}=False") &&
                  ForgeDirectorConfig.TryReadFromHostOptions(fakeRoot, out var matchedDiskDir, out _) &&
                  matchedDiskDir == "behind-enemy-lines",
                "Clicking 1-Click Match Host aligns local Mode, optional catalog mod toggles, and Battle Director mode on disk");

            // Customize drawer controls (DirectorPill-adaptive-frontline + LegoArcadeToggle)
            var openCustBtn = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("customizeOpenButton", flags)!.GetValue(win)!;
            openCustBtn.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
            FlushDispatcher();
            var dirPills = (Dictionary<string, Avalonia.Controls.Primitives.ToggleButton>)typeof(ForgeShellWindow).GetField("directorPills", flags)!.GetValue(win)!;
            var dirDesc = (Avalonia.Controls.TextBlock)typeof(ForgeShellWindow).GetField("directorDescLabel", flags)!.GetValue(win)!;
            check(dirPills.Count == 4 && dirPills["behind-enemy-lines"].IsChecked == true &&
                  dirDesc.Text!.Contains("encirclement", StringComparison.OrdinalIgnoreCase),
                "Customize drawer highlights active Battle Director pill and displays its concise 1-line description");

            dirPills["adaptive-frontline"].RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
            FlushDispatcher();
            check(host.GetHomeState().BattleDirectorMode == "adaptive-frontline" &&
                  dirDesc.Text!.Contains("momentum", StringComparison.OrdinalIgnoreCase),
                "Clicking Adaptive Frontline pill in Customize updates Battle Director mode and description immediately");

            // Empty host MatchHash aligns mode/mods/director without falsely claiming "Matched"
            await host.MatchSquadHostAsync(new ForgeSquadMemberState("Owen", "empire", "", "7ff", "standard", "2.7.0", "playing", "2026-12-25T20:00:00Z"));
            check(host.GetHomeState().ToastNotice is { } emptyHashWinToast &&
                  !emptyHashWinToast.StartsWith("Matched ", StringComparison.Ordinal) &&
                  emptyHashWinToast.Contains("did not report a squad code", StringComparison.Ordinal),
                "WindowsForgeHost.MatchSquadHostAsync requires a non-empty matching host squad code before claiming Matched");

            // Missing optional gameplay mod in host mask fails honestly instead of silently reporting "Matched"
            currentModEnabled.Remove(HellForgePreset.DoubledStratagems);
            await host.MatchSquadHostAsync(new ForgeSquadMemberState("Owen", "empire", "r34-dc5a", "7ff", "standard", "2.9.0", "playing", "2026-12-27T20:00:00Z"));
            check(host.GetHomeState().ToastNotice is { } missToast &&
                  missToast.StartsWith("Couldn't match squad host:", StringComparison.Ordinal) &&
                  missToast.Contains(HellForgePreset.DoubledStratagems, StringComparison.Ordinal),
                "MatchSquadHostAsync rejects missing required host gameplay mods instead of silently claiming Matched");
            currentModEnabled[HellForgePreset.DoubledStratagems] = true;

            // Opting out of ShareSquadPresence clears Squad Lobby, stops all /presence & /squad/lobby calls,
            // and switches the Home Squad strip into offline zero-account SQUAD LOADOUT CODE mode!
            seenRequests.Clear();
            ((ISessionReportSettings)host).ShareSquadPresence = false;
            await host.RefreshSquadLobbyAsync();
            FlushDispatcher();
            var copyCodeBtn = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("squadCopyCodeButton", flags)!.GetValue(win)!;
            var pasteCodeBtn = (Avalonia.Controls.Button)typeof(ForgeShellWindow).GetField("squadPasteMatchButton", flags)!.GetValue(win)!;
            check(squadBar.IsVisible && !matchBtn.IsVisible &&
                  copyCodeBtn.IsVisible && copyCodeBtn.IsEnabled &&
                  pasteCodeBtn.IsVisible && pasteCodeBtn.IsEnabled &&
                  squadText.Text!.StartsWith("cd29:", StringComparison.Ordinal) &&
                  host.GetHomeState().SquadLobby is { Count: 0 } &&
                  !seenRequests.Any(r => r.Path is "/presence" or "/squad/lobby"),
                "Disabling ShareSquadPresence suppresses all presence/lobby traffic while keeping offline Copy Code and Paste & Match active");
        }
        finally
        {
            HellForgeForm.CreateCommands = origCreateCommands;
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", savedPrefsEnv);
            if (Directory.Exists(v27Area)) Directory.Delete(v27Area, recursive: true);
        }
    }

    sealed class StubLobbyHttpHandler(Func<HttpRequestMessage, Task<HttpResponseMessage>> responder) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) =>
            responder(request);
    }

    sealed class StubHellForgeCommands(Func<IReadOnlyList<string>, CancellationToken, JsonElement> runner) : IHellForgeCommands
    {
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default) =>
            Task.FromResult(runner(args, ct));
    }
}

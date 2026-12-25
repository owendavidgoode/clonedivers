using System.Reflection;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class ForgeUpgradeRoutingTests
{
    internal static async Task Run(string area, Action<bool, string> check)
    {
        // Exercise the production controller without downloading or changing an installation.
        var root = Path.Combine(area, "upgrade-routing", "HellForge");
        Directory.CreateDirectory(Path.Combine(root, "app", "cli"));
        File.WriteAllText(Path.Combine(root, "hellforge-install.json"), """{"schemaVersion":1}""");
        File.WriteAllText(Path.Combine(root, "HellForge.exe"), "fixture");
        File.WriteAllText(Path.Combine(root, "app", "cli", "HellForge.Cli.exe"), "fixture");
        const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
        static void Set(WindowsForgeHost host, string name, object value) =>
            typeof(WindowsForgeHost).GetField(name, fields)!.SetValue(host, value);

        // A new game can replace the previous one between two five-second polls.
        await using (var ui = new WindowsForgeHost(new HellForgePreferences
        {
            InstallRoot = root, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false
        }) { IsGameProcessRunning = () => false })
        {
            var first = new HellForgeStatus(root, "0.5.0-beta", HellForgePack.SupportedBuild,
                false, true, true, false, true, null, null)
                { RunFolder = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")) };
            var next = first with { RunFolder = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")) };
            var samples = (SessionMemoryTracker)typeof(WindowsForgeHost).GetField("memoryTracker", fields)!.GetValue(ui)!;
            void Seed()
            {
                samples.TrySample(true, () => new SessionMemoryObservation(DateTimeOffset.UtcNow,
                    new SystemMemorySnapshot(4096, 500, 0, 0, 3000, 8192),
                    [new ProcessMemorySample(1234, "helldivers2", 100, 101, 177, 0)]));
                Set(ui, "gameProcessObserved", true);
                Set(ui, "sessionWasActive", true);
                Set(ui, "sessionStartUtc", DateTimeOffset.UtcNow.AddMinutes(-7));
            }
            bool Tracked() => (bool)typeof(WindowsForgeHost).GetField("sessionWasActive", fields)!.GetValue(ui)!;
            bool HasDuration() => typeof(WindowsForgeHost).GetField("sessionStartUtc", fields)!.GetValue(ui) != null;

            ui.ApplySessionStatus(first, launchAccepted: true);
            Seed();
            ui.ApplySessionStatus(first with { RunFolder = first.RunFolder!.ToUpperInvariant() });
            check(samples.SampleCount == 1 && samples.PeakGamePrivateBytes == 177 && Tracked() && HasDuration(),
                "a Windows path case change preserves this run's memory history and duration");
            ui.ApplySessionStatus(first with { RunFolder = null });
            check(samples.SampleCount == 1 && Tracked(), "a transient missing folder keeps the last known identity");
            ui.ApplySessionStatus(next);
            check(samples.SampleCount == 0 && samples.PeakGamePrivateBytes == 0 && !Tracked() && !HasDuration(),
                "a replacement session gets its own samples and duration without an idle poll");
            check(ui.GetHomeState().HeaderBadgeText == "Launching…",
                "a replacement cannot inherit the previous game's observed window");
            Seed();
            ui.ApplySessionStatus(next with { Running = false });
            check(samples.SampleCount == 1 && Tracked() && HasDuration(),
                "a normal completion preserves the run until its exit report is collected");
            ui.ApplySessionStatus(first with { Running = false });
            check(samples.SampleCount == 0 && !Tracked() && !HasDuration(),
                "an intervening completed game cannot become the previous game's report");
            Seed();
            ui.ApplySessionStatus(first with { RunFolder = null }, launchAccepted: true);
            check(samples.SampleCount == 0 && !HasDuration(),
                "a launch acknowledgement clears prior peaks before the next status poll");
            Seed();
            ui.ApplySessionStatus(null);
            check(samples.SampleCount == 0 && !Tracked() && !HasDuration(),
                "changing the installation clears game tracking and prior memory history");
        }

        foreach (var (version, engine, sdk) in new[] { ("0.4.0-beta", "0.1.47", 16), ("0.3.0-beta", "0.1.41", 15) })
        {
            var status = new HellForgeStatus(root, version, HellForgePack.SupportedBuild, true, true,
                false, false, true, null, null, CompatibilityProblem: "This launcher requires HellForge 0.5.", Engine: engine, ModSdk: sdk);
            await using var host = new WindowsForgeHost(new HellForgePreferences
            {
                InstallRoot = root, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false
            });
            host.IsGameProcessRunning = () => false;
            Set(host, "lastStatus", status);
            // Keep background polling out of this deterministic saved-status routing fixture.
            Set(host, "setupPolling", true);
            var calls = 0;
            IProgress<ForgeSetupProgress>? oldReport = null;
            host.UpdateForgeAsync = (target, report, _) =>
            {
                check(target == root, version + " upgrade targets the existing installation");
                calls++;
                if (calls == 1) oldReport = report;
                if (calls == 2)
                {
                    report!.Report(new("Checking current setup", CanCancel: true));
                    LauncherRedesignTests.FlushDispatcher();
                    check(host.GetSetupState() is { IsBusy: true, CanCancel: true, Progress.Stage: "Checking current setup" },
                        version + " current setup progress reaches the wizard");
                    oldReport!.Report(new("Retired upgrade", CanCancel: true));
                    LauncherRedesignTests.FlushDispatcher();
                    check(host.GetHomeState().Progress == null, version + " an old upgrade cannot revive Home progress during setup");
                    report.Report(new("Queued before failure", CanCancel: true, QrRows: ["fixture"]));
                }
                throw new IOException("Upgrade routing fixture stopped before download.");
            };
            var setupOpened = false;
            host.SetupVisibilityChanged += visible => setupOpened |= visible;
            check(host.GetHomeState().PrimaryActionLabel == "UPGRADE HELLFORGE", version + " Home offers upgrade");
            await host.TriggerPrimaryActionAsync();
            check(calls == 1 && !setupOpened, version + " Home upgrade bypasses incompatible-runtime new-install setup");

            await host.EnterSetupAsync();
            var setup = host.GetSetupState();
            check(setup.HasInstallation && setup.InstallFolder == root && setup.Step == 2 && setup.ForgeUpgradeAvailable,
                version + " direct wizard entry retains the existing root despite expected engine/SDK mismatch");
            // A routing regression must never fall through to installing at a real recommended drive.
            if (setup.HasInstallation && setup.InstallFolder == root && setup.Step == 2)
                await host.TriggerSetupPrimaryActionAsync();
            LauncherRedesignTests.FlushDispatcher();
            check(host.GetSetupState() is { Progress: null, QrRows: null, CanCancel: false, IsBusy: false },
                version + " delayed setup progress cannot restore a stale prompt after failure");
            check(calls == 2 && host.GetSetupState().Detail.Contains("stopped before download"),
                version + " wizard retries use in-place upgrade, never fresh installation");

            var previous = (HellForgeForm.SteamReadyCheck, HellForgeForm.CreateCommands,
                Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS"));
            try
            {
                HellForgeForm.SteamReadyCheck = () => true;
                HellForgeForm.CreateCommands = _ => throw new IOException("Unexpected fallthrough to game setup.");
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(area, "upgrade-reconnect.json"));
                var prefs = new HellForgePreferences { InstallRoot = Path.Combine(area, "saved"), Mode = "regular",
                    AutoPerformanceTier = false, DiscordRpcEnabled = false };
                await using var reconnect = new WindowsForgeHost(prefs) { IsGameProcessRunning = () => false };
                Set(reconnect, "inSetup", true);
                Set(reconnect, "setupInstallRoot", root);
                Set(reconnect, "setupFolder", root);
                Set(reconnect, "lastStatus", status);
                int upgrades = 0;
                reconnect.UpdateForgeAsync = (target, _, _) =>
                {
                    if (target == root) upgrades++;
                    throw new IOException("Stopped before upgrade.");
                };
                check(reconnect.GetSetupState().ForgeUpgradeAvailable, version + " reconnected drive offers an upgrade");
                await reconnect.TriggerSetupPrimaryActionAsync();
                check(upgrades == 1 && prefs.InstallRoot == root && reconnect.GetSetupState().Detail == "Stopped before upgrade.",
                    version + " reconnect upgrades the displayed installation exactly once on the first click");
            }
            finally
            {
                (HellForgeForm.SteamReadyCheck, HellForgeForm.CreateCommands) = (previous.Item1, previous.Item2);
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", previous.Item3);
            }

            Set(host, "lastStatus", status with { Running = true });
            var callsBeforeRunning = calls;
            await host.TriggerPrimaryActionAsync();
            check(calls == callsBeforeRunning, version + " running session cannot enter upgrade");

            Set(host, "lastStatus", status with { Engine = "unsupported" });
            await host.EnterSetupAsync();
            check(!host.GetSetupState().HasInstallation,
                version + " unsupported runtime still requires a separate reviewed installation");
        }
    }
}

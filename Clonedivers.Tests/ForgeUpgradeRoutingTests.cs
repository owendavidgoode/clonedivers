using System.Reflection;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class ForgeUpgradeRoutingTests
{
    internal static async Task Run(string area, Action<bool, string> check)
    {
        // Exercise the production controller without downloading or changing an installation.
        var root = Path.Combine(area, "upgrade-routing", "HellForge");
        Directory.CreateDirectory(root);
        File.WriteAllText(Path.Combine(root, "hellforge-install.json"), "{}");
        const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
        static void Set(WindowsForgeHost host, string name, object value) =>
            typeof(WindowsForgeHost).GetField(name, fields)!.SetValue(host, value);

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
            host.UpdateForgeAsync = (target, _, _) =>
            {
                check(target == root, version + " upgrade targets the existing installation");
                calls++;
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
            check(calls == 2 && host.GetSetupState().Detail.Contains("stopped before download"),
                version + " wizard retries use in-place upgrade, never fresh installation");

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

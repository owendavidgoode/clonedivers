using System.Text.Json;

namespace Clonedivers;

internal static class LinuxForgeTerminal
{
    internal static async Task<int> RunAsync(string[] args,
        Func<LinuxForgePreferences, string, CancellationToken, Task<LinuxForgePlayer>>? connect = null,
        string? privateDirectory = null)
    {
        if (args.Contains("--version")) { Console.WriteLine("Clonedivers Forge Linux " + AppInfo.Version); return 0; }
        if (args.Contains("--help") || args.Contains("-h"))
        {
            Console.WriteLine("""
                Clonedivers Forge for Linux
                --forge --gui                     Open Regular / Clones / Empire desktop
                --forge report                    Save a local support ZIP without connecting
                Connecting can change game settings, mods and local account data.
                --forge --allow-maintenance status  Show live readiness as JSON (--plain for a summary)
                --forge --allow-maintenance mods    Show the official mod catalog
                --forge --allow-maintenance account Show verified account import status
                --forge --allow-maintenance report  Include live status in the support ZIP
                --forge-root PATH selects the Forge installation.
                --forge-resources PATH selects the complete companion package.
                Commands preserve the dedicated prefix and official namespace/sandbox.
                Linux gameplay/account capture and Windows/Linux co-op are unqualified.
                --steam opens the preserved Steam fallback; Forge packages default to Forge.
                """);
            return 0;
        }
        using var cancellation = new CancellationTokenSource();
        ConsoleCancelEventHandler stop = (_, e) => { e.Cancel = true; cancellation.Cancel(); };
        Console.CancelKeyPress += stop;
        try
        {
            string? installRoot = null;
            var resources = Path.Combine(AppContext.BaseDirectory, "forge");
            var command = "status";
            var allowMaintenance = false;
            for (var i = 0; i < args.Length; i++)
                switch (args[i])
                {
                    case "--forge": case "--terminal": case "--tui": case "--plain": break;
                    case "--allow-maintenance": allowMaintenance = true; break;
                    case "--forge-root": installRoot = Value(args, ref i); break;
                    case "--forge-resources": resources = Value(args, ref i); break;
                    case "status": case "mods": case "account": case "report": command = args[i]; break;
                    default: throw new ArgumentException("Unsupported Forge diagnostic argument. Use --forge --help; player actions are in the desktop launcher.");
                }
            if (!allowMaintenance && command != "report")
                throw new InvalidOperationException("Connecting to Forge can change game settings, mods and local account data. Use --allow-maintenance for live diagnostics or report for an offline ZIP.");
            var preferences = LinuxForgePreferences.Load(privateDirectory == null ? null : Path.Combine(privateDirectory, "forge.json"));
            if (installRoot != null) preferences.InstallRoot = installRoot;
            connect ??= LinuxForgePlayer.ConnectAsync;
            if (command == "report")
            {
                // Export the Forge workflow even if its connection cannot start. Do not
                // silently fall back to Steam metadata and an unrelated old recording.
                ForgePlayerState? state = null; string? error = null;
                if (!allowMaintenance) error = "Offline report. Live status requires --allow-maintenance.";
                else
                {
                    try { await using var connection = await connect(preferences, resources, cancellation.Token); state = connection.State; }
                    catch (Exception ex) when (ex is not OperationCanceledException) { error = ex.Message; }
                }
                Console.WriteLine(LinuxSupport.SaveReport(null, new Settings(), configDirectory: privateDirectory, home: privateDirectory,
                    forge: new(preferences.InstallRoot, preferences.Mode, state, error)));
                return 0;
            }
            await using var player = await connect(preferences, resources, cancellation.Token);
            if (command == "mods") Console.WriteLine(JsonSerializer.Serialize(player.State?.Mods, HellForgePack.Json));
            else if (command == "account") Console.WriteLine(JsonSerializer.Serialize(player.State?.Account, HellForgePack.Json));
            else if (args.Contains("--plain"))
            {
                var view = ForgePresentation.Resolve(player.State, connected: true, active: player.SessionActive, ownsSession: player.OwnsSession,
                    canLaunch: player.CanLaunch, disconnected: player.Disconnected, error: player.Error);
                Console.WriteLine(view.Headline + "\n" + view.Detail + (view.Action == ForgeAction.None ? "" : "\nOpen the desktop launcher to " + view.Button.ToLowerInvariant() + "."));
            }
            else Console.WriteLine(JsonSerializer.Serialize(player.State, HellForgePack.Json));
            return 0;
        }
        catch (OperationCanceledException) { Console.Error.WriteLine("Stopped. Review official cleanup before reconnecting."); return 130; }
        catch (Exception error) { Console.Error.WriteLine(error.Message); return 1; }
        finally { Console.CancelKeyPress -= stop; }
    }
    static string Value(string[] args, ref int i) => ++i < args.Length ? args[i] : throw new ArgumentException("Missing Forge option value.");
}

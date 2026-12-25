using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using Clonedivers;

internal static class LinuxForgePlayerTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        await TerminalDiagnosticsAsync(root, check);
        await RequiredLoadOrderAsync(check);
        const string hello = "{\"bridge\":\"clonedivers-forge\",\"format\":1}\n";
        check(HellForgeGameplayCatalog.Pinned.Id == "build25480438-r30" && HellForgeGameplayCatalog.Pinned.Artifacts.Count == 19 &&
            HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(HellForgePreset.Optional),
            "Linux embeds and validates the r30 gameplay catalog with all eleven optional mods");
        var cleanupRoot = Path.Combine(root, "portable-cleanup");
        var cleanupRun = Path.Combine(cleanupRoot, "logs", "sessions", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(cleanupRun);
        var cleanupResult = Path.Combine(cleanupRun, "result.json");
        File.WriteAllText(cleanupResult, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"sdkShimOriginalsRestored":false}""");
        var cleanup = CrashTriage.AnalyzeLastSession(cleanupRoot, null);
        check(cleanup.Kind == CrashKind.UnconfirmedExit && cleanup.ExitCode == 0 &&
            !cleanup.ShouldUploadCrash && !cleanup.SuggestStepDown &&
            cleanup.Summary.Contains("cleanup", StringComparison.OrdinalIgnoreCase),
            "Portable triage warns when Forge could not restore files after a zero exit");
        File.WriteAllText(cleanupResult, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"sdkShimOriginalsRestored":true,"jobEmpty":true}""");
        check(CrashTriage.AnalyzeLastSession(cleanupRoot, null).Kind == CrashKind.Clean,
            "Portable triage accepts a clean zero exit with restored files");

        var activation = new Connection();
        var reusePlayer = new LinuxForgePlayer(activation, new LinuxForgePreferences { InstallRoot = root, Mode = "empire" });
        check(!await reusePlayer.ActivateInstalledAsync(default) && activation.Calls.Select(call => call[0]).SequenceEqual(["select-mode", "activate-pack"]),
            "Linux selects the current mode before probing installed files and falls back on a miss");
        activation.Activated = true;
        check(await reusePlayer.ActivateInstalledAsync(default) && activation.Calls.Last()[0] == "player-status" && !activation.Calls.Any(call => call[0] == "prepare-pack"),
            "Linux refreshes after activation without exporting or importing again");
        var brandNewLinux = LinuxForgePreferences.Load(Path.Combine(root, "brand-new-linux", "forge.json"));
        check(brandNewLinux.Mode == "clonedivers" && brandNewLinux.EnemySkin == "mixed-droids" && brandNewLinux.Covenant &&
            brandNewLinux.SquidSkin == "mixed-covenant" &&
            brandNewLinux.DeltaSquad && brandNewLinux.AutoPerformanceTier && brandNewLinux.PerformanceTier == "auto" &&
            brandNewLinux.SoundEffectsEnabled && brandNewLinux.DiscordRpcEnabled && !brandNewLinux.MinimizeToTray &&
            brandNewLinux.HostChaosIntensity == "total-war" && brandNewLinux.HostHeavySeaf == "constant" && brandNewLinux.HostFasterCorpseCleanup &&
            brandNewLinux.HostTheaterPreset == "clone-wars" && brandNewLinux.HostTheaterDefaultVersion == 4,
            "brand-new Linux installs default to mixed-droids, mixed-covenant, AutoPerformanceTier=true, and HostTheaterDefaultVersion=4");
        var legacyLinuxPath = Path.Combine(root, "legacy-linux-forge.json");
        File.WriteAllText(legacyLinuxPath, """{"Format":1,"Mode":"empire","Texture":"lighter","DeathTrooperVoice":true,"EnemySkin":"all-droids","SquidSkin":"native-squids","HostTheaterDefaultVersion":3}""");
        var legacyLinux = LinuxForgePreferences.Load(legacyLinuxPath);
        check(legacyLinux.EnemySkin == "mixed-droids" && legacyLinux.Covenant && legacyLinux.SquidSkin == "mixed-covenant" &&
            !legacyLinux.AutoPerformanceTier && legacyLinux.PerformanceTier == "high" &&
            legacyLinux.HostTheaterPreset == "clone-wars" && legacyLinux.HostChaosIntensity == "total-war" &&
            legacyLinux.HostHeavySeaf == "constant" && legacyLinux.HostTheaterDefaultVersion == 4 &&
            !legacyLinux.PackSelection().Options.GetValueOrDefault("deathtrooper") &&
            !legacyLinux.SelectionCommand().Contains("--deathtrooper"),
            "existing pre-v4 Linux forge.json migrates all-droids/native-squids once to mixed-droids/mixed-covenant and strips DeathTrooperVoice");
        var explicitStdLinuxPath = Path.Combine(root, "v230-explicit-std-linux.json");
        var explicitStdLinux = new LinuxForgePreferences { Mode = "clonedivers", EnemySkin = "all-droids", SquidSkin = "native-squids", HostTheaterPreset = "standard", HostChaosIntensity = "standard", HostHeavySeaf = "standard" };
        explicitStdLinux.Save(explicitStdLinuxPath);
        var savedLinuxJson = File.ReadAllText(explicitStdLinuxPath);
        var reloadedStdLinux = LinuxForgePreferences.Load(explicitStdLinuxPath);
        check(reloadedStdLinux.EnemySkin == "all-droids" && reloadedStdLinux.SquidSkin == "native-squids" &&
            reloadedStdLinux.HostTheaterPreset == "standard" && reloadedStdLinux.HostChaosIntensity == "standard" &&
            reloadedStdLinux.HostHeavySeaf == "standard" && reloadedStdLinux.HostTheaterDefaultVersion == 4 &&
            !savedLinuxJson.Contains("DeathTrooperVoice", StringComparison.OrdinalIgnoreCase),
            "v2.3+ Linux forge.json with HostTheaterDefaultVersion=4 preserves explicit post-v4 all-droids/native-squids/standard choices and never writes DeathTrooperVoice");

        // In v4, missing choices inherit the mixed defaults. A stale legacy
        // checkbox must not override a more specific selection by JSON order.
        var partialPath = Path.Combine(root, "partial-skins.json");
        foreach (var (json, enemy, squid) in new[]
        {
            ("""{"HostTheaterDefaultVersion":4}""", "mixed-droids", "mixed-covenant"),
            ("""{"HostTheaterDefaultVersion":4,"EnemySkin":null,"SquidSkin":null}""", "mixed-droids", "mixed-covenant"),
            ("""{"HostTheaterDefaultVersion":4,"Droids":false,"EnemySkin":null,"Covenant":true,"SquidSkin":null}""", "native-automatons", "all-covenant"),
            ("""{"HostTheaterDefaultVersion":4,"Mode":"empire","EnemySkin":"mixed-droids","Droids":false,"SquidSkin":"mixed-covenant","Covenant":false}""", "mixed-droids", "mixed-covenant"),
            ("""{"HostTheaterDefaultVersion":4,"enemySkin":"native-automatons","Droids":true,"SquidSkin":"all-covenant","Covenant":false}""", "native-automatons", "all-covenant"),
            ("""{"HostTheaterDefaultVersion":4,"Droids":false,"EnemySkin":"all-droids","Covenant":true,"SquidSkin":"native-squids"}""", "all-droids", "native-squids"),
            ("""{"HostTheaterDefaultVersion":4,"Droids":false,"Covenant":true}""", "native-automatons", "all-covenant")
        })
        {
            File.WriteAllText(partialPath, json);
            var loaded = LinuxForgePreferences.Load(partialPath);
            var selected = loaded.PackSelection().Options;
            check(loaded.EnemySkin == enemy && loaded.SquidSkin == squid && File.ReadAllText(partialPath) == json &&
                  selected["droids"] == (enemy != "native-automatons") && selected["mixed-droids"] == (enemy == "mixed-droids") &&
                  selected["covenant"] == (squid != "native-squids") && selected["mixed-covenant"] == (squid == "mixed-covenant"),
                  $"Linux resolves partial v4 preferences without rewriting them: {loaded.Mode}/{enemy}/{squid}");
        }

        var legacyLinuxCovTruePath = Path.Combine(root, "legacy-linux-cov-true.json");
        File.WriteAllText(legacyLinuxCovTruePath, """{"Format":1,"Mode":"clonedivers","EnemySkin":"native-automatons","Covenant":true}""");
        var legacyLinuxCovTrue = LinuxForgePreferences.Load(legacyLinuxCovTruePath);
        check(legacyLinuxCovTrue.EnemySkin == "native-automatons" && legacyLinuxCovTrue.SquidSkin == "all-covenant" && legacyLinuxCovTrue.Covenant,
            "existing pre-v4 Linux forge.json preserves explicit native-automatons and Covenant=true ('all-covenant') during v4 migration");

        // M4: Upgrading v2.0.3 manual PerformanceTier ('balanced'+'lighter' and 'ultra-potato'+'reduced512') reconciles PerformanceTier on Linux
        var linuxM4BalPath = Path.Combine(root, "linux-m4-balanced.json");
        File.WriteAllText(linuxM4BalPath, """{"Format":1,"Mode":"clonedivers","AutoPerformanceTier":false,"PerformanceTier":"balanced","Texture":"lighter"}""");
        var linuxM4Bal = LinuxForgePreferences.Load(linuxM4BalPath);
        var linuxM4PotPath = Path.Combine(root, "linux-m4-potato.json");
        File.WriteAllText(linuxM4PotPath, """{"Format":1,"Mode":"empire","AutoPerformanceTier":false,"PerformanceTier":"ultra-potato","Texture":"reduced512"}""");
        var linuxM4Pot = LinuxForgePreferences.Load(linuxM4PotPath);
        check(!linuxM4Bal.AutoPerformanceTier && linuxM4Bal.Texture == "lighter" && linuxM4Bal.PerformanceTier == "high" &&
              !linuxM4Pot.AutoPerformanceTier && linuxM4Pot.Texture == "reduced512" && linuxM4Pot.PerformanceTier == "low-512",
              "M4: LinuxForgePreferences.Load reconciles v2.0.3 manual PerformanceTier with saved Texture");

        // Milestone 2/v2.3: all 5 texture profiles + 3-way SquidSkin + no DeathTrooperVoice on Linux
        foreach (var tex in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
        {
            var lp = new LinuxForgePreferences
            {
                Mode = "empire",
                Texture = tex,
                AutoPerformanceTier = false,
                PerformanceTier = PerformanceTierAdvisor.TierFromPackTexture(tex),
                SquidSkin = "mixed-covenant"
            };
            lp.Validate();
            var cmd = lp.SelectionCommand();
            var sel = lp.PackSelection();
            check(sel.Version == "2026.12.20-r72" &&
                  sel.Texture == tex &&
                  sel.Options["mixed-covenant"] &&
                  sel.Options["covenant"] &&
                  !sel.Options.GetValueOrDefault("deathtrooper") &&
                  cmd.Contains("--squid-skin") && cmd.Contains("mixed-covenant") &&
                  !cmd.Contains("--deathtrooper"),
                  $"LinuxForgePreferences accepts texture '{tex}', emits --squid-skin without --deathtrooper, and resolves Empire r72 without deathtrooper");
        }

        // HellForge 0.5: PlayWithoutAccountSync & GalacticWar preferences validate, persist, and propagate to SelectionCommand
        var syncLaterPrefs = new LinuxForgePreferences { Mode = "empire", PlayWithoutAccountSync = true, GalacticWar = "open" };
        syncLaterPrefs.Validate();
        var syncLaterPath = Path.Combine(root, "linux-05-sync-later.json");
        syncLaterPrefs.Save(syncLaterPath);
        var syncLaterLoaded = LinuxForgePreferences.Load(syncLaterPath);
        var syncLaterCmd = syncLaterLoaded.SelectionCommand();
        check(syncLaterLoaded.PlayWithoutAccountSync && syncLaterLoaded.GalacticWar == "open" &&
              syncLaterCmd.Skip(1).Chunk(2).Any(p => p[0] == "--play-without-sync" && p[1] == "yes"),
              "LinuxForgePreferences persists PlayWithoutAccountSync=true & GalacticWar='open' and emits --play-without-sync yes");
        await SavedGalacticWarAsync(syncLaterLoaded, check);

        // #67 Pre-window launching UX on LinuxForgeHost ("Launching Helldivers 2 — please wait…" + "Cancel Launch" -> "Helldivers 2 is running" + "END SESSION")
        await using (var linuxLaunching = new LinuxForgeHost(["--forge-preview", "launching"]))
        {
            var st = linuxLaunching.GetHomeState();
            check(st.IsSessionRunning &&
                  st.HeaderBadgeText == "Launching…" &&
                  st.Headline == ForgeTacticalCopy.LaunchingHeadline &&
                  st.Detail == ForgeTacticalCopy.LaunchingDetail &&
                  st.PrimaryActionLabel == ForgeTacticalCopy.LaunchingPrimaryButton &&
                  !st.PrimaryActionEnabled &&
                  st.SecondaryActionLabel == ForgeTacticalCopy.CancelLaunchButton &&
                  st.Progress is { IsIndeterminate: true },
                  "LinuxForgeHost shows 'Launching Helldivers 2 — please wait…', pulsing progress, disabled primary CTA, and 'Cancel Launch' while staging (#67)");
        }
        await using (var linuxRunning = new LinuxForgeHost(["--forge-preview", "running"]))
        {
            var st = linuxRunning.GetHomeState();
            check(st.IsSessionRunning &&
                  st.HeaderBadgeText == "Session Active" &&
                  st.Headline == ForgeTacticalCopy.RunningHeadline &&
                  st.PrimaryActionLabel == "END SESSION" &&
                  st.PrimaryActionEnabled &&
                  st.SecondaryActionLabel == null &&
                  st.Progress == null,
                  "LinuxForgeHost transitions to 'Helldivers 2 is running' + primary 'END SESSION' once game is running (#67)");
        }

        // L4: LinuxForgeHost.CanClose omits 'Cancel Launch' when attached to an unowned session (!OwnsSession)
        await using (var unownedHost = new LinuxForgeHost(["--forge"], new LinuxForgePreferences { InstallRoot = root }) { IsGameProcessRunning = () => false })
        {
            var unownedConn = new Connection { Running = true };
            var unownedPlayer = new LinuxForgePlayer(unownedConn, new LinuxForgePreferences { InstallRoot = root });
            await unownedPlayer.RefreshAsync();
            typeof(LinuxForgeHost).GetField("player", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.SetValue(unownedHost, unownedPlayer);
            bool canCloseUnowned = unownedHost.CanClose(out var unownedReason);
            check(!canCloseUnowned && unownedReason != null && !unownedReason.Contains("Cancel Launch", StringComparison.Ordinal),
                  "L4: LinuxForgeHost.CanClose does not instruct user to click Cancel Launch when !OwnsSession");
        }

        var legacy512LinuxDir = Path.Combine(root, "legacy-linux-config-512");
        Directory.CreateDirectory(legacy512LinuxDir);
        File.WriteAllText(Path.Combine(legacy512LinuxDir, "config.json"), """{"TextureProfile":"reduced512","Options":{"empire":true}}""");
        var migratedLinux512 = LinuxForgePreferences.Load(Path.Combine(legacy512LinuxDir, "forge.json"));
        check(migratedLinux512.Mode == "empire" && migratedLinux512.Texture == "reduced512" &&
              !migratedLinux512.AutoPerformanceTier && migratedLinux512.PerformanceTier == PerformanceTierAdvisor.Low512,
            "Linux legacy config.json TextureProfile='reduced512' migrates cleanly to Texture='reduced512' and 'low-512' (L8)");

        await using (var linuxHostH4 = new LinuxForgeHost(["--forge-preview", "ready"], new LinuxForgePreferences { MinimizeToTray = true }))
        {
            check(linuxHostH4.GetHomeState().MinimizeToTray, "LinuxForgeHost exposes MinimizeToTray in ForgeHomeState on startup (H4)");
        }
        check(SquadFingerprint.Compute(HellForgeGameplayCatalog.Current).Equals("r30-8cd3", StringComparison.Ordinal) &&
            PerformanceTierAdvisor.Tiers.Count == 5 &&
            DiscordReportFormatter.Format("0.12.0", "r18-d9a9", "clonedivers", "mixed-droids", true, true, "auto", "lighter",
                PerformanceTierAdvisor.Recommend("AMD Radeon GPU", 8.0, 16.0), "/home/deck/HellForge", null).Split('\n').Length is >= 10 and <= 14,
            "Linux shares SquadFingerprint, 5-tier PerformanceTierAdvisor, and 10–14 line DiscordReportFormatter");
        foreach (var texture in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
        {
            var empire = new LinuxForgePreferences { Mode = "empire", Texture = texture, EnemySkin = "all-droids", Covenant = true };
            var on = empire.PackSelection();
            empire.EnemySkin = "mixed-droids";
            var mixed = empire.PackSelection();
            empire.Droids = false;
            var off = empire.PackSelection();
            var saved = Path.Combine(root, "empire-droids-" + texture + ".json"); empire.Save(saved);
            var restored = LinuxForgePreferences.Load(saved);
            check(on.Version == "2026.12.20-r72" && mixed.Version == "2026.12.20-r72" && off.Version == "2026.12.20-r72" &&
                on.Texture == texture && mixed.Texture == texture && off.Texture == texture &&
                on.Options["droids"] && !on.Options["mixed-droids"] && mixed.Options["droids"] && mixed.Options["mixed-droids"] && !off.Options["droids"] &&
                on.Options["covenant"] && off.Options["covenant"] && !restored.Droids &&
                restored.SelectionCommand().Skip(1).Chunk(2).Any(p => p[0] == "--droids" && p[1] == "no") &&
                restored.SelectionCommand().Skip(1).Chunk(2).Any(p => p[0] == "--texture" && p[1] == texture),
                "Linux Empire " + texture + " defaults CIS on, supports Mixed and Covenant, and persists/transmits all variant choices");
            var reduced = texture is "reduced1024" or "reduced512" or "potato256";
            check(on.Files.Count == (reduced ? 261 : 255) && mixed.Files.Count == on.Files.Count && off.Files.Count == (reduced ? 237 : 234) &&
                on.Files.Select(f => f.Name).SequenceEqual(mixed.Files.Select(f => f.Name)) &&
                on.Files.Any(f => f.Sha256 != mixed.Files.Single(g => g.Name == f.Name).Sha256) &&
                off.Files[0].Name == "9ba626afa44a3aa3.patch_1000",
                "Linux Empire " + texture + " exports all three enemy variants with fixed 1000+ archive layers");
            restored.Mode = "clonedivers";
            check(restored.PackSelection().Version == "2026.12.20-r54" && restored.PackSelection().Texture == texture &&
                !restored.PackSelection().Options["droids"] && restored.PackSelection().Options["covenant"] && restored.PackSelection().Files.Count == (reduced ? 165 : 159),
                "returning to Clones r54 preserves its saved texture, droid and Covenant selections");
        }
        var protocol = new ForgeProtocol(new StringReader(hello + "{\"id\":7,\"ok\":true,\"result\":{}}\n"), new StringWriter(), _ => { });
        await protocol.ConnectAsync(CancellationToken.None);
        try { await protocol.SendAsync(["status"]); } catch (InvalidDataException) { }
        check(protocol.Faulted, "an unknown bridge outcome is visible to the frontend as a lost connection");

        var preferences = new LinuxForgePreferences { InstallRoot = root };
        var broken = Path.Combine(root, "bad-host-root");
        Directory.CreateDirectory(broken);
        File.WriteAllText(Path.Combine(broken, "mods"), "blocked");
        var rejected = false;
        try { LinuxForgeHost.PersistHostOptions(broken, preferences.ToHostMutatorOptions()); }
        catch (IOException) { rejected = true; }
        check(rejected, "host settings persistence failure propagates before launch");

        var connection = new Connection { FailStop = true };
        var player = new LinuxForgePlayer(connection, preferences);
        await player.ApplySelectionAsync(); await player.LaunchAsync();
        var stopFailed = false;
        try { await player.DisposeAsync(); } catch (IOException e) when (e.Message == "stop failed") { stopFailed = true; }
        check(stopFailed && connection.Disposed, "failed session stop still closes the transport");

        connection = new Connection();
        player = new LinuxForgePlayer(connection, preferences);
        await player.ApplySelectionAsync(); await player.LaunchAsync();
        check(player.OwnsSession && player.SessionActive, "fixture session is owned before the bridge fails");
        connection.Faulted = true; connection.FailDispose = true;
        check(player.Disconnected && !player.SessionActive && !player.CanLaunch, "a faulted bridge no longer pins the window open with a session it cannot end");
        await player.DisposeAsync();
        check(connection.Disposed && connection.Calls.All(c => c[0] != "stop"), "closing after a bridge fault hands cleanup to the bridge's EOF path without a doomed stop");

        connection = new Connection(); player = new LinuxForgePlayer(connection, preferences);
        await player.ApplySelectionAsync();
        preferences.Mode = "regular"; connection.RefuseSelect = true;
        try { await player.ApplySelectionAsync(); throw new Exception("FAIL: refused selection was accepted"); } catch (ForgeCommandException) { }
        await player.LaunchAsync();
        var play = connection.Calls.FindLastIndex(c => c[0] == "play"); var select = connection.Calls.FindLastIndex(c => c[0] == "select-mode");
        check(connection.Refused.Count == 1 && connection.Refused[0][2] == "regular" && play > select && select >= 0 && connection.Calls[select][2] == "regular","launch re-sends the shown selection so a refused select-mode never plays the stale mode");
        preferences.Mode = "clonedivers";

        connection = new Connection(); player = new LinuxForgePlayer(connection, preferences);
        await player.ImportAsync();
        check(player.State?.Account is { Imported: true, Message: "Opened 3 owned Warbonds." } && player.Error == null,
            "Linux import refresh displays the bridge's owned-Warbond status without losing imported-account readiness");
        connection.Account = new(true, true, "Opened 1 owned Warbonds.");
        await player.RefreshAsync();
        check(player.State is { Account.Message: "Opened 1 owned Warbonds." }, "Linux idle refresh carries the owned-Warbond status into the displayed account message");
        await player.LaunchAsync();
        var imports = connection.Calls.Count(c => c[0] == "account-import");
        try { await player.ImportAsync(); throw new Exception("FAIL: active session accepted account import"); } catch (InvalidOperationException) { }
        check(connection.Calls.Count(c => c[0] == "account-import") == imports, "Linux active sessions defer imports and their owned-Warbond opening before reaching the bridge");

        var bytes = "fixture pack bytes"u8.ToArray(); var sha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
        var source = Path.Combine(root, "player-source.bin"); File.WriteAllBytes(source, bytes);
        HellForgePack.Selection Selection(string texture) => new("clonedivers", texture, "1.0", HellForgePack.SupportedBuild, new string('a', 64),
            new() { ["droids"] = true }, [new PackFile { Name = "0123456789abcdef.patch_0", Size = bytes.Length, Sha256 = sha }]);
        var exports = Path.Combine(root, "player-exports"); var partial = Path.Combine(exports, "linux-partial"); Directory.CreateDirectory(partial);
        var full = Path.Combine(exports, "linux-full");
        await HellForgePack.ExportAsync(new HellForgePack.Plan(Selection("full"), full, new() { [sha] = source }), false);
        var reused = await LinuxForgePlayer.FindExportAsync([partial, full], Selection("full"));
        check(reused?.Output == full && reused.Missing.Count == 0, "a verified earlier export is reused instead of writing another full pack copy");
        check(await LinuxForgePlayer.FindExportAsync([partial, full], Selection("lighter")) == null, "a different selection never reuses a mismatched export");
        var start = DateTime.UtcNow.AddHours(-5);
        for (var i = 0; i < 4; i++) { var old = Path.Combine(exports, "linux-old" + i); Directory.CreateDirectory(old); Directory.SetLastWriteTimeUtc(old, start.AddHours(i)); }
        Directory.SetLastWriteTimeUtc(partial, start.AddHours(-1)); Directory.SetLastWriteTimeUtc(full, start.AddHours(-2));
        var windows = Path.Combine(exports, "clonedivers-windows"); Directory.CreateDirectory(windows); Directory.SetLastWriteTimeUtc(windows, start.AddHours(-3));
        LinuxForgePlayer.PruneExports(exports, full);
        check(Directory.Exists(full) && Directory.Exists(windows) && Directory.Exists(Path.Combine(exports, "linux-old3")) && Directory.Exists(Path.Combine(exports, "linux-old2")) &&
            Directory.EnumerateDirectories(exports, "linux-*").Count() == 3, "an applied import prunes older Linux exports to the imported copy and two recent sources");

        var freshRoot = Path.Combine(root, "fresh-forge", "pfx", "drive_c", "Forge");
        Directory.CreateDirectory(freshRoot);
        var freshPrefs = new LinuxForgePreferences { InstallRoot = freshRoot, Mode = "regular" };
        var freshPlayer = new LinuxForgePlayer(new Connection(), freshPrefs);
        freshPrefs.Mode = "clonedivers";
        var freshPlan = await freshPlayer.PlanAppearanceAsync();
        var freshExportsRoot = Path.Combine(Path.GetDirectoryName(freshRoot)!, "Clonedivers-HellForge-cache", "exports");
        check(freshPlan.Selection.Mode == freshPrefs.PackSelection().Mode && freshPlan.Missing.Count > 0 &&
            freshPlan.Output.StartsWith(Path.Combine(freshExportsRoot, "linux-"), StringComparison.Ordinal),
            "appearance planning succeeds on a fresh Forge install without a mods folder");

        await DownloadEstimateAsync(root, freshPlan, check);
        var modsDir = Path.Combine(freshRoot, "mods");
        Directory.CreateDirectory(modsDir);
        File.WriteAllBytes(Path.Combine(modsDir, "sample.patch_0"), new byte[freshPlan.Missing.Min(f => f.Size)]);
        var withModsPlan = await freshPlayer.PlanAppearanceAsync();
        check(withModsPlan.Selection.Mode == freshPrefs.PackSelection().Mode && withModsPlan.Output != freshPlan.Output &&
            withModsPlan.Output.StartsWith(Path.Combine(freshExportsRoot, "linux-"), StringComparison.Ordinal),
            "appearance planning succeeds when a normal Forge mods folder exists");

        var fileModsRoot = Path.Combine(root, "file-mods-forge", "pfx", "drive_c", "Forge");
        Directory.CreateDirectory(fileModsRoot);
        File.WriteAllText(Path.Combine(fileModsRoot, "mods"), "not a directory");
        var fileModsPrefs = new LinuxForgePreferences { InstallRoot = fileModsRoot, Mode = "clonedivers" };
        var fileModsPlan = await new LinuxForgePlayer(new Connection(), fileModsPrefs).PlanAppearanceAsync();
        check(fileModsPlan.Selection.Mode == fileModsPrefs.PackSelection().Mode &&
            fileModsPlan.Output.StartsWith(Path.Combine(Path.GetDirectoryName(fileModsRoot)!, "Clonedivers-HellForge-cache", "exports", "linux-"), StringComparison.Ordinal),
            "appearance planning ignores a regular file at mods instead of failing");

        var v2Prefs = new LinuxForgePreferences { Mode = "clonedivers", Texture = "reduced512", EnemySkin = "mixed-droids", DeltaSquad = true, Covenant = false };
        var v2Sel = v2Prefs.PackSelection();
        check(v2Prefs.Droids && v2Prefs.EnemySkin == "mixed-droids" && v2Sel.Version == "2026.12.20-r54" && v2Sel.Texture == "reduced512" &&
            v2Sel.Options["commandos"] && v2Sel.Options["droids"] && v2Sel.Options["mixed-droids"] && v2Sel.Files.Count == 183 && v2Sel.Files.Sum(f => f.Size) == 6814503589L &&
            v2Sel.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_35").Sha256 == "5158f2ed70ba9c3fcaac912dc1d0c2509ff648003ed4b7b3585da59c6138d35a" &&
            v2Sel.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_32").Sha256 == "fd7488932188b2db9c60e24249d6472a3518a6d4982057de46f628a3cd84288c",
            $"Linux v2.1 EnemySkin and reduced512 resolve natively against Clones r54 Delta Squad (files={v2Sel.Files.Count}, bytes={v2Sel.Files.Sum(f => f.Size)}, intro={v2Sel.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_32").Sha256})");
        v2Prefs.DeltaSquad = false;
        var v2NoDelta = v2Prefs.PackSelection();
        check(v2NoDelta.Mode == "clonedivers" && !v2NoDelta.Options["commandos"] && v2NoDelta.Files.Count == 183 &&
            v2NoDelta.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_32").Sha256 == "c682704d250847586c1ada798010afbba208274da421b27e096d6f75ef00bb4a" &&
            v2NoDelta.Files.Sum(f => f.Size) - v2Sel.Files.Sum(f => f.Size) == 109204616L,
            "Linux DeltaSquad=false retains the recovered Venator intro with clone voices despite combinedRoster=true");
        v2Prefs.DeltaSquad = true;
        v2Prefs.EnemySkin = "native-automatons";
        check(!v2Prefs.Droids && !v2Prefs.PackSelection().Options["droids"] && v2Prefs.PackSelection().Files.Count == 156 && v2Prefs.SelectionCommand().Contains("native-automatons"),
            "Linux EnemySkin native-automatons updates Droids, selects 156 files, and propagates to select-mode arguments");

        try
        {
            var outsideMods = Path.Combine(root, "outside-mods");
            Directory.CreateDirectory(outsideMods);
            var linkModsRoot = Path.Combine(root, "link-mods-forge", "pfx", "drive_c", "Forge");
            Directory.CreateDirectory(linkModsRoot);
            Directory.CreateSymbolicLink(Path.Combine(linkModsRoot, "mods"), outsideMods);
            var rejectedLink = false;
            try { await new LinuxForgePlayer(new Connection(), new LinuxForgePreferences { InstallRoot = linkModsRoot, Mode = "clonedivers" }).PlanAppearanceAsync(); }
            catch (InvalidDataException) { rejectedLink = true; }
            check(rejectedLink, "appearance planning rejects a symlinked Forge mods folder");

            var danglingModsRoot = Path.Combine(root, "dangling-mods-forge", "pfx", "drive_c", "Forge");
            Directory.CreateDirectory(danglingModsRoot);
            Directory.CreateSymbolicLink(Path.Combine(danglingModsRoot, "mods"), Path.Combine(root, "missing-outside-mods"));
            var rejectedDangling = false;
            try { await new LinuxForgePlayer(new Connection(), new LinuxForgePreferences { InstallRoot = danglingModsRoot, Mode = "clonedivers" }).PlanAppearanceAsync(); }
            catch (InvalidDataException) { rejectedDangling = true; }
            check(rejectedDangling, "appearance planning rejects a dangling symlink at Forge mods");
        }
        catch (UnauthorizedAccessException) when (OperatingSystem.IsWindows()) { Console.WriteLine("SKIP: mods symlink fixtures require Windows privileges; Linux CI must run these cases."); }
        catch (IOException error) when (OperatingSystem.IsWindows() && (error.HResult & 0xffff) == 1314) { Console.WriteLine("SKIP: mods symlink fixtures require Windows privileges; Linux CI must run these cases."); }
    }

    static async Task DownloadEstimateAsync(string root, HellForgePack.Plan plan, Action<bool, string> check)
    {
        var home = Path.Combine(root, "estimate-home");
        var install = Directory.CreateDirectory(Path.Combine(home, "Forge")).FullName;
        var steam = LinuxPlatform.SteamRoots(home).First();
        var game = Path.Combine(steam, "steamapps", "common", GameLocator.GameFolderName);
        Directory.CreateDirectory(Path.Combine(game, "bin"));
        File.WriteAllText(Path.Combine(game, "bin", "helldivers2.exe"), "fixture");
        var data = Directory.CreateDirectory(Path.Combine(game, "data")).FullName;
        var file = plan.Missing.MinBy(f => f.Size)!.Clone();
        var content = new byte[file.Size];
        file.Sha256 = Convert.ToHexString(SHA256.HashData(content)).ToLowerInvariant();
        File.WriteAllBytes(Path.Combine(data, file.Name), content);
        var previousSteam = GameLocator.SteamLibraryFixture;
        var previousHome = Environment.GetEnvironmentVariable("HOME");
        try
        {
            GameLocator.SteamLibraryFixture = steam;
            if (OperatingSystem.IsLinux()) Environment.SetEnvironmentVariable("HOME", home);
            async Task<PackSizePreview> Estimate()
            {
                await using var host = new LinuxForgeHost(["--forge"], new() { InstallRoot = install, AutoPerformanceTier = false });
                var ready = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                host.StateChanged += () => ready.TrySetResult();
                typeof(LinuxForgeHost).GetMethod("ScheduleSizeEstimate", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.Invoke(host, [null]);
                await ready.Task.WaitAsync(TimeSpan.FromSeconds(10));
                return host.GetHomeState().SizePreview;
            }
            var steamOnly = await Estimate();
            check(steamOnly.DownloadBytes == plan.Missing.Sum(f => f.Size) && steamOnly.CachedBytes == 0,
                "Linux download estimate gives no credit for Steam-only size matches");
            var mods = Directory.CreateDirectory(Path.Combine(install, "mods")).FullName;
            File.WriteAllBytes(Path.Combine(mods, file.Name), content);
            var local = await HellForgePack.PlanAsync(plan.Selection with { Files = [file] }, Path.Combine(home, "export"), [mods]);
            check((await Estimate()).CachedBytes == file.Size && local.Local[file.Sha256] == Path.Combine(mods, file.Name),
                "Linux estimate credits Forge mods and the planner reuses verified local content");
        }
        finally
        {
            GameLocator.SteamLibraryFixture = previousSteam;
            if (OperatingSystem.IsLinux()) Environment.SetEnvironmentVariable("HOME", previousHome);
        }
    }

    static async Task TerminalDiagnosticsAsync(string root, Action<bool, string> check)
    {
        var home = Path.Combine(root, "terminal");
        new LinuxForgePreferences { Mode = "empire", InstallRoot = Path.Combine(home, "Forge") }.Save(Path.Combine(home, "forge.json"));
        var attempts = 0;
        async Task<LinuxForgePlayer> Connect(LinuxForgePreferences prefs, string resources, CancellationToken ct)
        {
            attempts++;
            var player = new LinuxForgePlayer(new Connection(), prefs);
            await player.ApplySelectionAsync(ct);
            return player;
        }
        async Task<(int Code, string Output, string Error)> Run(params string[] args)
        {
            var stdout = Console.Out; var stderr = Console.Error;
            using var output = new StringWriter(); using var error = new StringWriter();
            try
            {
                Console.SetOut(output); Console.SetError(error);
                var code = await LinuxForgeTerminal.RunAsync(args, Connect, home);
                return (code, output.ToString().Trim(), error.ToString());
            }
            finally { Console.SetOut(stdout); Console.SetError(stderr); }
        }

        foreach (var command in new[] { "status", "mods", "account" })
        {
            var refused = await Run("--forge", command);
            check(attempts == 0 && refused.Code != 0 && refused.Error.Contains("--allow-maintenance"),
                $"Forge {command} requires explicit maintenance permission before connecting");
        }
        var headless = ForgeEntryPolicy.Normalize([], forgeEdition: true);
        check(DesktopProgram.UseTerminal(headless, hasDisplay: false) && (await Run(headless)).Code != 0 &&
            (await Run("--forge", "--plain")).Code != 0 && (await Run("--forge", "--forge-root", "--allow-maintenance", "status")).Code != 0 && attempts == 0,
            "implicit headless status, plain output and option values cannot opt into maintenance");
        var report = await Run("--forge", "report");
        check(report.Code == 0 && attempts == 0 && File.Exists(report.Output), "Forge report saves a local ZIP without connecting");
        using (var zip = ZipFile.OpenRead(report.Output))
        using (var entry = zip.GetEntry("report.json")!.Open())
        using (var json = JsonDocument.Parse(entry))
        {
            var forge = json.RootElement.GetProperty("Forge");
            check(json.RootElement.GetProperty("Workflow").GetString() == "Forge" && forge.GetProperty("Mode").GetString() == "empire" &&
                forge.GetProperty("ObservedState").ValueKind == JsonValueKind.Null && forge.GetProperty("Error").GetString()!.Contains("--allow-maintenance"),
                "disconnected Forge report keeps the saved mode and explains missing live data");
        }
        var help = await Run("--forge", "--help");
        var version = await Run("--forge", "--version");
        check(help.Code == 0 && help.Output.Contains("--allow-maintenance") && version.Code == 0 && version.Output.Contains(AppInfo.Version) && attempts == 0,
            "Forge help explains maintenance and version remains offline");
        var live = await Run("--forge", "--allow-maintenance", "--plain", "status");
        check(live.Code == 0 && live.Output.Contains("Ready to play") && attempts == 1,
            "explicit maintenance permission retains connected Forge diagnostics");
        var connected = await Run("--forge", "report", "--allow-maintenance");
        using var archive = ZipFile.OpenRead(connected.Output);
        using var stream = archive.GetEntry("report.json")!.Open();
        using var document = JsonDocument.Parse(stream);
        check(connected.Code == 0 && attempts == 2 && document.RootElement.GetProperty("Forge").GetProperty("ObservedState").GetProperty("Ready").GetBoolean(),
            "an opted-in Forge report includes the connected state");
    }

    static async Task RequiredLoadOrderAsync(Action<bool, string> check)
    {
        var options = HellForgePreset.GuardDogsRequiredOnOptions.Select(name => new HellForgeOption(name, true))
            .Concat(HellForgePreset.GuardDogsRequiredOffOptions.Select(name => new HellForgeOption(name, false))).ToArray();
        var mods = HellForgePreset.Required.OrderBy(r => HellForgeGameplayCatalog.Pinned.Order.IndexOf(r.Id))
            .Select(r => new HellForgeMod(r.Id, r.Name, true, "", [], r.Version, r.Id == HellForgePreset.GuardDogs ? options : null)).ToList();
        var connection = new Connection { Account = new(true, true, "Imported"), Mods = new(mods, [], null) };
        await using var player = new LinuxForgePlayer(connection, new() { Mode = "regular" });
        var dispatcher = mods.FindIndex(m => m.Id == "local.hf-shared-dispatcher");
        var reroller = mods.FindIndex(m => m.Id == "local.operation-reroller");
        (mods[dispatcher], mods[reroller]) = (mods[reroller], mods[dispatcher]);
        await player.RefreshAsync();
        check(!player.CanLaunch && player.State is { Ready: false } && player.State.Detail.Contains("Restore the pinned mod order") &&
            ForgePresentation.Resolve(player.State, connected: true, canLaunch: player.CanLaunch).Action == ForgeAction.Prepare,
            "Linux offers preparation when a ready bridge returns transposed required mods");
        (mods[dispatcher], mods[reroller]) = (mods[reroller], mods[dispatcher]);
        await player.RefreshAsync();
        check(player.CanLaunch, "restoring required order restores Linux readiness");
        foreach (var mod in HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Id is HellForgePreset.CleanExit or HellForgePreset.ChaosInvasions))
            mods.Insert(0, new(mod.Id, mod.Name, true, "", [], mod.Version));
        await player.RefreshAsync();
        check(player.CanLaunch, "reordering optional mods alone preserves Linux readiness");
    }

    static async Task SavedGalacticWarAsync(LinuxForgePreferences saved, Action<bool, string> check)
    {
        var changed = new Connection();
        changed.OnWar = war => changed.War = war;
        await using (var player = new LinuxForgePlayer(changed, saved))
        {
            await player.ApplySelectionAsync();
            await player.LaunchAsync();
            check(changed.Calls.Select(c => c[0] == "select-mode" ? c[0] : string.Join(" ", c)).SequenceEqual(
                ["select-mode", "player-status", "select-mode", "player-status", "settings --war open", "player-status", "play --profile default", "player-status"]),
                "reconnected Linux launch applies and confirms the saved Galactic War choice before play");
        }
        foreach (var choice in new string?[] { null, "hellforge" })
        {
            var unchanged = new Connection();
            await using var player = new LinuxForgePlayer(unchanged, new() { GalacticWar = choice });
            await player.LaunchAsync();
            check(unchanged.Calls.Select(c => c[0]).SequenceEqual(["select-mode", "player-status", "play", "player-status"]),
                $"Linux launch skips Galactic War writes for a {(choice == null ? "missing" : "matching")} preference");
        }
        foreach (var scenario in new[] { "running", "rejected", "unconfirmed", "session started" })
        {
            var blocked = new Connection { Running = scenario == "running" };
            if (scenario == "rejected") blocked.OnWar = _ => throw new ForgeCommandException("War setting refused");
            if (scenario == "session started") blocked.OnWar = war => { blocked.War = war; blocked.Running = true; };
            await using var player = new LinuxForgePlayer(blocked, saved);
            try { await player.LaunchAsync(); throw new Exception("FAIL: launched despite " + scenario); }
            catch (Exception e) when (e is InvalidOperationException or ForgeCommandException) { }
            check(blocked.Calls.All(c => c[0] != "play") && blocked.Calls.Count(c => c[0] == "settings") == (scenario == "running" ? 0 : 1),
                "Linux refuses to play with an unsafe Galactic War change: " + scenario);
        }
    }

    sealed class Connection : IForgeConnection
    {
        internal bool Activated;
        internal bool RefuseSelect, FailDispose, FailStop, Running, Disposed;
        internal ForgeAccountView? Account;
        internal HellForgeMods? Mods;
        internal string War = "hellforge";
        internal Action<string>? OnWar;
        public bool Faulted { get; set; }
        internal readonly List<string[]> Calls = [], Refused = [];
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            if (Faulted) throw new InvalidOperationException("Forge bridge is not connected; review cleanup before reconnecting.");
            // Refused calls never reach Calls, so Calls holds only what the bridge accepted.
            if (args[0] == "select-mode" && RefuseSelect) { RefuseSelect = false; Refused.Add(args.ToArray()); throw new ForgeCommandException("Finish the running session before changing or launching Forge."); }
            Calls.Add(args.ToArray());
            if (args[0] == "settings") OnWar?.Invoke(args[2]);
            if (args[0] == "stop" && FailStop) throw new IOException("stop failed");
            object result = args[0] switch {
                "activate-pack" => new { activated = Activated },
                "player-status" => new ForgePlayerState(new(Path.GetTempPath(), "fixture", "25480438", !Running, true, Running, true, true, "observed", null, GalacticWar: War), !Running, "Fixture ready", Account, Mods),
                "play" => new { @event = "started" },
                _ => new { fixture = true }
            };
            if (args[0] == "play") Running = true;
            if (args[0] == "account-import") Account = new(true, true, "Opened 3 owned Warbonds.");
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
        public ValueTask DisposeAsync() { Disposed = true; return FailDispose ? ValueTask.FromException(new IOException("Official Linux wrapper ended abnormally")) : ValueTask.CompletedTask; }
    }
}

using System.Buffers.Binary;
using System.IO.Compression;
using System.IO.Pipes;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class Milestone1CoreTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        Console.WriteLine("Milestone 1 core services: preferences, 5-tier advisor, disk manager, squad hash, crash triage, verifier, host mutators, Discord RPC, self-install, telemetry, What's New, UI SFX, Discord report");

        var area = Path.Combine(root, "m1-core");
        Directory.CreateDirectory(area);

        TestPreferencesDefaultsAndMigration(Path.Combine(area, "prefs"), check);
        TestPerformanceTierAdvisor(Path.Combine(area, "tiers"), check);
        await TestForgeDiskManagerAsync(Path.Combine(area, "disk"), check);
        await PlayerOwnedModsAsync(Path.Combine(area, "player-mods"), check);
        TestSquadFingerprint(Path.Combine(area, "fingerprint"), check);
        TestCrashTriage(Path.Combine(area, "triage"), check);
        await TestForgeVerifierAsync(Path.Combine(area, "verifier"), check);
        TestHostMutatorConfig(Path.Combine(area, "mutators"), check);
        await TestDiscordRpcClientAsync(check);
        await AccessibilityIntegrationTests.Discord(check);
        TestSelfInstallHelper(Path.Combine(area, "self-install"), check);
        await TestSquadReportClientAsync(check);
        TestUploadMask(check);
        TestUploadBoundaries(check);
        await TestUploadBeforeClippingAsync(Path.Combine(area, "tail-clipping"), check);
        TestCrashTailFallback(Path.Combine(area, "tail-fallback"), check);
        await TestWhatsNewFetcherAsync(check);
        await TestUiSoundEffects(Path.Combine(area, "ui-sounds"), check);
        TestDiscordReportFormatter(check);
        SupportCollectionDiagnosticsTests.Run(check);
        await NoSessionTests.Run(check);
    }

    static void TestPreferencesDefaultsAndMigration(string dir, Action<bool, string> check)
    {
        Directory.CreateDirectory(dir);

        // 1. Brand-new object & missing hellforge.json (without legacy config.json) default to craziest full-variety mix + auto tier
        var freshObj = new HellForgePreferences();
        var freshLoaded = HellForgePreferences.Load(Path.Combine(dir, "brand-new", "hellforge.json"));
        foreach (var (label, p) in new[] { ("new HellForgePreferences()", freshObj), ("Load(missing hellforge.json)", freshLoaded) })
        {
            check(p.Mode == "clonedivers" &&
                  p.EnemySkin == "mixed-droids" &&
                  p.Droids &&
                  p.Covenant &&
                  p.SquidSkin == "mixed-covenant" &&
                  p.DeltaSquad &&
                  p.AutoPerformanceTier &&
                  p.PerformanceTier == "auto" &&
                  p.SoundEffectsEnabled &&
                  p.DiscordRpcEnabled &&
                  !p.MinimizeToTray &&
                  p.LastStepDownSuggestedTier == null &&
                  p.PendingStepDownReason == null &&
                  p.HostChaosIntensity == "total-war" &&
                  p.HostHeavySeaf == "constant" &&
                  p.HostFasterCorpseCleanup &&
                  p.HostTheaterPreset == "clone-wars" &&
                  p.HostTheaterDefaultVersion == 4 &&
                  p.PlayerLabel == null,
                  $"{label} defaults to all Star Wars & host goodies on (mixed-droids, mixed-covenant, DeltaSquad, total-war, constant, clone-wars, v4) and AutoPerformanceTier=true");
        }

        // 2. Existing pre-v4 hellforge.json migrates default all-droids/native-squids once to mixed-droids/mixed-covenant without mutating disk file
        var v1Path = Path.Combine(dir, "existing-v1.json");
        const string v1Json = """{"Format":1,"Mode":"clonedivers","Texture":"lighter"}""";
        File.WriteAllText(v1Path, v1Json);
        var loadedV1 = HellForgePreferences.Load(v1Path);
        check(loadedV1.EnemySkin == "mixed-droids" && loadedV1.SquidSkin == "mixed-covenant" && loadedV1.Covenant &&
              !loadedV1.AutoPerformanceTier && loadedV1.PerformanceTier == "high" && loadedV1.Texture == "lighter" &&
              loadedV1.HostTheaterDefaultVersion == 4 &&
              File.ReadAllText(v1Path) == v1Json,
              "existing pre-v4 hellforge.json migrates all-droids/native-squids to mixed-droids/mixed-covenant without mutating disk file");

        // 3. Existing v2.0.2 hellforge.json preserves explicit native-automatons while migrating legacy Covenant=false once to mixed-covenant, and post-v4 preserves explicit native-squids
        var v202Path = Path.Combine(dir, "existing-v202.json");
        File.WriteAllText(v202Path, """{"Format":1,"Mode":"empire","Texture":"reduced512","Droids":false,"EnemySkin":"native-automatons","Covenant":false}""");
        var loadedV202 = HellForgePreferences.Load(v202Path);
        check(loadedV202.Mode == "empire" && loadedV202.EnemySkin == "native-automatons" && !loadedV202.Droids &&
              loadedV202.SquidSkin == "mixed-covenant" && !loadedV202.AutoPerformanceTier && loadedV202.PerformanceTier == "low-512" &&
              loadedV202.HostTheaterDefaultVersion == 4,
              "existing pre-v4 hellforge.json preserves native-automatons, migrates native-squids to mixed-covenant, and maps reduced512 to low-512");

        // In v4, missing choices inherit the mixed defaults. A stale legacy
        // checkbox must not override a more specific selection by JSON order.
        var partialPath = Path.Combine(dir, "partial-skins.json");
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
            var loaded = HellForgePreferences.Load(partialPath);
            var selected = loaded.Selection().Options;
            check(loaded.EnemySkin == enemy && loaded.SquidSkin == squid && File.ReadAllText(partialPath) == json &&
                  selected["droids"] == (enemy != "native-automatons") && selected["mixed-droids"] == (enemy == "mixed-droids") &&
                  selected["covenant"] == (squid != "native-squids") && selected["mixed-covenant"] == (squid == "mixed-covenant"),
                  $"Windows resolves partial v4 preferences without rewriting them: {loaded.Mode}/{enemy}/{squid}");
        }

        // 4. Full round-trip of all new Milestone 1 fields
        var m1Path = Path.Combine(dir, "m1-full.json");
        var custom = new HellForgePreferences
        {
            Mode = "empire",
            EnemySkin = "mixed-droids",
            Covenant = true,
            DeltaSquad = false,
            AutoPerformanceTier = false,
            PerformanceTier = "ultra-potato",
            Texture = "potato256",
            SoundEffectsEnabled = false,
            DiscordRpcEnabled = false,
            MinimizeToTray = true,
            LastStepDownSuggestedTier = "ultra-potato",
            PendingStepDownReason = "Average frame rate was 27.4 FPS (< 35 FPS).",
            HostChaosIntensity = "total-war",
            HostHeavySeaf = "constant",
            HostFasterCorpseCleanup = false,
            PlayerLabel = "Commander Cody"
        };
        custom.Save(m1Path);
        var reloaded = HellForgePreferences.Load(m1Path);
        check(!reloaded.AutoPerformanceTier && reloaded.PerformanceTier == "ultra-potato" &&
              !reloaded.SoundEffectsEnabled && !reloaded.DiscordRpcEnabled && reloaded.MinimizeToTray &&
              reloaded.LastStepDownSuggestedTier == "ultra-potato" &&
              reloaded.PendingStepDownReason == "Average frame rate was 27.4 FPS (< 35 FPS)." &&
              reloaded.HostChaosIntensity == "total-war" && reloaded.HostHeavySeaf == "constant" &&
              !reloaded.HostFasterCorpseCleanup && reloaded.PlayerLabel == "Commander Cody",
              "all Milestone 1 HellForgePreferences properties round-trip cleanly");

        // 5. Validation rejects invalid enum values
        bool rejectedTier = false, rejectedChaos = false, rejectedSeaf = false, rejectedLabel = false;
        try { new HellForgePreferences { PerformanceTier = "extreme-8k" }.Validate(); } catch (InvalidDataException) { rejectedTier = true; }
        try { new HellForgePreferences { HostChaosIntensity = "insane" }.Validate(); } catch (InvalidDataException) { rejectedChaos = true; }
        try { new HellForgePreferences { HostHeavySeaf = "infinite" }.Validate(); } catch (InvalidDataException) { rejectedSeaf = true; }
        try { new HellForgePreferences { PlayerLabel = new string('x', 41) }.Validate(); } catch (InvalidDataException) { rejectedLabel = true; }
        check(rejectedTier && rejectedChaos && rejectedSeaf && rejectedLabel,
              "HellForgePreferences.Validate rejects unsupported tier, mutator enums, and oversized player labels");

        // 6. L8: Legacy config.json with TextureProfile="reduced512" migrates cleanly to Texture="reduced512" / PerformanceTier="low-512" and mixed factions
        var legacy512Dir = Path.Combine(dir, "legacy-reduced512");
        Directory.CreateDirectory(legacy512Dir);
        File.WriteAllText(Path.Combine(legacy512Dir, "config.json"),
            """{"TextureProfile":"reduced512","Options":{"empire":true,"droids":true,"covenant":false}}""");
        var migrated512 = HellForgePreferences.Load(Path.Combine(legacy512Dir, "hellforge.json"));
        check(migrated512.Mode == "empire" &&
              migrated512.Texture == "reduced512" &&
              !migrated512.AutoPerformanceTier &&
              migrated512.PerformanceTier == PerformanceTierAdvisor.Low512 &&
              migrated512.EnemySkin == "mixed-droids" &&
              migrated512.SquidSkin == "mixed-covenant",
              "legacy config.json TextureProfile='reduced512' migrates to Texture='reduced512', PerformanceTier='low-512', and mixed-droids/mixed-covenant (L8/v2.3)");
    }

    static void TestPerformanceTierAdvisor(string dir, Action<bool, string> check)
    {
        Directory.CreateDirectory(dir);

        var tiers = PerformanceTierAdvisor.Tiers;
        check(tiers.Count == 5 &&
              tiers[0].Id == "ultra" && tiers[0].MappedPackTexture == "full" &&
              tiers[1].Id == "high" && tiers[1].MappedPackTexture == "lighter" &&
              tiers[2].Id == "balanced" && tiers[2].MappedPackTexture == "reduced1024" &&
              tiers[3].Id == "low-512" && tiers[3].MappedPackTexture == "reduced512" &&
              tiers[4].Id == "ultra-potato" && tiers[4].MappedPackTexture == "potato256",
              "PerformanceTierAdvisor defines the 5-tier ladder mapped 1:1 onto full/lighter/reduced1024/reduced512/potato256");

        check(PerformanceTierAdvisor.NextLowerTier("ultra") == "high" &&
              PerformanceTierAdvisor.NextLowerTier("high") == "balanced" &&
              PerformanceTierAdvisor.NextLowerTier("balanced") == "low-512" &&
              PerformanceTierAdvisor.NextLowerTier("low-512") == "ultra-potato" &&
              PerformanceTierAdvisor.NextLowerTier("ultra-potato") == null,
              "PerformanceTierAdvisor.NextLowerTier steps down one notch at a time and stops at ultra-potato");

        check(PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 4090", 24.0, 64.0).RecommendedTierId == "ultra" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 4090", 24.0, 32.0).RecommendedTierId == "high" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 4080", 15.8, 32.0).RecommendedTierId == "high" &&
              PerformanceTierAdvisor.Recommend("AMD Radeon RX 9070", 16.0, 30.2, false, swapGb: 8.0, isLinux: true).RecommendedTierId == "high" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 3070", 7.85, 16.0).RecommendedTierId == "high" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 2060", 5.85, 16.0).RecommendedTierId == "balanced" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce GTX 1650", 3.85, 16.0).RecommendedTierId == "low-512" &&
              PerformanceTierAdvisor.Recommend("NVIDIA GeForce MX150", 1.95, 8.0).RecommendedTierId == "ultra-potato" &&
              PerformanceTierAdvisor.Recommend("Intel(R) UHD Graphics 620", 0.12, 8.0, true).RecommendedTierId == "ultra-potato" &&
              PerformanceTierAdvisor.Recommend("Unknown GPU", 0, 16.0).RecommendedTierId == "balanced",
              "PerformanceTierAdvisor.Recommend requires >18GB VRAM & >=40GB RAM for Ultra and assigns High (lighter) to 8–18GB GPUs");

        // Linux /proc/meminfo + /sys/class/drm fixture test
        var memInfo = Path.Combine(dir, "meminfo");
        var drm = Path.Combine(dir, "drm");
        var card0 = Path.Combine(drm, "card0", "device");
        Directory.CreateDirectory(card0);
        File.WriteAllText(memInfo, "MemTotal:       16384000 kB\nMemFree:         4000000 kB\n");
        File.WriteAllText(Path.Combine(card0, "vendor"), "0x1002\n");
        File.WriteAllText(Path.Combine(card0, "mem_info_vram_total"), (8L * 1024 * 1024 * 1024).ToString());
        var linuxRec = PerformanceTierAdvisor.ScanLinuxHardware(memInfo, drm, Path.Combine(dir, "no-nvidia"));
        check(linuxRec.GpuName == "AMD Radeon GPU" && linuxRec.VramGb == 8.0 && linuxRec.RamGb is > 15.5 and < 16.0 && linuxRec.RecommendedTierId == "high",
              "ScanLinuxHardware parses /proc/meminfo and sysfs mem_info_vram_total cleanly");

        var live = PerformanceTierAdvisor.ScanHardware();
        check(!string.IsNullOrWhiteSpace(live.GpuName) && PerformanceTierAdvisor.IsConcreteTier(live.RecommendedTierId),
              "ScanHardware executes safely on the current machine");
    }

    static async Task PlayerOwnedModsAsync(string dir, Action<bool, string> check)
    {
        foreach (var sweep in new[] { "startup", "manual", "low space" })
        {
            var root = Path.Combine(dir, sweep, "Forge");
            var mods = Path.Combine(root, "mods");
            var backup = Directory.CreateDirectory(Path.Combine(mods, "previous.bak")).FullName;
            var saved = Path.Combine(backup, "only-copy.bin");
            var files = new[] { saved, Path.Combine(mods, "my.bak.1"), Path.Combine(mods, "edit~"),
                Path.Combine(mods, "revision.tmp"), Path.Combine(mods, "work.partial") };
            var aged = DateTime.UtcNow.AddDays(-1);
            foreach (var path in files)
            {
                File.WriteAllText(path, "mine");
                File.SetLastWriteTimeUtc(path, aged);
            }
            Directory.SetLastWriteTimeUtc(backup, aged);
            File.SetAttributes(saved, FileAttributes.ReadOnly);
            try
            {
                File.WriteAllText(Path.Combine(mods, "hellforge-mods.json"), "{broken");
                var unpacked = Directory.CreateDirectory(Path.Combine(mods, ".unpacked")).FullName;
                var partial = Path.Combine(unpacked, ".zip-hashes.json.1234abcd.partial");
                File.WriteAllBytes(partial, [1, 2, 3]);
                File.SetLastWriteTimeUtc(partial, aged);
                var estimate = ForgeDiskManager.Analyze(root);
                var freed = sweep switch
                {
                    "startup" => await ForgeDiskManager.AutoCleanStaleAsync(root),
                    "manual" => await ForgeDiskManager.CleanSafeFilesAsync(root),
                    _ => ForgeDiskManager.CleanSafeFilesSync(root, reclaimUnpreservedExports: true)
                };
                check(estimate.ReclaimableBytes == 3 && freed == 3 && !File.Exists(partial) &&
                    files.All(p => File.Exists(p) && File.ReadAllText(p) == "mine") && new FileInfo(saved).IsReadOnly,
                    sweep + " cleanup preserves unregistered read-only mod backups and loose files with a damaged registry");
            }
            finally { if (File.Exists(saved)) File.SetAttributes(saved, FileAttributes.Normal); }
        }
    }

    static async Task TestForgeDiskManagerAsync(string dir, Action<bool, string> check)
    {
        var install = Path.Combine(dir, "HellForge");
        var cache = Path.Combine(dir, "Clonedivers-HellForge-cache");

        Directory.CreateDirectory(Path.Combine(install, "game"));
        Directory.CreateDirectory(Path.Combine(install, "mods", "pack.active"));
        Directory.CreateDirectory(Path.Combine(install, "mods", ".unpacked"));
        Directory.CreateDirectory(Path.Combine(install, "mods", "old-test.bak"));
        Directory.CreateDirectory(Path.Combine(install, "profiles", "default"));
        Directory.CreateDirectory(Path.Combine(install, "account-snapshot", "default"));
        Directory.CreateDirectory(Path.Combine(install, "logs", "sessions"));

        Directory.CreateDirectory(Path.Combine(cache, "appearance-downloads"));
        Directory.CreateDirectory(Path.Combine(cache, "exports", "abandoned-export"));
        var completedBackupDir = Directory.CreateDirectory(Path.Combine(cache, "backups", "20261120-120000-" + Guid.NewGuid().ToString("N"))).FullName;
        var pendingBackupDir = Directory.CreateDirectory(Path.Combine(cache, "backups", "20261121-120000-" + Guid.NewGuid().ToString("N"))).FullName;
        Directory.CreateDirectory(Path.Combine(cache, "transactions"));
        Directory.CreateDirectory(Path.Combine(cache, "gameplay", "build25480438-r5")); // retired catalog

        File.WriteAllBytes(Path.Combine(install, "game", "helldivers2.bin"), new byte[4000]);
        File.WriteAllBytes(Path.Combine(install, "mods", "pack.active", "active.patch_0"), new byte[2000]);
        File.WriteAllBytes(Path.Combine(install, "mods", ".unpacked", ".zip-hashes.json.1234abcd.partial"), new byte[150]);
        File.WriteAllBytes(Path.Combine(install, "mods", "old-test.bak", "stale.bin"), new byte[250]);
        File.WriteAllBytes(Path.Combine(install, "profiles", "default", "profile.json"), Encoding.UTF8.GetBytes("{\"xp\":9999}"));
        File.WriteAllBytes(Path.Combine(install, "account-snapshot", "default", "seal.json"), Encoding.UTF8.GetBytes("{\"seal\":1}"));
        File.WriteAllBytes(Path.Combine(install, "logs", "sessions", "modloader.log"), new byte[300]);

        File.WriteAllBytes(Path.Combine(cache, "appearance-downloads", new string('a', 64) + ".partial"), new byte[600]);
        File.WriteAllBytes(Path.Combine(cache, "exports", "abandoned-export", "part.bin"), new byte[700]);
        var completedOutcome = Encoding.UTF8.GetBytes("{\"outcome\":\"applied\"}");
        File.WriteAllBytes(Path.Combine(completedBackupDir, "outcome.json"), completedOutcome);
        File.WriteAllBytes(Path.Combine(completedBackupDir, "old.bin"), new byte[1000]);
        File.WriteAllBytes(Path.Combine(pendingBackupDir, "must-keep.bin"), new byte[800]);
        File.WriteAllText(Path.Combine(cache, "transactions", "pending.json"),
            JsonSerializer.Serialize(new { State = "pending", Backup = pendingBackupDir }));
        File.WriteAllBytes(Path.Combine(cache, "gameplay", "build25480438-r5", "old.zip"), new byte[500]);

        var before = ForgeDiskManager.Analyze(install);
        long expectedCache = 150 + 600 + 700 + 500;
        long expectedBackups = completedOutcome.Length + 1000 + 800;
        long expectedReclaimable = 150 + completedOutcome.Length + 1000;

        check(before.GameCopyBytes == 4000 &&
              before.ActivePackBytes == 2250 &&
              before.LogsBytes == 300 &&
              before.DownloadCacheBytes == expectedCache &&
              before.OldBackupsBytes == expectedBackups &&
              before.ReclaimableBytes == expectedReclaimable &&
              before.TotalBytes == 4000 + 2250 + 300 + expectedCache + expectedBackups,
              "ForgeDiskManager.Analyze computes exact category totals and protects pending recovery backups from reclaimable count");

        var freed = await ForgeDiskManager.CleanSafeFilesAsync(install);
        var after = ForgeDiskManager.Analyze(install);
        check(freed == expectedReclaimable &&
              after.ReclaimableBytes == 0 &&
              after.GameCopyBytes == 4000 &&
              after.ActivePackBytes == 2250 &&
              after.DownloadCacheBytes == 600 + 700 + 500 &&
              File.Exists(Path.Combine(install, "mods", "old-test.bak", "stale.bin")) &&
              File.Exists(Path.Combine(pendingBackupDir, "must-keep.bin")) &&
              File.ReadAllText(Path.Combine(install, "profiles", "default", "profile.json")) == "{\"xp\":9999}" &&
              File.ReadAllText(Path.Combine(install, "account-snapshot", "default", "seal.json")) == "{\"seal\":1}",
              "ForgeDiskManager.CleanSafeFilesAsync frees exact reclaimable bytes while preserving game, active mods, pending recovery, profiles, and account captures");

        var autoFreed = await ForgeDiskManager.AutoCleanStaleAsync(install);
        check(autoFreed == 0, "ForgeDiskManager.AutoCleanStaleAsync completes cleanly with 0 errors");

        // H1 regressions: non-terminal backups, applied-tx-referenced backups, corrupt-tx fail-closed, and locked/fresh gameplay imports!
        var h1Root = Path.Combine(dir, "h1-safety");
        var h1Install = Path.Combine(h1Root, "HellForge");
        var h1Cache = Path.Combine(h1Root, "Clonedivers-HellForge-cache");
        Directory.CreateDirectory(Path.Combine(h1Install, "mods"));
        var h1Backups = Path.Combine(h1Cache, "backups");
        var h1Tx = Path.Combine(h1Cache, "transactions");
        Directory.CreateDirectory(h1Backups);
        Directory.CreateDirectory(h1Tx);

        var unknownBackup = Path.Combine(h1Backups, "20261121-010000-" + Guid.NewGuid().ToString("N"));
        var recoveryNeededBackup = Path.Combine(h1Backups, "20261121-020000-" + Guid.NewGuid().ToString("N"));
        var inProgressBackup = Path.Combine(h1Backups, "20261121-030000-" + Guid.NewGuid().ToString("N"));
        var pendingTxBackup = Path.Combine(h1Backups, "20261121-035000-" + Guid.NewGuid().ToString("N"));
        var appliedTxBackup = Path.Combine(h1Backups, "20261121-040000-" + Guid.NewGuid().ToString("N"));
        var deletableCompleted = Path.Combine(h1Backups, "20261121-050000-" + Guid.NewGuid().ToString("N"));
        foreach (var b in new[] { unknownBackup, recoveryNeededBackup, inProgressBackup, pendingTxBackup, appliedTxBackup, deletableCompleted })
        {
            Directory.CreateDirectory(b);
            File.WriteAllBytes(Path.Combine(b, "data.bin"), new byte[400]);
        }
        File.WriteAllText(Path.Combine(unknownBackup, "outcome.json"), """{"outcome":"outcome-unknown"}""");
        File.WriteAllText(Path.Combine(recoveryNeededBackup, "outcome.json"), """{"outcome":"recovery-needed"}""");
        File.WriteAllText(Path.Combine(pendingTxBackup, "outcome.json"), """{"outcome":"applied"}""");
        File.WriteAllText(Path.Combine(appliedTxBackup, "outcome.json"), """{"outcome":"applied"}""");
        File.WriteAllText(Path.Combine(deletableCompleted, "outcome.json"), """{"outcome":"restored"}""");
        File.WriteAllText(Path.Combine(h1Tx, "pending.json"), JsonSerializer.Serialize(new { State = "pending", Backup = pendingTxBackup }));
        File.WriteAllText(Path.Combine(h1Tx, "applied.json"), JsonSerializer.Serialize(new { State = "applied", Backup = appliedTxBackup }));

        // Corrupt transaction JSON -> fail-closed on ALL backups/ (even deletableCompleted stays kept!)
        var corruptTxPath = Path.Combine(h1Tx, "corrupt.json");
        File.WriteAllText(corruptTxPath, "{corrupt-json");
        var failClosedAnalysis = ForgeDiskManager.Analyze(h1Install);
        var failClosedFreed = await ForgeDiskManager.CleanSafeFilesAsync(h1Install);
        check(failClosedAnalysis.ReclaimableBytes == 0 && failClosedFreed == 0 && Directory.Exists(deletableCompleted),
              "ForgeDiskManager fails closed on backups/ when any transactions/*.json is corrupt or unreadable (H1)");

        // Remove corrupt.json -> CleanSafeFilesAsync (staleOnly: false) reclaims terminal backups (restored & applied-tx) while keeping non-terminal & pending-tx backups!
        File.Delete(corruptTxPath);
        _ = await ForgeDiskManager.CleanSafeFilesAsync(h1Install);
        check(!Directory.Exists(deletableCompleted) &&
              !Directory.Exists(appliedTxBackup) &&
              Directory.Exists(unknownBackup) &&
              Directory.Exists(recoveryNeededBackup) &&
              Directory.Exists(inProgressBackup) &&
              Directory.Exists(pendingTxBackup),
              "CleanSafeFilesAsync reclaims terminal applied/restored backups while preserving non-terminal (outcome-unknown, recovery-needed, missing outcome) and pending-tx backups (H1)");

        // Gameplay imports age & transactions/*.lock synchronization check
        var importsDir = Path.Combine(h1Cache, "gameplay", HellForgeGameplayCatalog.Pinned.Id, "imports");
        Directory.CreateDirectory(importsDir);
        var freshImport = Path.Combine(importsDir, Guid.NewGuid().ToString("N") + ".zip");
        var staleImport = Path.Combine(importsDir, Guid.NewGuid().ToString("N") + ".zip");
        File.WriteAllBytes(freshImport, new byte[300]);
        File.WriteAllBytes(staleImport, new byte[500]);
        File.SetLastWriteTimeUtc(staleImport, DateTime.UtcNow.AddMinutes(-30));

        // While transactions/*.lock is held, NEITHER AutoCleanStaleAsync NOR CleanSafeFilesAsync touches gameplay imports!
        var txLockFile = Path.Combine(h1Tx, "active.json.lock");
        using (new FileStream(txLockFile, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            var lockedStale = await ForgeDiskManager.AutoCleanStaleAsync(h1Install);
            var lockedClean = await ForgeDiskManager.CleanSafeFilesAsync(h1Install);
            check(lockedStale == 0 && lockedClean == 0 && File.Exists(staleImport) && File.Exists(freshImport),
                  "ForgeDiskManager skips gameplay imports while transactions/*.lock is held (H1)");
        }

        // Once unlocked, AutoCleanStaleAsync deletes staleImport (>15m) while keeping freshImport (<15m)!
        var unlockedStaleFreed = await ForgeDiskManager.AutoCleanStaleAsync(h1Install);
        check(unlockedStaleFreed == 500 && !File.Exists(staleImport) && File.Exists(freshImport),
              "AutoCleanStaleAsync enforces staleCutoffUtc on gameplay/<id>/imports when unlocked (H1)");
    }

    static void TestSquadFingerprint(string dir, Action<bool, string> check)
    {
        Directory.CreateDirectory(dir);

        var catalogCode = SquadFingerprint.Compute(HellForgeGameplayCatalog.Current);
        check(System.Text.RegularExpressions.Regex.IsMatch(catalogCode, @"^r34-[0-9a-f]{4}$"),
              $"SquadFingerprint.Compute(Current) produces short deterministic r34 match code ({catalogCode})");

        // Build two player mod lists:
        // Player A: Clonedivers pack + all gameplay:false client code mods enabled + r16 gameplay preset
        // Player B: EmpireDivers pack + 0 gameplay:false client code mods enabled + r16 gameplay preset (reversed order)
        HellForgeMods BuildPlayerMods(string? starWarsMode, bool enableClientCodeMods, string difficultyVersion = "0.16.1", bool enableChaos = true)
        {
            var list = new List<HellForgeMod>();
            foreach (var req in HellForgePreset.Required)
                list.Add(new(req.Id, req.Name, true, "fixture", ["gameplay"], req.Id == "skyeshade.hell-forge" ? difficultyVersion : req.Version));
            list.Add(new("skyeshade.vanilla-plus", "Vanilla Plus", true, "fixture", ["gameplay"], ""));
            list.Add(new(HellForgePreset.ChaosInvasions, "Chaos Invasions", enableChaos, "fixture", ["gameplay", "code"], "0.5.108"));
            list.Add(new(HellForgePreset.DoubledStratagems, "Doubled Stratagems", true, "fixture", ["gameplay", "code"], "0.2.1"));

            foreach (var clientId in new[] { HellForgePreset.CleanExit, HellForgePreset.LegoCompactLeafWriter, HellForgePreset.EmpireLegoYoda, HellForgePreset.EmpireAtstWriter, HellForgePreset.EmpireTieSwitch, HellForgePreset.EmpireCameraPullback, HellForgePreset.TitanfallWalkerHud, HellForgePreset.StarWarsLocalization, HellForgePreset.DedicatedMeleeSlot })
                list.Add(new(clientId, clientId, enableClientCodeMods, "fixture", ["code"], "0.2.1"));

            if (starWarsMode != null)
                list.Add(new(HellForgePack.PackId(starWarsMode), "Star Wars Pack", true, "fixture", ["cosmetic"], "2026.11.19"));

            return new HellForgeMods(list, [], null);
        }

        var clonesFullClient = BuildPlayerMods("commandos", enableClientCodeMods: true);
        var empireNoClient = BuildPlayerMods("empire", enableClientCodeMods: false);
        empireNoClient.Mods.Reverse();
        var regularPlayer = BuildPlayerMods(null, enableClientCodeMods: true);

        var codeA = SquadFingerprint.Compute(clonesFullClient);
        var codeB = SquadFingerprint.Compute(empireNoClient);
        var codeReg = SquadFingerprint.Compute(regularPlayer);

        check(codeA == catalogCode && codeB == catalogCode && codeReg == catalogCode,
              "players on Clones, Empire, Regular, and different client-only visual/code mods share the exact same Squad Match Code");

        var diffVersion = SquadFingerprint.Compute(BuildPlayerMods("clonedivers", true, difficultyVersion: "0.16.0"));
        var chaosOff = SquadFingerprint.Compute(BuildPlayerMods("clonedivers", true, enableChaos: false));
        check(diffVersion != catalogCode && chaosOff != catalogCode && diffVersion != chaosOff,
              "changing a gameplay mod version or toggling gameplay:true Chaos Invasions changes the Squad Match Code");

        var current = HellForgeGameplayCatalog.Current;
        HellForgeGameplayCatalog Changed(string id) => new()
        {
            Format = current.Format, Id = current.Id, GameBuild = current.GameBuild, Order = [.. current.Order],
            Artifacts = current.Artifacts.Select(a => a.Id == id ? a with { ContentHash = new string('c', 64) } : a).ToList()
        };
        check(SquadFingerprint.Compute(Changed(HellForgePreset.ChaosInvasions)) != catalogCode &&
              SquadFingerprint.Compute(Changed(HellForgePreset.CleanExit)) == catalogCode,
              "same-version gameplay content changes affect the candidate code while client-only content does not");

        // On-disk custom mod declaring gameplay:false in hellforge-mod.json is excluded
        var customClientFolder = Path.Combine(dir, "custom-hud-mod");
        Directory.CreateDirectory(customClientFolder);
        File.WriteAllText(Path.Combine(customClientFolder, "hellforge-mod.json"), """{"format":1,"id":"user.custom-hud","gameplay":false}""");
        var withCustomClient = BuildPlayerMods("clonedivers", true);
        withCustomClient.Mods.Add(new("user.custom-hud", "Custom HUD", true, customClientFolder, [], "1.0.0"));
        check(SquadFingerprint.Compute(withCustomClient) == catalogCode,
              "custom mod declaring gameplay:false in hellforge-mod.json is excluded from co-op match code");

        // Runtime skyeshade.vanilla-plus reports version "0.2.0" on disk; must match catalog ("bundled").
        var withRuntimeVpVersion = BuildPlayerMods("clonedivers", true);
        var vpIdx = withRuntimeVpVersion.Mods.FindIndex(m => m.Id == "skyeshade.vanilla-plus");
        withRuntimeVpVersion.Mods[vpIdx] = withRuntimeVpVersion.Mods[vpIdx] with { Version = "0.2.0" };
        check(SquadFingerprint.Compute(withRuntimeVpVersion) == catalogCode,
              "runtime skyeshade.vanilla-plus version 0.2.0 normalizes identically to catalog match code");
    }

    static void TestEncodedLogTails(string dir, Action<bool, string> check)
    {
        var root = Path.Combine(dir, "encoded");
        var run = Guid.NewGuid().ToString("N");
        var session = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", run)).FullName;
        var engine = Directory.CreateDirectory(Path.Combine(session, "engine-logs")).FullName;
        var guard = Directory.CreateDirectory(Path.Combine(root, "userdata", "environment", "Local", "Clonedivers")).FullName;
        using var result = JsonDocument.Parse(JsonSerializer.Serialize(new {
            runId = run, gamePid = 123, startedUtc = "2026-01-01T00:00:00Z", completedUtc = "2026-01-01T00:01:00Z", exitCode = 0
        }));
        File.WriteAllText(Path.Combine(session, "result.json"), result.RootElement.GetRawText());
        var random = new Random(23001);
        Encoding[] formats = [new UTF8Encoding(true), Encoding.Unicode, Encoding.BigEndianUnicode,
            new UnicodeEncoding(false, false), new UTF8Encoding(false)];
        const string nonBmp = "\U0001F680\U00020000";
        check(CrashTriage.SanitizeLogLine("ok " + nonBmp + "\u200B\u009F\uD800! C:\\Users\\" + nonBmp + "\\logs") ==
            "ok " + nonBmp + "\uFFFD! C:\\Users\\<user>\\logs", "Windows preserves supplementary text and masks non-BMP profiles");
        check(SquadReportClient.ScrubSensitiveText("to\u200Bken=SampleVal " + nonBmp) == "[redacted-credential] " + nonBmp,
            "Format controls cannot hide a credential or strip adjacent supplementary text");
        foreach (char separator in "\v\f\u0085\u001C\u001D\u001E\u001F")
        {
            string row = $"HeaderKey{separator}SampleVal Bearer{separator}SampleToken";
            const string expected = "HeaderKey SampleVal Bearer [redacted]";
            check(SquadReportClient.ScrubSensitiveText(row) == expected && CrashTriage.SanitizeLogLine(row) == expected,
                $"Support and crash logs retain token boundaries at U+{(int)separator:X4}");
        }
        var timer = System.Diagnostics.Stopwatch.StartNew();
        for (int i = 0; i < 40; i++)
        {
            var encoding = formats[i % formats.Length];
            // Move the byte cut through an emoji and its adjacent code units.
            var row = "worker cr\0as\u0002h: [Crash] \U0001F680\u200B\U00020000 token=SampleVal C:\\Users\\SampleUser\U00020000\\logs 12345678901234567";
            var padding = i < 5 ? 0 : (CrashTriage.MaxLogTailBytes - encoding.GetByteCount("\n" + row)) /
                encoding.GetByteCount("x") - random.Next(4);
            var text = i < 5 ? row : new string('x', 32) + "\U0001F680" + new string('a', padding) + "\n" + row;
            File.WriteAllText(Path.Combine(session, "modloader.log"), text, encoding);
            File.WriteAllText(Path.Combine(engine, "console.txt"), text, encoding);
            var signal = i % 2 == 0 ? "guard_interven\0tion=1" : "unhandled fa\u0001ult";
            File.WriteAllText(Path.Combine(guard, "clean-exit.log"),
                (i < 5 ? "" : new string('a', 66000) + "\r\n") + "2026-01-01T00:00:30Z pid=123 " + signal, encoding);
            var evidence = ForgeExitEvidence.Read(session, result.RootElement);
            var logs = CrashTriage.ReadBoundedModloaderTail(session);
            var engines = CrashTriage.ReadBoundedEngineLogTail(session);
            check(evidence.Assisted == (i % 2 == 0) && evidence.Fault == (i % 2 != 0) &&
                engines.Count == 1 && engines[0].Contains("crash: [Crash] " + nonBmp) &&
                logs.Count == 1 && logs[0].Contains("crash: [Crash] " + nonBmp) &&
                !logs[0].Contains("Sample") && !logs[0].Contains("12345678901234567"),
                $"Encoded modloader, engine and PID-bound exit evidence {i}");
        }
        var path = Path.Combine(session, "modloader.log");
        File.WriteAllText(path, new string('x', 3 * 1024 * 1024) + " SampleVal", Encoding.Unicode);
        check(CrashTriage.ReadBoundedModloaderTail(session).Count == 0, "A cut single-line credential fragment is never exported");
        File.WriteAllText(path, new string('a', 80000) + "\n" + new string('b', CrashTriage.MaxLogTailBytes - 6) + " error");
        check(CrashTriage.ReadBoundedModloaderEvidence(session).Single().EndsWith(" error"), "An exact tail boundary keeps the complete line");
        check(timer.ElapsedMilliseconds < 1500, $"Wave 23 log fuzz 42 cases in {timer.Elapsed.TotalMilliseconds:F2} ms");
    }

    internal static void TestCrashTriage(string dir, Action<bool, string> check)
    {
        TestEncodedLogTails(dir, check);
        static HellForgeStatus MakeStatus(string root, string? failure = null, string? notice = null) =>
            new(root, HellForgeRelease.Version, HellForgePack.SupportedBuild, true, true, false, true, true, "observed", failure, notice);

        static string WriteSession(string baseDir, string name, int exitCode, string modloaderContent)
        {
            var root = Path.Combine(baseDir, name);
            var sess = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Path.Combine(sess, "game"));
            File.WriteAllText(Path.Combine(sess, "result.json"),
                JsonSerializer.Serialize(new { exitCode, completedUtc = "2026-11-21T22:00:00Z" }));
            File.WriteAllText(Path.Combine(sess, "game", "modloader.log"), modloaderContent);
            return root;
        }

        // Missing history is not evidence of a successful process exit.
        var noHistory = CrashTriage.AnalyzeLastSession(null, null, "ultra");
        check(noHistory.Kind == CrashKind.NoSession && noHistory.ExitCode is null && noHistory.SessionId is null &&
              noHistory.Summary == "No session record is available yet." && !noHistory.ShouldUploadCrash,
              "CrashTriage does not invent a clean exit when no installation/session exists");
        var emptyRoot = Path.Combine(dir, "empty-history");
        Directory.CreateDirectory(Path.Combine(emptyRoot, "logs", "sessions"));
        var emptyHistory = CrashTriage.AnalyzeLastSession(emptyRoot, MakeStatus(emptyRoot), "ultra");
        check(emptyHistory.Kind == CrashKind.NoSession && emptyHistory.ExitCode is null && emptyHistory.CompletedUtc is null &&
              emptyHistory.Summary == "No session record is available yet." && !emptyHistory.SuggestStepDown,
              "CrashTriage reports an empty session history without a fabricated success");

        // 1. Separate confirmed normal and assisted shutdowns.
        var cleanRoot = WriteSession(dir, "clean", 0, "[info] session ended normally\n");
        var clean = CrashTriage.AnalyzeLastSession(cleanRoot, MakeStatus(cleanRoot), "ultra");
        check(clean.Kind == CrashKind.Clean && !clean.ShouldUploadCrash && !clean.SuggestStepDown,
              "CrashTriage classifies exit 0 as Clean with ShouldUploadCrash=false");

        var stopRoot = WriteSession(dir, "hf-stop", CrashTriage.HellForgeStopExitCode, "[info] session ended via HellForge job stop\n");
        var stopClean = CrashTriage.AnalyzeLastSession(stopRoot, MakeStatus(stopRoot), "ultra");
        check(stopClean.Kind == CrashKind.AssistedStop && !stopClean.ShouldUploadCrash && !stopClean.SuggestStepDown,
              "CrashTriage separates job stops from unassisted quits without uploading a crash");

        var interruptedRoot = WriteSession(dir, "guarded-quit", 0, "quit\n");
        var run = Directory.GetDirectories(Path.Combine(interruptedRoot, "logs", "sessions")).Single();
        var logDir = Path.Combine(interruptedRoot, "userdata", "environment", "Local", "Clonedivers");
        Directory.CreateDirectory(logDir);
        var start = DateTimeOffset.UtcNow.AddMinutes(-2);
        var finish = DateTimeOffset.UtcNow;
        var id = Path.GetFileName(run);
        var retryFile = Path.Combine(run, "clonedivers-log-retry.json");
        var guard = Path.Combine(logDir, "clean-exit.log");
        var fault = Path.Combine(logDir, "clean-exit.journal");
        var observed = Path.Combine(run, "clonedivers-process-exit.json");
        var originalResult = JsonSerializer.Serialize(new { exitCode = 0, runId = id, gamePid = 21, startedUtc = start,
            completedUtc = finish, gameExitedNaturally = true, jobActiveAtStop = 1,
            engineLogError = "IO_SharingViolation_File, %USERPROFILE%/HellForge/userdata/environment/Local/Clonedivers/clean-exit.log" });
        File.WriteAllText(Path.Combine(run, "result.json"), originalResult);
        File.WriteAllText(guard, $"{start.AddSeconds(-10):O} pid=21 guard_intervention=1\n" +
            $"{start.AddSeconds(1):O} pid=22 guard_intervention=1\n{start.AddSeconds(2):O} pid=21 guard_intervention=0\n");
        CrashTriageResult Recheck() => CrashTriage.AnalyzeLastSession(interruptedRoot, MakeStatus(interruptedRoot));
        check(Recheck().Kind == CrashKind.UnconfirmedExit && File.Exists(retryFile) &&
              File.ReadAllText(Path.Combine(run, "result.json")) == originalResult,
              "Transient log errors are retried without replacing the first report or inferring a clean exit");
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=21 guard_intervention=1 reason=window_destroyed\n");
        check(Recheck().Kind == CrashKind.AssistedStop, "Same-session guard intervention wins over a reported zero");
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=21 guard_intervention=1 reason=committed teardown fault\n");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "Guarded teardown faults still surface as faults");
        using (var result = JsonDocument.Parse(originalResult))
        {
            var combined = ForgeExitEvidence.Read(run, result.RootElement);
            check(combined.Fault && combined.Assisted, "Guard intervention and a simultaneous fault remain independent evidence");
        }
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=21 passed on: severe fault occurred while gameplay ticks were still active; watchdog cancelled\n");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "An active-play severe fault survives an apparent zero exit");
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=22 passed on: severe fault occurred while gameplay ticks were still active; watchdog cancelled\n");
        check(Recheck().Kind == CrashKind.UnconfirmedExit, "An unrelated severe fault cannot displace unknown shutdown evidence");
        File.WriteAllText(fault, "");
        void FinalReceipt(int pid, int code) => File.WriteAllText(observed, JsonSerializer.Serialize(new { Run = id, Pid = pid,
            StartedTicks = start.UtcTicks, CreatedTicks = start.AddSeconds(1).UtcTicks, FinalCode = code }));
        File.WriteAllText(observed, JsonSerializer.Serialize(new { Run = id, Pid = 21,
            StartedTicks = start.UtcTicks, CreatedTicks = start.AddSeconds(1).UtcTicks }));
        check(Recheck().Kind == CrashKind.UnconfirmedExit, "A missing terminal code cannot default to success");
        File.WriteAllText(observed, "{");
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=21 passed on: severe fault\n");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "A truncated receipt cannot hide a fault journal");
        File.Delete(observed);
        using (new FileStream(guard, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            check(Recheck().Kind == CrashKind.UnexpectedCrash, "The backup journal survives a locked primary log");
        File.WriteAllText(fault, "");
        using (var timeout = JsonDocument.Parse(JsonSerializer.Serialize(new { gameExitWaitTimedOut = true, exitCode = 0 })))
            check(ForgeExitEvidence.Read(run, timeout.RootElement).Unconfirmed, "A runner timeout makes the initial zero uncertain");
        FinalReceipt(21, 0);
        var duplicate = File.ReadAllText(observed).TrimEnd('}') + ",\"FinalCode\":0}";
        File.WriteAllText(observed, duplicate);
        check(Recheck().Kind == CrashKind.UnconfirmedExit, "Ambiguous terminal receipts are refused");
        FinalReceipt(22, 0);
        check(Recheck().Kind == CrashKind.UnconfirmedExit, "A different PID's receipt cannot clear an uncertain exit");
        FinalReceipt(21, 0);
        check(Recheck().Kind == CrashKind.Clean, "A confirmed zero exit with a different child left in the job is clean");
        FinalReceipt(21, CrashTriage.HellForgeStopExitCode);
        check(Recheck() is { Kind: CrashKind.AssistedStop, ExitCode: CrashTriage.HellForgeStopExitCode },
              "The terminal process code supersedes a premature zero in the session report");

        var recoveryReceipt = Path.Combine(run, "clonedivers-process-exit.recovered.json");
        FinalReceipt(21, 7);
        File.Copy(observed, recoveryReceipt);
        File.WriteAllText(observed, "{");
        check(Recheck() is { Kind: CrashKind.UnexpectedCrash, ExitCode: 7 } && File.ReadAllText(observed) == "{",
              "A recovery receipt preserves the final code across restart and leaves a damaged original alone");
        FinalReceipt(21, 0);
        check(Recheck() is { Kind: CrashKind.UnexpectedCrash, ExitCode: 7 },
              "A recovered process result outranks an older provisional receipt");
        FinalReceipt(22, 7);
        File.Copy(observed, recoveryReceipt, true);
        FinalReceipt(21, 0);
        check(Recheck().Kind == CrashKind.Clean, "A different PID's recovery cannot supplant a matching receipt");
        File.WriteAllText(observed, "{");
        File.WriteAllText(recoveryReceipt, "[");
        using (var idle = JsonDocument.Parse(JsonSerializer.Serialize(new { exitCode = 0, runId = id, gamePid = 21,
                   startedUtc = start, completedUtc = finish, gameExitedNaturally = true, jobActiveAtStop = 0 })))
            check(ForgeExitEvidence.Read(run, idle.RootElement) is { FinalCode: null, Unconfirmed: true },
                  "When both receipts are damaged, an idle job count cannot certify a provisional zero");
        File.Delete(recoveryReceipt);

        // A later Diagnostics read may have only the session's bounded engine log.
        var retained = Path.Combine(run, "engine-logs");
        Directory.CreateDirectory(retained);
        var savedLog = Path.Combine(retained, "Clonedivers-clean-exit.log");
        const string collected = "%USERPROFILE%/Forge/userdata/environment/Local/Clonedivers/clean-exit.log";
        void ArchiveResult(params string[] files) => File.WriteAllText(Path.Combine(run, "result.json"),
            JsonSerializer.Serialize(new { exitCode = 0, runId = id, gamePid = 21, startedUtc = start, completedUtc = finish,
                gameExitedNaturally = true, jobActiveAtStop = 0, engineLogFiles = files }));
        FinalReceipt(21, 0);
        File.WriteAllText(guard, "");
        File.WriteAllText(fault, "");
        File.WriteAllText(savedLog, $"{start.AddSeconds(-3):O} pid=21 guard_intervention=1\n" +
            $"{start.AddSeconds(1):O} pid=22 guard_intervention=1\n{finish.AddSeconds(1):O} pid=21 guard_intervention=1\n");
        ArchiveResult(collected, collected);
        check(Recheck().Kind == CrashKind.Clean, "Stale and foreign archived guard rows do not apply");
        File.AppendAllText(savedLog, $"{start.AddSeconds(2):O} pid=21 guard_intervention=1\n");
        check(Recheck() is { Kind: CrashKind.AssistedStop, ShouldUploadCrash: false },
            "Retained intervention survives rotation of both live histories");
        ArchiveResult();
        check(Recheck().Kind == CrashKind.Clean, "Unlisted archive is ignored");
        ArchiveResult(collected, "/elsewhere/userdata/environment/Local/Clonedivers/clean-exit.log");
        check(Recheck().Kind == CrashKind.Clean, "Ambiguous archive source is ignored");
        ArchiveResult(collected.Replace('/', '\\'));
        File.WriteAllText(fault, $"{start.AddSeconds(3):O} pid=21 teardown fault\n");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "Retained assistance cannot hide a journal fault");
        File.WriteAllText(fault, "");
        File.AppendAllText(savedLog, $"{start.AddSeconds(4):O} pid=21 teardown fault\n");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "Retained faults also survive rotation");
        File.Delete(savedLog);
        File.WriteAllText(Path.Combine(run, "result.json"), originalResult);
        // A successful retry is the only retained log when runner collection
        // failed and a later launch rotated the local file. The last eight
        // display lines can omit the relevant row and include another PID.
        void CollectRetry(string marker)
        {
            File.Delete(retryFile);
            File.WriteAllText(guard, $"{start.AddSeconds(2):O} pid=21 {marker}\n" +
                string.Concat(Enumerable.Repeat($"{start.AddSeconds(3):O} pid=22 guard_intervention=1 error\n", 9)));
            File.SetLastWriteTimeUtc(guard, start.AddSeconds(4).UtcDateTime);
            _ = Recheck();
            File.WriteAllText(guard, "");
        }
        CollectRetry("guard_intervention=1");
        check(Recheck() is { Kind: CrashKind.AssistedStop, ShouldUploadCrash: false } &&
              File.ReadAllText(Path.Combine(run, "result.json")) == originalResult,
              "Collected intervention survives log rotation without rewriting the runner failure");
        var recoveredLog = File.ReadAllText(retryFile);
        foreach (var changed in new[] {
            recoveredLog.Replace(id, Guid.NewGuid().ToString("N")),
            recoveredLog.Replace("/21/", "/22/"),
            recoveredLog.Replace($"/{start.UtcTicks}/", $"/{start.AddTicks(1).UtcTicks}/"),
            recoveredLog.Replace($"/{finish.UtcTicks}", $"/{finish.AddTicks(1).UtcTicks}"),
            recoveredLog.Replace("clean-exit.log", "another.log"),
            recoveredLog.Replace("{", "{\"GuardFault\":true,"),
            "{"
        })
        {
            File.WriteAllText(retryFile, changed);
            check(Recheck().Kind == CrashKind.Clean, "Unrelated or damaged retry evidence cannot change a confirmed exit");
        }
        CollectRetry("guard_intervention=0");
        check(Recheck().Kind == CrashKind.Clean, "Foreign display rows never establish intervention");
        CollectRetry("passed on: severe fault");
        check(Recheck().Kind == CrashKind.UnexpectedCrash, "Collected fault survives rotation independently of intervention");
        File.Delete(retryFile);
        File.WriteAllText(guard,
            $"{start.AddSeconds(2):O} pid=21 guard_intervention=1\n" +
            "Authorization: Bearer\n  errorCanaryRetryFold\n" +
            "error: Authorization: Bearer\n  errorCanaryRetryInline\n" +
            "crash: survived_retry_fold_diag\n");
        File.SetLastWriteTimeUtc(guard, start.AddSeconds(4).UtcDateTime);
        _ = Recheck();
        var scrubbedRetryJson = File.ReadAllText(retryFile);
        File.WriteAllText(guard, "");
        check(Recheck() is { Kind: CrashKind.AssistedStop, ShouldUploadCrash: false } &&
              !scrubbedRetryJson.Contains("CanaryRetryFold", StringComparison.Ordinal) &&
              !scrubbedRetryJson.Contains("CanaryRetryInline", StringComparison.Ordinal) &&
              scrubbedRetryJson.Contains("survived_retry_fold_diag", StringComparison.Ordinal),
              "ForgeExitEvidence scrubs multiline folded credentials before line filtering while preserving retry classification and diagnostics");
        File.Delete(retryFile);
        FinalReceipt(21, CrashTriage.HellForgeStopExitCode);

        var stopWithCrashRoot = WriteSession(dir, "hf-stop-crash", CrashTriage.HellForgeStopExitCode,
            "2026-11-25 16:29:00 [error] crash: c0000005 on thread 100 at game.dll+0x123456\n");
        var stopWithCrash = CrashTriage.AnalyzeLastSession(stopWithCrashRoot, MakeStatus(stopWithCrashRoot), "ultra");
        check(stopWithCrash.Kind == CrashKind.UnexpectedCrash && stopWithCrash.ShouldUploadCrash,
              "CrashTriage still flags 0xB7520003 as UnexpectedCrash when modloader.log recorded an actual crash");

        // 2. HarmlessQuit (helldivers2.exe+0x626296, exit 1)
        var quitRoot = WriteSession(dir, "quit", 1,
            "2026-11-21 22:00:00 [error] crash: c0000005 on thread 1420 at helldivers2.exe+0x626296 (access violation)\n");
        var quit = CrashTriage.AnalyzeLastSession(quitRoot, MakeStatus(quitRoot), "ultra");
        check(quit.Kind == CrashKind.HarmlessQuit &&
              quit.Summary == "Known game-exit fault — check the mission result." &&
              !quit.ShouldUploadCrash && !quit.SuggestStepDown,
              "CrashTriage classifies helldivers2.exe+0x626296 exit 1 as HarmlessQuit with exact plain-English message and ShouldUploadCrash=false");

        // 3. OutOfVram (DXGI device hung & 700AFB)
        var vramRoot = WriteSession(dir, "vram", 1,
            "[render] D3D12 error: DXGI_ERROR_DEVICE_HUNG (0x887a0006)\n[error] crash: at helldivers2.exe+0x700AFB\n");
        var vram = CrashTriage.AnalyzeLastSession(vramRoot, MakeStatus(vramRoot), "ultra");
        check(vram.Kind == CrashKind.OutOfVram && vram.SuggestStepDown && vram.SuggestedTierId == "high" && vram.ShouldUploadCrash,
              "CrashTriage classifies D3D12/DXGI/700AFB crash as OutOfVram, suggests next lower tier (high), and sets ShouldUploadCrash=true");

        // 4. ModMismatch (ALAMO041)
        var mismatchRoot = WriteSession(dir, "mismatch", 1, "[net] Lobby join rejected: ALAMO041 mod mismatch with host\n");
        var mismatch = CrashTriage.AnalyzeLastSession(mismatchRoot, MakeStatus(mismatchRoot), "balanced");
        check(mismatch.Kind == CrashKind.ModMismatch && !mismatch.ShouldUploadCrash && !mismatch.SuggestStepDown &&
              mismatch.RecommendedAction!.Contains("Verify & Repair", StringComparison.OrdinalIgnoreCase),
              "CrashTriage classifies ALAMO041 as ModMismatch recommending Verify & Repair with ShouldUploadCrash=false");

        // 5. MissingLinuxNetwork (pasta / passt missing)
        var pastaRoot = Path.Combine(dir, "pasta-missing");
        Directory.CreateDirectory(pastaRoot);
        var pasta = CrashTriage.AnalyzeLastSession(pastaRoot, MakeStatus(pastaRoot, failure: "Required tool pasta is missing from PATH"), "balanced");
        check(pasta.Kind == CrashKind.MissingLinuxNetwork && !pasta.ShouldUploadCrash &&
              pasta.RecommendedAction!.Contains("sudo apt install passt", StringComparison.Ordinal),
              "CrashTriage classifies missing pasta/passt as MissingLinuxNetwork recommending 'sudo apt install passt'");

        // 6. UnexpectedCrash with > 64 KB modloader.log tail truncation
        var bigBuilder = new StringBuilder();
        for (int i = 0; i < 1600; i++)
            bigBuilder.AppendLine($"2026-11-21 21:00:00 [trace] routine engine line {i:D4} padding01234567890123456789");
        for (int i = 1; i <= 10; i++)
            bigBuilder.AppendLine($"2026-11-21 21:59:{i:D2} [error] fatal fault #{i} in C:\\Users\\SecretPlayer\\AppData\\test");
        var unexpectedRoot = WriteSession(dir, "unexpected", -1073741819, bigBuilder.ToString());
        var unexpected = CrashTriage.AnalyzeLastSession(unexpectedRoot, MakeStatus(unexpectedRoot), "balanced");
        check(unexpected.Kind == CrashKind.UnexpectedCrash && unexpected.ShouldUploadCrash && !unexpected.SuggestStepDown &&
              unexpected.RelevantLogLines.Count == 8 &&
              unexpected.RelevantLogLines.All(l => !l.Contains("SecretPlayer", StringComparison.Ordinal)) &&
              unexpected.RelevantLogLines[^1].Contains("fatal fault #10", StringComparison.Ordinal),
              "CrashTriage bounds modloader.log read to 64 KB, returns last 8 sanitized error lines, and sets ShouldUploadCrash=true");

        // 7. FPS step-down check
        var fpsStep = CrashTriage.ShouldSuggestStepDownFromFps(29.8, "balanced");
        var fpsOk = CrashTriage.ShouldSuggestStepDownFromFps(42.0, "balanced");
        var fpsBottom = CrashTriage.ShouldSuggestStepDownFromFps(24.0, "ultra-potato");
        check(fpsStep && fpsStep.SuggestedTierId == "low-512" && !fpsOk && !fpsBottom,
              "ShouldSuggestStepDownFromFps suggests next lower tier below 35 FPS and stops at ultra-potato");
    }

    static async Task TestForgeVerifierAsync(string dir, Action<bool, string> check)
    {
        var install = Path.Combine(dir, "HellForge");
        Directory.CreateDirectory(Path.Combine(install, "mods", ".unpacked"));
        Directory.CreateDirectory(Path.Combine(install, "profiles", "default"));
        Directory.CreateDirectory(Path.Combine(install, "account-snapshot", "default"));
        File.WriteAllText(Path.Combine(install, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");

        // Sentinel save & capture files that Verify & Repair MUST NEVER touch
        var profilePath = Path.Combine(install, "profiles", "default", "profile.json");
        var sealPath = Path.Combine(install, "account-snapshot", "default", "seal.json");
        const string profileBytes = """{"character":"Rex","level":150,"superCredits":1200}""";
        const string sealBytes = """{"steamAccount":"76561198000000001","capturedUtc":"2026-11-20T00:00:00Z"}""";
        File.WriteAllText(profilePath, profileBytes);
        File.WriteAllText(sealPath, sealBytes);

        // Stale partial file to reclaim in Step 5
        var stalePartial = Path.Combine(install, "mods", ".unpacked", ".zip-hashes.json.deadbeef.partial");
        File.WriteAllBytes(stalePartial, new byte[512]);

        var fake = new VerifierFakeCommands(install);
        fake.SeedReadyGameplayMods(install, scrambleOrder: true); // Force Step 3 order/sharing repair!

        // Fixture Star Wars pack for Step 4
        var blob = Encoding.UTF8.GetBytes("verified-star-wars-pack-archive");
        var blobSha = Convert.ToHexString(SHA256.HashData(blob)).ToLowerInvariant();
        var localSourceDir = Path.Combine(dir, "local-pack-source");
        Directory.CreateDirectory(localSourceDir);
        File.WriteAllBytes(Path.Combine(localSourceDir, "9ba626afa44a3aa3.patch_0"), blob);

        var fixtureSelection = new HellForgePack.Selection(
            "commandos", "reduced512", "2026.11.19-r20", HellForgePack.SupportedBuild, new string('b', 64),
            new Dictionary<string, bool> { ["commandos"] = true, ["droids"] = true, ["mixed-droids"] = true, ["covenant"] = true },
            [new PackFile { Name = "9ba626afa44a3aa3.patch_0", Size = blob.Length, Sha256 = blobSha, Url = "https://github.com/owendavidgoode/clonedivers/releases/download/test/a" }]);

        var prefs = new HellForgePreferences { InstallRoot = install, Mode = "clonedivers", Texture = "reduced512" };
        var progressEvents = new List<OperationProgress>();

        var report = await ForgeVerifier.VerifyAndRepairCoreAsync(
            install,
            prefs,
            new SyncProgress<OperationProgress>(progressEvents.Add),
            CancellationToken.None,
            commands: fake,
            captureBlockCheck: () => null,
            selectionOverride: () => fixtureSelection,
            extraSearchFolders: [localSourceDir]);

        check(report.Healthy && report.Steps.Count == 5 && report.Steps.All(s => s.Passed) &&
              report.Steps[2].Name == "Gameplay preset (r34)" &&
              !report.Steps[2].Detail.Contains("r8", StringComparison.OrdinalIgnoreCase) &&
              report.GameplayModsRepaired >= 1 && report.PackVerified && report.PackRepaired &&
              report.BytesReclaimed >= 512 && !File.Exists(stalePartial) &&
              File.ReadAllText(profilePath) == profileBytes &&
              File.ReadAllText(sealPath) == sealBytes &&
              progressEvents.Count >= 5,
              "ForgeVerifier runs all 5 check & repair steps, labels Step 3 with dynamic r34 tag, repairs drifted preset & pack, reclaims stale cache, and leaves saves/account untouched");

        // Second run when already healthy performs 0 repairs
        var second = await ForgeVerifier.VerifyAndRepairCoreAsync(
            install,
            prefs,
            null,
            CancellationToken.None,
            commands: fake,
            captureBlockCheck: () => null,
            selectionOverride: () => fixtureSelection,
            extraSearchFolders: [localSourceDir]);
        check(second.Healthy && second.Steps.Count == 5 && second.GameplayModsRepaired == 0 && !second.PackRepaired &&
              second.Summary.Contains("r34 gameplay preset", StringComparison.Ordinal) &&
              !second.Summary.Contains("r8", StringComparison.OrdinalIgnoreCase),
              "ForgeVerifier second pass confirms clean state with zero redundant repairs and dynamic r34 summary");

        // Warm-switch & ForgeVerifier handling for mode-scoped local pack.* overlays (e.g. imperial-command-voice-local)
        var empireOverlayDir = Path.Combine(install, "mods", "imperial-command-voice-local");
        Directory.CreateDirectory(empireOverlayDir);
        const string empireOverlayId = "pack.11111111-2222-4333-8444-555555555555";
        const string thirdPartyPackId = "pack.99999999-8888-4777-8666-555555555555";
        var thirdPartyDir = Path.Combine(install, "mods", "custom-reticle-pack");
        Directory.CreateDirectory(thirdPartyDir);
        var empireOverlayMod = new HellForgeMod(empireOverlayId, "Imperial command voice (local)", true, empireOverlayDir, ["data"]);
        var thirdPartyMod = new HellForgeMod(thirdPartyPackId, "Custom Reticle Pack", true, thirdPartyDir, ["data"]);
        var localizedGameplayMod = new HellForgeMod("pack.77777777-6666-4555-8444-333333333333", "Imperial Patrols (Localized)", true, thirdPartyDir, ["gameplay"]);
        var localizedCosmeticMod = new HellForgeMod("pack.77777777-6666-4555-8444-222222222222", "Imperial Patrols (Localized)", true, thirdPartyDir, ["data"]);
        var explicitGameplayLocalMod = new HellForgeMod("pack.77777777-6666-4555-8444-111111111111", "Imperial Patrols (Local)", true, empireOverlayDir, ["gameplay"]);
        var untaggedLocalMod = new HellForgeMod("pack.77777777-6666-4555-8444-000000000000", "Imperial Patrols (Local)", true, Path.Combine(install, "mods", "untagged-empty"), []);
        var codePackDir = Path.Combine(install, "mods", "imperial-code-local");
        Directory.CreateDirectory(codePackDir);
        File.WriteAllText(Path.Combine(codePackDir, "hellforge-mod.json"), """{"id":"pack.66666666-5555-4444-8333-222222222222","name":"Imperial Patrols (Local)","version":"1.0.0","gameplay":true}""");
        var codePackLocalMod = new HellForgeMod("pack.66666666-5555-4444-8333-222222222222", "Imperial Patrols (Local)", true, codePackDir, ["data"]);
        var linkedCodePackDir = Path.Combine(install, "mods", "imperial-code-linked-local");
        using (var mklink = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("cmd.exe", $"/c mklink /J \"{linkedCodePackDir}\" \"{codePackDir}\"") { CreateNoWindow = true, UseShellExecute = false })!)
            mklink.WaitForExit();
        var linkedCodePackMod = new HellForgeMod("pack.66666666-5555-4444-8333-111111111111", "Imperial Patrols (Local)", true, linkedCodePackDir, ["data"]);
        var baselineCode = SquadFingerprint.Compute(await new HellForgeClient(install, fake).ModsAsync());
        var withLocalizedGameplay = new HellForgeMods([.. fake.Mods, localizedGameplayMod], [], "r7");
        var withLinkedCodePack = new HellForgeMods([.. fake.Mods, linkedCodePackMod], [], "r7");
        check(HellForgePreset.OptionalOverlayTargetMode(empireOverlayMod) == "empire" &&
              HellForgePreset.OptionalOverlayTargetMode(thirdPartyMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(localizedGameplayMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(localizedCosmeticMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(explicitGameplayLocalMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(untaggedLocalMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(codePackLocalMod) == null &&
              HellForgePreset.OptionalOverlayTargetMode(linkedCodePackMod) == null &&
              !SquadFingerprint.IsGameplayMod(empireOverlayMod) &&
              SquadFingerprint.IsGameplayMod(localizedGameplayMod) &&
              SquadFingerprint.IsGameplayMod(explicitGameplayLocalMod) &&
              SquadFingerprint.IsGameplayMod(codePackLocalMod) &&
              SquadFingerprint.IsGameplayMod(linkedCodePackMod) &&
              SquadFingerprint.Compute(withLocalizedGameplay) != baselineCode &&
              SquadFingerprint.Compute(withLinkedCodePack) != baselineCode,
              "OptionalOverlayTargetMode requires positive cosmetic-overlay identity and rejects '(Localized)', gameplay tags, linked folders, and hellforge-mod.json code packs so Squad Match Codes stay accurate");
        Directory.Delete(linkedCodePackDir);
        fake.Mods.Add(empireOverlayMod);
        fake.Mods.Add(thirdPartyMod);
        var overlayClient = new HellForgeClient(install, fake);
        check(HellForgePreset.ModeCompanionProblem(await overlayClient.ModsAsync(), "commandos")?.Contains("Disable Imperial command voice (local)", StringComparison.Ordinal) == true,
              "ModeCompanionProblem flags an active Empire-only local overlay when Clones mode is selected");
        var overlayRepair = await ForgeVerifier.VerifyAndRepairCoreAsync(
            install,
            prefs,
            null,
            CancellationToken.None,
            commands: fake,
            captureBlockCheck: () => null,
            selectionOverride: () => fixtureSelection,
            extraSearchFolders: [localSourceDir]);
        check(overlayRepair.Healthy && overlayRepair.PackRepaired &&
              !fake.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
              fake.Mods.Single(m => m.Id == thirdPartyPackId).Enabled,
              "ForgeVerifier warm-repairs active Clones mode by disabling Empire local pack.* overlay while preserving unrelated third-party pack.* state");
        var empireFixtureDir = Path.Combine(dir, "empire-warm-pack");
        Directory.CreateDirectory(empireFixtureDir);
        var empireSelection = new HellForgePack.Selection(
            "empire", "reduced512", "2026.12.25-r73", HellForgePack.SupportedBuild, new string('e', 64),
            new Dictionary<string, bool> { ["empire"] = true, ["droids"] = true, ["mixed-droids"] = true, ["covenant"] = true },
            [new PackFile { Name = "9ba626afa44a3aa3.patch_1000", Size = blob.Length, Sha256 = blobSha, Url = "https://github.com/owendavidgoode/clonedivers/releases/download/test/e" }]);
        File.WriteAllBytes(Path.Combine(empireFixtureDir, "9ba626afa44a3aa3.patch_1000"), blob);
        File.WriteAllText(Path.Combine(empireFixtureDir, "manifest.json"),
            """{"Guid":"ef3458f5-f409-4f24-8933-05fdc10a0061","Name":"EmpireDivers 2026.12.25-r73","Description":"Fixture","Version":1,"Options":[]}""");
        File.WriteAllText(Path.Combine(empireFixtureDir, HellForgePack.ReceiptName),
            JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = empireSelection }, HellForgePack.Json));
        await overlayClient.InstallPackAsync(empireFixtureDir, empireSelection);
        check(fake.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
              HellForgePreset.ModeCompanionProblem(await overlayClient.ModsAsync(), "empire") == null,
              "switching to Empire automatically re-enables the installed Empire local pack.* overlay");
        check(await overlayClient.ActivateInstalledPackAsync(fixtureSelection) &&
              !fake.Mods.Single(m => m.Id == empireOverlayId).Enabled,
              "warm-switching back to Clones disables the Empire local pack.* overlay in place");
        check(await overlayClient.ActivateInstalledPackAsync(empireSelection) &&
              fake.Mods.Single(m => m.Id == empireOverlayId).Enabled,
              "warm-switching back to Empire re-enables the Empire local pack.* overlay in place");
        await overlayClient.PrepareRegularAsync();
        check(!fake.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
              HellForgePreset.ModeCompanionProblem(await overlayClient.ModsAsync(), "regular") == null,
              "switching to Regular disables the Empire local pack.* overlay cleanly");

        // Postcondition gate: an acknowledged switch that leaves an overlay in the wrong state rolls back cleanly
        fake.IgnoreSwitchId = empireOverlayId;
        bool ignoredSwitchThrew = false;
        try { await overlayClient.ActivateInstalledPackAsync(empireSelection); }
        catch (IOException) { ignoredSwitchThrew = true; }
        fake.IgnoreSwitchId = null;
        check(ignoredSwitchThrew && !fake.Mods.Any(m => m.Enabled && HellForgePack.IsStarWarsOverhaulMod(m)) &&
              !fake.Mods.Single(m => m.Id == empireOverlayId).Enabled,
              "ActivateInstalledPackAsync verifies overlay postconditions before committing and rolls back when a switch does not stick");

        // ModeCompanionProblem & InstalledModeSwitchProblem agree on unwanted Empire-only companion in Clones mode
        await overlayClient.ActivateInstalledPackAsync(fixtureSelection);
        var idxAtst = fake.Mods.FindIndex(m => m.Id == HellForgePreset.EmpireAtstWriter);
        if (idxAtst >= 0)
        {
            fake.Mods[idxAtst] = fake.Mods[idxAtst] with { Enabled = true };
            var driftedClones = await overlayClient.ModsAsync();
            check(HellForgePreset.ModeCompanionProblem(driftedClones, "commandos")?.Contains("Disable Empire AT-ST", StringComparison.Ordinal) == true &&
                  HellForgePreset.InstalledModeSwitchProblem(driftedClones, "commandos") == HellForgePreset.ModeCompanionProblem(driftedClones, "commandos"),
                  "ModeCompanionProblem and InstalledModeSwitchProblem both reject an enabled Empire-only companion in Clones mode");
            fake.Mods[idxAtst] = fake.Mods[idxAtst] with { Enabled = false };
        }

        // Two-stage Empire -> Clones sequence (InstallGameplayAsync for Clones followed by cancelled or failed Clones pack activation):
        // Stage 1 must NOT disable Empire's active AT-ST companion prematurely, so cancellation or rollback leaves Empire 100% launch-ready.
        check(await overlayClient.ActivateInstalledPackAsync(empireSelection) &&
              fake.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
              fake.Mods.Single(m => m.Id == empireOverlayId).Enabled,
              "Empire fixture starts healthy with Empire pack, AT-ST companion, and local voice overlay enabled");
        await overlayClient.InstallGameplayAsync(overlayClient.GameplayCache, activeMode: "clonedivers");
        var afterStage1 = await overlayClient.ModsAsync();
        check(afterStage1.Mods.Single(m => m.Id == HellForgePack.PackId("empire")).Enabled &&
              afterStage1.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
              afterStage1.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
              HellForgePreset.ModeCompanionProblem(afterStage1, "empire") == null,
              "Stage 1 InstallGameplayAsync(clonedivers) while Empire is active preserves Empire's AT-ST companion if the user cancels before appearance switch");
        fake.FailSwitchId = empireOverlayId;
        bool twoStageSwitchFailed = false;
        try { await overlayClient.ActivateInstalledPackAsync(fixtureSelection); }
        catch (IOException) { twoStageSwitchFailed = true; }
        fake.FailSwitchId = null;
        var afterFailedStage2 = await overlayClient.ModsAsync();
        var startedEmpireAfterRollback = await overlayClient.PlayAsync(empireSelection);
        check(twoStageSwitchFailed &&
              afterFailedStage2.Mods.Single(m => m.Id == HellForgePack.PackId("empire")).Enabled &&
              afterFailedStage2.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
              afterFailedStage2.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
              HellForgePreset.ModeCompanionProblem(afterFailedStage2, "empire") == null &&
              startedEmpireAfterRollback.GetProperty("event").GetString() == "started",
              "failed Stage 2 Clones activation after Stage 1 gameplay check restores Empire pack, AT-ST writer, local overlay, and full PlayAsync launch readiness");
        using (var cancelStage2 = new CancellationTokenSource())
        {
            fake.CancelOnSettings = cancelStage2;
            bool stage2Cancelled = false;
            try { await overlayClient.ActivateInstalledPackAsync(fixtureSelection, cancelStage2.Token); }
            catch (OperationCanceledException) { stage2Cancelled = true; }
            fake.CancelOnSettings = null;
            var afterCancelledStage2 = await overlayClient.ModsAsync();
            var startedAfterCancel = await overlayClient.PlayAsync(empireSelection);
            check(stage2Cancelled &&
                  afterCancelledStage2.Mods.Single(m => m.Id == HellForgePack.PackId("empire")).Enabled &&
                  afterCancelledStage2.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
                  afterCancelledStage2.Mods.Single(m => m.Id == empireOverlayId).Enabled &&
                  HellForgePreset.ModeCompanionProblem(afterCancelledStage2, "empire") == null &&
                  startedAfterCancel.GetProperty("event").GetString() == "started",
                  "cancelled Stage 2 Clones activation after Stage 1 gameplay check restores Empire pack, AT-ST writer, local overlay, and PlayAsync launch readiness");
        }
        // Independent gameplay repair when Clones IS already the active pack rejects an ignored companion switch and repairs when honoured
        check(await overlayClient.ActivateInstalledPackAsync(fixtureSelection), "switch cleanly to Clones before testing active-mode companion repair");
        fake.Mods[idxAtst] = fake.Mods[idxAtst] with { Enabled = true };
        fake.IgnoreSwitchId = HellForgePreset.EmpireAtstWriter;
        IOException? ignoredGameplayEx = null;
        try { await overlayClient.InstallGameplayAsync(overlayClient.GameplayCache, activeMode: "clonedivers"); }
        catch (IOException ex) { ignoredGameplayEx = ex; }
        fake.IgnoreSwitchId = null;
        check(ignoredGameplayEx != null &&
              ignoredGameplayEx.Message.Contains("previous mod selection was restored", StringComparison.Ordinal) &&
              ignoredGameplayEx.InnerException?.Message.Contains("Disable Empire AT-ST", StringComparison.Ordinal) == true &&
              fake.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
              overlayClient.InterruptedGameplayProblem() == null,
              "independent InstallGameplayAsync(clonedivers) verifies companion postconditions and rolls back when a companion switch does not stick");
        await overlayClient.InstallGameplayAsync(overlayClient.GameplayCache, activeMode: "clonedivers");
        check(!fake.Mods.Single(m => m.Id == HellForgePreset.EmpireAtstWriter).Enabled &&
              HellForgePreset.ModeCompanionProblem(await overlayClient.ModsAsync(), "commandos") == null,
              "independent InstallGameplayAsync(clonedivers) when Clones is already active repairs an unwanted enabled Empire-only companion");

        // Regular-only installation (zero Star Wars overhaul packs installed, including an applied 2.5.4/r28 install upgrading Heavy SEAF .43 -> .47)
        // transitioning to its first Star Wars pack: cancelling before pack download OR failing first InstallPackAsync leaves Regular 100% ready for PlayRegularAsync.
        var regOnlyInstall = Path.Combine(dir, "HellForge-RegularOnly");
        Directory.CreateDirectory(Path.Combine(regOnlyInstall, "mods", ".unpacked"));
        File.WriteAllText(Path.Combine(regOnlyInstall, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        File.WriteAllText(Path.Combine(regOnlyInstall, "mods", "hellforge-mods.json"), """{"format":1,"share":false}""");
        var regFake = new VerifierFakeCommands(regOnlyInstall);
        regFake.SeedReadyGameplayMods(regOnlyInstall, scrambleOrder: false);
        var regClient = new HellForgeClient(regOnlyInstall, regFake);
        await regClient.InstallGameplayAsync(regClient.GameplayCache, activeMode: "regular");
        await regClient.PrepareRegularAsync();
        check(!regFake.Mods.Any(HellForgePack.IsStarWarsOverhaulMod) &&
              !regFake.Mods.Any(m => m.Enabled && HellForgePreset.IsModeCompanion(m.Id)),
              "Regular-only setup completes with zero overhaul packs and all Star Wars companions disabled");

        // Upgrade from live and local receipts using the current Heavy SEAF archive.
        var pinnedCat = HellForgeGameplayCatalog.Pinned;
        var heavyArtIdx = pinnedCat.Artifacts.FindIndex(a => a.Id == "local.heavy-seaf-presence");
        var origHeavyArt = pinnedCat.Artifacts[heavyArtIdx];
        string? stagedHeavyCacheZip = null;
        try
        {
            Directory.CreateDirectory(regClient.GameplayCache);
            var stagedHeavyZip = Path.Combine(dir, "staged-heavy.zip");
            if (File.Exists(stagedHeavyZip)) File.Delete(stagedHeavyZip);
            using (var zf = System.IO.Compression.ZipFile.Open(stagedHeavyZip, System.IO.Compression.ZipArchiveMode.Create))
            {
                using var mw = new StreamWriter(zf.CreateEntry("hellforge-mod.json").Open());
                mw.Write(JsonSerializer.Serialize(new { id = origHeavyArt.Id, name = origHeavyArt.Name, version = origHeavyArt.Version, gameplay = true }));
            }
            var stagedBytes = File.ReadAllBytes(stagedHeavyZip);
            var stagedSha = Convert.ToHexString(SHA256.HashData(stagedBytes)).ToLowerInvariant();
            var updatedHeavyArt = origHeavyArt with { Bytes = stagedBytes.Length, Sha256 = stagedSha };
            stagedHeavyCacheZip = Path.Combine(regClient.GameplayCache, updatedHeavyArt.FileName);
            File.Move(stagedHeavyZip, stagedHeavyCacheZip, overwrite: true);
            pinnedCat.Artifacts[heavyArtIdx] = updatedHeavyArt;

            foreach (var (revision, previous) in new[]
            {
                ("r28", "1.2.0-clonedivers.43"), ("r30", "1.2.0-clonedivers.44"),
                ("r30", "1.2.0-clonedivers.45"), ("r30", "1.2.0-clonedivers.46")
            })
            {
                var regHeavyIdx = regFake.Mods.FindIndex(m => m.Id == "local.heavy-seaf-presence");
                var regHeavyMod = regFake.Mods[regHeavyIdx];
                File.WriteAllText(Path.Combine(regHeavyMod.Folder, "hellforge-mod.json"),
                    JsonSerializer.Serialize(new { id = regHeavyMod.Id, name = regHeavyMod.Name, version = previous, gameplay = true }));
                regFake.Mods[regHeavyIdx] = regHeavyMod with { Version = previous };
                var backup = Path.Combine(regClient.CacheRoot, "backups", "gameplay-" + Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(backup);
                File.WriteAllText(regClient.PackIntentPath + ".gameplay.json", JsonSerializer.Serialize(new
                {
                    Root = regClient.Root,
                    Catalog = $"build25480438-{revision}",
                    Backup = backup,
                    SnapshotSha256 = new string('b', 64),
                    State = "applied",
                    OptionalDefaultsApplied = true,
                    OptionalDefaults = pinnedCat.Artifacts.Where(a => a.Optional).Select(a => a.Id).OrderBy(id => id, StringComparer.Ordinal).ToArray()
                }));

                // Stage 1 succeeds, then the player cancels the Empire download.
                await regClient.InstallGameplayAsync(regClient.GameplayCache, activeMode: "empire");
                var afterUpgrade = await regClient.ModsAsync();
                var startedRegular = await regClient.PlayRegularAsync();
                check(afterUpgrade.Mods.Single(m => m.Id == "local.heavy-seaf-presence").Version == "1.2.0-clonedivers.49" &&
                      !afterUpgrade.Mods.Any(m => m.Enabled && HellForgePreset.IsModeCompanion(m.Id)) &&
                      HellForgePreset.ModeCompanionProblem(afterUpgrade, "regular") == null &&
                      startedRegular.GetProperty("event").GetString() == "started",
                      $"{revision} upgrades Heavy SEAF {previous} to .49 while keeping Regular playable and Star Wars companions disabled after cancellation");
            }
        }
        finally
        {
            pinnedCat.Artifacts[heavyArtIdx] = origHeavyArt;
            if (stagedHeavyCacheZip != null && File.Exists(stagedHeavyCacheZip)) File.Delete(stagedHeavyCacheZip);
        }

        // Player selects Empire/Clones/Delta for the first time, runs Stage 1 gameplay setup, then cancels pack download before Stage 2
        foreach (var firstStarWarsMode in new[] { "empire", "clonedivers", "commandos" })
        {
            await regClient.InstallGameplayAsync(regClient.GameplayCache, activeMode: firstStarWarsMode);
            var afterCancelBeforeDownload = await regClient.ModsAsync();
            var startedRegAfterCancel = await regClient.PlayRegularAsync();
            check(!afterCancelBeforeDownload.Mods.Any(m => m.Enabled && HellForgePreset.IsModeCompanion(m.Id)) &&
                  HellForgePreset.ModeCompanionProblem(afterCancelBeforeDownload, "regular") == null &&
                  startedRegAfterCancel.GetProperty("event").GetString() == "started",
                  $"cancelling first {firstStarWarsMode} pack download after Stage 1 gameplay setup preserves Regular-only PlayRegularAsync readiness");
        }
        // Now attempt first Empire pack import and fail during ConfigureAsync -> rollback removes pack and preserves Regular-only PlayRegularAsync readiness
        int modAddsBeforeFirstImport = regFake.ModAddCount;
        regFake.FailSwitchId = HellForgePreset.EmpireAtstWriter;
        IOException? firstImportEx = null;
        try { await regClient.InstallPackAsync(empireFixtureDir, empireSelection); }
        catch (IOException ex) { firstImportEx = ex; }
        regFake.FailSwitchId = null;
        var afterFailedFirstImport = await regClient.ModsAsync();
        var startedRegAfterFailedImport = await regClient.PlayRegularAsync();
        check(firstImportEx != null &&
              firstImportEx.Message.Contains("previous appearance and selection were restored", StringComparison.Ordinal) &&
              firstImportEx.InnerException?.Message.Contains("Simulated CLI switch error for " + HellForgePreset.EmpireAtstWriter, StringComparison.Ordinal) == true &&
              regFake.ModAddCount == modAddsBeforeFirstImport + 1 &&
              !afterFailedFirstImport.Mods.Any(HellForgePack.IsStarWarsOverhaulMod) &&
              !afterFailedFirstImport.Mods.Any(m => m.Enabled && HellForgePreset.IsModeCompanion(m.Id)) &&
              startedRegAfterFailedImport.GetProperty("event").GetString() == "started",
              "failed first Star Wars pack import on a Regular-only installation imports once, removes the pack on rollback, keeps companions disabled, and preserves PlayRegularAsync readiness");

        // Warm-switch error isolation: activation failure in ForgeVerifier reports failure + rollback recovery rather than falling back to export/reinstall
        await overlayClient.ActivateInstalledPackAsync(fixtureSelection);
        var idxOverlay = fake.Mods.FindIndex(m => m.Id == empireOverlayId);
        fake.Mods[idxOverlay] = fake.Mods[idxOverlay] with { Enabled = true }; // force needsRepair in Clones mode
        int modAddsBefore = fake.ModAddCount;
        fake.FailSwitchId = empireOverlayId;
        var failedWarm = await ForgeVerifier.VerifyAndRepairCoreAsync(
            install,
            prefs,
            null,
            CancellationToken.None,
            commands: fake,
            captureBlockCheck: () => null,
            selectionOverride: () => fixtureSelection,
            extraSearchFolders: [localSourceDir]);
        fake.FailSwitchId = null;
        check(!failedWarm.Healthy && !failedWarm.Steps[^1].Passed &&
              failedWarm.Steps[^1].Detail.Contains("Mode switch did not finish", StringComparison.Ordinal) &&
              failedWarm.Steps[^1].Detail.Contains("restored through HellForge", StringComparison.Ordinal) &&
              fake.Mods[idxOverlay].Enabled &&
              fake.ModAddCount == modAddsBefore,
              "ForgeVerifier propagates warm-switch activation failures with rollback outcome instead of falling through to pack export/reinstallation");
        fake.Mods[idxOverlay] = fake.Mods[idxOverlay] with { Enabled = false };

        fake.Mods.RemoveAll(m => m.Id is empireOverlayId or thirdPartyPackId);
        Directory.Delete(codePackDir, recursive: true);
        check(await overlayClient.ActivateInstalledPackAsync(fixtureSelection),
              "restoring fixture Clones state after local overlay tests succeeds");

        // Step 2 capture block stops safely before mutating mods
        var blocked = await ForgeVerifier.VerifyAndRepairCoreAsync(
            install,
            prefs,
            null,
            CancellationToken.None,
            commands: fake,
            captureBlockCheck: () => "Account sync cleanup is pending.");
        check(!blocked.Healthy && blocked.Steps.Count == 2 && !blocked.Steps[1].Passed,
              "ForgeVerifier stops safely at Step 2 when hosts/capture cleanup is pending");
    }

    static void TestHostMutatorConfig(string dir, Action<bool, string> check)
    {
        var install = Path.Combine(dir, "HellForge");
        Directory.CreateDirectory(Path.Combine(install, "mods"));

        var ts = new DateTimeOffset(2026, 11, 21, 23, 0, 0, TimeSpan.Zero);
        HostMutatorConfig.Write(install, "total-war", "heavy", fasterCorpseCleanup: true, updatedUtc: ts);

        var filePath = HostMutatorConfig.GetFilePath(install);
        var rawBytes = File.ReadAllBytes(filePath);
        var hasUtf8Bom = rawBytes.Length >= 3 && rawBytes[0] == 0xEF && rawBytes[1] == 0xBB && rawBytes[2] == 0xBF;
        using var doc = JsonDocument.Parse(rawBytes);

        check(!hasUtf8Bom &&
              doc.RootElement.GetProperty("format").GetInt32() == 1 &&
              doc.RootElement.GetProperty("chaosIntensity").GetString() == "total-war" &&
              doc.RootElement.GetProperty("heavySeaf").GetString() == "heavy" &&
              doc.RootElement.GetProperty("fasterCorpseCleanup").GetBoolean() &&
              doc.RootElement.TryGetProperty("updatedUtc", out _),
              "HostMutatorConfig writes exact camelCase JSON without UTF-8 BOM at <installRoot>/mods/clonedivers-host-options.json");

        var readBack = HostMutatorConfig.Read(install);
        check(readBack.ChaosIntensity == "total-war" && readBack.HeavySeaf == "heavy" && readBack.FasterCorpseCleanup && readBack.UpdatedUtc == ts,
              "HostMutatorConfig.Read round-trips written options");
    }

    internal static async Task TestDiscordRpcClientAsync(Action<bool, string> check)
    {
        static string Ack(string request)
        {
            using var json = JsonDocument.Parse(request);
            return JsonSerializer.Serialize(new { cmd = "SET_ACTIVITY", evt = (string?)null,
                nonce = json.RootElement.GetProperty("nonce").GetString(), data = new { } });
        }
        // 1. Empty App ID gracefully no-ops without throwing
        using (var noopRpc = new DiscordRpcClient(appId: "", connectOverride: _ => Task.FromResult<Stream?>(null)))
        {
            noopRpc.SetPresence("In Orbit", "Clonedivers");
            noopRpc.ClearPresence();
            check(!await noopRpc.SetPresenceAsync("In Orbit", "Clonedivers") && !noopRpc.IsConnected,
                  "DiscordRpcClient gracefully no-ops when App ID is empty");
        }

        // 2. Real Windows named pipe server round-trip testing binary LE framing (Handshake + SetPresence + ClearPresence)
        var pipeName = "clonedivers-rpc-test-" + Guid.NewGuid().ToString("N");
        var receivedFrames = new List<(int Opcode, string Json)>();

        using var server = await RpcPipe.CreateAsync(pipeName);
        var serverTask = Task.Run(async () =>
        {
            // Frame 1: Handshake
            var hs = await DiscordRpcClient.ReadFrameAsync(server);
            if (hs != null) receivedFrames.Add(hs.Value);
            await DiscordRpcClient.WriteFrameAsync(server, DiscordRpcClient.OpcodeFrame, """{"cmd":"DISPATCH","evt":"READY","data":{"v":1}}""");

            // Frame 2: SetPresence
            var set = await DiscordRpcClient.ReadFrameAsync(server);
            if (set != null) receivedFrames.Add(set.Value);
            await DiscordRpcClient.WriteFrameAsync(server, DiscordRpcClient.OpcodeFrame, Ack(set!.Value.Json));

            // Frame 3: ClearPresence
            var clr = await DiscordRpcClient.ReadFrameAsync(server);
            if (clr != null) receivedFrames.Add(clr.Value);
            await DiscordRpcClient.WriteFrameAsync(server, DiscordRpcClient.OpcodeFrame, Ack(clr!.Value.Json));
        });

        await using (var rpc = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(server.Peer!)))
        {
            var setOk = await rpc.SetPresenceAsync("Squad Match r7-a9c4", "Playing Clonedivers");
            var clearOk = await rpc.ClearPresenceAsync();
            await serverTask;

            check(setOk && clearOk && receivedFrames.Count == 3 &&
                  receivedFrames[0].Opcode == DiscordRpcClient.OpcodeHandshake &&
                  receivedFrames[0].Json.Contains("123456789012345678", StringComparison.Ordinal) &&
                  receivedFrames[1].Opcode == DiscordRpcClient.OpcodeFrame &&
                  receivedFrames[1].Json.Contains("Squad Match r7-a9c4", StringComparison.Ordinal) &&
                  receivedFrames[1].Json.Contains("Playing Clonedivers", StringComparison.Ordinal) &&
                  receivedFrames[2].Opcode == DiscordRpcClient.OpcodeFrame &&
                  receivedFrames[2].Json.Contains("\"activity\":null", StringComparison.Ordinal),
                  "DiscordRpcClient exchanges valid LE-framed HANDSHAKE, SET_ACTIVITY, and ClearPresence frames over IPC pipe");
        }

        // 3. M6 regression: WaitAsync timeout/cancellation does NOT call ResetConnection() outside gate, and generation counter drops superseded updates!
        var pipeNameM6 = "clonedivers-rpc-m6-" + Guid.NewGuid().ToString("N");
        var m6Frames = new List<(int Opcode, string Json)>();
        var holdReply = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var serverReceivedFirstSet = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var serverReceivedFinalClear = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);

        using var serverM6 = await RpcPipe.CreateAsync(pipeNameM6);
        var serverM6Task = Task.Run(async () =>
        {
            var hs = await DiscordRpcClient.ReadFrameAsync(serverM6);
            if (hs != null) m6Frames.Add(hs.Value);
            await DiscordRpcClient.WriteFrameAsync(serverM6, DiscordRpcClient.OpcodeFrame, """{"cmd":"DISPATCH","evt":"READY","data":{"v":1}}""");

            // Hold Caller 1 inside ReadFrameAsync while Caller 2 times out on gate.WaitAsync AND fire-and-forget updates queue up!
            var firstSet = await DiscordRpcClient.ReadFrameAsync(serverM6);
            if (firstSet != null) m6Frames.Add(firstSet.Value);
            serverReceivedFirstSet.TrySetResult();
            await holdReply.Task;
            await DiscordRpcClient.WriteFrameAsync(serverM6, DiscordRpcClient.OpcodeFrame, Ack(firstSet!.Value.Json));

            // Next frame MUST be ClearPresence ("activity":null) because superseded SetPresence("Superseded") was dropped!
            var nextFrame = await DiscordRpcClient.ReadFrameAsync(serverM6);
            if (nextFrame != null) m6Frames.Add(nextFrame.Value);
            await DiscordRpcClient.WriteFrameAsync(serverM6, DiscordRpcClient.OpcodeFrame, Ack(nextFrame!.Value.Json));
            serverReceivedFinalClear.TrySetResult();
        });

        var rpcM6 = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(serverM6.Peer!));
        {
            var caller1Task = rpcM6.SetPresenceAsync("Initial Active", "In Mission");
            await serverReceivedFirstSet.Task;

            // Caller 2 times out waiting for gate while Caller 1 holds gate
            using var shortCts = new CancellationTokenSource(TimeSpan.FromMilliseconds(60));
            var caller2TimedOutOk = !await rpcM6.SetPresenceAsync("TimedOutCaller", "ShouldNotReset", ct: shortCts.Token);

            // Queue fire-and-forget SetPresence followed immediately by ClearPresence while gate is STILL held by Caller 1
            rpcM6.SetPresence("Superseded State", "Should Be Dropped");
            rpcM6.ClearPresence();

            // Release Caller 1's reply on the pipe
            holdReply.TrySetResult();
            var caller1Succeeded = await caller1Task;
            await serverReceivedFinalClear.Task.WaitAsync(TimeSpan.FromSeconds(3));
            await serverM6Task;

            check(caller2TimedOutOk && caller1Succeeded && rpcM6.IsConnected &&
                  m6Frames.Count == 3 &&
                  m6Frames[1].Json.Contains("Initial Active", StringComparison.Ordinal) &&
                  m6Frames[2].Json.Contains("\"activity\":null", StringComparison.Ordinal) &&
                  m6Frames.All(f => !f.Json.Contains("Superseded State", StringComparison.Ordinal)),
                  "DiscordRpcClient preserves active connection on gate timeout and drops superseded fire-and-forget updates (M6)");

            // Atomic concurrent Dispose() safety
            Parallel.For(0, 4, _ => rpcM6.Dispose());
            check(!rpcM6.IsConnected, "DiscordRpcClient.Dispose is atomic and idempotent under concurrent calls (M6)");
        }
    }

    // Two real byte-mode pipes keep IPC duplex even on restricted Windows
    // runners where a client cannot open a pipe with write access.
    sealed class RpcPipe(Stream input, Stream output) : Stream
    {
        public Stream? Peer { get; private init; }

        public static async Task<RpcPipe> CreateAsync(string name)
        {
            static NamedPipeServerStream Sender(string id) =>
                new(id, PipeDirection.Out, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous);
            static async Task<Stream> Receiver(string id, NamedPipeServerStream sender)
            {
                var reader = new NamedPipeClientStream(".", id, PipeDirection.In, PipeOptions.Asynchronous);
                await Task.WhenAll(sender.WaitForConnectionAsync(), reader.ConnectAsync(2000)).WaitAsync(TimeSpan.FromSeconds(3));
                return reader;
            }
            var send = Sender(name);
            var reply = Sender(name + "-reply");
            return new RpcPipe(await Receiver(name, send), reply)
                { Peer = new RpcPipe(await Receiver(name + "-reply", reply), send) };
        }

        public override bool CanRead => input.CanRead;
        public override bool CanWrite => output.CanWrite;
        public override bool CanSeek => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        public override void Flush() => output.Flush();
        public override int Read(byte[] b, int off, int len) => input.Read(b, off, len);
        public override void Write(byte[] b, int off, int len) => output.Write(b, off, len);
        public override ValueTask<int> ReadAsync(Memory<byte> b, CancellationToken ct = default) => input.ReadAsync(b, ct);
        public override ValueTask WriteAsync(ReadOnlyMemory<byte> b, CancellationToken ct = default) => output.WriteAsync(b, ct);
        protected override void Dispose(bool disposing)
        {
            if (disposing) { input.Dispose(); output.Dispose(); Peer?.Dispose(); }
            base.Dispose(disposing);
        }
    }

    static void TestSelfInstallHelper(string dir, Action<bool, string> check)
    {
        var fakeProfile = Path.Combine(dir, "User");
        var fakeDownloads = Path.Combine(fakeProfile, "Downloads");
        var fakeLocalApp = Path.Combine(fakeProfile, "AppData", "Local");
        var fakeDesktop = Path.Combine(fakeProfile, "Desktop");
        var fakeStartMenu = Path.Combine(fakeProfile, "StartMenu", "Programs");
        Directory.CreateDirectory(fakeDownloads);

        var downloadedExe = Path.Combine(fakeDownloads, "Clonedivers.exe");
        var payload = Encoding.UTF8.GetBytes("MZ-fake-clonedivers-single-file-binary-payload");
        File.WriteAllBytes(downloadedExe, payload);

        check(SelfInstallHelper.IsRunningFromDownloads(downloadedExe, fakeProfile, fakeLocalApp, isWindowsOverride: true) &&
              !SelfInstallHelper.IsRunningFromDownloads(Path.Combine(fakeLocalApp, "Clonedivers", "Clonedivers.exe"), fakeProfile, fakeLocalApp, isWindowsOverride: true) &&
              !SelfInstallHelper.IsRunningFromDownloads(@"D:\Tools\Clonedivers.exe", fakeProfile, fakeLocalApp, isWindowsOverride: true),
              "SelfInstallHelper.IsRunningFromDownloads accurately detects %USERPROFILE%\\Downloads and excludes installed paths");

        var result = SelfInstallHelper.InstallToLocalAppDataAndCreateShortcuts(
            downloadedExe,
            localAppData: fakeLocalApp,
            desktopDir: fakeDesktop,
            startMenuProgramsDir: fakeStartMenu,
            createShortcuts: true);

        bool exeCopiedExact = File.Exists(result.InstalledExePath) && File.ReadAllBytes(result.InstalledExePath).SequenceEqual(payload);
        bool desktopValidLnk = result.DesktopShortcutPath != null && File.Exists(result.DesktopShortcutPath) &&
                               BinaryPrimitives.ReadInt32LittleEndian(File.ReadAllBytes(result.DesktopShortcutPath).AsSpan(0, 4)) == 0x0000004C;
        bool startMenuValidLnk = result.StartMenuShortcutPath != null && File.Exists(result.StartMenuShortcutPath) &&
                                 BinaryPrimitives.ReadInt32LittleEndian(File.ReadAllBytes(result.StartMenuShortcutPath).AsSpan(0, 4)) == 0x0000004C;

        check(exeCopiedExact && result.ShortcutsCreated && desktopValidLnk && startMenuValidLnk,
              "SelfInstallHelper copies Clonedivers.exe to LocalAppData\\Clonedivers and creates valid Desktop & Start Menu .lnk shortcuts");

        // H2 regression: PowerShell fallback resolves absolute System32\WindowsPowerShell\v1.0\powershell.exe, never redirects unread pipes, and ignores planted Downloads\powershell.exe!
        var plantedMarker = Path.Combine(fakeDownloads, "planted-ran.txt");
        var plantedPs = Path.Combine(fakeDownloads, "powershell.exe");
        File.WriteAllBytes(plantedPs, Encoding.UTF8.GetBytes("not-a-real-pe-binary"));
        var psShortcut = Path.Combine(fakeDesktop, "Clonedivers-PS.lnk");
        var psi = SelfInstallHelper.CreatePowerShellShortcutStartInfo(psShortcut, result.InstalledExePath, Path.GetDirectoryName(result.InstalledExePath)!, "PS fallback test");
        var expectedSysPs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), @"WindowsPowerShell\v1.0\powershell.exe");
        bool psCreated = SelfInstallHelper.TryCreateShortcutViaPowerShell(psShortcut, result.InstalledExePath, Path.GetDirectoryName(result.InstalledExePath)!, "PS fallback test");
        bool missingSysRejected = !SelfInstallHelper.TryCreateShortcutViaPowerShell(
            Path.Combine(fakeDesktop, "ShouldNotExist.lnk"),
            result.InstalledExePath,
            Path.GetDirectoryName(result.InstalledExePath)!,
            "missing sys",
            systemDirOverride: Path.Combine(dir, "nonexistent-system32"));
        check(Path.IsPathFullyQualified(psi.FileName) &&
              string.Equals(psi.FileName, expectedSysPs, StringComparison.OrdinalIgnoreCase) &&
              !psi.RedirectStandardOutput &&
              !psi.RedirectStandardError &&
              psCreated && File.Exists(psShortcut) &&
              !File.Exists(plantedMarker) &&
              missingSysRejected,
              "SelfInstallHelper resolves fully-qualified System32 powershell.exe without unread pipe redirection or Downloads hijacking (H2)");
    }

    static void TestUploadMask(Action<bool, string> check)
    {
        const string version = "2.6.0.1";
        const string summary = "error 203.0.113.7:27015 jane.doe+test@example.com https://example.org/private/CanaryPath";
        var tail = string.Join('\n',
            summary,
            "04:41:01 error [2001:db8::1]:443 ::1 fe80::23%12 2001:db8:0:0:1:2:3:4 ::ffff:192.0.2.5",
            $@"error {Environment.MachineName.ToLowerInvariant()}\local \\CanaryMachine\share 12345678901234567",
            @"error C:\Users\Canary User\Games\log.txt /home/CanaryHome/x /run/media/CanaryMount/Game /media/CanaryDisk/Game",
            @"error C:\Games\media\textures\ok.dds https://example.org/CanaryHook?token=CanaryQuery",
            "error {\"who\":\"name@example.net\",\"url\":\"https://example.org/CanaryUrl\"}",
            "error:2001:db8:1234::5. failed to load //cdn.example.org/CanaryRelative?key=value",
            "error " + new string('x', 205) + " private@example.org");
        var crash = SquadReportClient.SanitizeCrashReport(new("Rex", version, 1, "UnexpectedCrash", summary, LogTail: tail));
        var session = SquadReportClient.SanitizeSessionReport(new("Rex", version, 1, StatusSummary: summary));
        check(session.LauncherVersion == version && crash.LauncherVersion == version &&
              new[] { session.StatusSummary, crash.Summary, crash.LogTail }.All(s => s != null &&
                  s.Contains("<ip>:27015") && s.Contains("<email>") && s.Contains("<url-redacted>") &&
                  !s.Contains("203.0.113") && !s.Contains("example.") && !s.Contains("Canary")),
              "upload-only masks cover session and crash summaries and every log line without changing four-part versions");
        check(crash.LogTail is { } text && text.Split('\n').Length == 8 && text.Split('\n').All(l => l.Length <= 220) &&
              text.Contains("04:41:01") && text.Contains("[<ip>]:443") && text.Contains(@"C:\Games\media\textures\ok.dds") &&
              !text.Contains(Environment.MachineName, StringComparison.OrdinalIgnoreCase) &&
              !new[] { "2001:", "::1", "fe80:", "::ffff", "192.0.2", "12345678901234567", "private@" }.Any(text.Contains),
              "uploaded diagnostics mask IPv6, local and UNC hosts, IDs and profile paths before clipping, preserving timestamps and game media");
        var bounds = SquadReportClient.SanitizeCrashReport(new("Rex", version, 1, "UnexpectedCrash",
            "0.0.0.0 255.255.255.255 256.0.0.1 1.2.3.4.5 09:23:41"));
        check(bounds.Summary == "<ip> <ip> 256.0.0.1 1.2.3.4.5 09:23:41",
            "upload IPv4 matching enforces octet and digit boundaries without eating clocks");
    }

    const string CrashSymbols = "Fatal: std::bad_alloc in stingray::RenderDevice::create_resource";

    static void TestUploadBoundaries(Action<bool, string> check)
    {
        void Expect(string input, string expected, string label)
        {
            var line = $"error {CrashSymbols} {input}";
            var masked = $"error {CrashSymbols} {expected}";
            var report = SquadReportClient.SanitizeCrashReport(new("Shadow::Wolf", "2.6.0.1", 1, "UnexpectedCrash", line, LogTail: line));
            check(report.Summary == masked && report.LogTail == masked && report.Player == "Shadow::Wolf", label);
        }

        Expect("at 203.0.113.7. .198.51.100.2:443, 1.2.3.4.5", "at <ip>. .<ip>:443, 1.2.3.4.5",
            "IPv4 masking preserves sentence punctuation, five-part versions and crash symbols");
        Expect("Foo::deadbeef ::bad_alloc 04:41:01 [::1]:90 error:2001:db8::1", "Foo::deadbeef ::bad_alloc 04:41:01 [<ip>]:90 error:<ip>",
            "IPv6 masking preserves C++ scopes, timestamps and diagnostic prefixes");
        Expect("renderer::d3d::add() 玩家::飛行", "renderer::d3d::add() 玩家::飛行",
            "nested hex-like symbols and Unicode names with scope separators remain readable");
        Expect("[fe80::1a2b:3c4d:5e6f:7890%14]:60 fe80::1%wlan0 fe80::2%eth_0", "[<ip>]:60 <ip> <ip>",
            "numeric and named IPv6 zones are removed with the address");
        Expect("file:///C:/Users/Canary User/AppData/log C://Users/Canary User/Game", "<url-redacted> C://Users/<user>/Game",
            "file URLs and doubled drive separators do not expose multi-word profile names");
        Expect("C:/Games/Helldivers 2/data//9ba626afa44a3aa3.patch_0 // shader //comment //cdn.example.org/private?token=x",
            "C:/Games/Helldivers 2/data//9ba626afa44a3aa3.patch_0 // shader //comment <url-redacted>",
            "local archive names and comments survive while protocol-relative URLs are masked");
        Expect("cannot open //JONES-NAS/Backups/AlexJones/pack.zip or //fileserver:8443/private/Owen.zip?sig=Abc_123 or '/media/O'Connor Family/SteamLibrary/pack.zip'",
            "cannot open <url-redacted> or <url-redacted> or '/media/<user>/SteamLibrary/pack.zip'",
            "single-label network authorities and apostrophe-containing profile mounts are masked");
        var host = Environment.MachineName;
        Expect($"{host.ToLowerInvariant()} {host}I R{host} x-{host}-x <{host}>", $"<host> {host}I R{host} x-{host}-x <{host}>",
            "local hostname matching leaves identifiers, other hosts and redaction tags intact");
        Expect(@"\\CanaryHost\share /run/media/Canary Disk/game jane@example.org 12345678901234567",
            @"<host>\share /run/media/<user>/game <email> <steam-id>", "other upload masks retain native crash symbols");
        Expect("alice@12345678901234567.example " + new string('b', 40) + "@example.org", "<email> <email>",
            "earlier ID and secret masking cannot leave part of an email address in a diagnostic");
        var longLine = $"error {CrashSymbols} x" + new string('\\', 50_000);
        var longReport = SquadReportClient.SanitizeCrashReport(new("Rex", "2.6.0", 1, "UnexpectedCrash", longLine, LogTail: longLine));
        check(longReport.Summary == longLine[..240] && longReport.LogTail == longLine[..220],
            "long separator runs cannot time out profile masking and erase the crash diagnostic");
    }

    static async Task TestUploadBeforeClippingAsync(string root, Action<bool, string> check)
    {
        var session = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")));
        File.WriteAllText(Path.Combine(session.FullName, "result.json"), """{"gameExitCode":1,"status":"failed"}""");
        var prefix = $"error {CrashSymbols} ".PadRight(206, 'x') + " ";
        File.WriteAllText(Path.Combine(session.CreateSubdirectory("game").FullName, "modloader.log"),
            prefix + "alice@" + new string('a', 40) + ".example\n" +
            prefix + "carol@" + new string('z', 40) + ".example\nLobby member 7");
        var triage = CrashTriage.AnalyzeLastSession(root, null, "auto");
        string? tail = null;
        using var http = new HttpClient(new MockHttpHandler(async (req, ct) =>
        {
            if (req.RequestUri!.AbsolutePath == "/crash")
            {
                using var body = JsonDocument.Parse(await req.Content!.ReadAsStringAsync(ct));
                tail = body.RootElement.GetProperty("logTail").GetString();
            }
            return new HttpResponseMessage(HttpStatusCode.OK);
        }));
        await new SquadReportClient(http).ReportSessionCompletedAsync(new("Rex", "2.6.0", 1), triage);
        check(triage.ShouldUploadCrash && tail == prefix + "<email>\n" + prefix + "<email>",
            "triage through serialized crash upload masks an email crossing both clipping limits without losing diagnostic context");
    }

    static void TestCrashTailFallback(string root, Action<bool, string> check)
    {
        var session = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")));
        File.WriteAllText(Path.Combine(session.FullName, "result.json"), """{"gameExitCode":1,"status":"failed"}""");
        var log = Path.Combine(session.CreateSubdirectory("game").FullName, "modloader.log");
        File.WriteAllLines(log, Enumerable.Range(1, 10).Select(i => $"Lobby member {i}"));
        var triage = CrashTriage.AnalyzeLastSession(root, null, "auto");
        var report = SquadReportClient.BuildCrashReportFromSession(new("Rex", "2.6.0", 1), triage);
        check(triage.ShouldUploadCrash && triage.RelevantLogLines.Count == 8 && triage.RelevantLogLines.Last() == "Lobby member 10" &&
              report.LogTail == null && SquadReportClient.SanitizeCrashReport(report with { LogTail = "Lobby member 10" }).LogTail == null,
              "non-diagnostic tail remains available locally but never enters a session or direct crash upload");
        File.AppendAllText(log, "error: lost graphics device\nLobby member 11\n");
        var relevant = CrashTriage.AnalyzeLastSession(root, null, "auto");
        check(SquadReportClient.BuildCrashReportFromSession(new("Rex", "2.6.0", 1), relevant).LogTail == "error: lost graphics device",
              "a real diagnostic still uploads without surrounding lobby chatter");
    }

    static async Task TestSquadReportClientAsync(Action<bool, string> check)
    {
        var requests = new List<(string Path, string Body)>();
        using var http = new HttpClient(new MockHttpHandler((req, _) =>
        {
            var body = req.Content!.ReadAsStringAsync().GetAwaiter().GetResult();
            requests.Add((req.RequestUri!.AbsolutePath, body));
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent("{\"ok\":true}") });
        }));

        var client = new SquadReportClient(http, "https://clonedivers-telemetry.goodecraft.com", TimeSpan.FromSeconds(5));
        var session = new SquadSessionReport(
            Player: "Rex 76561198012345678",
            LauncherVersion: "2.0.3",
            ExitCode: 1,
            HostLabel: "Cody",
            MatchHash: "r7-a9c4",
            Mode: "clonedivers",
            PerfTier: "high",
            Gpu: "RTX 3070",
            RamGb: 16.0,
            DurationSec: 1840.5,
            AvgFps: 74.2,
            Low1Fps: 52.1,
            StatusSummary: "Harmless game-exit bug — your mission saved fine.");

        var harmlessTriage = new CrashTriageResult(CrashKind.HarmlessQuit, 1, CrashTriage.HarmlessQuitMessage, null, false, null, false, []);
        var realCrashTriage = new CrashTriageResult(
            CrashKind.UnexpectedCrash,
            -1073741819,
            "Crash in C:\\Users\\OwenSecret\\HellForge with Bearer mySecretToken123 and seal.json",
            null,
            false,
            null,
            true,
            ["token=supersecret999 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"]);

        var sessionOk = await client.SendSessionAsync(session);
        var harmlessBlocked = await client.SendCrashAsync(SquadReportClient.BuildCrashReportFromSession(session, harmlessTriage), harmlessTriage);
        var realCrashOk = await client.SendCrashAsync(SquadReportClient.BuildCrashReportFromSession(session, realCrashTriage), realCrashTriage);

        check(sessionOk && !harmlessBlocked && realCrashOk &&
              requests.Count == 2 && requests[0].Path == "/session" && requests[1].Path == "/crash" &&
              requests[0].Body.Contains("\"matchHash\":\"r7-a9c4\"", StringComparison.Ordinal) &&
              requests[1].Body.Contains("\"crashClass\":\"UnexpectedCrash\"", StringComparison.Ordinal) &&
              !requests[0].Body.Contains("76561198012345678", StringComparison.Ordinal) &&
              !requests[1].Body.Contains("OwenSecret", StringComparison.Ordinal) &&
              !requests[1].Body.Contains("mySecretToken123", StringComparison.Ordinal) &&
              !requests[1].Body.Contains("supersecret999", StringComparison.Ordinal) &&
              !requests[1].Body.Contains("seal.json", StringComparison.Ordinal) &&
              !requests[1].Body.Contains("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", StringComparison.Ordinal),
              "SquadReportClient posts /session and /crash matching #36 Worker schema, blocks HarmlessQuit uploads, and scrubs Steam IDs, tokens, hex hashes, user paths, and capture filenames");

        // Timeout resilience test (never throws!)
        using var slowHttp = new HttpClient(new MockHttpHandler(async (_, ct) =>
        {
            await Task.Delay(TimeSpan.FromSeconds(10), ct);
            return new HttpResponseMessage(HttpStatusCode.OK);
        }));
        var fastTimeoutClient = new SquadReportClient(slowHttp, "https://clonedivers-telemetry.goodecraft.com", TimeSpan.FromMilliseconds(120));
        var timedOutCleanly = !await fastTimeoutClient.SendSessionAsync(session);
        check(timedOutCleanly, "SquadReportClient enforces bounded timeout and returns false without throwing");

        // Launcher behavior telemetry (/launcher), error classification, privacy scrubbing, opt-out, and UI exception flood guard
        var launcherEvents = new List<string>();
        var eventSignal = new SemaphoreSlim(0);
        using var launcherHttp = new HttpClient(new MockHttpHandler((req, _) =>
        {
            if (req.RequestUri!.AbsolutePath == "/launcher")
            {
                var body = req.Content!.ReadAsStringAsync().GetAwaiter().GetResult();
                lock (launcherEvents) { launcherEvents.Add(body); }
                eventSignal.Release();
            }
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent("{\"ok\":true}") });
        }));
        var launcherClient = new SquadReportClient(launcherHttp, "https://clonedivers-telemetry.goodecraft.com", TimeSpan.FromSeconds(5));
        var launcherOk = await launcherClient.SendLauncherEventAsync(new SquadLauncherEventReport(
            Player: $"Fives {Environment.MachineName} 76561198012345678",
            LauncherVersion: "2.6.1",
            Platform: "Windows",
            Operation: "setup_pack",
            Outcome: "FAILED",
            ErrorClass: "DiskSpace",
            Summary: "Failed writing C:\\Users\\OwenSecret\\HellForge and //JONES-NAS/pack.zip with Bearer secret999 {'token':'CanarySingle','privateKey':'CanaryPriv'} passwd=\"CanaryTrunc",
            Mode: "empire",
            PerfTier: "high",
            MatchHash: "r31-85d9",
            Gpu: $"RTX 4070 {Environment.MachineName} 203.0.113.9",
            RamGb: 32.0,
            DurationSec: 47.5));
        var badOpRejected = !await launcherClient.SendLauncherEventAsync(new SquadLauncherEventReport("Rex", "2.6.1", "windows", "unknown_op", "ok"));
        var badOutcomeRejected = !await launcherClient.SendLauncherEventAsync(new SquadLauncherEventReport("Rex", "2.6.1", "windows", "setup_pack", "exploded"));
        check(launcherOk && badOpRejected && badOutcomeRejected && launcherEvents.Count == 1 &&
              launcherEvents[0].Contains("\"platform\":\"windows\"", StringComparison.Ordinal) &&
              launcherEvents[0].Contains("\"operation\":\"setup_pack\"", StringComparison.Ordinal) &&
              launcherEvents[0].Contains("\"outcome\":\"failed\"", StringComparison.Ordinal) &&
              launcherEvents[0].Contains("\"errorClass\":\"DiskSpace\"", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains("76561198012345678", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains(Environment.MachineName, StringComparison.OrdinalIgnoreCase) &&
              !launcherEvents[0].Contains("203.0.113", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains("OwenSecret", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains("JONES-NAS", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains("secret999", StringComparison.Ordinal) &&
              !launcherEvents[0].Contains("Canary", StringComparison.Ordinal),
              "SquadReportClient posts /launcher with allowlisted operation/outcome and masks machine names, IPs, paths, hosts, and tokens across Player, Gpu, and Summary");

        check(SquadReportClient.ClassifyLauncherError(new HttpRequestException("504")) == "Network" &&
              SquadReportClient.ClassifyLauncherError(new InvalidDataException("SHA-256 verification failed")) == "IntegrityMismatch" &&
              SquadReportClient.ClassifyLauncherError(new IOException("There is not enough space on the disk")) == "DiskSpace" &&
              SquadReportClient.ClassifyLauncherError(new UnauthorizedAccessException("denied")) == "AccessDenied",
              "ClassifyLauncherError maps network, integrity, disk space, and permission failures to stable error classes");

        await eventSignal.WaitAsync(TimeSpan.FromSeconds(3)); // consume initial SendLauncherEventAsync release
        var winPrefs = new HellForgePreferences { PlayerLabel = "Cody", Mode = "empire", ShareSessionReports = true };
        await using var winHost = new WindowsForgeHost(winPrefs, updatedToVersion: "2.6.1")
        {
            SquadReporter = launcherClient,
            ReadSetupDrives = () => []
        };
        // Duplicate consecutive UI exceptions are suppressed and total UI exceptions per session cap at 5
        winHost.ReportUnhandledUiException(new InvalidOperationException("Layout failed at C:\\Users\\CodySecret\\Desktop"));
        winHost.ReportUnhandledUiException(new InvalidOperationException("Layout failed at C:\\Users\\CodySecret\\Desktop"));
        for (int i = 0; i < 8; i++)
            winHost.ReportUnhandledUiException(new InvalidOperationException($"Distinct render error {i}"));
        for (int i = 0; i < 5; i++)
            await eventSignal.WaitAsync(TimeSpan.FromSeconds(5));
        await Task.Delay(80);
        int countAfterBurst;
        bool allScrubbed;
        lock (launcherEvents)
        {
            countAfterBurst = launcherEvents.Count;
            allScrubbed = launcherEvents.All(b => !b.Contains("CodySecret", StringComparison.Ordinal));
        }
        check(countAfterBurst == 6 && allScrubbed,
              "WindowsForgeHost deduplicates consecutive identical UI exceptions, caps ui_exception uploads at 5 per run, and scrubs user paths");

        winPrefs.ShareSessionReports = false;
        winHost.ReportLauncherOp("pack_apply", "failed", "DiskSpace", "Should not upload when disabled");
        await Task.Delay(80);
        lock (launcherEvents)
        {
            check(launcherEvents.Count == 6, "WindowsForgeHost suppresses launcher telemetry when ShareSessionReports is disabled");
        }
    }

    static async Task TestWhatsNewFetcherAsync(Action<bool, string> check)
    {
        foreach (var platform in new[] { "Windows", "Linux" })
        {
            using var reader = new StreamReader(typeof(Milestone1CoreTests).Assembly
                .GetManifestResourceStream($"Clonedivers.Tests.{platform}Notes.md")!);
            var notes = reader.ReadToEnd();
            var highlights = WhatsNewFetcher.ExtractBullets(notes);
            check(highlights.Count == 5 && highlights.SequenceEqual(WhatsNewFetcher.BuildFallback().Bullets) &&
                notes.Split('\n').Take(5).Select(line => line.TrimEnd()).SequenceEqual(highlights.Select(line => "- " + line)),
                $"{platform} release opens with the five complete offline What's New bullets");
        }

        const string sampleReleaseBody = """
            > [!NOTE]
            > Prerelease build status banner that should be stripped.

            ## Highlights
            - **Smart 5-Tier Performance Advisor** — automatically picks the safest texture tier for your GPU VRAM and RAM.
            - **1-Click Verify & Repair** — checks Forge `25480438`, repairs all 14 `r7` gameplay mods, and cleans old backups.
            - **Squad Match Fingerprint (`r7-a9c4`)** — instant co-op compatibility check regardless of local Star Wars skins.
            - **Star Wars Holoterminal UI Audio** — subtle procedural chimes with zero external asset bloat.
            - Full Changelog: https://github.com/owendavidgoode/clonedivers/compare/v2.0.2...v2.0.3
            - Clonedivers.exe: 65947696 bytes — a42e43e7afe520d0ccd23fe25f9ac5d818c00419d9401de51e59553c87866742

            ## Checksums & SHA-256
            | File | Bytes | SHA-256 |
            | --- | --- | --- |
            | Clonedivers.exe | 65,947,696 | `a42e43e7afe520d0ccd23fe25f9ac5d818c00419d9401de51e59553c87866742` |
            """;

        using var okHttp = new HttpClient(new MockHttpHandler((req, _) =>
        {
            var json = JsonSerializer.Serialize(new
            {
                tag_name = "v2.0.3",
                html_url = "https://github.com/owendavidgoode/clonedivers/releases/tag/v2.0.3",
                body = sampleReleaseBody
            });
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(json, Encoding.UTF8, "application/json") });
        }));

        var fetched = await WhatsNewFetcher.FetchAsync("2.0.3", client: okHttp, isLinux: false, bypassCache: true);
        check(!fetched.IsFallback && fetched.Tag == "v2.0.3" &&
              fetched.Bullets.Count == 4 &&
              fetched.Bullets[0].StartsWith("Smart 5-Tier Performance Advisor", StringComparison.Ordinal) &&
              fetched.Bullets.All(b => !b.Contains("a42e43e7", StringComparison.OrdinalIgnoreCase) && !b.Contains('|') && !b.Contains("**", StringComparison.Ordinal)),
              "WhatsNewFetcher extracts 3–5 clean bullets and strips SHA tables, callouts, hashes, and markdown noise");

        using var offlineHttp = new HttpClient(new MockHttpHandler((_, _) => throw new HttpRequestException("Simulated offline")));
        var fallback = await WhatsNewFetcher.FetchAsync("linux-v0.9.3", client: offlineHttp, isLinux: true, bypassCache: true);
        check(fallback.IsFallback && fallback.Tag == "linux-v0.9.3" && fallback.Bullets.Count is >= 3 and <= 5,
              "WhatsNewFetcher returns clean 3–5 bullet offline fallback on network failure");
    }

    static async Task TestUiSoundEffects(string dir, Action<bool, string> check)
    {
        foreach (var kind in Enum.GetValues<UiSoundKind>())
        {
            var wav = UiSoundEffects.GetWavBytes(kind);
            var riff = Encoding.ASCII.GetString(wav, 0, 4);
            var wave = Encoding.ASCII.GetString(wav, 8, 4);
            var fmt = Encoding.ASCII.GetString(wav, 12, 4);
            var dataTag = Encoding.ASCII.GetString(wav, 36, 4);
            var audioFormat = BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(20, 2));
            var channels = BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(22, 2));
            var sampleRate = BinaryPrimitives.ReadInt32LittleEndian(wav.AsSpan(24, 4));
            var bitsPerSample = BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(34, 2));
            var dataBytes = BinaryPrimitives.ReadInt32LittleEndian(wav.AsSpan(40, 4));

            short firstSample = BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(44, 2));
            short lastSample = BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(wav.Length - 2, 2));
            int peak = 0;
            for (int offset = 44; offset + 1 < wav.Length; offset += 2)
                peak = Math.Max(peak, Math.Abs((int)BinaryPrimitives.ReadInt16LittleEndian(wav.AsSpan(offset, 2))));

            check(riff == "RIFF" && wave == "WAVE" && fmt == "fmt " && dataTag == "data" &&
                  audioFormat == 1 && channels == 1 && sampleRate == 44100 && bitsPerSample == 16 &&
                  dataBytes == wav.Length - 44 && firstSample == 0 && lastSample == 0 &&
                  peak is > 1000 and < 20000,
                  $"UiSoundEffects.{kind} synthesizes valid click-free, quiet 44.1 kHz PCM WAV in memory (peak={peak})");
        }

        var played = new List<UiSoundKind>();
        var prevHandler = UiSoundEffects.CustomPlaybackHandler;
        var prevEnabled = UiSoundEffects.Enabled;
        try
        {
            UiSoundEffects.CustomPlaybackHandler = (k, _) => played.Add(k);
            UiSoundEffects.Enabled = false;
            UiSoundEffects.PlayButtonBlip();
            UiSoundEffects.PlayModeSwitch();
            check(played.Count == 0, "UiSoundEffects respects Enabled=false mute flag");

            UiSoundEffects.Enabled = true;
            UiSoundEffects.PlayLaunchConfirm();
            UiSoundEffects.PlayCompletion();
            check(played.SequenceEqual([UiSoundKind.LaunchConfirm, UiSoundKind.Completion]),
                  "UiSoundEffects dispatches requested holoterminal clips when Enabled=true");

            // Exercise the Linux cache and fallback order on any host, without an OS audio process.
            Directory.CreateDirectory(dir);
            const UiSoundKind clip = UiSoundKind.ButtonBlip;
            var expected = UiSoundEffects.GetWavBytes(clip);
            var stale = (byte[])expected.Clone();
            stale[45] ^= 1;
            File.WriteAllBytes(Path.Combine(dir, "buttonblip.wav"), stale);
            var tools = new List<string>();
            bool fresh = false, canceled = false;
            var queued = UiSoundEffects.PlaybackToken;
            await UiSoundEffects.PlayLinuxClipAsync(dir, clip, expected, queued, (tool, path, token) =>
            {
                tools.Add(tool);
                fresh = File.ReadAllBytes(path).SequenceEqual(expected);
                UiSoundEffects.Enabled = false;
                canceled = token.IsCancellationRequested;
                UiSoundEffects.Enabled = true;
                return Task.FromResult(false);
            });
            check(fresh, "same-length stale UI WAV replaced before dispatch");
            check(canceled && tools.SequenceEqual(["paplay"]), "mute cancels the active request and blocks fallback after re-enable");

            tools.Clear();
            Task<bool> SilentPlayer(string tool, string path, CancellationToken token)
            {
                tools.Add(tool);
                return Task.FromResult(tool == "aplay");
            }
            await UiSoundEffects.PlayLinuxClipAsync(dir, clip, expected, queued, SilentPlayer);
            check(tools.Count == 0, "queued UI sound cannot survive a fast mute and unmute");
            tools.Clear();
            var current = UiSoundEffects.PlaybackToken;
            UiSoundEffects.Enabled = true;
            await UiSoundEffects.PlayLinuxClipAsync(dir, clip, expected, current, SilentPlayer);
            check(tools.SequenceEqual(["paplay", "aplay"]), "new sound can fall back after unmute and repeated enable");

            tools.Clear();
            await UiSoundEffects.PlayLinuxClipAsync(dir, clip, expected, current, (tool, _, _) =>
            {
                tools.Add(tool);
                UiSoundEffects.Enabled = false;
                throw new IOException("silent player unavailable");
            });
            check(tools.SequenceEqual(["paplay"]), "muted UI sound does not retry after a player error");
        }
        finally
        {
            UiSoundEffects.CustomPlaybackHandler = prevHandler;
            UiSoundEffects.Enabled = prevEnabled;
        }
    }

    static void TestCredentialBoundaries(Action<bool, string> check)
    {
        void Expect(string input, string sensitive, string? credentials = null)
        {
            string label = input.Replace("\r", "").Replace("\n", "\\n");
            check(SquadReportClient.ScrubSensitiveText(input) == sensitive, $"sensitive text boundaries for {label}");
            check(SquadReportClient.ScrubCredentials(input) == (credentials ?? sensitive), $"credential boundaries for {label}");
        }

        Expect("Negotiate CanaryToken=", "Negotiate [redacted]");
        Expect("Negotiate CanaryToken==", "Negotiate [redacted]");
        Expect("Negotiate\r\n  CanaryToken==", "Negotiate [redacted]");
        Expect("Negotiate CanaryToken= crash: retained", "Negotiate [redacted] crash: retained");
        Expect("Negotiate password= abc:SampleVal", "Negotiate [redacted-credential]");
        Expect("Negotiate AAPIKEY= status=401", "Negotiate [redacted] status=401");
        Expect("Negotiate SampleToken== status=401", "Negotiate [redacted] status=401");
        Expect("Negotiate SampleToken= token=SampleVal", "Negotiate [redacted] [redacted-credential]");
        Expect("Bearer password= YWJjZA==", "Bearer [redacted-credential]");
        Expect("Bearer password= YWI=, status=401", "Bearer [redacted-credential], status=401");
        Expect("Bearer MySecret=", "Bearer [redacted]");
        Expect("Basic CanaryToken==, crash: retained", "Basic [redacted], crash: retained");
        Expect("ApiKey CanarySecret=; error: boom", "ApiKey [redacted]; error: boom");
        Expect("Bearer MyToken=abc", "Bearer [redacted-credential]");
        Expect("Negotiate token=CanaryVal", "Negotiate [redacted-credential]");
        Expect("Bearer password=\"Canary Val\"", "Bearer [redacted-credential]");
        Expect("Negotiate password= \"Canary Secret\"", "Negotiate [redacted-credential]");
        Expect("Bearer \"\n  [123]Canary\"", "Bearer [redacted]");
        Expect("Bearer \"\n  {\\\"k\\\":1}Canary\"", "Bearer [redacted]");
        Expect("Bearer \"\n  {\"k\":1}Canary\"", "Bearer [redacted]");
        Expect("Bearer \"\n  {\"k\":1}Canary", "Bearer [redacted]");
        Expect("message=\"Bearer '\n  [123]Canary'\" error: boom", "message=\"Bearer [redacted]\" error: boom");
        Expect("Negotiate '\r\n  {\"k\":1}Canary' {\"code\":401}", "Negotiate [redacted] {\"code\":401}");
        Expect("Digest username=\"alice\", response=\"\n  [123]Canary\" crash: retained", "Digest [redacted] crash: retained");
        Expect("Authorization: Bearer \"\n  [123]Canary\" crash: retained", "[redacted-credential] crash: retained");

        double MeasurePaddedAuth(int count)
        {
            string input = string.Concat(Enumerable.Repeat("Negotiate authorization== ", count));
            string expected = string.Concat(Enumerable.Repeat("Negotiate [redacted] ", count));
            double best = double.MaxValue;
            for (int i = 0; i < 3; i++)
            {
                var timer = System.Diagnostics.Stopwatch.StartNew();
                string output = SquadReportClient.ScrubCredentials(input);
                timer.Stop();
                if (output != expected) return double.PositiveInfinity;
                best = Math.Min(best, timer.Elapsed.TotalMilliseconds);
            }
            return best;
        }
        double small = MeasurePaddedAuth(1000);
        double large = MeasurePaddedAuth(4000);
        check(double.IsFinite(small) && large < 50 && large <= small * 7 + 2,
            $"padded authorization tokens redact exactly and scale linearly (1000 in {small:F2} ms, 4000 in {large:F2} ms)");
        string siblings = string.Concat(Enumerable.Repeat("msg=\"foo ticket=\" status=401 retry=0 detail=\"offline\" ", 4000));
        var siblingTimer = System.Diagnostics.Stopwatch.StartNew();
        string siblingOutput = SquadReportClient.ScrubCredentials(siblings);
        siblingTimer.Stop();
        check(siblingOutput == siblings && siblingTimer.Elapsed.TotalMilliseconds < 500,
            $"long sibling chains preserve 4000 quoted messages without repeated suffix scans ({siblingTimer.Elapsed.TotalMilliseconds:F2} ms)");

        double MeasurePreservedText(string input)
        {
            double best = double.MaxValue;
            for (int i = 0; i < 3; i++)
            {
                var timer = System.Diagnostics.Stopwatch.StartNew();
                string output = SquadReportClient.ScrubCredentials(input);
                timer.Stop();
                if (output != input) return double.PositiveInfinity;
                best = Math.Min(best, timer.Elapsed.TotalMilliseconds);
            }
            return best;
        }
        double MeasureColonClauses(int count) => MeasurePreservedText(
            "msg=\"foo ticket=\" status=401 detail=\"offline\", " +
            string.Concat(Enumerable.Repeat("crash: disk full, reason=\"timeout\", ", count)) + "code=12");
        double MeasureJsonTails(int count) => MeasurePreservedText(string.Join(",",
            Enumerable.Repeat("\"msg=\\\"foo ticket=\\\" status=401 detail=\\\"offline\\\"\"", count)));
        double firstTail = MeasureJsonTails(1000);
        double lastTail = MeasureJsonTails(4000);
        check(double.IsFinite(firstTail) && lastTail <= firstTail * 7 + 2,
            $"JSON tails scale linearly (1000 in {firstTail:F2} ms, 4000 in {lastTail:F2} ms)");
        double shortChain = MeasureColonClauses(4000);
        double longChain = MeasureColonClauses(16000);
        check(double.IsFinite(shortChain) && longChain <= shortChain * 7 + 2,
            $"colon clauses preserve comma-separated fields and scale linearly (4000 in {shortChain:F2} ms, 16000 in {longChain:F2} ms)");

        foreach (string suffix in new[]
        {
            " and [0] ", ", crash: retry failed [0] again, reason=\"timeout\"; ",
            ", crash: retry failed [0] again  reason=\"timeout\" retry failed; "
        })
        {
            string joinedMessage = "msg=\"foo ticket=\" status=401 detail=\"offline\"" + suffix;
            double shortJoined = MeasurePreservedText(string.Concat(Enumerable.Repeat(joinedMessage, 1000)));
            double longJoined = MeasurePreservedText(string.Concat(Enumerable.Repeat(joinedMessage, 4000)));
            check(double.IsFinite(shortJoined) && longJoined <= shortJoined * 7 + 2,
                $"joined JSON scales linearly across message boundaries for {suffix.Trim()} (1000 in {shortJoined:F2} ms, 4000 in {longJoined:F2} ms)");
        }

        const string url = "https://example.org/cb?";
        const string omitted = url + "[query omitted]";
        const string redacted = "<url-redacted>";
        const string next = "https://example.org/next?";
        Expect(url + "x=1,[1,2]", redacted + ",[1,2]", omitted + ",[1,2]");
        Expect(url + "x=1,{\"ok\":true}", redacted + ",{\"ok\":true}", omitted + ",{\"ok\":true}");
        Expect(url + "ids=first,[A],[B],[ \"Canary", redacted, omitted);
        Expect(url + "ids=first,[A],[B],[\"one\", \"Canary Two", redacted, omitted);
        Expect(url + "filter={ \"name\":\"Canary", redacted, omitted);
        Expect(url + "filter={ \"id\" : 1 , \"name\" : \"Canary", redacted, omitted);
        Expect(url + "filter={\t'name':\t'Canary Two error: boom", redacted + " error: boom", omitted + " error: boom");
        Expect(url + "filter={\"id\":1, error: boom", redacted + ", error: boom", omitted + ", error: boom");
        Expect(url + "ids=[ " + next + "x=1", redacted + " " + redacted, omitted + " " + next + "[query omitted]");
        Expect("msg=\"foo password=\"bar\"\"", "msg=\"foo [redacted-credential]\"");
        Expect("msg=\"token=\" listen= \":443\" and {\"token\":\"Canary\"}",
            "msg=\"token=\" listen= \":443\" and {\"token\":\"[redacted-credential]\"}");
        Expect("msg=\"foo password=\" status=SampleVal\"\"", "msg=\"foo [redacted-credential]\"");
        Expect("msg=\"foo password=\" private YWI=\"\"", "msg=\"foo [redacted-credential]\"");
        Expect("msg=\"error Negotiate password= YWI=\" status=401 \"detail\":\"offline\"",
            "msg=\"error Negotiate [redacted-credential]\" status=401 \"detail\":\"offline\"");
        Expect("msg=\"error Negotiate password= YWI=\" status=401 detail=\"truncated",
            "msg=\"error Negotiate [redacted-credential]\" status=401 detail=\"truncated");
        Expect(url + "filter={id:1, name:SampleVal}&code=Canary", redacted, omitted);
        Expect(url + "filter={ id: 1, name: SampleVal }&code=Canary", redacted, omitted);
        Expect(url + "ids=[one, urn:SampleVal]&code=Canary", redacted, omitted);
        Expect(url + "ids=[private crash: retained " + next + "code=Canary]",
            redacted + " crash: retained " + redacted + "]", omitted + " crash: retained " + next + "[query omitted]]");
        Expect(url + "ids=[private " + next + "code=Canary]",
            redacted + " " + redacted + "]", omitted + " " + next + "[query omitted]]");
        static string JsonField(string name, string value) =>
            "{\"" + name + "\":\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\t", "\\t") + "\"}";
        static string Log(string value) => JsonField("log", value);
        static string Outer(string value) => JsonField("outer", value);
        void ExpectLog(string input, string expected)
        {
            Expect(input, expected.Replace('\t', ' '), expected);
            Expect(Log(input), Log(expected));
            Expect(Outer(Log(input)), Outer(Log(expected)));
        }

        const string copy = "[\\\"msg=\\u0022foo ticket=\\u0022 status=401 detail=\\u0022offline\\u0022\\\"]";
        const string masked = "[\\\"msg=\\u0022foo [redacted-credential]\\\"]";
        // A mismatched closer only invalidates scans that saw its opener.
        check(SquadReportClient.ScrubCredentials(copy + ",[" + copy + "}") == masked + ",[" + copy + "}",
            "JSON tail syntax errors stay local to the enclosing array");

        static (string Input, string Expected) ContainerSeries(string shape, int count)
        {
            static string Repeat(string value, int n) => string.Join(",", Enumerable.Repeat(value, n));
            if (shape == "unclosed")
            {
                string suffix = ",[" + Repeat(copy, count - 1);
                return (copy + suffix, masked + suffix);
            }
            if (shape.StartsWith("deep", StringComparison.Ordinal))
            {
                // A successful pop before the mismatch leaves two messages
                // outside the failing opener. The other tails leave just one.
                var (suffix, preserved) = shape switch
                {
                    "deep mismatch" => (copy + "}", 1),
                    "deep pop mismatch" => (copy + ",[" + copy + "]}", 2),
                    "deep inner colon" => (copy[..^1] + ":1]", 1),
                    _ => (copy, 1)
                };
                string Prefix(string value) => string.Concat(Enumerable.Repeat(value + ",[", count - preserved));
                return (Prefix(copy) + suffix, Prefix(masked) + suffix);
            }
            string input = shape == "nested" ? Repeat("[" + copy + "," + copy + "]", count / 2) : Repeat(copy, count);
            return (input, input);
        }

        // Interleave sizes and shapes so each gets timed after JIT warmup.
        string[] shapes = { "flat", "nested", "unclosed", "deep", "deep mismatch", "deep pop mismatch", "deep inner colon" };
        var times = new Dictionary<(string Shape, int Count), double>();
        for (int round = 0; round < 4; round++)
        foreach (string shape in shapes)
        foreach (int count in new[] { 1000, 2000, 4000, 8000 })
        {
            var (input, expected) = ContainerSeries(shape, count);
            var timer = System.Diagnostics.Stopwatch.StartNew();
            string output = SquadReportClient.ScrubCredentials(input);
            timer.Stop();
            var key = (shape, count);
            double best = times.GetValueOrDefault(key, double.MaxValue);
            times[key] = output == expected ? Math.Min(best, timer.Elapsed.TotalMilliseconds) : double.NaN;
        }
        foreach (string shape in shapes)
        {
            double t1 = times[(shape, 1000)], t2 = times[(shape, 2000)];
            double t4 = times[(shape, 4000)], t8 = times[(shape, 8000)];
            check(t4 < 15 && t4 <= t1 * 7 + 2 && t8 <= t2 * 7 + 2,
                $"JSON container benchmark {shape} scales linearly (1000/2000/4000/8000 in {t1:F2}/{t2:F2}/{t4:F2}/{t8:F2} ms)");
        }

        // Partial records reach the JSON tail scanner before any escape decoding.
        const string logPrefix = "{\"log\":\"msg=\\\"foo ticket=\\\" status=401 detail=\\\"offline\\\"\",\"dir\":\"";
        foreach (string path in new[] { @"C:\\temp\\", @"C:\\\\temp\\\\", "literal" + new string('\\', 3) + "\"end" })
        {
            string fragment = logPrefix + path + "\"";
            ExpectLog(fragment, fragment);
            ExpectLog(fragment + "}", fragment + "}");
        }
        foreach (var (outerQuote, wrapper) in new[] { ("\"", "\\\""), ("\"", "\\u0022"), ("\\\"", "\\u0022") })
        {
            string start = "{\"log\":\"msg=".Replace("\"", outerQuote) + wrapper + "foo ";
            string dir = "\",\"dir\":\"".Replace("\"", outerQuote);
            string message = start + "ticket=" + wrapper + " status=401 detail=" + wrapper;
            string literalEscape = message + "offline" + wrapper + dir + @"\\u0022" + outerQuote;
            ExpectLog(literalEscape, literalEscape);
            string suffix = dir + " failed" + wrapper + " status=401" + outerQuote;
            ExpectLog(message + " SampleVal" + wrapper + suffix, start + "[redacted-credential]" + suffix);
        }

        foreach (var (tail, secret) in new[]
        {
            ("", false),
            (", crash: disk full, code=12, retry failed", false),
            (". Clients' sockets closed", false),
            (", crash: disk full, code=12, retry failed\" status=401", true),
            (". failed\" status=401", true)
        })
        {
            string message = "msg=\"foo ticket=\" status=401 detail=\"" + (secret ? " SampleVal" : "offline") + "\"" + tail;
            string json = Log(message);
            string nested = Outer(json.Replace("\\\"", "\\u0022"));
            // Partial records exercise the escaped wrappers before JSON decoding.
            static string Fragment(string value) => "\\\"log\\\": \\\"" + value.Replace("\"", "\\u0022") + "\\\"";
            string safe = secret ? "msg=\"foo [redacted-credential]" + tail : message;
            Expect(json, Log(safe));
            Expect(nested, Outer(Log(safe)));
            Expect(json[..^1], Log(safe)[..^1]);
            Expect(Fragment(message), Fragment(safe));
        }
        foreach (string q in new[] { "\"", "'", "\\\"", "\\u0022" })
        {
            Expect($"msg={q}foo password={q} status=Canary YWI={q}{q}", $"msg={q}foo [redacted-credential]{q}");
            Expect($"msg={q}foo password={q} status=SampleVal,YWI={q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            Expect($"msg={q}foo password={q} status=SampleVal YWI={q}{q}", $"msg={q}foo [redacted-credential]{q}");
            Expect($"msg={q}error Negotiate password={q} status=SampleVal,YWI={q}{q} status=401",
                $"msg={q}error Negotiate [redacted-credential]{q} status=401");
            foreach (string suffix in new[] { ", failed", "; failed", ". Fault", "!" })
                Expect($"msg={q}foo ticket={q} status=SampleVal,YWI={q}{suffix}{q} status=401",
                    $"msg={q}foo [redacted-credential]{suffix}{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401,YWI={q}{q} status=401",
                $"msg={q}foo [redacted-credential]{q} status=401");
            foreach (string padded in new[] { "abcdabc= ", "abcdabc=\t", "Z/8=", "Y+I=", "YWI= ", "Zg==", "Zg== ", "Z/8= \t", "Y+I= " })
            {
                Expect($"msg={q}foo ticket={q} status=401 {padded}{q} failed{q} status=401",
                    $"msg={q}foo [redacted-credential] failed{q} status=401");
                Expect($"msg={q}Negotiate ticket={q} status=401 {padded}{q} failed{q} status=401",
                    $"msg={q}Negotiate [redacted-credential] failed{q} status=401");
                foreach (string tail in new[] { ", failed", ". failed", ", crash: write error, failed" })
                    Expect($"msg={q}foo ticket={q} status=401 detail={q} {padded}{q}{tail}{q} status=401",
                        $"msg={q}foo [redacted-credential]{tail}{q} status=401");
            }
            Expect($"msg={q}Negotiate ticket={q} abcdabc= {q} failed{q} status=401",
                $"msg={q}Negotiate [redacted-credential] failed{q} status=401");
            Expect($"ticket={q} Z/8= {q} password= {q} Canary{q}", "[redacted-credential] [redacted-credential]");
            Expect($"ticket={q} YWI={q} api_key={q} Canary{q}", "[redacted-credential] [redacted-credential]");
            Expect($"msg={q}foo ticket={q} status=401 detail={q} Z/token={q}, failed{q} status=401",
                $"msg={q}foo [redacted-credential], failed{q} status=401");
            string ticketMessage = $"msg={q}foo ticket={q} status=401 detail={q}offline{q}";
            string hidden = $"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}";
            string scrubbed = $"msg={q}foo [redacted-credential]";
            const string retry = ", crash: disk full, code=12, retry failed";
            const string resumed = ", crash: retry failed [0] again";
            foreach (string firstField in new[]
            {
                "reason=\"timeout\"", "code=12", "\"reason\"=\"timeout\"", $"reason={q}timeout{q}",
                $"{q}reason{q}={q}timeout{q}", "reason=\",true,\"", "\",true,\""
            })
            {
                string clauseStart = ", crash: " + firstField;
                foreach (string suffix in new[] { "", " retry failed" })
                {
                    string message = ticketMessage + clauseStart + suffix;
                    ExpectLog(message, message);
                }
                foreach (string ending in new[] { " retry failed", " failed" })
                {
                    string tail = $"{clauseStart}{ending}{q} status=401";
                    ExpectLog(hidden + tail, scrubbed + tail);
                }
            }
            foreach (string prefix in new[] { "reason=", "", "retry failed", "retry failed " })
            {
                string tail = $", crash: {prefix}\",true,\" failed{q} status=401\"";
                ExpectLog(hidden + tail, scrubbed + tail);
            }
            foreach (string reason in new[]
            {
                "\"timeout\"", "\"\"", "\"}\"", "\",\"", "\"]\"", "\":\"", "\"timeout\" ",
                "\",[1]\"", "\",true,\"", "\"}, failed\""
            })
            {
                string tail = $"{resumed}, reason={reason}{q} status=401";
                ExpectLog(hidden + tail, scrubbed + tail);
            }
            foreach (string diagnosticClause in new[]
            {
                resumed + " reason=\"timeout\"", ", crash: disk full reason=\"timeout\"",
                $"{resumed}  reason={q}timeout{q} retry failed", $"{resumed}\t reason={q}timeout{q}",
                $"{resumed} code=12 retry failed reason={q}timeout{q} still offline",
                $"{resumed} reason={q}timeout{q} retry failed", resumed + " code=12 retry failed",
                resumed + " \"reason\"=\"timeout\" retry failed", resumed + " reason=\"timeout\" retry failed",
                ", crash: disk full reason=\"timeout\" retry failed"
            })
            {
                ExpectLog(ticketMessage + diagnosticClause, ticketMessage + diagnosticClause);
                string tail = $"{diagnosticClause} failed{q} status=401";
                ExpectLog(hidden + tail, scrubbed + tail);
            }
            if (q.Length > 1)
            {
                string outer = q.Length == 6 ? "\\\"" : "\"";
                string nestedTail = $"{outer}log{outer}:{outer}{ticketMessage}{outer},{outer}next{outer}:[false,null,12],{outer}ok{outer}:true}}";
                ExpectLog(nestedTail, nestedTail);
                string lateClose = $", crash: retry failed{outer},true,[0],{outer} failed{q} status=401{outer}";
                ExpectLog(hidden + lateClose, scrubbed + lateClose);
                foreach (string literal in new[] { "true", "false", "null", "-1.25e+3", "0" })
                {
                    string fragment = $"{outer}log{outer}: {outer}{ticketMessage}{outer},{literal},{outer}two {q}pairs{q}{outer}]";
                    ExpectLog(fragment, fragment);
                    foreach (string endQuote in new[] { "", outer })
                    {
                        string tail = $", crash: retry failed{outer},{literal},{outer} failed{q} status=401{endQuote}";
                        ExpectLog(hidden + tail, scrubbed + tail);
                    }
                }
                foreach (string invalid in new[] { ",true,,false", ",true,]", ",true,processed", ",true,01", ",true,1.", ",true,NaN" })
                {
                    string tail = ", crash: retry failed" + outer + invalid;
                    ExpectLog(hidden + tail, scrubbed + tail);
                }
                foreach (string close in new[] { "}", " ] }", $", {outer}next{outer}: 1", ", 42]", ", true]" })
                {
                    string fragment = $"{outer}log{outer}: {outer}{ticketMessage}{outer}{close}";
                    ExpectLog(fragment, fragment);
                }
                if (q.Length == 6)
                {
                    string nestedClose = $"{outer}log{outer}: {outer}{ticketMessage}{outer}}}\"}}";
                    ExpectLog(nestedClose, nestedClose);
                }
                foreach (string reason in new[] { "timeout", "", "}", ",", ", failed" })
                {
                    string tail = $"{resumed} reason={outer}{reason}{outer}{q} status=401";
                    ExpectLog(hidden + tail, scrubbed + tail);
                }
                string stray = $"{resumed} failed{outer}, failed{q} status=401";
                ExpectLog(hidden + stray, scrubbed + stray);
            }
            foreach (string note in new[]
            {
                "[0] again", "{\"k\":1} again", "[0] and [1]", "[0] and {\"k\":1}",
                "[0] again, code=12, retry failed", "[0] again {\"k\":1} later"
            })
            {
                string prose = ", crash: retry failed " + note;
                string withReason = $"{prose}, reason={q}timeout{q}";
                ExpectLog(ticketMessage + withReason, ticketMessage + withReason);
                foreach (string ending in new[] { prose, withReason + " failed" })
                {
                    string tail = $"{ending}{q} status=401";
                    ExpectLog(hidden + tail, scrubbed + tail);
                }
            }
            foreach (string suffix in new[]
            {
                " and [1,2]", " and  [1,2]", " and {\"a\":1}", " and [1,{\"a\":[0]}]",
                " and [1,2] and [3,4]", ", crash: retry failed [0] again, reason=\"timeout\" failed",
                ", crash: disk full reason=\"timeout\"", resumed + " reason=\"timeout\", failed",
                " and [1] and [2]", retry + " [0]", retry + " [0], failed", retry + " [0] again",
                " and  [1,2]. failed", " and [1,2] reason=\"timeout\", failed", " and [1,2",
                " and [0] and {\"a\":1}, failed", retry + " [0] requests"
            })
            {
                string tail = $"{suffix}{q} status=401";
                ExpectLog(hidden + tail, scrubbed + tail);
            }
            foreach (string suffix in new[]
            {
                " and  [1,2]", " and [1] and [2]", retry + " [0]", retry + " [0] again",
                ", crash: retry failed [0] again, reason=\"timeout\"",
                $", crash: retry failed [0] reason={q}timeout{q}",
                $", crash: retry failed [0] again; reason={q}timeout{q}",
                ". Clients' sockets [offline]", ". Clients' sockets[0] closed", ", crash: Clients' sockets [offline]",
                retry + " [0] Clients' sockets closed"
            })
            {
                string preserved = ticketMessage + suffix;
                ExpectLog(preserved, preserved);
            }
            const string tokenObject = "{\"token\":\"SampleVal\"}";
            const string safeObject = "{\"token\":\"[redacted-credential]\"}";
            foreach (string suffix in new[] { "", " status=401", $" reason={q}timeout{q}", ". Done.", ", crash: disk full" })
                ExpectLog(ticketMessage + " and  " + tokenObject + suffix, ticketMessage + " and  " + safeObject + suffix);
            ExpectLog(ticketMessage + retry + " " + tokenObject + " again", ticketMessage + retry + " " + safeObject + " again");
            ExpectLog(tokenObject + $" msg={q}unclosed", safeObject + $" msg={q}unclosed");
            ExpectLog($"msg={q}ok{q} {tokenObject} msg2={q}unclosed", $"msg={q}ok{q} {safeObject} msg2={q}unclosed");
            ExpectLog(hidden + $" and {tokenObject}{q} status=401", $"{scrubbed} and {safeObject}{q} status=401");
            foreach (string note in new[] { "(offline)", "[offline]", "{offline}", "([offline] {retry})" })
            {
                string withNote = ticketMessage + retry + " " + note + " again";
                ExpectLog(withNote, withNote);
                string tail = $"{retry} {note}{q} status=401";
                ExpectLog(hidden + tail, scrubbed + tail);
            }
            foreach (string close in new[] { ")", "]", "}", "])}" })
            {
                foreach (string ending in new[] { close, retry + close, retry + close + " failed" })
                {
                    string tail = $"{ending}{q} status=401";
                    ExpectLog(hidden + tail, scrubbed + tail);
                }
            }
            foreach (string suffix in new[]
            {
                "status= 401", "status = 401", "status: 401", "status : 401", "status[0]= 401", "status[0] = 401", "status[0][1] = 401",
                "'status'= 401", "and  {\"k\":1}", "and   [1,2]", "and\t {\"k\":1}"
            })
            {
                string tail = $". requests{q} {suffix}";
                ExpectLog(hidden + tail, scrubbed + tail);
                string clauseTail = $"{retry} requests{q} {suffix}";
                ExpectLog(hidden + clauseTail, scrubbed + clauseTail);
            }
            string joined = ticketMessage + " and  {\"k\":1}";
            ExpectLog(joined, joined);
            string unfinished = $"{retry} (failed{q} status=401";
            ExpectLog(hidden + unfinished, scrubbed + unfinished);
            string wrapped = "(" + ticketMessage + ") status=401";
            ExpectLog(wrapped, wrapped);
            if (q.Length > 1)
            {
                string outer = q.Length == 6 ? "\\\"" : "\"";
                string tail = $", crash: retry failed{outer} status=401";
                Expect(ticketMessage + $", msg={outer}foo ticket={outer} status=401 detail={outer} SampleVal{outer}" + tail,
                    ticketMessage + $", msg={outer}foo [redacted-credential]" + tail);
            }
            string clause = ticketMessage + ", crash: disk full, ";
            // The same code field is seen first inside the crash clause, then
            // outside it when the second message is scrubbed independently.
            Expect(clause + hidden + ", code=12, retry failed", clause + scrubbed + ", code=12, retry failed");
            Expect(hidden + ", crash: disk full; code=12, retry failed", scrubbed + ", crash: disk full; code=12, retry failed");
            Expect(hidden + $". requests{q} and {{\"code\":401}}", scrubbed + $". requests{q} and {{\"code\":401}}");
            Expect(hidden + $". requests{q} and [1,2]", scrubbed + $". requests{q} and [1,2]");
            if (q != "'")
                Expect(ticketMessage + ", msg='foo ticket=' status=401 detail=' SampleVal', crash: requests' status=401",
                    ticketMessage + ", msg='foo [redacted-credential], crash: requests' status=401");
            foreach (string tail in new[]
            {
                ", crash: disk full, code=12, retry failed",
                $", crash: disk full, reason={q}timeout{q}, retry failed",
                $", crash: disk full, code=12, retry failed, reason={q}timeout{q}, no response",
                ", crash: disk full, 'reason'='timeout', Clients' sockets closed",
                ", crash: disk full, code=12 , retry failed, retry=0, Clients' sockets closed",
                ", crash: disk full, code=12; retry=0, error: timeout, code=15, still offline",
                ". Clients' sockets closed", "! Users' profiles unavailable", "? Process' exit delayed",
                ". USERS' sessions expired", ", crash: Clients' sockets closed", ", crash: process' exit delayed",
                ", crash: disk full, code=12, Users' profiles missing; error: no connection"
            })
            {
                string message = ticketMessage + tail;
                Expect(message, message);
            }
            foreach (string tail in new[]
            {
                ", crash: disk full, code=12, retry failed",
                $", crash: disk full, reason={q}timeout{q}, retry failed",
                ", crash: disk full, code=12, Clients' sockets failed",
                ", crash: disk full, reason=\"timeout\", requests",
                ". failed", ". requests", ". Clients' sockets failed", ", crash: requests"
            })
            {
                string message = $"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{tail}{q}";
                string safe = $"msg={q}foo [redacted-credential]{tail}{q}";
                Expect(message + " status=401", safe + " status=401");
                Expect(message, safe);
            }
            string spacedField = $"msg={q}foo ticket={q} status=401 message= {q}offline{q}";
            Expect(spacedField, spacedField);
            foreach (string tail in new[] { ". Couldn't connect", "! Server's socket closed", "? Retry didn't work",
                ", crash: write error, disk full", ", crash: disk full, code=12", $", crash: disk full, reason={q}timeout{q}",
                $", error: Couldn't connect, {q}reason{q}: {q}timeout{q}", $", crash: write error, disk full, retry=0, reason={q}timeout{q}" })
            {
                string message = $"msg={q}foo ticket={q} status=401 detail={q}offline{q}" + tail;
                Expect(message, message);
            }
            foreach (string tail in new[] { ". Couldn't connect", ". Server's socket closed", ", crash: write error, failed" })
                Expect($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{tail}{q} status=401",
                    $"msg={q}foo [redacted-credential]{tail}{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}. failed{q}.",
                $"msg={q}foo [redacted-credential]. failed{q}.");
            foreach (string padded in new[] { "abc=", "abcdabc=", "abcdefghijk=", "abcdefghijklmno=", "Message=" })
            {
                Expect($"msg={q}foo ticket={q} status=401 {padded}{q} failed{q} status=401",
                    $"msg={q}foo [redacted-credential] failed{q} status=401");
                foreach (string prefix in new[] { "", "status=401 ", "status=401 retry=0 " })
                    Expect($"msg={q}Negotiate ticket={q} {prefix}{padded}{q} failed{q} status=401",
                        $"msg={q}Negotiate [redacted-credential] failed{q} status=401");
            }
            foreach (string suffix in new[] { ". failed", "! failed", "? failed", ", failed", "; failed", ": failed", " failed", ", crash: failed", "; error: connection failed" })
            {
                foreach (string secret in new[] { "SampleVal", "YWI=", "abcdabc=" })
                    Expect($"msg={q}foo ticket={q} status=401 detail={q} {secret}{q}{suffix}{q} status=401",
                        $"msg={q}foo [redacted-credential]{suffix}{q} status=401");
                Expect($"msg={q}foo ticket={q} status=401 retry=0 {q}detail{q}: {q} YWI={q}{suffix}{q} status=401",
                    $"msg={q}foo [redacted-credential]{suffix}{q} status=401");
            }
            foreach (string fields in new[] { "status=401", "status=401 retry=0" })
            {
                foreach (string tail in new[] { ", crash: disk full", "; error: connection reset", ", crash: disk full; retry=1",
                    ". All retries exhausted.", "! Try again", "? No response", $". status=401 detail={q}ok{q}",
                    $"! retry=0 reason={q}offline{q}? All retries exhausted." })
                {
                    string message = $"msg={q}foo ticket={q} {fields} detail={q}offline{q}" + tail;
                    Expect(message, message);
                }
            }
            Expect($"ticket={q} YWI={q} password={q} Canary{q}", "[redacted-credential] [redacted-credential]");
            Expect($"ticket={q} YWI={q} detail={q}offline{q}", $"[redacted-credential] detail={q}offline{q}");
            Expect($"msg={q}foo ticket={q} status=401 message={q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            Expect($"msg={q}Negotiate ticket={q} url={q}! failed{q} status=401",
                $"msg={q}Negotiate [redacted-credential]! failed{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401 detail={q} YWI={q}. retry=0 failed{q} status=401",
                $"msg={q}foo [redacted-credential]. retry=0 failed{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401 detail={q}offline{q}. All done.\r\nfailed{q}",
                $"msg={q}foo ticket={q} status=401 detail={q}offline{q}. All done. failed{q}",
                $"msg={q}foo ticket={q} status=401 detail={q}offline{q}. All done.\r\nfailed{q}");
            foreach (string prefix in new[] { "", "status=401 ", "status=401, ", "status=401,\t" })
            {
                foreach (string token in new[] { "YWI=", "dG9rZW4=", "abc1234=" })
                    Expect($"msg={q}foo ticket={q} {prefix}{token}{q} failed{q} status=401",
                        $"msg={q}foo [redacted-credential] failed{q} status=401");
                Expect($"msg={q}error Negotiate ticket={q} {prefix}YWI={q}, failed{q} status=401",
                    $"msg={q}error Negotiate [redacted-credential], failed{q} status=401");
            }
            foreach (string suffix in new[] { ", failed", "; failed", ": failed", ") failed", " retry=0, failed", ", retry=0; code=3 failed" })
                Expect($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{suffix}{q} status=401",
                    $"msg={q}foo [redacted-credential]{suffix}{q} status=401");
            foreach (string prefix in new[] { "status=401, YWI=", "status=401 YWI=", "YWI=", "status=401 detail=" })
                Expect($"msg={q}foo ticket={q} {prefix}{q}, failed{q} status=401",
                    $"msg={q}foo [redacted-credential], failed{q} status=401");
            foreach (string fields in new[] { "status=401 retry=0 ", "status=401, retry=0, ", "status=offline;retry=0; attempt=2 ", "status=401 retry=0 attempt=2 " })
            {
                string message = $"msg={q}foo ticket={q} {fields}detail={q}offline{q}";
                Expect(message, message);
                string chain = message + $", retry=0; {q}reason{q}={q}no network{q} code=401";
                Expect(chain, chain);
            }
            foreach (string name in new[] { "msg", "err", "url", "uri", "env", "app", "pid", "tid", "uid", "tag", "log", "src", "dst", "cmd",
                "message", "details", "context", "service", "summary", "version", "request", "outcome", "handler", "backend",
                "process", "channel", "command", "warning", "problem", "failure" })
            {
                string message = $"msg={q}foo ticket={q} status=401 {name}={q}offline{q}";
                Expect(message, message);
            }
            Expect($"msg={q}foo ticket={q} status=401 retry=SampleVal detail={q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401 password=123 detail={q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401, url={q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            Expect($"msg={q}error Negotiate token={q} url={q}offline{q}",
                $"msg={q}error Negotiate [redacted]{q} url={q}offline{q}");
            Expect($"msg={q}foo ticket={q} status=401 detail={q}offline{q}; retry=0\r\nfailed{q}",
                $"msg={q}foo ticket={q} status=401 detail={q}offline{q}; retry=0 failed{q}",
                $"msg={q}foo ticket={q} status=401 detail={q}offline{q}; retry=0\r\nfailed{q}");
            Expect($"msg={q}foo ticket={q} status=SampleVal {q}{q} status=401",
                $"msg={q}foo [redacted-credential]{q} status=401");
            Expect($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q} failed{q} status=401",
                $"msg={q}foo [redacted-credential] failed{q} status=401");
            foreach (string tail in new[] { "", ".", "!", "?", " retry=0", ",code=401" })
            {
                string fields = $"{q} status=401 detail={q} offline{q}" + tail;
                Expect($"msg={q}foo ticket=" + fields, $"msg={q}foo ticket=" + fields);
                Expect($"msg={q}error Negotiate token=" + fields, $"msg={q}error Negotiate [redacted]" + fields);
            }
            foreach (string sep in new[] { "=", ": " })
            {
                string fields = $"{q} status=401 {q}detail{q}{sep}{q}offline{q} retry=0";
                Expect($"msg={q}error Negotiate password= YWI=" + fields, $"msg={q}error Negotiate [redacted-credential]" + fields);
                Expect($"msg={q}foo ticket=" + fields, $"msg={q}foo ticket=" + fields);
                Expect($"msg={q}foo ticket={q} status=401 {q}detail{q}{sep}{q} SampleVal{q} failed{q}",
                    $"msg={q}foo [redacted-credential] failed{q}");
            }
            string emptyDetail = $"{q} status=401 detail={q}{q}";
            Expect($"msg={q}foo password=" + emptyDetail, $"msg={q}foo password=" + emptyDetail);
            Expect($"msg={q}token={q} password={q} Canary{q}", $"msg={q}token={q} [redacted-credential]");
            Expect($"msg={q}error Negotiate token={q} status=offline detail={q}{q}",
                $"msg={q}error Negotiate [redacted]{q} status=offline detail={q}{q}");
            foreach (string scheme in new[] { "Negotiate", "Bearer", "Basic", "ApiKey" })
            {
                Expect($"msg={q}error {scheme} token=" + emptyDetail, $"msg={q}error {scheme} [redacted]" + emptyDetail);
                Expect($"msg={q}error {scheme} token==" + emptyDetail, $"msg={q}error {scheme} [redacted]" + emptyDetail);
            }
            string inner = q == "'" ? "\"" : "'";
            foreach (string quote in new[] { inner, q })
            {
                string query = $"ids=[{quote}see https://b/p YWI={quote}]";
                Expect($"msg={q}GET https://a/?" + query + $"{q} status=401",
                    $"msg={q}GET {redacted}{q} status=401", $"msg={q}GET https://a/?[query omitted]{q} status=401");
                Expect($"msg={q}GET https://a/?" + query + $"{q}.",
                    $"msg={q}GET {redacted}{q}.", $"msg={q}GET https://a/?[query omitted]{q}.");
            }
            Expect($"msg={q}password={q} status=Canary YWI={q}{q}", $"msg={q}[redacted-credential]{q}");
            Expect($"msg={q}error Negotiate password= YWI={q} status=401,detail={q}{q}",
                $"msg={q}error Negotiate [redacted-credential]{q} status=401,detail={q}{q}");
            Expect($"msg={q}foo token:{q} code: Canary YWI={q}{q} status=401", $"msg={q}foo [redacted-credential]{q} status=401");
            foreach (string separator in new[] { ",", ";", " ", ", ", "; " })
            {
                string tail = $"{q} status=401{separator}detail={q}offline{q}";
                Expect($"msg={q}error Negotiate password= YWI=" + tail, $"msg={q}error Negotiate [redacted-credential]" + tail);
                Expect($"msg={q}error Negotiate token=" + tail, $"msg={q}error Negotiate [redacted]" + tail);
            }
            Expect(url + $"ids=[{q}see https://b/p YWI={q}]&code=Canary", redacted, omitted);
            Expect(url + $"filter={{{q}ids{q}:[{q}see https://b/p YWI={q}, {q}other{q}]}}&code=Canary", redacted, omitted);
            Expect(url + $"ids=[{q}see https://b/p?x=1 YWI={q}]&code=Canary", redacted, omitted);
            Expect(url + $"ids=[{q}see https://b/p?x={q}]&code=Canary", redacted, omitted);
            Expect(url + $"ids=[{q}private crash: retained https://b/?ids=[{q}]{q}]&code=Canary",
                redacted + " crash: retained " + redacted, omitted + " crash: retained https://b/?[query omitted]");
            Expect(url + $"ids=[{q}private crash: retained https://b/?ids=[{q}]text{q}]&code=Canary",
                redacted + " crash: retained " + redacted, omitted + " crash: retained https://b/?[query omitted]");
            Expect(url + $"ids=[{q}private crash: retained https://b/?ids=[{q},two{q}]&code=Canary",
                redacted + " crash: retained " + redacted, omitted + " crash: retained https://b/?[query omitted]");
            foreach (string sibling in new[] { "status=401", "code: 401", "status=401 retry=0" })
            {
                string tail = $"{q} {sibling} detail={q}offline{q}";
                Expect($"msg={q}error Negotiate password= YWI=" + tail, $"msg={q}error Negotiate [redacted-credential]" + tail);
            }
            Expect(url + $"tok={q}YWI={q}", redacted, omitted);
            Expect(url + $"tok={q}SampleVal crash: still private={q}", redacted, omitted);
            string diagnostic = $" crash: retained msg={q}{q}";
            Expect(url + $"name={q}SampleVal msg={q}{q}", redacted + $" msg={q}{q}", omitted + $" msg={q}{q}");
            Expect(url + $"name={q}SampleVal" + diagnostic, redacted + diagnostic, omitted + diagnostic);
            Expect(url + $"ids=[{q}SampleVal" + diagnostic + " status=401",
                redacted + diagnostic + " status=401", omitted + diagnostic + " status=401");
            Expect(url + $"ids=[{q}private crash: retained " + next + $"ids=[{q}]{q}]&code=Canary",
                redacted + " crash: retained " + redacted, omitted + " crash: retained " + next + "[query omitted]");
            Expect(url + $"filter={{{q}ids{q}:[{q}private crash: retained " + next + $"ids=[{q}]}}{q}]&code=Canary",
                redacted + " crash: retained " + redacted, omitted + " crash: retained " + next + "[query omitted]");
            Expect($"msg={q}Negotiate password= YWI={q}", $"msg={q}Negotiate [redacted-credential]{q}");
            Expect($"msg={q}error Negotiate password= YWI={q}.", $"msg={q}error Negotiate [redacted-credential]{q}.");
            Expect($"msg={q}error Negotiate password= YWI={q} status={q}offline{q}",
                $"msg={q}error Negotiate [redacted-credential]{q} status={q}offline{q}");
            Expect($"msg={q}Negotiate password= YQ=={q} status=401", $"msg={q}Negotiate [redacted-credential]{q} status=401");
            Expect($"Negotiate SampleToken= status={q}offline{q}", $"Negotiate [redacted] status={q}offline{q}");
            Expect($"Negotiate {q}\n  [123]{{{q}k{q}:{q}see https://example.org/path={q}}}SampleVal{q}", "Negotiate [redacted]");
            Expect(url + $"name={q}SampleVal crash: still private{q}.", redacted + ".", omitted + ".");
            Expect(url + $"ids=[ {q}SampleVal crash: retained " + next + $"ids=[{q}two{q}].",
                redacted + " crash: retained " + redacted + ".", omitted + " crash: retained " + next + "[query omitted].");
            Expect(url + $"ids=[ {q}SampleVal crash: retained msg={q}ok{q}",
                redacted + $" crash: retained msg={q}ok{q}", omitted + $" crash: retained msg={q}ok{q}");
            Expect($"Bearer {q}\n  [123]{{{q}k{q}:1}}SampleVal{q}", "Bearer [redacted]");
            Expect($"Negotiate {q}\r\n  [{{{q}k{q}:[{q}private{q}]}}] [123]SampleVal{q} crash: retained",
                "Negotiate [redacted] crash: retained");
            Expect(url + $"ids=first,[ {q}SampleVal", redacted, omitted);
            Expect(url + $"filter=first,{{ {q}k{q}: {q}SampleVal", redacted, omitted);
            Expect(url + $"ids=[ {q}SampleVal crash: retained " + next + $"ids=[{q}two{q}]",
                redacted + " crash: retained " + redacted, omitted + " crash: retained " + next + "[query omitted]");
            Expect(url + $"ids=first,[{q}SampleVal http://b/?ids=[{q}two{q}]",
                redacted + " " + redacted, omitted + " http://b/?[query omitted]");
            Expect(url + $"name={q}SampleVal error: boom " + next + $"name={q}two{q}",
                redacted + " error: boom " + redacted, omitted + " error: boom " + next + "[query omitted]");
            Expect(url + $"filter={{\"id\":1, {q}name{q}: {q}Canary", redacted, omitted);
            Expect(url + $"ids=first,[A],[B],[\"one\", {q}CanaryC crash: retained " + next + "x=1",
                redacted + " crash: retained " + redacted, omitted + " crash: retained " + next + "[query omitted]");
            Expect(url + $"ids=[{q}Canary Two " + next + "x=1",
                redacted + " " + redacted, omitted + " " + next + "[query omitted]");
        }
        Expect(url + "ids=[\"Canary crash: still private\"] error: boom", redacted + " error: boom", omitted + " error: boom");
        Expect(url + "name=\"Canary crash: still private\" error: boom", redacted + " error: boom", omitted + " error: boom");
        foreach (string suffix in new[] { ".", "!", "?", ",", ";", ")", ")." })
        {
            Expect(url + "name='SampleVal msg=''" + suffix, redacted + " msg=''" + suffix, omitted + " msg=''" + suffix);
            Expect(url + "name='SampleVal still private'" + suffix, redacted + suffix, omitted + suffix);
        }
        foreach (string suffix in new[] { ",", ";", ":", "!", "?", ")", "]", "}", ").", "\"", "'", "\\\"", "\\u0022" })
            Expect(url + "name=\"SampleVal crash: still private\"" + suffix, redacted + suffix, omitted + suffix);
        Expect(url + "name=\"SampleVal crash: still private\"&code=SampleVal", redacted, omitted);
        Expect(url + "ids=[ \"SampleVal crash: retained msg=\".ok\"",
            redacted + " crash: retained msg=\".ok\"", omitted + " crash: retained msg=\".ok\"");
        Expect(url + "ids=[\"SampleVal crash: retained " + next + "ids=[\",two\"]",
            redacted + " crash: retained " + redacted, omitted + " crash: retained " + next + "[query omitted]");
    }

    static void TestSanitizerFuzz(Action<bool, string> check)
    {
        const string secretTree = """{"token":[{"n":17,"data":[true,"FuzzKey",null]}],"status":401}""";
        check(SquadReportClient.ScrubSensitiveText(secretTree) ==
              """{"token":[{"n":"[redacted-credential]","data":["[redacted-credential]","[redacted-credential]",null]}],"status":401}""",
              "Nested credential masking preserves arrays, keys, nulls and the next diagnostic field");
        check(SquadReportClient.ScrubSensitiveText(@"\\host\c$\Users\FuzzUser\logs") == @"\\host\c$\Users\<user>\logs",
              "UNC administrative shares hide the profile name and retain the log directory");
        foreach (var (source, expected) in new[]
        {
            (@"\\home\Users\SampleUser\logs", @"\\home\Users\<user>\logs"),
            ("//home/Users/SampleUser/logs", "//home/Users/<user>/logs"),
            (@"\\host\Users\Jane Doe\logs", @"\\host\Users\<user>\logs"),
            (@"\\host\Users\Jane Doe", @"\\host\Users\<user>"),
            (@"C:\Users\Jane Doe", @"C:\Users\<user>"),
            (@"C:\Users\Jane Doe: Access denied", @"C:\Users\<user>: Access denied"),
            (@"C:\Users\jane doe: Access denied", @"C:\Users\<user>: Access denied"),
            (@"C:\Users\Jane o'brien: Access denied", @"C:\Users\<user>: Access denied"),
            (@"C:\Users\jane doe", @"C:\Users\<user>"),
            ("""{"dir":"C:\\Users\\jane o'brien"}""", """{"dir":"C:\\Users\\<user>"}"""),
            (@"C:\Users\Alice Status: 401", @"C:\Users\<user> Status: 401"),
            (@"C:\Users\Alice Reason: timeout", @"C:\Users\<user> Reason: timeout"),
            (@"C:\Users\Alice Error: failed", @"C:\Users\<user> Error: failed"),
            (@"C:\Users\jane doe hReSuLt: 5", @"C:\Users\<user> hReSuLt: 5"),
            (@"C:\Users\Alice EXITCODE: 1", @"C:\Users\<user> EXITCODE: 1"),
            (@"C:\Users\Jane portman: Access denied", @"C:\Users\<user>: Access denied"),
            (@"at C:\Users\Jane Doe: Access denied", @"at C:\Users\<user>: Access denied"),
            (@"C:\Users\Alice reason: timeout", @"C:\Users\<user> reason: timeout"),
            (@"C:\Users\Alice detail: offline", @"C:\Users\<user> detail: offline"),
            (@"C:\Users\Alice error: disk full", @"C:\Users\<user> error: disk full"),
            (@"C:\Users\Alice status: 401", @"C:\Users\<user> status: 401"),
            (@"C:\Users\Alice status=401", @"C:\Users\<user> status=401"),
            (@"C:\Users\Alice failed", @"C:\Users\<user> failed"),
            (@"C:\Users\Jane Doe failed to open", @"C:\Users\<user> failed to open"),
            (@"C:\Users\Alice D:\Users\Bob", @"C:\Users\<user> D:\Users\<user>"),
            ("""{"dir":"C:\\Users\\Jane O'Brien"}""", """{"dir":"C:\\Users\\<user>"}"""),
            (@"C:\Users\Jane O'Brien\logs", @"C:\Users\<user>\logs"),
            (@"C:\Users\O'Brien\logs", @"C:\Users\<user>\logs"),
            (@"C:\Users\D'Angelo", @"C:\Users\<user>"),
            (@"C:\Users\D'Souza: Access denied", @"C:\Users\<user>: Access denied"),
            (@"'C:\Users\Jane O''Brien'", @"'C:\Users\<user>'"),
            (@"'C:\Users\Jane Doe'", @"'C:\Users\<user>'"),
            (@"C:\Users\Jane Doe's", @"C:\Users\<user>'s"),
            (@"C:\Users\Alice's", @"C:\Users\<user>'s"),
            (@"C:\Users\James'", @"C:\Users\<user>'"),
            (@"C:\Users\Jane O'Brien's", @"C:\Users\<user>'s"),
            (@"C:\Users\Jane O'Brien: Access denied", @"C:\Users\<user>: Access denied"),
            (@"at C:\Users\Jane O'Brien reason: timeout", @"at C:\Users\<user> reason: timeout"),
            (@"C:\Users\Jane Doe failed status=401", @"C:\Users\<user> failed status=401"),
            (@"C:\Users\Jane failed\logs", @"C:\Users\<user>\logs"),
            (@"'C:\Users\Jane failed'", @"'C:\Users\<user>'"),
            (@"path='\\host\Users\Jane Doe' failed", @"path='\\host\Users\<user>' failed"),
            (@"open ""C:\Users\Jane Doe"" failed", @"open ""C:\Users\<user>"" failed"),
            (@"dir=\\host\Users\Jane Doe, status=401", @"dir=\\host\Users\<user>, status=401"),
            (@"dir=C:\Users\Jane Doe status=401", @"dir=C:\Users\<user> status=401"),
            (@"[C:\Users\Jane Doe] failed", @"[C:\Users\<user>] failed"),
            (@"C:\Users\<user>\logs", @"C:\Users\<user>\logs"),
            (@"Path C:\Users\Alice failed", @"Path C:\Users\<user> failed"),
            (@"at C:\Users\Alice failed to open", @"at C:\Users\<user> failed to open"),
            (@"C:\\Users\\home\\logs", @"C:\\Users\\<user>\\logs"),
            (@"D:\\Users\\Users\\logs", @"D:\\Users\\<user>\\logs"),
            (@"C:\\Users\\Jane Doe\\logs", @"C:\\Users\\<user>\\logs"),
            ("""{"dir":"C:\\Users\\Jane Doe"}""", """{"dir":"C:\\Users\\<user>"}"""),
            ("""{"profileDir":"\\\\host\\Users\\Jane Doe"}""", """{"profileDir":"\\\\host\\Users\\<user>"}"""),
            ("""{"dir":"C:\\Users\\home\\logs"}""", """{"dir":"C:\\Users\\<user>\\logs"}"""),
            ("""{"dir":"D:\\Users\\Users\\logs"}""", """{"dir":"D:\\Users\\<user>\\logs"}"""),
            ("/home/SampleUser/logs", "/home/<user>/logs")
        })
            check(SquadReportClient.ScrubSensitiveText(source) == expected, $"Core masks the full profile in {source}");

        const int seed = 0x51A7, cases = 5120;
        const string id = "76561198012345678";
        var random = new Random(seed);
        string Pick(params string[] choices) => choices[random.Next(choices.Length)];
        static bool Safe(string text) => !text.Contains("FuzzKey") && !text.Contains("FuzzUser") && !text.Contains(id);

        // Walk both trees in order. Only the generated sensitive leaves may change.
        static bool Matches(JsonElement before, JsonElement after, string profile)
        {
            if (before.ValueKind == JsonValueKind.Object)
            {
                if (after.ValueKind != JsonValueKind.Object) return false;
                var fields = after.EnumerateObject();
                foreach (var field in before.EnumerateObject())
                    if (!fields.MoveNext() || !fields.Current.NameEquals(field.Name) ||
                        !Matches(field.Value, fields.Current.Value, profile)) return false;
                return !fields.MoveNext();
            }
            if (before.ValueKind == JsonValueKind.Array)
            {
                if (after.ValueKind != JsonValueKind.Array) return false;
                var items = after.EnumerateArray();
                foreach (var item in before.EnumerateArray())
                    if (!items.MoveNext() || !Matches(item, items.Current, profile)) return false;
                return !items.MoveNext();
            }
            if (before.ValueKind == JsonValueKind.Number && before.GetRawText() == id)
                return after.ValueKind == JsonValueKind.String && after.ValueEquals("<steam-id>");
            if (before.ValueKind != JsonValueKind.String) return after.GetRawText() == before.GetRawText();
            string value = before.GetString()!;
            string expected = value.StartsWith("FuzzKey", StringComparison.Ordinal) ? "[redacted-credential]" :
                value.StartsWith("https://", StringComparison.Ordinal) ? "<url-redacted>" :
                value.Replace(profile, "<user>");
            return after.ValueKind == JsonValueKind.String && after.ValueEquals(expected);
        }

        var clock = System.Diagnostics.Stopwatch.StartNew();
        double worst = 0;
        for (int i = 0; i < cases; i++)
        {
            string profile = "FuzzUser" + i + (i % 3 == 0 ? " Doe" : "");
            string path = Pick(@"C:\Users\", @"\\server\Users\", @"\\host\c$\Users\", "/c/Users/", "/mnt/c/Users/", "/home/", "/Users/",
                               @"\\home\Users\", "//home/Users/") + profile + (i % 7 == 0 ? "" : "/logs");
            string quote = Pick("\"", "'", "\\\"", "\\u0022");
            string run = new('\\', random.Next(1, 65));
            string key = Pick("password", "sessionid", "api_key", "ticket", "access_token");
            string marker = "FuzzKey" + i;
            string url = "https://example.org/cb?ids=" + Pick("[1,2]", "{\"v\":1}", "ok") +
                         Pick("&", @"\u0026") + "code=" + marker;
            string prose = Pick("Clients' sockets", "Process' exit", "Server's disk", "Couldn't connect");
            string input;
            bool structured = i % 2 == 0;
            if (structured)
            {
                string payload = JsonSerializer.Serialize(new { path, url, trace = prose + run + quote });
                string secret = Pick($"\"{marker}\"", $"[\"{marker}\",{{\"v\":\"{marker}\"}}]", $"{{\"data\":[\"{marker}\"]}}");
                var prefix = new StringBuilder();
                var suffix = new char[random.Next(1, 60)];
                for (int level = suffix.Length - 1; level >= 0; level--)
                {
                    bool array = random.Next(2) == 0;
                    prefix.Append(array ? "[" : "{\"node\":");
                    suffix[level] = array ? ']' : '}';
                }
                input = prefix.Append($"{{\"{key}\":{secret},\"event\":{payload},\"id\":{id},\"status\":401}}")
                    .Append(suffix).ToString();
            }
            else if (i % 4 == 1)
            {
                // Cut through the escape run or closing delimiters after the last secret.
                string json = JsonSerializer.Serialize(new { path, url, id, log = prose, token = marker + run });
                input = json[..^random.Next(1, run.Length * 2 + 3)];
            }
            else
            {
                string assignment = key + Pick("=", ": ", " = ") + quote + marker + run + quote;
                string partial = Pick("{\"log\":", "[{\"broken\":", "{\"status\":401,", "trace: ");
                string pathField = i % 7 == 0 ? $"'{path}'" : path;
                input = partial + $" crash: {prose}, {pathField} {id} {url}" + Pick(" ", ", ", "; ", "\r\n") +
                        assignment + Pick("", "]", "},", " retry=0", " failed" + quote);
            }

            double Measure(string sample, out string output)
            {
                long start = System.Diagnostics.Stopwatch.GetTimestamp();
                output = SquadReportClient.ScrubSensitiveText(sample, int.MaxValue);
                double ms = System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds;
                worst = Math.Max(worst, ms);
                return ms;
            }

            Measure(input, out string output);
            bool ok = Safe(output) && !output.Contains(" Doe");
            // Sample each grammar twice at 8x size, outside generation and oracle time.
            if (i < 8)
            {
                double Best(int n)
                {
                    string batch = structured ? "[" + string.Join(",", Enumerable.Repeat(input, n)) + "]"
                                              : string.Join("\n", Enumerable.Repeat(input, n));
                    return Math.Min(Measure(batch, out _), Measure(batch, out _));
                }
                double small = Best(8), large = Best(64);
                check(large <= small * 16 + 2, $"Core fuzz scaling case {i}, 8/64 copies in {small:F2}/{large:F2} ms");
            }
            if (structured)
            {
                using var source = JsonDocument.Parse(input);
                using var result = JsonDocument.Parse(output);
                ok &= Matches(source.RootElement, result.RootElement, profile);
            }
            if (!ok || worst >= 50)
            {
                check(false, $"Core sanitizer fuzz seed {seed} case {i} ({worst:F2} ms peak) {input} => {output}");
                return;
            }
        }
        // Each generated number is tested as a root, an array element and an object field.
        const int numericSamples = 128;
        bool CheckNumber(string number, bool steam)
        {
            string replacement = steam ? "\"<steam-id>\"" : number;
            foreach (string format in new[] { "#", "[#]", "{\"id\":#}" })
            {
                string input = format.Replace("#", number);
                string expected = format.Replace("#", replacement);
                long start = System.Diagnostics.Stopwatch.GetTimestamp();
                string actual = SquadReportClient.ScrubSensitiveText(input);
                worst = Math.Max(worst, System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                using var parsed = JsonDocument.Parse(actual);
                if (parsed.RootElement.GetRawText() != expected) return false;
            }
            return true;
        }
        check(CheckNumber(id, true), "Core JSON Steam ID is a quoted marker at every depth");
        check(CheckNumber("12345678901234567", false), "Core JSON preserves unrelated 17-digit numbers at every depth");
        check(SquadReportClient.ScrubSensitiveText("""["76561198012345678","12345678901234567",123456789012345678]""") ==
              """["<steam-id>","12345678901234567",123456789012345678]""",
              "Core JSON string IDs are masked once and ordinary strings and counters retain their types");
        for (int i = 0; i < numericSamples; i++)
        {
            bool steam = i % 2 == 0;
            long number = steam ? random.NextInt64(76561190000000000L, 76561200000000000L)
                                : random.NextInt64(10000000000000000L, 70000000000000000L);
            if (!CheckNumber(number.ToString(System.Globalization.CultureInfo.InvariantCulture), steam) || worst >= 50)
            {
                check(false, $"Core numeric sanitizer fuzz seed {seed} input {number} ({worst:F2} ms peak)");
                return;
            }
        }
        clock.Stop();
        check(clock.ElapsedMilliseconds < 1500,
            $"Core sanitizer fuzz {cases + 3 * numericSamples} cases in {clock.Elapsed.TotalMilliseconds:F2} ms, slowest call {worst:F2} ms");
    }

    static void TestDiagnosticJson(Action<bool, string> check)
    {
        const string dir = "{\"dir\":\"/home/\U0001F680Alice/log\"}";
        const string id = """{"id":12345678901234567}""";
        foreach (bool keepUrl in new[] { false, true })
        {
            string Scrub(string value) => SquadReportClient.ScrubDiagnosticText(value, int.MaxValue, keepUrl);
            using var path = JsonDocument.Parse(Scrub(dir));
            using var number = JsonDocument.Parse(Scrub(id));
            using var scalar = JsonDocument.Parse(Scrub("12345678901234567"));
            check(path.RootElement.GetProperty("dir").GetString() == "/home/<user>/log" &&
                number.RootElement.GetProperty("id").GetString() == "<steam-id>" &&
                scalar.RootElement.GetString() == "<steam-id>",
                $"Diagnostic JSON masks decoded paths and quotes ID replacements (keepUrl={keepUrl})");

            string inner = JsonSerializer.Serialize(new { dir = "/home/\U0001F680[1]Alice/log", ids = new[] { 12345678901234567L } });
            for (int depth = 0; depth <= 8; depth++)
            {
                string record = JsonSerializer.Serialize(new { log = inner });
                string line = Scrub("info " + record + " done");
                using var outer = JsonDocument.Parse(line[5..^5]);
                string decoded = outer.RootElement.GetProperty("log").GetString()!;
                for (int layer = 0; layer < depth; layer++) decoded = JsonSerializer.Deserialize<string>(decoded)!;
                using var leaf = JsonDocument.Parse(decoded);
                check(line.StartsWith("info ") && line.EndsWith(" done") && !line.Contains("Alice") &&
                    leaf.RootElement.GetProperty("dir").GetString() == "/home/<user>/log" &&
                    leaf.RootElement.GetProperty("ids")[0].GetString() == "<steam-id>",
                    $"Embedded diagnostic JSON survives {depth} string wrappers (keepUrl={keepUrl})");
                inner = JsonSerializer.Serialize(inner);
            }
        }
        using var crash = JsonDocument.Parse(CrashTriage.SanitizeLogLine(dir));
        using var limited = JsonDocument.Parse(SquadReportClient.ScrubDiagnosticText(id, 12));
        check(crash.RootElement.GetProperty("dir").GetString() == "/home/<user>/log" &&
            limited.RootElement.ValueKind == JsonValueKind.Object, "Crash and length-limited diagnostic JSON remain parseable");
        check(SquadReportClient.ScrubDiagnosticText("/home/Alice [12345678901234567]", 240) ==
            "/home/<user> [\"<steam-id>\"]", "A separate JSON array after a profile path keeps its own ID policy");
        string payload = SquadReportClient.ScrubDiagnosticText("payload[12345678901234567]", 240);
        using (var array = JsonDocument.Parse(payload["payload".Length..]))
            check(payload.StartsWith("payload", StringComparison.Ordinal) && array.RootElement.GetArrayLength() == 1 &&
                array.RootElement[0].GetString() == "<steam-id>", "An identifier-adjacent array keeps a quoted ID marker");
        foreach (string suffix in new[] { ".", ",", ";", ":", "!", "?", " status=401", " failed.", " disk full", " Doe: Access denied", " HTTP/1.1", " foo/bar" })
            check(SquadReportClient.ScrubDiagnosticText("/home/Alice [12345678901234567]" + suffix, 240) ==
                "/home/<user> [\"<steam-id>\"]" + suffix,
                $"Separate JSON array stays intact after a profile before '{suffix}'");
        check(SquadReportClient.ScrubDiagnosticText("""/home/Alice {"id":12345678901234567}.""", 240) ==
            """/home/<user> {"id":"<steam-id>"}.""", "Separate JSON object keeps its ID policy after a profile");
        foreach (string tail in new[] { " https://example.org/next", "\nnext/path" })
            check(SquadReportClient.ScrubUserPaths("/home/Alice [1]" + tail, "<user>") == "/home/<user> [1]" + tail,
                "A separator inside a later URL or line cannot extend the profile");
        foreach (string suffix in new[] { "\nnext", "\nnext/path", " \r\nnext/path" })
        {
            string raw = "/home/Alice HTTP/2 200 OK text/plain;" + suffix;
            string expected = "/home/<user> HTTP/2 200 OK text/plain;" + suffix;
            using var doc = JsonDocument.Parse(SquadReportClient.ScrubDiagnosticText(JsonSerializer.Serialize(new { dir = raw }), 240));
            check(SquadReportClient.ScrubUserPaths(raw, "<user>") == expected &&
                doc.RootElement.GetProperty("dir").GetString() == expected,
                "Windows preserves unwrapped media type before a semicolon and line break");
        }
        SanitizerControlFixtures.CheckJsonEscapes(check, s => SquadReportClient.ScrubSensitiveText(s), "<steam-id>", "Sensitive text");
        SanitizerControlFixtures.CheckJsonEscapes(check, s => SquadReportClient.ScrubDiagnosticText(s, 240), "<steam-id>", "Diagnostic text");
        foreach (var (input, expected, field) in SanitizerControlFixtures.Cases(linux: false))
        {
            string json = JsonSerializer.Serialize(new { log = input });
            using var masked = JsonDocument.Parse(SquadReportClient.ScrubDiagnosticText(json, 240));
            check(SquadReportClient.ScrubSensitiveText(input) == expected &&
                SquadReportClient.ScrubDiagnosticText(input, 240) == expected &&
                CrashTriage.SanitizeLogLine(input) == expected &&
                masked.RootElement.GetProperty("log").GetString() == field,
                $"Windows preserves control-separated word and number boundaries in {json}");
        }
        foreach (var (path, expected) in SanitizerPathFixtures.Cases("<user>"))
        {
            string json = JsonSerializer.Serialize(new { dir = path });
            using var masked = JsonDocument.Parse(SquadReportClient.ScrubDiagnosticText(json, 240));
            check(SquadReportClient.ScrubSensitiveText(path) == expected &&
                masked.RootElement.GetProperty("dir").GetString() == expected,
                $"Windows masks bracketed profile segments in plain and JSON paths ({path})");
        }

        foreach (string number in new[] { "123456789012345", "12345678901234567" })
        {
            string wrapped = number;
            for (int depth = 1; depth <= 18; depth++)
            {
                wrapped = JsonSerializer.Serialize(wrapped);
                foreach (string output in new[] { SquadReportClient.ScrubDiagnosticText(wrapped, int.MaxValue), SquadReportClient.ScrubSensitiveText(wrapped, int.MaxValue) })
                {
                    string decoded = output;
                    for (int layer = 0; layer < depth; layer++)
                    {
                        using var wrapper = JsonDocument.Parse(decoded);
                        decoded = wrapper.RootElement.GetString()!;
                    }
                    using var scalar = JsonDocument.Parse(decoded);
                    check(depth > 16 ? scalar.RootElement.ValueKind == JsonValueKind.Null :
                        number.Length == 17 ? scalar.RootElement.ValueEquals("<steam-id>") :
                        scalar.RootElement.GetRawText() == number,
                        $"Wrapped {number.Length}-digit JSON scalar parses at every layer through depth {depth}");
                }
            }
        }

        string deep = JsonSerializer.Serialize(new
        {
            dir = "/home/\U0001F680[1]Alice/log", log = "info [1,2] done",
            session = "/home/Alice/session[1]/log", file = @"C:\Users\Alice\file[1].log",
            child = "/Users/Alice/{}/[1].log", spaced = @"C:\Users\Alice\file [1] copy.log",
            repeated = "/home/Jane Doe/session[1][2]/log", protocol = "/home/Alice [1] HTTP/1.1",
            prose = "info [1] copy.log", absolute = "/tmp/captures/file [1] copy.log",
            captures = "/tmp/My Captures/file [1] copy.log",
            surname = @"/tmp/O'Brien Captures/file [1] copy.log",
            team = @"/tmp/Users' Data/file [1] copy.log",
            comma = @"C:\Program Files (x86)\App, Inc\file [1] copy.log",
            symbols = @"/tmp/Doe, Jane + @~_-/O'Brien,log [1] copy.log",
            closed = @"'/tmp/run.log' info [1] copy.log",
            program = @"C:\Program Files\App\file [1] copy.log",
            saved = @"C:\Users\Alice\Saved Games\file [1] copy.log",
            share = @"\\server\Shared Data\My Captures\file [1] copy.log",
            detached = "/tmp/run.log info [1] copy.log",
            build = "/tmp/build=123/file [1] copy.log",
            qa = "/tmp/QA; Team/file [1] copy.log",
            arg = "arg=/tmp/build=123/file [1] copy.log",
            cmd = "cmd; /tmp/QA; Team/file [1] copy.log",
            clause = "/tmp/run.log; info [1] copy.log",
            field = "/tmp/run.log key=[1]",
            nextDrive = @"C:\Logs\run.log arg=D:\Build\file [1] copy.log",
            nextPath = "/var/log/a.log out=/tmp/My Captures/file [1] copy.log",
            driveList = @"C:\Logs\run.log;D:\Build\file [1] copy.log",
            nextRoot = @"/var/log/a.log out=D:\Build\file [1] copy.log",
            indexedBuild = "/tmp/build=123[1].log",
            indexedVersion = "/tmp/file;v2[1].log",
            compactClause = "/tmp/run.log;info [1] copy.log",
            compactField = "/tmp/run.log;key=[1]",
            posixToDrive = @"/tmp/a.log;D:\Build\file[1]\foo [2]\log",
            driveToPosix = @"C:\a.log=/tmp/dir[1]/foo [2]/log",
            posixToShare = @"/tmp/a.log=\\host\share\file[1]\foo [2]\log",
            sameRoot = "/tmp/file;v2[1]/foo [2]/log",
            arrays = """[12, 34] [true,null] [12345678901234] [123456789012345] [12345678901234567] ["SampleVal"] [[1]] {"x":1}"""
        });
        for (int depth = 1; depth <= 17; depth++)
        {
            deep = JsonSerializer.Serialize(deep);
            if (depth < 16) continue;
            string decoded = SquadReportClient.ScrubDiagnosticText(deep, int.MaxValue);
            for (int layer = 0; layer < depth; layer++) decoded = JsonSerializer.Deserialize<string>(decoded)!;
            using var leaf = JsonDocument.Parse(decoded);
            check(depth == 17 ? decoded == "null" :
                leaf.RootElement.GetProperty("dir").GetString() == "/home/<user>/log" &&
                leaf.RootElement.GetProperty("session").GetString() == "/home/<user>/session[1]/log" &&
                leaf.RootElement.GetProperty("file").GetString() == @"C:\Users\<user>\file[1].log" &&
                leaf.RootElement.GetProperty("child").GetString() == "/Users/<user>/{}/[1].log" &&
                leaf.RootElement.GetProperty("spaced").GetString() == @"C:\Users\<user>\file [1] copy.log" &&
                leaf.RootElement.GetProperty("log").GetString() == "info null done" &&
                leaf.RootElement.GetProperty("repeated").GetString() == "/home/<user>/session[1][2]/log" &&
                leaf.RootElement.GetProperty("protocol").GetString() == "/home/<user> null HTTP/1.1" &&
                leaf.RootElement.GetProperty("prose").GetString() == "info null copy.log" &&
                leaf.RootElement.GetProperty("absolute").GetString() == "/tmp/captures/file [1] copy.log" &&
                leaf.RootElement.GetProperty("captures").GetString() == "/tmp/My Captures/file [1] copy.log" &&
                leaf.RootElement.GetProperty("surname").GetString() == @"/tmp/O'Brien Captures/file [1] copy.log" &&
                leaf.RootElement.GetProperty("team").GetString() == @"/tmp/Users' Data/file [1] copy.log" &&
                leaf.RootElement.GetProperty("comma").GetString() == @"C:\Program Files (x86)\App, Inc\file [1] copy.log" &&
                leaf.RootElement.GetProperty("symbols").GetString() == @"/tmp/Doe, Jane + @~_-/O'Brien,log [1] copy.log" &&
                leaf.RootElement.GetProperty("closed").GetString() == @"'/tmp/run.log' info null copy.log" &&
                leaf.RootElement.GetProperty("program").GetString() == @"C:\Program Files\App\file [1] copy.log" &&
                leaf.RootElement.GetProperty("saved").GetString() == @"C:\Users\<user>\Saved Games\file [1] copy.log" &&
                leaf.RootElement.GetProperty("share").GetString() == @"\\server\Shared Data\My Captures\file [1] copy.log" &&
                leaf.RootElement.GetProperty("detached").GetString() == "/tmp/run.log info null copy.log" &&
                leaf.RootElement.GetProperty("build").GetString() == "/tmp/build=123/file [1] copy.log" &&
                leaf.RootElement.GetProperty("qa").GetString() == "/tmp/QA; Team/file [1] copy.log" &&
                leaf.RootElement.GetProperty("arg").GetString() == "arg=/tmp/build=123/file [1] copy.log" &&
                leaf.RootElement.GetProperty("cmd").GetString() == "cmd; /tmp/QA; Team/file [1] copy.log" &&
                leaf.RootElement.GetProperty("clause").GetString() == "/tmp/run.log; info null copy.log" &&
                leaf.RootElement.GetProperty("field").GetString() == "/tmp/run.log key=null" &&
                leaf.RootElement.GetProperty("arrays").GetString() == "null null null null null null null null",
                $"Windows preserves path brackets and omits only excess JSON at wrapper depth {depth}");
            if (depth == 16)
            {
                check(leaf.RootElement.GetProperty("nextDrive").GetString() == @"C:\Logs\run.log arg=D:\Build\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("nextPath").GetString() == "/var/log/a.log out=/tmp/My Captures/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("driveList").GetString() == @"C:\Logs\run.log;D:\Build\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("nextRoot").GetString() == @"/var/log/a.log out=D:\Build\file [1] copy.log",
                    "Windows preserves file indices in a second rooted path after an assignment or semicolon at depth 16");
                check(leaf.RootElement.GetProperty("indexedBuild").GetString() == "/tmp/build=123[1].log" &&
                    leaf.RootElement.GetProperty("indexedVersion").GetString() == "/tmp/file;v2[1].log",
                    "Windows keeps attached indices after filename punctuation at depth 16");
                check(leaf.RootElement.GetProperty("compactClause").GetString() == "/tmp/run.log;info null copy.log" &&
                    leaf.RootElement.GetProperty("compactField").GetString() == "/tmp/run.log;key=null",
                    "Windows omits detached arrays in compact semicolon clauses at depth 16");
                check(leaf.RootElement.GetProperty("posixToDrive").GetString() == @"/tmp/a.log;D:\Build\file[1]\foo [2]\log" &&
                    leaf.RootElement.GetProperty("driveToPosix").GetString() == @"C:\a.log=/tmp/dir[1]/foo [2]/log" &&
                    leaf.RootElement.GetProperty("posixToShare").GetString() == @"/tmp/a.log=\\host\share\file[1]\foo [2]\log",
                    "Windows follows the new path root across attached and spaced indices at depth 16");
                check(leaf.RootElement.GetProperty("sameRoot").GetString() == "/tmp/file;v2[1]/foo [2]/log",
                    "Windows keeps the original path root after a semicolon inside a directory at depth 16");
            }
        }

        const string invisible = "\u200B\uFEFF\u200C\u200D\u00AD\0\t\n\v\u001C\u0085\u009F" +
            "\u034F\u0903\u180B\u180E\u202E\u2065\u20DD\uFE0F\uFFF8\u115F\u3164\uFFA0\U000E0001\U000E0100\U000E0FFF";
        foreach (var c in invisible.EnumerateRunes())
        {
            string record = JsonSerializer.Serialize(new Dictionary<string, object> { ["to" + c + "ken"] = new[] { "SampleVal" } });
            using var masked = JsonDocument.Parse(SquadReportClient.ScrubSensitiveText(record));
            check(masked.RootElement.EnumerateObject().Single().Value[0].GetString() == "[redacted-credential]" &&
                !SquadReportClient.ScrubDiagnosticText(record, 240).Contains("SampleVal") &&
                !SquadReportClient.ScrubCredentials(record).Contains("SampleVal"),
                $"Decoded JSON keys ignore invisible U+{c.Value:X4} during secret classification");
        }
    }

    internal static void TestDiscordReportFormatter(Action<bool, string> check)
    {
        TestDiagnosticJson(check);
        TestCredentialBoundaries(check);
        var hw = new HardwarePerformanceRecommendation("NVIDIA GeForce RTX 4070", 12.0, 32.0, "ultra", "12 GB VRAM");

        // Case 1: Clean session (0 error lines)
        var cleanReport = DiscordReportFormatter.Format(
            appVersion: "2.0.3",
            squadMatchCode: "r7-a9c4",
            mode: "clonedivers",
            enemySkin: "mixed-droids",
            covenant: true,
            deltaSquad: true,
            performanceTier: "auto",
            packTexture: "full",
            hardware: hw,
            installRoot: @"C:\Users\Alice\HellForge",
            triage: new CrashTriageResult(CrashKind.Clean, 0, "Last session exited cleanly.", null, false, null, false, []));

        var cleanLines = cleanReport.Split('\n');
        check(cleanLines.Length is >= 10 and <= 14 &&
              cleanReport.Contains("v2.0.3", StringComparison.Ordinal) &&
              cleanReport.Contains("r7-a9c4", StringComparison.Ordinal) &&
              cleanReport.Contains("RTX 4070", StringComparison.Ordinal) &&
              cleanReport.Contains(@"C:\Users\<user>\HellForge", StringComparison.Ordinal) &&
              !cleanReport.Contains("Alice", StringComparison.Ordinal),
              $"DiscordReportFormatter clean report has {cleanLines.Length} lines (within 10–14) and redacts OS username");

        // Case 2: Crash session with 8 error lines -> capped cleanly to 14 total lines
        var crashReport = DiscordReportFormatter.Format(
            appVersion: "2.0.3",
            squadMatchCode: "r7-a9c4",
            mode: "empire",
            enemySkin: "mixed-droids",
            covenant: true,
            deltaSquad: false,
            performanceTier: "high",
            packTexture: "lighter",
            hardware: hw,
            installRoot: @"D:\HellForge",
            triage: new CrashTriageResult(
                CrashKind.OutOfVram,
                1,
                "GPU ran out of video memory or hung (D3D12).",
                "Switch to Balanced",
                true,
                "balanced",
                true,
                ["err 1", "err 2", "err 3", "err 4", "err 5", "err 6", "err 7", "err 8"]));

        var crashLines = crashReport.Split('\n');
        check(crashLines.Length == 14 && crashReport.Length < 1900 &&
              crashReport.Contains(@"D:\HellForge", StringComparison.Ordinal) &&
              crashReport.Contains("err 8", StringComparison.Ordinal) &&
              !crashReport.Contains("err 1", StringComparison.Ordinal),
              $"DiscordReportFormatter crash report caps tail lines to produce exactly {crashLines.Length} lines (within 10–14) and < 1900 chars");

        // Case 3 (L9): Forward-slash Windows/macOS user paths (C:/Users/<user> and /Users/<user>) are redacted across all 3 formatters/scrubbers!
        var fwdDiscord1 = DiscordReportFormatter.Format(
            "2.0.3", "r7-a9c4", "clonedivers", "mixed-droids", true, true, "auto", "full", hw,
            "C:/Users/ForwardAlice/HellForge", null);
        var fwdDiscord2 = DiscordReportFormatter.Format(
            "2.0.3", "r7-a9c4", "clonedivers", "mixed-droids", true, true, "auto", "full", hw,
            "/Users/MacBob/HellForge", null);
        static bool ValidJsonWithout(string rawJson, int? expectedCode, params string[] forbidden)
        {
            foreach (var scrubbed in new[] { SquadReportClient.ScrubCredentials(rawJson), SquadReportClient.ScrubSensitiveText(rawJson, 1000) })
            {
                if (forbidden.Any(f => scrubbed.Contains(f, StringComparison.OrdinalIgnoreCase))) return false;
                using var doc = System.Text.Json.JsonDocument.Parse(scrubbed);
                if (expectedCode is int code &&
                    (!doc.RootElement.TryGetProperty("code", out var codeEl) || codeEl.ValueKind != JsonValueKind.Number || codeEl.GetInt32() != code))
                {
                    return false;
                }
            }
            return true;
        }
        foreach (var key in new[] { "token", "access_token", "ticket", "steamLoginSecure", "sessionid", "password", "secret", "api_key", "authorization" })
        {
            check(ValidJsonWithout($"{{\"{key}\": \"private value\", \"code\": 401}}", 401, "value") &&
                  ValidJsonWithout($"{{\"{key}\": [\"Canary42\"], \"code\": 401}}", 401, "Canary42") &&
                  ValidJsonWithout($"{{\"{key}\": {{\"nested\": \"Canary42\"}}, \"code\": 401}}", 401, "Canary42") &&
                  ValidJsonWithout($"{{\"{key}\": 987654, \"code\": 401}}", 401, "987654") &&
                  !SquadReportClient.ScrubCredentials($"{key}:\"Canary42\"").Contains("Canary42") &&
                  !SquadReportClient.ScrubCredentials($"{key}=Canary42").Contains("Canary42") &&
                  !SquadReportClient.ScrubCredentials($"Prefix {{\"{key}\":12345,\"code\":401}}").Contains("12345") &&
                  SquadReportClient.ScrubCredentials($"Prefix {{\"{key}\":12345,\"code\":401}}").Contains("\"code\":401") &&
                  !SquadReportClient.ScrubCredentials($"{{\\\"{key}\\\":\\\"Canary42\\\"}}").Contains("Canary42") &&
                  !SquadReportClient.ScrubSensitiveText($"{{\\u0022{key}\\u0022:\\u0022Canary42\\u0022}}", 1000).Contains("Canary42") &&
                  ValidJsonWithout(System.Text.Json.JsonSerializer.Serialize(new { payload = $"{{\"{key}\":\"Canary42\"}}", code = 401 }), 401, "Canary42"),
                  $"redacts JSON, container, numeric, plain, escaped-JSON, and \\u0022 {key} while preserving sibling properties and valid JSON");
        }
        foreach (var scheme in new[] { "Bearer", "Basic", "Negotiate" })
        {
            var serHeader = System.Text.Json.JsonSerializer.Serialize(new { message = $"Authorization: {scheme} \"quotedSecret99\"", code = 401 });
            var rawSibling = $"{{\"message\":\"Authorization: {scheme} plainSecret99\",\"code\":401}}";
            check(!SquadReportClient.ScrubSensitiveText($"{scheme} \"quotedSecret99\"").Contains("quotedSecret99") &&
                  !SquadReportClient.ScrubCredentials($"Prefix {rawSibling}").Contains("plainSecret99") &&
                  SquadReportClient.ScrubCredentials($"Prefix {rawSibling}").Contains("\"code\":401") &&
                  ValidJsonWithout($"{{\"authorization\": \"{scheme} secretToken99\", \"code\": 401}}", 401, "secretToken99") &&
                  ValidJsonWithout($"{{\"msg\": \"{scheme} \\\"quotedSecret99\\\"\", \"code\": 401}}", 401, "quotedSecret99") &&
                  ValidJsonWithout(serHeader, 401, "quotedSecret99") &&
                  ValidJsonWithout(rawSibling, 401, "plainSecret99"),
                  $"redacts quoted, \\u0022, and sibling-property JSON {scheme} credentials while preserving code=401 and valid JSON");
        }
        const string digestSample = "Authorization: Digest username=\"alice\", realm=\"api\", uri=\"/dir;v=1/index.html\", nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", response=\"6629fae49393a05397450978507c4ef1\"";
        const string jsonDigestSample = "{\"authorization\": \"Digest username=\\\"alice\\\", uri=\\\"/dir;v=1\\\", nonce=\\\"dcd98b7102dd2f0e8b11d0f600bfb0c093\\\", response=\\\"6629fae49393a05397450978507c4ef1\\\"\", \"code\": 401}";
        const string embeddedJsonDigest = "{\"message\":\"Authorization: Digest uri=\\\"/a;b\\\", nonce=\\\"testnonce\\\", response=\\\"0123456789abcdef0123456789abcdef\\\"\",\"code\":401}";
        var u0022Digest = System.Text.Json.JsonSerializer.Serialize(new { message = "Authorization: Digest uri=\"/a;b\", nonce=\"testnonce\", response=\"0123456789abcdef0123456789abcdef\"", code = 401 });
        check(!SquadReportClient.ScrubSensitiveText(digestSample).Contains("dcd98b71") &&
              !SquadReportClient.ScrubSensitiveText(digestSample).Contains("6629fae4") &&
              !SquadReportClient.ScrubSensitiveText(digestSample["Authorization: ".Length..]).Contains("6629fae4") &&
              !SquadReportClient.ScrubSensitiveText("Digest username=\"alice\", algorithm= MD5, response=\"Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials(digestSample).Contains("6629fae4") &&
              !SquadReportClient.ScrubCredentials("Prefix " + u0022Digest).Contains("testnonce") &&
              !SquadReportClient.ScrubCredentials("Prefix " + u0022Digest).Contains("0123456789abcdef") &&
              SquadReportClient.ScrubCredentials("Prefix " + u0022Digest).Contains("\"code\":401") &&
              ValidJsonWithout(jsonDigestSample, 401, "dcd98b71", "6629fae4") &&
              ValidJsonWithout(embeddedJsonDigest, 401, "testnonce", "0123456789abcdef") &&
              ValidJsonWithout(u0022Digest, 401, "testnonce", "0123456789abcdef"),
              "redacts multi-parameter quoted, whitespace-unquoted, JSON-escaped, \\u0022, and sibling-property Digest authorization while preserving code=401 and valid JSON");

        var prefixedSteamJson = SquadReportClient.ScrubSensitiveText("Prefix {\"id\":76561198012345678,\"code\":401}", 1000);
        using (var parsedPrefixedSteam = System.Text.Json.JsonDocument.Parse(prefixedSteamJson["Prefix ".Length..]))
        {
            check(!prefixedSteamJson.Contains("76561198012345678") &&
                  parsedPrefixedSteam.RootElement.GetProperty("id").GetString() == "<steam-id>" &&
                  parsedPrefixedSteam.RootElement.GetProperty("code").GetInt32() == 401,
                  "ScrubSensitiveText preserves valid JSON on prefixed objects containing numeric Steam IDs");
        }

        var multiTagPrefix = string.Concat(Enumerable.Range(1, 12).Select(n => $"[tag{n}]")) + " ";
        var taggedSteamJson = SquadReportClient.ScrubSensitiveText(multiTagPrefix + "{\"id\":76561198012345678,\"code\":401}", 1000);
        using (var parsedTagged = System.Text.Json.JsonDocument.Parse(taggedSteamJson[multiTagPrefix.Length..]))
        {
            check(!taggedSteamJson.Contains("76561198012345678") &&
                  parsedTagged.RootElement.GetProperty("id").GetString() == "<steam-id>" &&
                  parsedTagged.RootElement.GetProperty("code").GetInt32() == 401,
                  "ScrubSensitiveText preserves valid JSON after >8 preceding bracketed log tags");
        }

        var digits40 = new string('9', 42);
        foreach (var scrubbed40 in new[]
        {
            SquadReportClient.ScrubCredentials($"Prefix {{\"num\":{digits40},\"code\":401}}"),
            SquadReportClient.ScrubSensitiveText($"Prefix {{\"num\":{digits40},\"code\":401}}", 1000)
        })
        {
            using var parsed40 = System.Text.Json.JsonDocument.Parse(scrubbed40["Prefix ".Length..]);
            check(!scrubbed40.Contains(digits40) && parsed40.RootElement.GetProperty("code").GetInt32() == 401,
                  "Prefixed JSON with 40+ digit numeric literal redacts to quoted string and preserves valid JSON");
        }

        foreach (var scrubbedPlus in new[]
        {
            SquadReportClient.ScrubCredentials("Prefix {\"message\":\"Bearer abc\\u002BCanary42\",\"code\":401}"),
            SquadReportClient.ScrubSensitiveText("Prefix {\"message\":\"Bearer abc\\u002BCanary42\",\"code\":401}", 1000)
        })
        {
            using var parsedPlus = System.Text.Json.JsonDocument.Parse(scrubbedPlus["Prefix ".Length..]);
            check(!scrubbedPlus.Contains("Canary42") && parsedPlus.RootElement.GetProperty("code").GetInt32() == 401,
                  "Prefixed JSON with \\u002B inside Bearer token redacts complete decoded credential and preserves valid JSON");
        }

        var cantParseOut = SquadReportClient.ScrubSensitiveText("Can't parse {\"message\":\"Bearer\\u0020Canary42\",\"id\":76561198012345678}", 1000);
        var cantParseCred = SquadReportClient.ScrubCredentials("Can't parse {\"message\":\"Bearer\\u0020Canary42\",\"id\":76561198012345678}");
        using (var parsedCant = System.Text.Json.JsonDocument.Parse(cantParseOut["Can't parse ".Length..]))
        {
            check(!cantParseOut.Contains("Canary42") &&
                  !cantParseCred.Contains("Canary42") &&
                  !cantParseOut.Contains("76561198012345678") &&
                  parsedCant.RootElement.GetProperty("id").GetString() == "<steam-id>",
                  "English apostrophes in prefix text do not break embedded JSON parsing or \\u0020 Bearer redaction");
        }

        check(!SquadReportClient.ScrubCredentials("password=abc'Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc'Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("token[]=Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("token[]=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("token[0]=[ {\"v\":\"Canary42\"} ]").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("{'token':[\"Canary42\"]}").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("{'token':[']Canary42']}").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("{'token':[\"Canary42\"]}", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("\"token\"=\"Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("\"password\"=abc/Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("\"password\"=abc/Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("https://user:Canary42@example.com/path").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("https://user:pa(ss)Canary42,;@example.org/path").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://user:pa(ss)Canary42,;@example.org/path", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://user:Canary42@example.com/path", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org?state=76561198012345678&code=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?state=a)b&code=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://user:pa)ss@example.org/cb?code=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://user:pass@[::1]/cb?code=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("https://user:Canary42@[::1]:8080/cb?token=Canary99").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("https://user:Canary42@[::1]:8080/cb?token=Canary99").Contains("Canary99") &&
              SquadReportClient.ScrubSensitiveText("(https://example.org/cb?state=a)b&code=Canary42)", 240) == "(<url-redacted>)" &&
              !SquadReportClient.ScrubSensitiveText("{\"76561198012345678\":1}", 240).Contains("76561198012345678") &&
              SquadReportClient.ScrubSensitiveText("{\"76561198012345678\":1}", 240) == "{\"<steam-id>\":1}" &&
              !SquadReportClient.ScrubSensitiveText("https://example.com/cb?name=O'Brien&code=Canary42", 240).Contains("Canary42") &&
              SquadReportClient.ScrubSensitiveText("'https://example.com/cb?code=Canary42'", 240) == "'<url-redacted>'" &&
              SquadReportClient.ScrubSensitiveText("'https://example.org/cb?name=O'Brien&code=Canary42'", 240) == "'<url-redacted>'" &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?ids=[1,2]&code=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.com/cb?ids[]=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("url=https://example.com/cb?ids[]=Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("https://example.com/cb?token[]=Canary42").Contains("Canary42"),
              "redacts apostrophe passwords, standalone bracketed assignments, single-quoted container keys, URL userinfo, and apostrophe/bracketed URL queries");

        check(!SquadReportClient.ScrubCredentials("Authorization: ApiKey Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("Authorization: ApiKey Canary42", 240).Contains("Canary42"),
              "redacts Authorization header with custom ApiKey scheme");
        check(!SquadReportClient.ScrubCredentials("password='private Canary42'").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password='private Canary42'", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("{'token':'Canary42'}").Contains("Canary42"),
              "redacts single-quoted password and token values");
        check(!SquadReportClient.ScrubCredentials("Prefix {\"to\\u006ben\":\"Canary42\"}").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("Prefix {\"to\\u006ben\":\"Canary42\"}", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("payload=\"{\\\"to\\\\u006ben\\\":\\\"Canary42\\\"}\"").Contains("Canary42"),
              "redacts Unicode-escaped secret keys in prefixed and quoted JSON");
        check(!SquadReportClient.ScrubCredentials("password=\"Canary42\\").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=\"Canary42\\", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=\\\"Canary42\\").Contains("Canary42"),
              "redacts truncated quoted passwords ending in backslash");
        var ampQuotedPwSens = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1&password='private Canary42' ok=1", 240);
        var combinedSemiSens = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;password='private CanaryComb1';code=CanaryAfterSemi1\ncrash: survived_combined_semi", 500);
        var combinedCommaSens = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1,token=\"private CanaryComb2\",code=CanaryAfterComma2\ncrash: survived_combined_comma", 500);
        var combinedEscSens = SquadReportClient.ScrubSensitiveText("{\"url\":\"https://example.org/cb?x=1;password=\\\"private CanaryEscPw\\\";code=CanaryAfterEscPw\", oops}\ncrash: survived_combined_esc", 500);
        check(!SquadReportClient.ScrubCredentials("password:\"abc[1]Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password:\"abc{1}Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=abc[1]Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc[1]Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=abc\\Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc\\Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=abc,Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc,Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=abc;Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc;Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password=Canary1,token=\"Canary2\"").Contains("Canary1") &&
              !SquadReportClient.ScrubCredentials("password=Canary1,token=\"Canary2\"").Contains("Canary2") &&
              !SquadReportClient.ScrubCredentials("password=Canary1;token='Canary2'").Contains("Canary1") &&
              !SquadReportClient.ScrubCredentials("password=Canary1;token='Canary2'").Contains("Canary2") &&
              !SquadReportClient.ScrubCredentials("password=abc,'Canary42").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=abc,'Canary42", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1,token=\"Canary42\"", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1,token=\"private Canary42\"", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;password='Canary42'", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;password='private Canary42'", 240).Contains("Canary42") &&
              !ampQuotedPwSens.Contains("Canary42") && ampQuotedPwSens.Contains("ok=1") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1&code=\"private Canary42\" ok=1", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;code='private Canary42' ok=1", 240).Contains("Canary42") &&
              !combinedSemiSens.Contains("CanaryComb1") && !combinedSemiSens.Contains("CanaryAfterSemi1") && combinedSemiSens.Contains("crash: survived_combined_semi") &&
              !combinedCommaSens.Contains("CanaryComb2") && !combinedCommaSens.Contains("CanaryAfterComma2") && combinedCommaSens.Contains("crash: survived_combined_comma") &&
              !combinedEscSens.Contains("CanaryEscPw") && !combinedEscSens.Contains("CanaryAfterEscPw") && combinedEscSens.Contains("crash: survived_combined_esc") &&
              !SquadReportClient.ScrubSensitiveText("password=Canary1,\"token\":\"Canary2\"", 240).Contains("Canary2") &&
              !SquadReportClient.ScrubCredentials("password=pa}ss]Canary42").Contains("Canary42"),
              "redacts quoted/unquoted bracketed, comma/semicolon, mixed-quoting adjacent, URL-adjacent, and backslash password values");

        foreach (var scheme in new[] { "Bearer", "Basic", "Negotiate", "Token", "ApiKey", "Hawk" })
        {
            var foldedCred = SquadReportClient.ScrubCredentials($"Authorization: {scheme}\r\n  CanaryFold_{scheme}==\r\ncrash: survived_fold_{scheme}");
            var foldedSens = SquadReportClient.ScrubSensitiveText($"Authorization: {scheme}\r\n  CanaryFold_{scheme}==\r\ncrash: survived_fold_{scheme}", 500);
            var quotedFoldCred = SquadReportClient.ScrubCredentials($"\"Authorization\": {scheme}\r\n  CanaryQuotedFold_{scheme}==\r\ncrash: survived_qfold_{scheme}");
            var quotedFoldSens = SquadReportClient.ScrubSensitiveText($"\"Authorization\": {scheme}\r\n  CanaryQuotedFold_{scheme}==\r\ncrash: survived_qfold_{scheme}", 500);
            var emptyCred = SquadReportClient.ScrubCredentials($"Authorization: {scheme}\r\ncrash: survived_empty_{scheme}");
            var emptySens = SquadReportClient.ScrubSensitiveText($"Authorization: {scheme}\r\ncrash: survived_empty_{scheme}", 500);
            var stackCred = SquadReportClient.ScrubCredentials($"Authorization: {scheme} CanaryPadded_{scheme}==\r\n  at Clonedivers.Program.Main()");
            var stackSens = SquadReportClient.ScrubSensitiveText($"Authorization: {scheme} CanaryPadded_{scheme}=\r\n  at Clonedivers.Program.Main()", 500);
            check(!foldedCred.Contains($"CanaryFold_{scheme}") &&
                  foldedCred.Contains($"crash: survived_fold_{scheme}") &&
                  !foldedSens.Contains($"CanaryFold_{scheme}") &&
                  foldedSens.Contains($"crash: survived_fold_{scheme}") &&
                  !quotedFoldCred.Contains($"CanaryQuotedFold_{scheme}") &&
                  quotedFoldCred.Contains($"crash: survived_qfold_{scheme}") &&
                  !quotedFoldSens.Contains($"CanaryQuotedFold_{scheme}") &&
                  quotedFoldSens.Contains($"crash: survived_qfold_{scheme}") &&
                  emptyCred.Contains($"crash: survived_empty_{scheme}") &&
                  emptySens.Contains($"crash: survived_empty_{scheme}") &&
                  !stackCred.Contains($"CanaryPadded_{scheme}") &&
                  stackCred.Contains("at Clonedivers.Program.Main()") &&
                  !stackSens.Contains($"CanaryPadded_{scheme}") &&
                  stackSens.Contains("at Clonedivers.Program.Main()"),
                  $"quoted/unquoted folded, Base64-padded, and truncated {scheme} Authorization headers redact secrets while preserving diagnostics and stack frames");
        }
        var customParamFold = SquadReportClient.ScrubSensitiveText("Authorization: Hawk id=\"1\",\r\n  mac=\"CanaryHawkMac==\"\r\n  at Clonedivers.Program.HawkFrame()\r\ncrash: survived_hawk_param", 500);
        var quotedCustomObj = SquadReportClient.ScrubCredentials("{\"Authorization\": Hawk\r\n  CanaryObjHawk, \"code\": 401}");
        var unquotedAuthBrace = SquadReportClient.ScrubCredentials("{Authorization: Hawk CanaryBraceHawk}");
        var quotedEmptyNextSecret = SquadReportClient.ScrubCredentials("\"Authorization\":\r\n  \"token\": \"CanaryAfterEmptyAuth\"");
        var quotedEmptyUnindentedSecret = SquadReportClient.ScrubCredentials("\"Authorization\":\r\n\"token\": \"CanaryAfterUnindentedAuth\"");
        var quotedEmptyNextCode = SquadReportClient.ScrubCredentials("\"Authorization\":\r\n  \"code\": 401");
        var quotedEmptySameLineSecret = SquadReportClient.ScrubCredentials("\"Authorization\": \"token\": \"CanarySameLineAuth\"");
        var quotedSameLineUnquotedSibling = SquadReportClient.ScrubCredentials("\"token\": password=\"CanarySameLineUnquotedPw\" and \"token\": password=CanarySameLinePlainPw and \"token\": k=\"CanaryQuotedEqVal\"");
        var quotedEmptyIndentedEqSecret = SquadReportClient.ScrubCredentials("\"token\":\r\n  password=\"CanaryIndentedEqSibling\"");
        var containerPrefixSecret = SquadReportClient.ScrubCredentials("password=[abc]CanaryBracketPrefix\n\"password\": [abc]CanaryQuotedBracketPrefix, \"code\": 401\nAuthorization: [abc]CanaryAuthBracketPrefix");
        var unclosedContainerDiag = SquadReportClient.ScrubSensitiveText("password=abc[CanaryUnclosed\ncrash: survived_unclosed_bracket", 500);
        var unclosedQuoteDiag = SquadReportClient.ScrubSensitiveText("password=\"CanaryUnclosedQuote\ncrash: survived_unclosed_quote", 500);
        var unclosedQuoteNextSecret = SquadReportClient.ScrubCredentials("password=\"CanaryUnclosedFirst\npassword=\"CanarySecondLine\"\n\"token\":\"CanaryUnclosedQuotedKey\n\"password\":\"CanarySecondQuotedKey\"");
        var unclosedDigestDiag = SquadReportClient.ScrubSensitiveText("Authorization: Digest username=\"CanaryUnclosedDigest\ncrash: survived_unclosed_digest", 500);
        var bareUnclosedSchemeDiag = SquadReportClient.ScrubSensitiveText("Digest username=\"CanaryBareUnclosedDigest\ncrash: survived_bare_digest\nBearer \"CanaryBareUnclosedBearer\ncrash: survived_bare_bearer\nBearer\r\ncrash: survived_bare_empty_bearer", 500);
        var swUnclosed = System.Diagnostics.Stopwatch.StartNew();
        var manyUnclosedOut = SquadReportClient.ScrubCredentials(
            string.Concat(Enumerable.Repeat("password=abc[CanaryUnclosedBatch\n", 4000)) +
            string.Concat(Enumerable.Repeat("\\\"token\\\":[CanaryEscUnclosedBatch\n", 4000)) +
            string.Concat(Enumerable.Repeat("\\u0022token\\u0022:[CanaryU0022UnclosedBatch\n", 4000)) +
            string.Concat(Enumerable.Repeat("\\\"token\\\":[CanarySingleLineEsc\"", 4000)) + "\n" +
            string.Concat(Enumerable.Repeat("\"token=[\"\n", 4000)) +
            string.Concat(Enumerable.Repeat("\"password=[[\"\n", 4000)) +
            string.Concat(Enumerable.Repeat("\"password=[[{[{\"\n", 4000)) +
            "password=" + new string('[', 8000) + "CanaryDeepUnclosed\n" +
            "\"" + string.Concat(Enumerable.Repeat("\\\"token\\\":[CanaryOuterEscBatch\\n", 4000)) + "\"\n" +
            "crash: survived_batch");
        swUnclosed.Stop();
        var quotedAssignLikeValues = SquadReportClient.ScrubCredentials("\"token\": abc=CanaryEqVal, \"password\": abc:CanaryColonVal");
        var unquotedAuthContainers = SquadReportClient.ScrubCredentials("Authorization: [\"CanaryAuthArr\"]\nAuthorization: {\"v\":\"CanaryAuthObj\"}\nAuthorization: Bearer [\"CanaryBearerArr\"]\nAuthorization: Hawk [\"CanaryHawkArr\"]");
        var semiUrlQuerySuffix = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;token=abc;code=CanarySemiSuffix", 500);
        var semiBracketUrlQuerySuffix = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1;ids=[1,2]&code=CanarySemiBracketSuffix and https://example.org/cb?x=1;ids=[]&code=CanaryEmptyBracketSuffix and https://example.org/cb?x=1;ids=['a']&code=CanaryQuotedBracketSuffix and https://example.org/cb?ids=[\"a\"]&code=CanaryDoubleQuotedBracketSuffix and https://example.org/cb?x=1;ids=[\"a\",\"b\"]&code=CanarySemiDoubleQuotedBracketSuffix and https://example.org/cb?scope=read,urn:example&code=CanaryUrnScopeSuffix and https://example.org/cb?ids=[[1,2]]&code=CanaryNestedBracketSuffix and https://example.org/cb?x=1;ids=[[1,2]]&code=CanarySemiNestedBracketSuffix and https://example.org/cb?ids=[O'Brien] crash: retained_after_bracket_apostrophe and https://example.org/cb?x=1;ids=[O'Brien]&code=CanarySemiBracketApostrophe crash: retained_after_semi_bracket_apostrophe and https://example.org/cb?filter=[name='Jane Doe']&code=CanaryBracketAssignTail crash: retained_after_bracket_assign and https://example.org/cb?x=1;filter=[name='Jane Doe']&code=CanarySemiBracketAssignTail crash: retained_after_semi_bracket_assign and https://example.org/cb?x=1;'field'=value&code=CanarySingleQuotedFieldTail and https://example.org/cb?x=1;'field'='Jane Doe'&code=CanarySingleQuotedFieldValTail and https://example.org/cb?x=1;'field'=[1, 2]&code=CanarySpacedBracketTail crash: retained_after_spaced_bracket", 1600);
        var swUnclosedUrlBrackets = System.Diagnostics.Stopwatch.StartNew();
        var manyUnclosedUrlBrackets = SquadReportClient.ScrubSensitiveText(
            string.Concat(Enumerable.Repeat("https://e/p?x=1;ids=[", 2000))
            + string.Concat(Enumerable.Repeat("https://e/p?filter={", 2000))
            + " https://example.org/cb?code=CanaryUrlBatchTail crash: survived_url_bracket_batch", 200_000);
        swUnclosedUrlBrackets.Stop();
        var inlineJsonUrlQuery = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?filter={\"id\":1}&code=CanaryJsonUrl1 crash: retained_json_url1 and " +
            "https://example.org/cb?filter={\"id\": 1, \"tags\": [\"a\", \"b\"]}&code=CanaryJsonUrl2 and " +
            "https://example.org/cb?filters=[{\"id\":1},{\"id\":2}]&code=CanaryJsonUrl3 and " +
            "https://example.org/cb?x=1;filter={\"id\":1}&code=CanaryJsonUrl4 and " +
            "https://example.org/cb?filter=\\u0022x\\u0022&code=CanaryJsonUrl6 and " +
            "https://example.org/cb?filter=\\u0022a\\\"b\\u0022&code=CanaryJsonUrl8 and " +
            "https://example.org/cb?ids=[1],[2]&code=CanaryJsonUrl9 and " +
            "https://example.org/cb?filters={\"a\":1},{\"b\":2}&code=CanaryJsonUrl10 and " +
            "https://example.org/cb?ids=first,[1],last&code=CanaryJsonUrl11 and " +
            "https://example.org/cb?x=1;filter=\\u0022x\\u0022&code=CanaryJsonUrl7 and " +
            "{https://example.org/cb?filter={\"id\":1}&code=CanaryJsonUrl5}", 1800);
        var inlineJsonUrlKeepPath = SquadReportClient.ScrubCredentials(
            "Redirect https://example.org/cb?filter={\"id\":1}&code=CanaryKeepPathJson and https://example.org/cb?ids=[1],[2]&code=CanaryKeepPathMulti and https://example.org/cb?ids=first,[1],last&code=CanaryKeepPathMixed and {https://example.org/cb?code=CanaryWrappedBrace}");
        var externalSemiJsonDiag = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?code=CanarySemiExt,{\"error\":500}; crash: retained", 240);
        var externalColonJsonDiag = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?code=CanaryColonExt,{\"error\":500}: crash: retained", 240);
        var externalSemiJsonCred = SquadReportClient.ScrubCredentials(
            "https://example.org/cb?code=CanarySemiExtCred,{\"error\":500}; crash: retained and https://example.org/cb?code=CanaryColonExtCred,{\"error\":500}: crash: retained");
        var trailingMultiContainerEofSens = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?ids=first,[CanaryEofA],[CanaryEofB]", 240);
        var trailingMultiContainerEofCred = SquadReportClient.ScrubCredentials(
            "https://example.org/cb?ids=first,[CanaryEofCredA],[CanaryEofCredB]");
        var truncatedChainSens = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?ids=first,[CanaryTruncA],[CanaryTruncB],[ and https://example.org/cb?ids=first,[CanaryTruncC],[CanaryTruncD],[CanaryTruncE and https://example.org/cb?ids=first,[A],[B],[\"one\", \"CanaryTruncSpaced", 240);
        var truncatedChainCred = SquadReportClient.ScrubCredentials(
            "https://example.org/cb?ids=first,[CanaryTruncCredA],[CanaryTruncCredB],[ and https://example.org/cb?ids=first,[CanaryTruncCredC],[CanaryTruncCredD],[CanaryTruncCredE and https://example.org/cb?ids=first,[A],[B],[\"one\", \"CanaryTruncCredSpaced");
        var swSemiBracketChain = System.Diagnostics.Stopwatch.StartNew();
        var manySemiBrackets = SquadReportClient.ScrubCredentials(
            "https://example.org/cb?x=1" + string.Concat(Enumerable.Repeat(";[1]", 5000)) + "&code=CanarySemiChainPerf");
        swSemiBracketChain.Stop();
        var chainThenSemiExtJsonSens = SquadReportClient.ScrubSensitiveText(
            "https://example.org/cb?ids=first,[1],[2];{\"error\":500}: crash: retained", 240);
        var chainThenSemiExtJsonCred = SquadReportClient.ScrubCredentials(
            "https://example.org/cb?ids=first,[1],[2];{\"error\":500}: crash: retained");
        var nbspSecrets = SquadReportClient.ScrubSensitiveText(
            "token=\u00A0CanaryNbsp1 token\u00A0=\u00A0CanaryNbsp2 \"token\":\u00A0\"CanaryNbsp3\" \"token\":\u00A0CanaryNbsp4 Authorization:\u00A0Bearer\u00A0CanaryNbsp5 Bearer\u00A0CanaryNbsp6", 600);
        var nbspCredentials = SquadReportClient.ScrubCredentials(
            "token=\u00A0CanaryNbsp7\nAuthorization:\u00A0Digest\u00A0username=\"alice\",\u00A0response=\"CanaryNbsp8\"");
        var embeddedQuoteSecrets = SquadReportClient.ScrubSensitiveText(
            "password=abc\"CanaryEmb1 password=abc\\\"CanaryEmb2 {\"token\":\"CanaryEmb4\"}\nAuthorization: Bearer abc\"CanaryEmb3", 600);
        var embeddedQuoteOuterJson = SquadReportClient.ScrubSensitiveText(
            "{\"msg\":\"password=abc\\\"CanaryEmb5\",\"code\":401", 600);
        var paddedTokenOuterJson = SquadReportClient.ScrubSensitiveText(
            "{\"msg\":\"token=CanaryPad1==\",\"code\":401", 600);
        var paddedAuthOuterJson = SquadReportClient.ScrubSensitiveText(
            "{\"msg\":\"Authorization: Bearer CanaryPad2==\",\"code\":401", 600);
        var paddedEscOuterJson = SquadReportClient.ScrubSensitiveText(
            "payload=\"{\\\"msg\\\":\\\"token=CanaryPad3==\\\",\\\"code\\\":401\"", 600);
        var paddedU0022OuterJson = SquadReportClient.ScrubSensitiveText(
            "{\\u0022msg\\u0022:\\u0022error token=CanaryPad4==\\u0022,\\u0022code\\u0022:401", 600);
        var mixedUnclosedBsThenU0022Json = SquadReportClient.ScrubSensitiveText(
            "label=\\\"broken {\\u0022msg\\u0022:\\u0022error token=CanaryPad5==\\u0022,\\u0022code\\u0022:401", 600);
        var u0022OuterUrlJson = SquadReportClient.ScrubSensitiveText(
            "{\\u0022url\\u0022:\\u0022https://example.org/cb?filter==\\u0022,\\u0022code\\u0022:401", 600);
        var inchMarkBeforeQuotedToken = SquadReportClient.ScrubSensitiveText(
            "error display=27\" token=\"CanaryInch1\" and label=\"unclosed token=\"CanaryInch2\" and label=\"unclosed token=\" CanaryInch4\" and label=\"unclosed token=\" CanaryInch5\". and msg=\"token=\" password=\".CanarySib1\" and msg=\"token=\" password=\" CanarySib2\"", 900);
        var emptyTokenQuotedSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=\" status=\"offline\"", 200);
        var emptyTokenSpacedEqSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=\" status= \"offline\"", 200);
        var filledTokenQuotedSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=CanarySib3\" status=\"offline\"", 200);
        var filledTokenSpacedEqSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=CanarySib4\" status= \"offline\"", 200);
        var emptyTokenColonValSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=\" listen= \":443\"", 200);
        var filledTokenColonValSibling = SquadReportClient.ScrubSensitiveText(
            "msg=\"token=CanarySib5\" listen= \":443\"", 200);
        var colonValSiblingCred = SquadReportClient.ScrubCredentials(
            "msg=\"token=\" listen= \":443\" and msg=\"token=CanarySib6\" listen=\":443\"");
        var foldedBase64SpacedElem = SquadReportClient.ScrubSensitiveText(
            "{\"token\": [\"\n  YWJjZA=\", \" CanaryFoldedGap\"]}\n{\"token\": [\"\n  YWI=\", \" Y2Q=\"]}\n{\"token\": [\"\n  YWI=\" , \" Y2Q=\"]}", 400);
        var foldedBase64PaddedCred = SquadReportClient.ScrubCredentials(
            "{\"token\": [\"\n  YWI=\", \" Y2Q=\"]}\n{\"token\": [\"\n  YWI=\" , \" Y2Q=\"]}");
        var foldedQuotedScalarSens = SquadReportClient.ScrubSensitiveText(
            "password=\"\n  YWI=\" and \"secret\": \"\n  Y2Q=\" and password=\"\n  abc=CanaryEqFold\" and Bearer \"\n  YWI=\"", 240);
        var foldedQuotedScalarCred = SquadReportClient.ScrubCredentials(
            "password=\"\n  YWI=\" and \"secret\": \"\n  Y2Q=\" and password=\"\n  abc=CanaryEqFold\" and Bearer \"\n  YWI=\"");
        var foldedArraySiblingSens = SquadReportClient.ScrubSensitiveText(
            "{\"token\": [\"\n  YWI=\" , \" Y2Q=\"], \"code\":401}", 240);
        var foldedArraySiblingCred = SquadReportClient.ScrubCredentials(
            "{\"token\": [\"\n  YWI=\" , \" Y2Q=\"], \"code\":401}");
        var crossLineFoldedQuoteReset = SquadReportClient.ScrubCredentials(
            "label=\"broken token=\n  abc msg=\"token=\" password=\"CanaryCrossRaw\"\n" +
            "label=\\\"broken token=\n  abc msg=\\\"token=\\\" password=\\\"CanaryCrossBs\\\"\n" +
            "label=\\u0022broken token=\n  abc msg=\\u0022token=\\u0022 password=\\u0022CanaryCrossU0022\\u0022");
        var embeddedQuoteCreds = SquadReportClient.ScrubCredentials(
            "password=abc\"CanaryEmb6 token=abc\"def\"CanaryEmb7\nerror display=27\" token=\"CanaryInch3\"");
        var commaUrlQuerySuffix = SquadReportClient.ScrubSensitiveText("https://example.org/cb?x=1,token=abc,code=CanaryCommaSuffix", 500);
        var pathAdjUnquoted = SquadReportClient.ScrubCredentials("https://example.org/path,token=CanaryPathAdj");
        var emptyBearerStack = SquadReportClient.ScrubSensitiveText("Authorization: Bearer\r\n  at Clonedivers.Program.EmptyBearerFrame()", 500);
        var emptyHawkStack = SquadReportClient.ScrubSensitiveText("Authorization: Hawk\r\n  at Clonedivers.Program.EmptyHawkFrame()", 500);
        var schemelessPaddedStack = SquadReportClient.ScrubSensitiveText("Authorization: CanaryRawPadded==\r\n  at Clonedivers.Program.SchemelessFrame()", 500);
        var foldedPaddedPw = SquadReportClient.ScrubCredentials("password =\r\n  CanaryPaddedPw==");
        var escapedSlashUrlSens = SquadReportClient.ScrubSensitiveText("{\"url\":\"https:\\/\\/user:CanaryEscUser@example.org\\/cb?code=CanaryEscQuery\", oops}", 500);
        var digestFoldDiag = SquadReportClient.ScrubSensitiveText("Authorization: Digest\r\n  username=\"alice\",  \r\n  response=\"CanaryDigestFold==\"\r\n  at Clonedivers.Program.DigestFrame()\r\ncrash: survived_digest_fold", 500);
        var digestEmptyDiag = SquadReportClient.ScrubSensitiveText("Authorization: Digest\r\ncrash: survived_empty_digest", 500);
        var digestInlineStack = SquadReportClient.ScrubCredentials("Authorization: Digest username=\"alice\", response=\"CanaryDigestInline==\"\r\n  at Clonedivers.Program.DigestInlineFrame()");
        var emptyPwDiag = SquadReportClient.ScrubSensitiveText("password=\r\ncrash: survived_empty_pw", 500);
        check(!customParamFold.Contains("CanaryHawkMac") && customParamFold.Contains("at Clonedivers.Program.HawkFrame()") && customParamFold.Contains("crash: survived_hawk_param") &&
              !quotedCustomObj.Contains("CanaryObjHawk") && quotedCustomObj.Contains("\"code\": 401") &&
              !unquotedAuthBrace.Contains("CanaryBraceHawk") && unquotedAuthBrace == "{[redacted-credential]}" &&
              !quotedEmptyNextSecret.Contains("CanaryAfterEmptyAuth") &&
              !quotedEmptyUnindentedSecret.Contains("CanaryAfterUnindentedAuth") &&
              quotedEmptyNextCode.Contains("\"code\": 401") &&
              !quotedEmptySameLineSecret.Contains("CanarySameLineAuth") &&
              !quotedSameLineUnquotedSibling.Contains("CanarySameLineUnquotedPw") &&
              !quotedSameLineUnquotedSibling.Contains("CanarySameLinePlainPw") &&
              !quotedSameLineUnquotedSibling.Contains("CanaryQuotedEqVal") &&
              !quotedEmptyIndentedEqSecret.Contains("CanaryIndentedEqSibling") &&
              !containerPrefixSecret.Contains("CanaryBracketPrefix") &&
              !containerPrefixSecret.Contains("CanaryQuotedBracketPrefix") &&
              containerPrefixSecret.Contains("\"code\": 401") &&
              !containerPrefixSecret.Contains("CanaryAuthBracketPrefix") &&
              !unclosedContainerDiag.Contains("CanaryUnclosed") && unclosedContainerDiag.Contains("crash: survived_unclosed_bracket") &&
              !unclosedQuoteDiag.Contains("CanaryUnclosedQuote") && unclosedQuoteDiag.Contains("crash: survived_unclosed_quote") &&
              !unclosedQuoteNextSecret.Contains("CanaryUnclosedFirst") && !unclosedQuoteNextSecret.Contains("CanarySecondLine") &&
              !unclosedQuoteNextSecret.Contains("CanaryUnclosedQuotedKey") && !unclosedQuoteNextSecret.Contains("CanarySecondQuotedKey") &&
              !unclosedDigestDiag.Contains("CanaryUnclosedDigest") && unclosedDigestDiag.Contains("crash: survived_unclosed_digest") &&
              !bareUnclosedSchemeDiag.Contains("CanaryBareUnclosedDigest") && bareUnclosedSchemeDiag.Contains("crash: survived_bare_digest") &&
              !bareUnclosedSchemeDiag.Contains("CanaryBareUnclosedBearer") && bareUnclosedSchemeDiag.Contains("crash: survived_bare_bearer") &&
              bareUnclosedSchemeDiag.Contains("crash: survived_bare_empty_bearer") &&
              !manyUnclosedOut.Contains("CanaryUnclosedBatch") && !manyUnclosedOut.Contains("CanaryEscUnclosedBatch") &&
              !manyUnclosedOut.Contains("CanaryU0022UnclosedBatch") && !manyUnclosedOut.Contains("CanarySingleLineEsc") &&
              !manyUnclosedOut.Contains("CanaryDeepUnclosed") &&
              !manyUnclosedOut.Contains("CanaryOuterEscBatch") && manyUnclosedOut.Contains("crash: survived_batch") &&
              swUnclosed.Elapsed.TotalMilliseconds < 300 &&
              !quotedAssignLikeValues.Contains("CanaryEqVal") && !quotedAssignLikeValues.Contains("CanaryColonVal") &&
              !unquotedAuthContainers.Contains("CanaryAuthArr") && !unquotedAuthContainers.Contains("CanaryAuthObj") &&
              !unquotedAuthContainers.Contains("CanaryBearerArr") && !unquotedAuthContainers.Contains("CanaryHawkArr") &&
              !semiUrlQuerySuffix.Contains("CanarySemiSuffix") &&
              !semiBracketUrlQuerySuffix.Contains("Canary") &&
              semiBracketUrlQuerySuffix.Contains("crash: retained_after_bracket_apostrophe") &&
              semiBracketUrlQuerySuffix.Contains("crash: retained_after_semi_bracket_apostrophe") &&
              semiBracketUrlQuerySuffix.Contains("crash: retained_after_bracket_assign") &&
              semiBracketUrlQuerySuffix.Contains("crash: retained_after_semi_bracket_assign") &&
              semiBracketUrlQuerySuffix.Contains("crash: retained_after_spaced_bracket") &&
              !manyUnclosedUrlBrackets.Contains("CanaryUrlBatchTail") &&
              manyUnclosedUrlBrackets.Contains("crash: survived_url_bracket_batch") &&
              swUnclosedUrlBrackets.Elapsed.TotalMilliseconds < 200 &&
              !inlineJsonUrlQuery.Contains("Canary") &&
              inlineJsonUrlQuery.Contains("crash: retained_json_url1") &&
              inlineJsonUrlQuery.EndsWith("{<url-redacted>}", StringComparison.Ordinal) &&
              !inlineJsonUrlKeepPath.Contains("Canary") &&
              inlineJsonUrlKeepPath == "Redirect https://example.org/cb?[query omitted] and https://example.org/cb?[query omitted] and https://example.org/cb?[query omitted] and {https://example.org/cb?[query omitted]}" &&
              externalSemiJsonDiag == "<url-redacted>,{\"error\":500}; crash: retained" &&
              externalColonJsonDiag == "<url-redacted>,{\"error\":500}: crash: retained" &&
              externalSemiJsonCred == "https://example.org/cb?[query omitted],{\"error\":500}; crash: retained and https://example.org/cb?[query omitted],{\"error\":500}: crash: retained" &&
              trailingMultiContainerEofSens == "<url-redacted>" &&
              trailingMultiContainerEofCred == "https://example.org/cb?[query omitted]" &&
              truncatedChainSens == "<url-redacted> and <url-redacted> and <url-redacted>" &&
              truncatedChainCred == "https://example.org/cb?[query omitted] and https://example.org/cb?[query omitted] and https://example.org/cb?[query omitted]" &&
              manySemiBrackets == "https://example.org/cb?[query omitted]" &&
              swSemiBracketChain.Elapsed.TotalMilliseconds < 150 &&
              chainThenSemiExtJsonSens == "<url-redacted>;{\"error\":500}: crash: retained" &&
              chainThenSemiExtJsonCred == "https://example.org/cb?[query omitted];{\"error\":500}: crash: retained" &&
              !nbspSecrets.Contains("Canary") &&
              !nbspCredentials.Contains("Canary") &&
              !embeddedQuoteSecrets.Contains("Canary") &&
              embeddedQuoteSecrets.Contains("{\"token\":\"[redacted-credential]\"}", StringComparison.Ordinal) &&
              !embeddedQuoteOuterJson.Contains("Canary") &&
              embeddedQuoteOuterJson.EndsWith(",\"code\":401", StringComparison.Ordinal) &&
              !paddedTokenOuterJson.Contains("Canary") &&
              paddedTokenOuterJson == "{\"msg\":\"[redacted-credential]\",\"code\":401" &&
              !paddedAuthOuterJson.Contains("Canary") &&
              paddedAuthOuterJson == "{\"msg\":\"[redacted-credential]\",\"code\":401" &&
              !paddedEscOuterJson.Contains("Canary") &&
              paddedEscOuterJson.EndsWith("\\\"code\\\":401\"", StringComparison.Ordinal) &&
              !paddedU0022OuterJson.Contains("Canary") &&
              paddedU0022OuterJson.EndsWith(",\\u0022code\\u0022:401", StringComparison.Ordinal) &&
              !mixedUnclosedBsThenU0022Json.Contains("Canary") &&
              mixedUnclosedBsThenU0022Json.EndsWith(",\\u0022code\\u0022:401", StringComparison.Ordinal) &&
              u0022OuterUrlJson.EndsWith(",\\u0022code\\u0022:401", StringComparison.Ordinal) &&
              !inchMarkBeforeQuotedToken.Contains("Canary") &&
              inchMarkBeforeQuotedToken.StartsWith("error display=27\" [redacted-credential]", StringComparison.Ordinal) &&
              emptyTokenQuotedSibling == "msg=\"token=\" status=\"offline\"" &&
              emptyTokenSpacedEqSibling == "msg=\"token=\" status= \"offline\"" &&
              filledTokenQuotedSibling == "msg=\"[redacted-credential]\" status=\"offline\"" &&
              filledTokenSpacedEqSibling == "msg=\"[redacted-credential]\" status= \"offline\"" &&
              emptyTokenColonValSibling == "msg=\"token=\" listen= \":443\"" &&
              filledTokenColonValSibling == "msg=\"[redacted-credential]\" listen= \":443\"" &&
              colonValSiblingCred == "msg=\"token=\" listen= \":443\" and msg=\"[redacted-credential]\" listen=\":443\"" &&
              !foldedBase64SpacedElem.Contains("Canary") &&
              !foldedBase64SpacedElem.Contains("YWI=") &&
              !foldedBase64SpacedElem.Contains("Y2Q=") &&
              !foldedBase64PaddedCred.Contains("YWI=") &&
              !foldedBase64PaddedCred.Contains("Y2Q=") &&
              foldedQuotedScalarSens == "[redacted-credential] and \"secret\":\"[redacted-credential]\" and [redacted-credential] and Bearer [redacted]" &&
              foldedQuotedScalarCred == "[redacted-credential] and \"secret\":\"[redacted-credential]\" and [redacted-credential] and Bearer [redacted]" &&
              foldedArraySiblingSens == "{\"token\":\"[redacted-credential]\", \"code\":401}" &&
              foldedArraySiblingCred == "{\"token\":\"[redacted-credential]\", \"code\":401}" &&
              !crossLineFoldedQuoteReset.Contains("Canary") &&
              !embeddedQuoteCreds.Contains("Canary") &&
              !commaUrlQuerySuffix.Contains("CanaryCommaSuffix") &&
              !pathAdjUnquoted.Contains("CanaryPathAdj") &&
              emptyBearerStack.Contains("at Clonedivers.Program.EmptyBearerFrame()") &&
              emptyHawkStack.Contains("at Clonedivers.Program.EmptyHawkFrame()") &&
              !schemelessPaddedStack.Contains("CanaryRawPadded") && schemelessPaddedStack.Contains("at Clonedivers.Program.SchemelessFrame()") &&
              !foldedPaddedPw.Contains("CanaryPaddedPw") &&
              !escapedSlashUrlSens.Contains("CanaryEscUser") && !escapedSlashUrlSens.Contains("CanaryEscQuery") &&
              !digestFoldDiag.Contains("CanaryDigestFold") && digestFoldDiag.Contains("at Clonedivers.Program.DigestFrame()") && digestFoldDiag.Contains("crash: survived_digest_fold") &&
              digestEmptyDiag.Contains("crash: survived_empty_digest") &&
              !digestInlineStack.Contains("CanaryDigestInline") && digestInlineStack.Contains("at Clonedivers.Program.DigestInlineFrame()") &&
              emptyPwDiag.Contains("crash: survived_empty_pw"),
              "folded/quoted custom-param and Digest headers, quoted empty headers before sibling properties, unquoted container delimiters, and JSON-escaped URLs scrub secrets and preserve structure");

        var triageRoot = Path.Combine(Path.GetTempPath(), "clonedivers-triage-multiline-" + Guid.NewGuid().ToString("N"));
        try
        {
            var sessionDir = Path.Combine(triageRoot, "logs", "sessions", "0123456789abcdef0123456789abcdef");
            Directory.CreateDirectory(Path.Combine(sessionDir, "game"));
            File.WriteAllText(Path.Combine(sessionDir, "result.json"), "{\"gameExitCode\":1,\"status\":\"failed\"}");
            var foldedSchemesLog = string.Concat(new[] { "Bearer", "Basic", "Negotiate", "Token", "ApiKey", "Hawk" }
                .Select(s => $"Authorization: {s}\r\n  error_Canary{s}Fold\r\nAuthorization: {s}\r\n"));
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"),
                "error: auth payload {\n  \"token\":\n    \"error_CanaryJson\",\n  \"code\": 401\n}\n\"api_secret\": [\n  \"error_CanaryArr1\",\n  {\"v\": \"error_CanaryArr2\"}\n]\npassword =\n  error_CanaryPlain\n" +
                foldedSchemesLog +
                "error: diagnostic_after_empty_schemes\npassword=abc[error_CanaryUnclosedTriage\nAuthorization: Digest username=\"alice\",\r\n  response=\"error_CanaryDigest\"\ncrash: unexpected fault\n");
            var endToEndTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var endToEndDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, endToEndTriage);
            var endToEndCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), endToEndTriage));
            var triageJoined = string.Join("\n", endToEndTriage.RelevantLogLines);
            check(endToEndTriage.Kind == CrashKind.UnexpectedCrash &&
                  endToEndCrash.LogTail != null &&
                  new[] { triageJoined, endToEndDiscord, endToEndCrash.LogTail }.All(outText =>
                      !outText.Contains("CanaryJson") &&
                      !outText.Contains("CanaryArr1") &&
                      !outText.Contains("CanaryArr2") &&
                      !outText.Contains("CanaryPlain") &&
                      !outText.Contains("CanaryBearerFold") &&
                      !outText.Contains("CanaryBasicFold") &&
                      !outText.Contains("CanaryNegotiateFold") &&
                      !outText.Contains("CanaryTokenFold") &&
                      !outText.Contains("CanaryApiKeyFold") &&
                      !outText.Contains("CanaryHawkFold") &&
                      !outText.Contains("CanaryDigest") &&
                      !outText.Contains("CanaryUnclosedTriage") &&
                      outText.Contains("diagnostic_after_empty_schemes") &&
                      outText.Contains("crash: unexpected fault")),
                  "end-to-end CrashTriage, DiscordReportFormatter, and SquadReportClient scrub multiline JSON, containers, plain assignments, and all folded auth schemes while retaining diagnostic lines");

            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"),
                "error: semi_url https://example.org/cb?x=1;password='private CanaryTriageComb1';code=CanaryTriageAfterSemi1\n" +
                "error: comma_url https://example.org/cb?x=1,token=\"private CanaryTriageComb2\",code=CanaryTriageAfterComma2\n" +
                "error: esc_url {\"url\":\"https://example.org/cb?x=1;password=\\\"private CanaryTriageEscPw\\\";code=CanaryTriageAfterEscPw\", oops}\n" +
                "crash: survived_triage_url_tail\n");
            var urlTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var urlDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, urlTriage);
            var urlCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), urlTriage));
            var urlTriageJoined = string.Join("\n", urlTriage.RelevantLogLines);
            check(urlTriage.Kind == CrashKind.UnexpectedCrash &&
                  urlCrash.LogTail != null &&
                  urlTriageJoined.Contains("https://example.org/cb?[query omitted]") &&
                  urlDiscord.Contains("<url-redacted>") && !urlDiscord.Contains("[query omitted]") &&
                  urlCrash.LogTail.Contains("<url-redacted>") && !urlCrash.LogTail.Contains("[query omitted]") &&
                  new[] { urlTriageJoined, urlDiscord, urlCrash.LogTail }.All(outText =>
                      !outText.Contains("CanaryTriageComb1") &&
                      !outText.Contains("CanaryTriageAfterSemi1") &&
                      !outText.Contains("CanaryTriageComb2") &&
                      !outText.Contains("CanaryTriageAfterComma2") &&
                      !outText.Contains("CanaryTriageEscPw") &&
                      !outText.Contains("CanaryTriageAfterEscPw") &&
                      outText.Contains("error: semi_url") &&
                      outText.Contains("error: comma_url") &&
                      outText.Contains("error: esc_url") &&
                      outText.Contains("crash: survived_triage_url_tail")),
                  "end-to-end CrashTriage, DiscordReportFormatter, and SquadReportClient redact quoted semicolon/comma/escaped-JSON URL queries and trailing query parameters while retaining all four diagnostic lines");

            var prettyJsonLog =
                "{\"description\": \"" + new string('x', 300) + "\", \"token\": \"CanaryPrettyJsonSecret\", \"message\":\n" +
                "  \"crash: device lost\",\n" +
                "  \"p1\": 1,\n  \"p2\": 2,\n  \"p3\": 3,\n  \"p4\": 4,\n  \"p5\": 5,\n  \"p6\": 6,\n  \"p7\": 7,\n  \"p8\": 8\n" +
                "}\n";
            using var parsedPrettyCred = System.Text.Json.JsonDocument.Parse(SquadReportClient.ScrubCredentials(prettyJsonLog));
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), prettyJsonLog);
            var prettyTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var prettyDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, prettyTriage);
            var prettyCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), prettyTriage));
            var prettyDirectCrash = SquadReportClient.SanitizeCrashReport(
                new SquadCrashReport("Rex", "2.6.0", 1, "UnexpectedCrash", "Unexpected", LogTail: prettyJsonLog));
            var prettyTriageJoined = string.Join("\n", prettyTriage.RelevantLogLines);
            check(prettyTriage.Kind == CrashKind.UnexpectedCrash &&
                  parsedPrettyCred.RootElement.GetProperty("message").GetString() == "crash: device lost" &&
                  prettyCrash.LogTail != null &&
                  prettyDirectCrash.LogTail != null &&
                  new[] { prettyTriageJoined, prettyDiscord, prettyCrash.LogTail, prettyDirectCrash.LogTail }.All(outText =>
                      !outText.Contains("CanaryPrettyJsonSecret") &&
                      outText.Contains("crash: device lost")),
                  "pretty-printed multiline JSON preserves value-line breaks and diagnostic prioritization across 8+ trailing properties");

            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"),
                "Loading default settings\nAccess violation at game.dll\n");
            var avTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var avDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, avTriage);
            var avCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), avTriage));
            var avTriageJoined = string.Join("\n", avTriage.RelevantLogLines);
            check(avTriage.Kind == CrashKind.UnexpectedCrash &&
                  avCrash.LogTail != null &&
                  new[] { avTriageJoined, avDiscord, avCrash.LogTail }.All(outText =>
                      !outText.Contains("Loading default settings", StringComparison.Ordinal) &&
                      outText.Contains("Access violation at game.dll", StringComparison.Ordinal)),
                  "diagnostic line prioritization recognizes engine crash evidence and does not false-match 'default' on substring 'fault'");

            var stackLog = "Loading default settings\nSystem.InvalidOperationException: boom\n  at Clonedivers.Program.Main()\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), stackLog);
            var stackTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var stackDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, stackTriage);
            var stackCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), stackTriage));
            var stackDirectCrash = SquadReportClient.SanitizeCrashReport(new SquadCrashReport(
                "Rex", "2.6.0", 1, "crash", "boom", LogTail: stackLog));
            var stackTriageJoined = string.Join("\n", stackTriage.RelevantLogLines);
            check(stackCrash.LogTail != null &&
                  stackDirectCrash.LogTail != null &&
                  new[] { stackTriageJoined, stackDiscord, stackCrash.LogTail, stackDirectCrash.LogTail }.All(outText =>
                      !outText.Contains("Loading default settings", StringComparison.Ordinal) &&
                      outText.Contains("System.InvalidOperationException: boom", StringComparison.Ordinal) &&
                      outText.Contains("at Clonedivers.Program.Main()", StringComparison.Ordinal)),
                  "diagnostic line prioritization retains adjacent stack frames across triage, Discord, and crash uploads");

            var deepFrames = "  at Example.ThrowException()\n" +
                string.Join("\n", Enumerable.Range(1, 10).Select(i => $"  at Clonedivers.Program.Step{i}()"));
            var deepStackLog = $"Loading default settings\nSystem.InvalidOperationException: deep boom\n{deepFrames}\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), deepStackLog);
            var deepTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var deepDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, deepTriage);
            var deepDirectCrash = SquadReportClient.SanitizeCrashReport(new SquadCrashReport(
                "Rex", "2.6.0", 1, "crash", "deep boom", LogTail: deepStackLog));
            var deepTriageJoined = string.Join("\n", deepTriage.RelevantLogLines);
            check(deepTriage.RelevantLogLines.Count == 8 &&
                  deepDirectCrash.LogTail != null &&
                  new[] { deepTriageJoined, deepDiscord, deepDirectCrash.LogTail }.All(outText =>
                      outText.Contains("System.InvalidOperationException: deep boom", StringComparison.Ordinal) &&
                      outText.Contains("at Example.ThrowException()", StringComparison.Ordinal) &&
                      outText.Contains("at Clonedivers.Program.Step1()", StringComparison.Ordinal)),
                  "deep stack traces with exception-named frames fill the line budget without evicting the matched exception header");

            var twoDiagLog =
                "System.InvalidOperationException: first failure\n" +
                "  at First.Step1()\n" +
                "  at First.Step2()\n" +
                "  at First.Step3()\n" +
                "  at First.Step4()\n" +
                "  at First.Step5()\n" +
                "System.IO.IOException: second failure\n" +
                "  at Second.Step1()\n" +
                "  at Second.Step2()\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), twoDiagLog);
            var twoTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var twoDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, twoTriage);
            var twoDirectCrash = SquadReportClient.SanitizeCrashReport(new SquadCrashReport(
                "Rex", "2.6.0", 1, "crash", "second failure", LogTail: twoDiagLog));
            check(twoTriage.RelevantLogLines.Count == 8 &&
                  twoTriage.RelevantLogLines[0] == "System.InvalidOperationException: first failure" &&
                  twoDiscord.Contains("System.InvalidOperationException: first failure", StringComparison.Ordinal) &&
                  !twoDiscord.Contains("at First.", StringComparison.Ordinal) &&
                  twoDiscord.Contains("System.IO.IOException: second failure", StringComparison.Ordinal) &&
                  twoDiscord.Contains("at Second.Step1()", StringComparison.Ordinal) &&
                  twoDirectCrash.LogTail != null &&
                  twoDirectCrash.LogTail.StartsWith("System.InvalidOperationException: first failure\n", StringComparison.Ordinal),
                  "multiple independent diagnostics retain earlier exception headers and never leave orphaned stack frames");

            var bannerFrames = string.Join("\n", Enumerable.Range(1, 8).Select(i => $"  at Clonedivers.Program.BannerFrame{i}()"));
            var bannerStackLog = $"Loading default settings\n--- Crash report ---\n{bannerFrames}\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), bannerStackLog);
            var bannerTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var bannerDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, bannerTriage);
            var bannerSessionCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), bannerTriage));
            var bannerDirectCrash = SquadReportClient.SanitizeCrashReport(new SquadCrashReport(
                "Rex", "2.6.0", 1, "crash", "banner", LogTail: bannerStackLog));
            check(bannerTriage.RelevantLogLines.Count == 8 &&
                  bannerTriage.RelevantLogLines[0] == "--- Crash report ---" &&
                  bannerSessionCrash.LogTail != null &&
                  bannerDirectCrash.LogTail != null &&
                  new[] { string.Join("\n", bannerTriage.RelevantLogLines), bannerDiscord, bannerSessionCrash.LogTail, bannerDirectCrash.LogTail }.All(outText =>
                      !outText.Contains("Loading default settings", StringComparison.Ordinal) &&
                      outText.Contains("--- Crash report ---", StringComparison.Ordinal) &&
                      outText.Contains("at Clonedivers.Program.BannerFrame1()", StringComparison.Ordinal)),
                  "section banner headers preceding 8+ stack frames are retained instead of misclassified as frames");

            var laterSixFrames = string.Join("\n", Enumerable.Range(1, 6).Select(i => $"  at Later.Frame{i}()"));
            var nonKeywordTwoBlockLog =
                "Loading default settings\n" +
                "--- Backtrace ---\n" +
                "  at Early.Frame1()\n" +
                "System.IO.IOException: later boom\n" +
                $"{laterSixFrames}\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), nonKeywordTwoBlockLog);
            var btTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var btSessionRaw = SquadReportClient.BuildCrashReportFromSession(new SquadSessionReport("Rex", "2.6.0", 1), btTriage);
            var btSessionSanitized = SquadReportClient.SanitizeCrashReport(btSessionRaw);
            var btDirectOnce = SquadReportClient.SanitizeCrashReport(new SquadCrashReport(
                "Rex", "2.6.0", 1, "crash", "later boom", LogTail: nonKeywordTwoBlockLog));
            var btDirectTwice = SquadReportClient.SanitizeCrashReport(btDirectOnce);
            var btDiscordShortLog =
                "Loading default settings\n" +
                "--- Backtrace ---\n" +
                "  at Early.Frame1()\n" +
                "System.IO.IOException: later boom\n" +
                "  at Later.Frame1()\n" +
                "  at Later.Frame2()\n";
            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"), btDiscordShortLog);
            var btShortTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var btShortDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, btShortTriage);
            check(btTriage.RelevantLogLines.Count == 8 &&
                  btTriage.RelevantLogLines[0] == "--- Backtrace ---" &&
                  btSessionRaw.LogTail != null &&
                  btSessionSanitized.LogTail != null &&
                  btDirectOnce.LogTail != null &&
                  btDirectTwice.LogTail != null &&
                  new[] { btSessionRaw.LogTail, btSessionSanitized.LogTail, btDirectOnce.LogTail, btDirectTwice.LogTail }.All(tail =>
                      !tail.Contains("Loading default settings", StringComparison.Ordinal) &&
                      tail.StartsWith("--- Backtrace ---\nSystem.IO.IOException: later boom\n", StringComparison.Ordinal) &&
                      tail.Split('\n').Length == 8) &&
                  !btShortDiscord.Contains("Loading default settings", StringComparison.Ordinal) &&
                  !btShortDiscord.Contains("at Early.Frame1()", StringComparison.Ordinal) &&
                  btShortDiscord.Contains("--- Backtrace ---", StringComparison.Ordinal) &&
                  btShortDiscord.Contains("System.IO.IOException: later boom", StringComparison.Ordinal),
                  "non-keyword stack headers selected in pass 1 survive subsequent session, sanitization, and Discord passes");

            File.WriteAllText(Path.Combine(sessionDir, "game", "modloader.log"),
                "passt installation verified\nE_OUTOFMEMORY (0x8007000e)\n");
            var oomTriage = CrashTriage.AnalyzeLastSession(triageRoot, null, "auto");
            var oomDiscord = DiscordReportFormatter.Format("2.6.0", "r31-test", "clonedivers", "mixed-droids", true, true, "auto", "full", hw, triageRoot, oomTriage);
            var oomSessionCrash = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(
                new SquadSessionReport("Rex", "2.6.0", 1), oomTriage));
            check(oomTriage.Kind == CrashKind.UnexpectedCrash &&
                  oomTriage.RelevantLogLines.Count == 2 &&
                  oomSessionCrash.LogTail != null &&
                  new[] { string.Join("\n", oomTriage.RelevantLogLines), oomDiscord, oomSessionCrash.LogTail }.All(outText =>
                      outText.Contains("passt installation verified", StringComparison.Ordinal) &&
                      outText.Contains("E_OUTOFMEMORY (0x8007000e)", StringComparison.Ordinal)),
                  "unattributed E_OUTOFMEMORY (0x8007000e) is retained alongside prerequisite lines without changing VRAM classification");
        }
        finally
        {
            try { Directory.Delete(triageRoot, recursive: true); } catch { }
        }
        check(!SquadReportClient.ScrubCredentials("password=[ {\"v\":\"Canary42\"} ]").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password=[ {\"v\":\"Canary42\"} ]", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password: {\"a\":\"Canary42\"}").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("password: [ {\"v\":\"Canary42\"} ]").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("password: [ {\"v\":\"Canary42\"} ]", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("token = [\"Canary42\"]").Contains("Canary42"),
              "redacts unspaced and spaced container secret assignments");
        check(!SquadReportClient.ScrubCredentials("payload=\"{\\\"token\\\":\\\"Canary42\\\"}\"").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("payload=\"{\\\"token\\\":\\\"Canary42\\\"}\"", 240).Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("payload=\"{\\\"token\\\":[\\\"Canary42\\\"],\\\"code\\\":401}\"").Contains("Canary42") &&
              SquadReportClient.ScrubCredentials("payload=\"{\\\"token\\\":[\\\"Canary42\\\"],\\\"code\\\":401}\"").Contains("\\\"code\\\":401"),
              "redacts quoted serialized JSON secrets while preserving sibling properties");
        check(!SquadReportClient.ScrubSensitiveText("url=https://example.com/cb?code=Canary42", 240).Contains("Canary42"),
              "redacts url=... query parameter secrets");
        check(!SquadReportClient.ScrubCredentials("{\"bad\":\"\\uD800\",\"token\":\"Canary42\"}").Contains("Canary42") &&
              !SquadReportClient.ScrubSensitiveText("{\"bad\":\"\\uD800\",\"token\":\"Canary42\"}", 1000).Contains("Canary42"),
              "redacts secrets when sibling JSON string contains lone Unicode surrogate");
        check(SquadReportClient.ScrubSensitiveText("{\"message\":\"long\"}", 1) == "" &&
              SquadReportClient.ScrubSensitiveText("[\"long\"]", 1) == "",
              "ScrubSensitiveText returns empty string for maxLength=1 on top-level JSON");
        check(!SquadReportClient.ScrubCredentials("{\\\"access_token\\\":[12345],\\\"code\\\":401}").Contains("12345") &&
              SquadReportClient.ScrubCredentials("{\\\"access_token\\\":[12345],\\\"code\\\":401}").Contains("\\\"code\\\":401") &&
              !SquadReportClient.ScrubCredentials("{\\\"authorization\\\":12345,\\\"code\\\":401}").Contains("12345") &&
              SquadReportClient.ScrubCredentials("{\\\"authorization\\\":12345,\\\"code\\\":401}") == "{\\\"authorization\\\":\\\"[redacted-credential]\\\",\\\"code\\\":401}" &&
              SquadReportClient.ScrubCredentials("{\\\"authorization\\\":12345}") == "{\\\"authorization\\\":\\\"[redacted-credential]\\\"}" &&
              SquadReportClient.ScrubCredentials("{\\\"authorization\\\":Bearer Canary42,\\\"code\\\":401}") == "{\\\"authorization\\\":\\\"[redacted-credential]\\\",\\\"code\\\":401}" &&
              !SquadReportClient.ScrubCredentials("\"authorization\": Digest username=\"alice\", realm=\"test\", response=\"Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("Digest username*=UTF-8''alice, response=\"Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("\"authorization\": Digest username*=UTF-8''alice, response=\"Canary42\"").Contains("Canary42") &&
              !SquadReportClient.ScrubCredentials("{\\\"authorization\\\":Digest username*=UTF-8''alice, response=\\\"Canary42\\\", \\\"code\\\":401}").Contains("Canary42") &&
              SquadReportClient.ScrubCredentials("{\\\"authorization\\\":Digest username*=UTF-8''alice, response=\\\"Canary42\\\", \\\"code\\\":401}").Contains("\\\"code\\\":401") &&
              !SquadReportClient.ScrubCredentials("{\\\"authorization\\\":Digest username=\\\"alice\\\", qop=auth, response=\\\"Canary42\\\", \\\"code\\\":401}").Contains("Canary42") &&
              SquadReportClient.ScrubCredentials("{\\\"authorization\\\":Digest username=\\\"alice\\\", qop=auth, response=\\\"Canary42\\\", \\\"code\\\":401}").Contains("\\\"code\\\":401"),
              "redacts backslash-escaped JSON container and authorization values while preserving closing delimiters and code=401");
        check(!SquadReportClient.ScrubSensitiveText("{\\u0022token\\u0022:{\\u0022nested\\u0022:\\u0022Canary42\\u0022},\\u0022code\\u0022:401}", 1000).Contains("Canary42"),
              "redacts \\u0022-escaped JSON container values");
        check(ValidJsonWithout("{\"token\":\"Canary1\",\"token\":[\"Canary2\"],\"dup\":1,\"dup\":2,\"code\":401}", 401, "Canary1", "Canary2"),
              "redacts duplicate JSON object secret keys while preserving valid JSON");

        var deepJson120 = new string('[', 120) + "76561198012345678" + new string(']', 120);
        var scrubbedDeep120 = SquadReportClient.ScrubSensitiveText(deepJson120, 2000);
        using (var _ = System.Text.Json.JsonDocument.Parse(scrubbedDeep120, new JsonDocumentOptions { MaxDepth = 200 }))
        {
            check(!scrubbedDeep120.Contains("76561198012345678") && scrubbedDeep120.Contains("\"<steam-id>\""),
                  "ScrubSensitiveText preserves valid JSON across >32 (120) nested container levels with numeric Steam IDs");
        }

        var numericSteamAndUrlJson = System.Text.Json.JsonSerializer.Serialize(new
        {
            steamId = 76561198012345678L,
            url = "https://example.com/callback?state=ok&secretParam=Canary42",
            code = 401
        });
        var scrubbedSteamUrlJson = SquadReportClient.ScrubSensitiveText(numericSteamAndUrlJson, 1000);
        using (var parsedSteamUrl = System.Text.Json.JsonDocument.Parse(scrubbedSteamUrlJson))
        {
            check(!scrubbedSteamUrlJson.Contains("76561198012345678") &&
                  !scrubbedSteamUrlJson.Contains("Canary42") &&
                  parsedSteamUrl.RootElement.GetProperty("code").GetInt32() == 401,
                  "ScrubSensitiveText preserves valid JSON on numeric Steam IDs and \\u0026-escaped URL query strings");
        }
        check(!SquadReportClient.ScrubSensitiveText("Prefix {\"url\":\"https://example.com/cb?a=1\\u0026token=Canary42\"}", 1000).Contains("Canary42"),
              "ScrubSensitiveText redacts \\u0026 URL query tails in non-JSON prefixed log lines");
        var truncatedJson = SquadReportClient.ScrubSensitiveText("{\"message\":\"" + new string('x', 500) + "\"}", 60);
        var truncatedArr = SquadReportClient.ScrubSensitiveText("[\"item1\",\"item2\",\"item3\"]", 10);
        var truncatedStrScalar = SquadReportClient.ScrubSensitiveText("\"Bearer abc\\u002BCanary42 and long tail " + new string('z', 60) + "\"", 28);
        var truncatedEscStrScalar = SquadReportClient.ScrubSensitiveText("\"hello\\nworld\"", 8);
        var truncatedNumScalar = SquadReportClient.ScrubSensitiveText("123.45", 4);
        var truncatedSteamScalar = SquadReportClient.ScrubSensitiveText("76561198012345678", 240);
        var truncatedBoolTooShort = SquadReportClient.ScrubSensitiveText("true", 2);
        var truncatedNegTooShort = SquadReportClient.ScrubSensitiveText("-5", 1);
        var mixedTruncObj = SquadReportClient.ScrubSensitiveText("Prefix {\"x\":1}", 12);
        var mixedTruncTight = SquadReportClient.ScrubSensitiveText("Prefix {\"x\":1}", 8);
        var mixedTruncTwo = SquadReportClient.ScrubSensitiveText("Prefix {\"x\":1} Mid [1,2,3,4]", 23);
        using (var _ = System.Text.Json.JsonDocument.Parse(truncatedJson))
        using (var _2 = System.Text.Json.JsonDocument.Parse(truncatedArr))
        using (var _3 = System.Text.Json.JsonDocument.Parse(truncatedStrScalar))
        using (var _4 = System.Text.Json.JsonDocument.Parse(truncatedEscStrScalar))
        using (var _5 = System.Text.Json.JsonDocument.Parse(truncatedNumScalar))
        using (var _6 = System.Text.Json.JsonDocument.Parse(truncatedSteamScalar))
        using (var _7 = System.Text.Json.JsonDocument.Parse(mixedTruncObj["Prefix ".Length..]))
        using (var _8 = System.Text.Json.JsonDocument.Parse(mixedTruncTwo.Substring("Prefix ".Length, 7)))
        using (var _9 = System.Text.Json.JsonDocument.Parse(mixedTruncTwo["Prefix {\"x\":1} Mid ".Length..]))
        {
            check(truncatedJson.Length <= 60 &&
                  truncatedArr == "[]" &&
                  truncatedStrScalar.Length <= 28 && !truncatedStrScalar.Contains("Canary42") &&
                  truncatedEscStrScalar == "\"hello\"" &&
                  truncatedNumScalar == "123" &&
                  truncatedSteamScalar == "\"<steam-id>\"" &&
                  truncatedBoolTooShort == "" &&
                  truncatedNegTooShort == "" &&
                  mixedTruncObj == "Prefix {}" &&
                  mixedTruncTight == "Prefix " &&
                  mixedTruncTwo == "Prefix {\"x\":1} Mid []",
                  "ScrubSensitiveText preserves valid JSON across truncated top-level containers, top-level scalars, and mixed-text JSON spans");
        }
        var mixedUrlPipeJson = SquadReportClient.ScrubSensitiveText("https://example.org?q=x|{\"code\":401,\"token\":\"Canary42\"}", 240);
        var mixedUrlPipeTrunc = SquadReportClient.ScrubSensitiveText("https://example.org?q=x|{\"code\":401,\"msg\":\"longtail\"}", 20);
        var mixedUrlCommaArr = SquadReportClient.ScrubSensitiveText("https://example.org?fields=a,b&code=Canary42,[1,2]", 240);
        var mixedUrlCommaObj = SquadReportClient.ScrubSensitiveText("https://example.org?fields=a,b&code=Canary42,{\"x\":1,\"token\":\"CanaryObj42\"}", 240);
        using (var _10 = System.Text.Json.JsonDocument.Parse(mixedUrlPipeJson["<url-redacted>|".Length..]))
        using (var _11 = System.Text.Json.JsonDocument.Parse(mixedUrlPipeTrunc["<url-redacted>|".Length..]))
        using (var _12 = System.Text.Json.JsonDocument.Parse(mixedUrlCommaArr["<url-redacted>,".Length..]))
        using (var _13 = System.Text.Json.JsonDocument.Parse(mixedUrlCommaObj["<url-redacted>,".Length..]))
        {
            check(!mixedUrlPipeJson.Contains("Canary42") &&
                  mixedUrlPipeJson.StartsWith("<url-redacted>|{", StringComparison.Ordinal) &&
                  mixedUrlPipeTrunc == "<url-redacted>|{}" &&
                  mixedUrlCommaArr == "<url-redacted>,[1,2]" &&
                  !mixedUrlCommaObj.Contains("Canary") &&
                  mixedUrlCommaObj.StartsWith("<url-redacted>,{\"x\":1,", StringComparison.Ordinal),
                  "ScrubSensitiveText stops URL query redaction before delimiter-separated adjacent JSON and tracks its JsonSpan");
        }
        static string BuildAdversarialPayload(int unit) =>
            "token=\"" + new string('\\', unit * 2) + " Bearer \"" + new string('a', unit * 2)
            + new string('{', unit * 2) + string.Concat(Enumerable.Repeat("a.b.", unit))
            + string.Concat(Enumerable.Repeat("token[", unit))
            + string.Concat(Enumerable.Repeat("https://", unit))
            + string.Concat(Enumerable.Repeat("{\\\"x\\\":[", unit / 2))
            + string.Concat(Enumerable.Repeat("token=[\\'a], ", unit / 2))
            + string.Concat(Enumerable.Repeat("\\\"token\\\":[\\'a], ", unit / 2)) + "\""
            + " password=[\\'" + string.Concat(Enumerable.Repeat("\\'", unit))
            + " password=Canary42";
        _ = SquadReportClient.ScrubSensitiveText(BuildAdversarialPayload(64), 10000);
        var swSmall = System.Diagnostics.Stopwatch.StartNew();
        var outSmall = SquadReportClient.ScrubSensitiveText(BuildAdversarialPayload(1000), 500000);
        swSmall.Stop();
        var swLarge = System.Diagnostics.Stopwatch.StartNew();
        var outLarge = SquadReportClient.ScrubSensitiveText(BuildAdversarialPayload(4000), 500000);
        swLarge.Stop();
        double smallMs = Math.Max(0.25, swSmall.Elapsed.TotalMilliseconds);
        double largeMs = swLarge.Elapsed.TotalMilliseconds;
        check(largeMs < 200 && largeMs <= Math.Max(15.0, smallMs * 9.0) &&
              !outSmall.Contains("Canary42") && !outLarge.Contains("Canary42") &&
              outLarge.Contains("a.b.", StringComparison.Ordinal),
              $"ScrubSensitiveText scales linearly from 1x ({swSmall.Elapsed.TotalMilliseconds:F2} ms) to 4x ({largeMs:F2} ms) malformed input without timeout fallback");
        check(SquadReportClient.ScrubSensitiveText(new string('a', 160)).Contains("<hex-redacted>"), "redacts a 160-character Steam ticket");
        TestSanitizerFuzz(check);
        var scrubbedSquad = SquadReportClient.ScrubSensitiveText("Failed loading C:/Users/ForwardAlice/AppData and /Users/MacBob/Library");
        var scrubbedTriage = CrashTriage.SanitizeLogLine("Fault at C:/Users/ForwardAlice/HellForge and /Users/MacBob/HellForge");
        check(fwdDiscord1.Contains("C:/Users/<user>/HellForge", StringComparison.Ordinal) &&
              !fwdDiscord1.Contains("ForwardAlice", StringComparison.Ordinal) &&
              fwdDiscord2.Contains("/Users/<user>/HellForge", StringComparison.Ordinal) &&
              !fwdDiscord2.Contains("MacBob", StringComparison.Ordinal) &&
              !scrubbedSquad.Contains("ForwardAlice", StringComparison.Ordinal) &&
              !scrubbedSquad.Contains("MacBob", StringComparison.Ordinal) &&
              !scrubbedTriage.Contains("ForwardAlice", StringComparison.Ordinal) &&
              !scrubbedTriage.Contains("MacBob", StringComparison.Ordinal),
              "SquadReportClient, DiscordReportFormatter, and CrashTriage redact both backslash and forward-slash user paths (L9)");
    }

    sealed class MockHttpHandler(Func<HttpRequestMessage, CancellationToken, Task<HttpResponseMessage>> handler) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) =>
            handler(request, cancellationToken);
    }

    sealed class VerifierFakeCommands(string installRoot) : IHellForgeCommands
    {
        public List<HellForgeMod> Mods { get; } = [];
        public bool Multiplayer { get; set; } = true;
        public string? IgnoreSwitchId { get; set; }
        public string? FailSwitchId { get; set; }
        public CancellationTokenSource? CancelOnSettings { get; set; }
        public int ModAddCount { get; private set; }
        public bool LocalPlayFab { get; set; } = true;
        readonly Dictionary<string, string> hashesByFolder = new(StringComparer.OrdinalIgnoreCase);

        public void SeedReadyGameplayMods(string root, bool scrambleOrder)
        {
            Mods.Clear();
            var modsDir = Path.Combine(root, "mods");
            Directory.CreateDirectory(modsDir);

            // Bundled mods
            foreach (var (id, name, ver) in new[]
            {
                ("hellforge.editor", "HellForge Editor", "0.4.2"),
                ("skyeshade.hell-forge", "Hell Forge Difficulty", "0.16.1"),
                ("skyeshade.vanilla-plus", "Vanilla Plus", "")
            })
            {
                var f = Path.Combine(modsDir, id);
                Directory.CreateDirectory(f);
                File.WriteAllText(Path.Combine(f, "hellforge-mod.json"), JsonSerializer.Serialize(new { id, name, version = ver }));
                Mods.Add(new(id, name, true, f, ["gameplay"], ver));
            }

            // All r18 catalog artifacts with real 0.5.0-beta parity (pack.* extracted to folder with archive: null)
            foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts)
            {
                var folder = Path.Combine(modsDir, artifact.Id);
                Directory.CreateDirectory(folder);
                string? archive = null;
                if (artifact.Id.StartsWith("pack.", StringComparison.Ordinal))
                {
                    File.WriteAllText(Path.Combine(folder, "manifest.json"),
                        JsonSerializer.Serialize(new { Version = 1, Guid = artifact.Id["pack.".Length..], Name = artifact.Name }));
                    File.WriteAllBytes(Path.Combine(folder, "0000000000000001.patch_0"), [1, 2, 3, 4]);
                    archive = null;
                }
                else
                {
                    File.WriteAllText(Path.Combine(folder, "hellforge-mod.json"),
                        JsonSerializer.Serialize(new { id = artifact.Id, name = artifact.Name, version = artifact.Version }));
                }
                hashesByFolder[folder] = artifact.ContentHash;

                HellForgeOption[]? options = artifact.Id == HellForgePreset.GuardDogs
                    ? [
                        new("Smarter Guard Dogs and Sentries", true),
                        new("Guard Dogs", true),
                        new("Sentries", true),
                        new("Intelligence", true),
                        new("Safety", true),
                        new("Sentry Safety", false),
                        new("SEAF Safety", false),
                        new("Targeting Laser", false),
                        new("Targeting Marker", false)
                    ]
                    : null;

                Mods.Add(new(artifact.Id, artifact.Name, true, folder, ["gameplay"], artifact.Version, options, archive));
            }

            if (scrambleOrder)
                Mods.Reverse();
            else
                Mods.Sort((a, b) => HellForgeGameplayCatalog.Pinned.Order.IndexOf(a.Id).CompareTo(HellForgeGameplayCatalog.Pinned.Order.IndexOf(b.Id)));
        }

        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            object response;
            switch (args[0])
            {
                case "status":
                    response = new
                    {
                        install = installRoot,
                        hellforge = HellForgeRelease.Version,
                        engine = HellForgeRelease.Engine,
                        modSdk = HellForgeRelease.Sdk,
                        gameBuild = HellForgePack.SupportedBuild,
                        networkBlock = "wfp",
                        ready = new { gameCopy = true, sessionRunner = true, linuxNamespace = true },
                        session = new { running = false, lastStatus = "observed", lastFailure = (string?)null, lastRun = (string?)null },
                        settings = new { sandbox = true, multiplayer = Multiplayer, localPlayFab = LocalPlayFab }
                    };
                    break;

                case "mods":
                    response = new
                    {
                        mods = Mods.Select(m => new
                        {
                            id = m.Id,
                            name = m.Name,
                            enabled = m.Enabled,
                            folder = m.Folder,
                            tags = m.Tags,
                            version = m.Version,
                            archive = m.Archive,
                            options = m.Options?.Select(o => new { name = o.Name, on = o.On })
                        }),
                        problems = Array.Empty<string>(),
                        modlist = "r7"
                    };
                    break;

                case "mod-hash":
                {
                    var target = args[2];
                    string hash;
                    if (target.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                    {
                        using var zip = System.IO.Compression.ZipFile.OpenRead(target);
                        string id;
                        if (zip.GetEntry("hellforge-mod.json") is { } hfEntry)
                        {
                            using var s = hfEntry.Open();
                            using var doc = JsonDocument.Parse(s);
                            id = doc.RootElement.GetProperty("id").GetString()!;
                        }
                        else if (zip.GetEntry("manifest.json") is { } packEntry)
                        {
                            using var s = packEntry.Open();
                            using var doc = JsonDocument.Parse(s);
                            id = "pack." + doc.RootElement.GetProperty("Guid").GetString()!;
                        }
                        else throw new InvalidDataException("Archive holds no mod.");
                        hash = HellForgeGameplayCatalog.Pinned.Artifacts.FirstOrDefault(a => a.Id == id)?.ContentHash ?? new string('0', 64);
                    }
                    else
                    {
                        var mf = Path.Combine(target, "hellforge-mod.json");
                        if (!File.Exists(mf)) throw new FileNotFoundException($"HellForge: Could not find file '{mf}'.");
                        hash = hashesByFolder.TryGetValue(target, out var known) ? known : new string('0', 64);
                    }
                    response = new { hash };
                    break;
                }

                case "mod-switch":
                {
                    var id = args[2];
                    if (FailSwitchId == id) throw new IOException("Simulated CLI switch error for " + id);
                    var on = args[4] == "yes";
                    if (IgnoreSwitchId != id)
                    {
                        var idx = Mods.FindIndex(m => m.Id == id);
                        if (idx >= 0) Mods[idx] = Mods[idx] with { Enabled = on };
                    }
                    response = new { ok = true };
                    break;
                }

                case "mod-pack":
                {
                    var id = args[2];
                    var idx = Mods.FindIndex(m => m.Id == id);
                    if (idx >= 0 && args[3] == "--option")
                    {
                        var optName = args[4];
                        var on = args[6] == "yes";
                        var opts = (Mods[idx].Options ?? []).ToList();
                        var oi = opts.FindIndex(o => o.Name == optName);
                        if (oi >= 0) opts[oi] = new(optName, on);
                        else opts.Add(new(optName, on));
                        Mods[idx] = Mods[idx] with { Options = opts.ToArray() };
                    }
                    else if (idx >= 0 && args[3] == "--all" && Mods[idx].Options != null)
                    {
                        var on = args[4] == "yes";
                        Mods[idx] = Mods[idx] with { Options = Mods[idx].Options!.Select(o => new HellForgeOption(o.Name, on)).ToArray() };
                    }
                    response = new { ok = true };
                    break;
                }

                case "mod-order":
                {
                    var orderIds = args[2].Split(',', StringSplitOptions.RemoveEmptyEntries);
                    var rank = orderIds.Select((id, i) => (id, i)).ToDictionary(x => x.id, x => x.i, StringComparer.Ordinal);
                    Mods.Sort((a, b) => rank.GetValueOrDefault(a.Id, 999).CompareTo(rank.GetValueOrDefault(b.Id, 999)));
                    response = new { ok = true };
                    break;
                }

                case "mod-add":
                {
                    ModAddCount++;
                    var manifestOrZip = args[2];
                    if (manifestOrZip.EndsWith("manifest.json", StringComparison.OrdinalIgnoreCase))
                    {
                        using var doc = JsonDocument.Parse(File.ReadAllText(manifestOrZip));
                        var guid = doc.RootElement.GetProperty("Guid").GetString()!;
                        var name = doc.RootElement.GetProperty("Name").GetString()!;
                        var packId = "pack." + guid;
                        var dest = Path.Combine(installRoot, "mods", packId);
                        if (Directory.Exists(dest))
                        {
                            PackArtifactEngine.ClearReadOnlyInDirectory(dest);
                            Directory.Delete(dest, true);
                        }
                        Directory.CreateDirectory(dest);
                        foreach (var srcFile in Directory.GetFiles(Path.GetDirectoryName(manifestOrZip)!))
                            File.Copy(srcFile, Path.Combine(dest, Path.GetFileName(srcFile)), overwrite: true);

                        var existing = Mods.FindIndex(m => m.Id == packId);
                        var modEntry = new HellForgeMod(packId, name, true, dest, ["cosmetic"]);
                        if (existing >= 0) Mods[existing] = modEntry;
                        else Mods.Add(modEntry);
                        response = new { id = packId };
                    }
                    else if (manifestOrZip.EndsWith(".zip", StringComparison.OrdinalIgnoreCase) && File.Exists(manifestOrZip))
                    {
                        using var zip = System.IO.Compression.ZipFile.OpenRead(manifestOrZip);
                        if (zip.GetEntry("hellforge-mod.json") is { } hfEntry)
                        {
                            using var s = hfEntry.Open();
                            using var doc = JsonDocument.Parse(s);
                            var id = doc.RootElement.GetProperty("id").GetString()!;
                            var name = doc.RootElement.GetProperty("name").GetString()!;
                            var ver = doc.RootElement.TryGetProperty("version", out var vp) ? vp.GetString() ?? "" : "";
                            var dest = Path.Combine(installRoot, "mods", id);
                            Directory.CreateDirectory(dest);
                            File.WriteAllText(Path.Combine(dest, "hellforge-mod.json"), doc.RootElement.GetRawText());
                            hashesByFolder[dest] = HellForgeGameplayCatalog.Pinned.Artifacts.FirstOrDefault(a => a.Id == id)?.ContentHash ?? new string('0', 64);
                            var existing = Mods.FindIndex(m => m.Id == id);
                            var entry = existing >= 0 ? Mods[existing] with { Name = name, Version = ver, Enabled = true, Folder = dest } : new HellForgeMod(id, name, true, dest, ["gameplay"], ver);
                            if (existing >= 0) Mods[existing] = entry; else Mods.Add(entry);
                            response = new { id };
                        }
                        else response = new { ok = true };
                    }
                    else
                    {
                        response = new { ok = true };
                    }
                    break;
                }

                case "mod-remove":
                {
                    var remId = args[2];
                    var existing = Mods.FirstOrDefault(m => m.Id == remId);
                    Mods.RemoveAll(m => m.Id == remId);
                    if (existing != null && Directory.Exists(existing.Folder))
                    {
                        PackArtifactEngine.ClearReadOnlyInDirectory(existing.Folder);
                        Directory.Delete(existing.Folder, true);
                    }
                    response = new { ok = true };
                    break;
                }

                case "settings":
                    if (CancelOnSettings is { } cts)
                    {
                        CancelOnSettings = null;
                        cts.Cancel();
                        cts.Token.ThrowIfCancellationRequested();
                    }
                    Multiplayer = true;
                    LocalPlayFab = true;
                    response = new { ok = true };
                    break;

                case "play":
                    response = new { @event = "started" };
                    break;

                default:
                    response = new { ok = true };
                    break;
            }

            return Task.FromResult(JsonSerializer.SerializeToElement(response));
        }
    }
}

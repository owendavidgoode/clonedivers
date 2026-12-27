using System.Reflection;
using System.Text.Json;
using Clonedivers;
using Clonedivers.Ui;

internal static class V29LinuxTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        var area = Path.Combine(root, "v29-linux-" + Guid.NewGuid().ToString("N"));
        var installRoot = Path.Combine(area, "pfx", "drive_c", "Forge");
        Directory.CreateDirectory(Path.Combine(installRoot, "mods"));
        Directory.CreateDirectory(Path.Combine(installRoot, "game", "data"));
        await File.WriteAllTextAsync(Path.Combine(installRoot, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        const string baseIni = "max_num_jobs = 4096\nd3d12 = {\n  scratch_space = 64\n}\nsound_engine = {\n  command_queue_size = 524288\n  pool_size = 16777216\n}\n";
        var iniPath = Path.Combine(installRoot, "game", "data", "settings.ini");
        await File.WriteAllTextAsync(iniPath, baseIni);

        var prefs = new LinuxForgePreferences
        {
            InstallRoot = installRoot,
            Mode = "clonedivers",
            DeltaSquad = false,
            EnemySkin = "mixed-droids",
            SquidSkin = "mixed-covenant",
            HostTheaterPreset = "standard",
            AutoPerformanceTier = false,
            PerformanceTier = PerformanceTierAdvisor.Ultra,
            Texture = "full",
            DiscordRpcEnabled = false,
            ShareSessionReports = false,
            ShareSquadPresence = false
        };

        var conn = new FakeLinuxBridgeConnection(installRoot);
        var player = new LinuxForgePlayer(conn, prefs);
        await player.RefreshAsync();

        await using var host = new LinuxForgeHost(["--forge", "--forge-root", installRoot], prefs)
        {
            IsGameProcessRunning = () => false
        };
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
        typeof(LinuxForgeHost).GetField("player", flags)!.SetValue(host, player);

        // 1. Cockpit, Comms & Sidearm hot-reload on Linux (presentation-only sync, zero hash churn, zero SyncEngineFiles)
        var initialHash = host.GetHomeState().SquadMatchHash;
        await host.SetTacticalRadioVolumeAsync(50);
        await host.SetWalkerCockpitAsync(startFirstPerson: true, hudOpacityPct: 45, toggleVk: 0x78);
        await host.SetDedicatedMeleeWeaponAsync("hatchet");

        var afterCockpit = host.GetHomeState();
        var hostOpts = HostMutatorConfig.Read(installRoot);
        ForgeDirectorConfig.TryReadMeleeSlotWeapon(installRoot, out var linuxMelee);
        check(afterCockpit.TacticalRadioVolumePct == 50 &&
              afterCockpit.WalkerStartFirstPerson &&
              afterCockpit.WalkerHudOpacityPct == 45 &&
              afterCockpit.WalkerToggleVk == 0x78 &&
              afterCockpit.DedicatedMeleeWeapon == "hatchet" &&
              hostOpts.TacticalRadioVolumePct == 50 &&
              hostOpts.WalkerStartFirstPerson == true &&
              hostOpts.WalkerHudOpacityPct == 45 &&
              hostOpts.WalkerToggleVk == 0x78 &&
              linuxMelee == "hatchet" &&
              afterCockpit.SquadMatchHash == initialHash &&
              await File.ReadAllTextAsync(iniPath) == baseIni,
            "LinuxForgeHost writes cockpit options and melee-slot-weapon.txt with zero SquadFingerprint churn and zero SyncEngineFiles");

        // 2. Offline Squad Loadout Code Paste & Match + unapplied-pack prompt on Linux
        ForgeConfirmRequest? linuxConfirm = null;
        host.AttachUiCallbacks(
            confirmAsync: req => { linuxConfirm = req; return Task.FromResult(false); },
            pickFolderAsync: _ => Task.FromResult<string?>(null),
            saveFileAsync: (_, _) => Task.FromResult<string?>(null));

        conn.Ready = false; // Simulate unapplied Empire pack on disk
        var code = SquadFingerprint.EncodeSquadLoadoutCode(
            matchHash: afterCockpit.SquadMatchHash,
            optionalMask: afterCockpit.OptionalModMask,
            mode: "empire",
            deltaSquad: false,
            enemySkin: "all-droids",
            squidSkin: "native-squids",
            theaterPreset: "level12-ultrakill",
            directorMode: "campaign-arc");

        await host.ApplySquadLoadoutCodeAsync(code);
        var afterMatch = host.GetHomeState();
        check(afterMatch.Mode == "empire" &&
              afterMatch.EnemySkin == "all-droids" &&
              afterMatch.SquidSkin == "native-squids" &&
              afterMatch.HostTheaterPreset == "level12-ultrakill" &&
              afterMatch.BattleDirectorMode == "campaign-arc" &&
              conn.LastSelectModeArgs.Contains("level12-ultrakill") &&
              linuxConfirm is { Title: "Prepare Matched Pack Now?" },
            "LinuxForgeHost.ApplySquadLoadoutCodeAsync syncs mode, enemy roster, L12 ULTRAKILL theater, Battle Director, and prompts pack preparation when unapplied");

        // Verify CRC-16 tampering rejection on Linux loadout codes & POSIX hardlink ReadOnly survival
        check(!SquadFingerprint.TryDecodeSquadLoadoutCode(code.Replace("-1-", "-f-", StringComparison.Ordinal), out _),
            "Linux SquadLoadoutCode CRC-16 rejects mutated enemy mask");
        var linuxBlobDirA = Path.Combine(area, "cache", "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var linuxBlobDirB = Path.Combine(area, "cache", "exports", "empire-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(linuxBlobDirA);
        Directory.CreateDirectory(linuxBlobDirB);
        var blobPayload = "linux-immutable-shard"u8.ToArray();
        var blobSha = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(blobPayload)).ToLowerInvariant();
        var srcBlob = Path.Combine(linuxBlobDirA, "a.patch_0");
        var dstBlob = Path.Combine(linuxBlobDirB, "a.patch_0");
        await File.WriteAllBytesAsync(srcBlob, blobPayload);
        await File.WriteAllTextAsync(Path.Combine(linuxBlobDirA, HellForgePack.ReceiptName), "{}");
        PackArtifactEngine.TryMarkReadOnly(srcBlob);
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(srcBlob, dstBlob, blobPayload.Length, blobSha);
        PackArtifactEngine.DeleteFileClearingReadOnly(srcBlob);
        check(!File.Exists(srcBlob) && File.Exists(dstBlob) && (File.GetAttributes(dstBlob) & FileAttributes.ReadOnly) != 0,
            "DeleteFileClearingReadOnly preserves ReadOnly on surviving hardlink peer");

        // LinuxForgePlayer.PruneExports unlinks stale linux-* exports without stripping ReadOnly from surviving hardlinked kept exports
        var pruneRoot = Path.Combine(area, "cache", "linux-prune");
        var linuxStale = Path.Combine(pruneRoot, "linux-" + new string('1', 32));
        var linuxMidA = Path.Combine(pruneRoot, "linux-" + new string('2', 32));
        var linuxMidB = Path.Combine(pruneRoot, "linux-" + new string('3', 32));
        var linuxKeep = Path.Combine(pruneRoot, "linux-" + new string('4', 32));
        foreach (var (d, minsAgo) in new[] { (linuxStale, 30), (linuxMidA, 20), (linuxMidB, 10), (linuxKeep, 0) })
        {
            Directory.CreateDirectory(d);
            Directory.SetLastWriteTimeUtc(d, DateTime.UtcNow.AddMinutes(-minsAgo));
        }
        var staleShard = Path.Combine(linuxStale, "shared.patch_0");
        var keepShard = Path.Combine(linuxKeep, "shared.patch_0");
        await File.WriteAllBytesAsync(staleShard, blobPayload);
        await File.WriteAllTextAsync(Path.Combine(linuxStale, HellForgePack.ReceiptName), "{}");
        PackArtifactEngine.TryMarkReadOnly(staleShard);
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(staleShard, keepShard, blobPayload.Length, blobSha);
        Directory.SetLastWriteTimeUtc(linuxStale, DateTime.UtcNow.AddMinutes(-30));
        Directory.SetLastWriteTimeUtc(linuxKeep, DateTime.UtcNow);
        LinuxForgePlayer.PruneExports(pruneRoot, linuxKeep, others: 2);
        check(!Directory.Exists(linuxStale) &&
              File.Exists(keepShard) &&
              (File.GetAttributes(keepShard) & FileAttributes.ReadOnly) != 0,
            "LinuxForgePlayer.PruneExports unlinks stale export while preserving ReadOnly on surviving hardlinked kept export");

        // 3. Proactive Frame-Pacing Advisor + SnoozedPacingTier on LinuxForgeHost
        var runId = "0123456789abcdef0123456789abcdef";
        var stamp = DateTimeOffset.Parse("2026-12-27T01:40:00Z");
        var runDir = Path.Combine(installRoot, "logs", "sessions", runId);
        Directory.CreateDirectory(runDir);
        await File.WriteAllTextAsync(Path.Combine(runDir, "result.json"), """
            {
              "completedUtc": "2026-12-27T01:40:00Z",
              "observedSeconds": 360,
              "avgFps": 58.0,
              "low1Fps": 14.0
            }
            """);
        ulong GiB(double g) => (ulong)(g * 1024d * 1024d * 1024d);
        var memTracker = (SessionMemoryTracker)typeof(LinuxForgeHost).GetField("memoryTracker", flags)!.GetValue(host)!;
        memTracker.Reset();
        memTracker.Ingest(new SessionMemoryObservation(
            stamp,
            new SystemMemorySnapshot(GiB(16), GiB(1.0), GiB(8), GiB(2.5), GiB(17), GiB(24)),
            [new ProcessMemorySample(3003, "helldivers2", (long)GiB(9), (long)GiB(9), (long)GiB(7), (long)GiB(1.5))]));

        var triage = new CrashTriageResult(
            CrashKind.Clean, 0, "Last session exited cleanly.", null, false, null, false, [],
            SessionId: runId, CompletedUtc: stamp);
        host.CompleteSessionTriage(triage, PerformanceTierAdvisor.Ultra, durationSec: 360);
        check(host.GetHomeState().StepDownBanner is { NextTierId: PerformanceTierAdvisor.High },
            "LinuxForgeHost surfaces proactive GTT/RAM spillover step-down banner");

        host.DismissStepDownBanner();
        check(host.GetHomeState().StepDownBanner == null &&
              prefs.SnoozedPacingTier == PerformanceTierAdvisor.Ultra,
            "LinuxForgeHost snoozes proactive pacing step-down banner per tier");
    }

    sealed class FakeLinuxBridgeConnection : IForgeConnection
    {
        readonly string root;
        readonly Dictionary<string, bool> modStates = new(StringComparer.Ordinal);
        public bool Ready { get; set; } = true;
        public List<string> LastSelectModeArgs { get; private set; } = [];

        public FakeLinuxBridgeConnection(string root)
        {
            this.root = root;
            var clonesCompanions = HellForgePreset.RequiredCompanionsForMode("clonedivers").ToHashSet(StringComparer.Ordinal);
            foreach (var art in HellForgeGameplayCatalog.Current.Artifacts)
                modStates[art.Id] = !HellForgePreset.AllModeCompanions.Contains(art.Id) || clonesCompanions.Contains(art.Id);
        }

        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            switch (args[0])
            {
                case "select-mode":
                    LastSelectModeArgs = args.ToList();
                    return Task.FromResult(JsonSerializer.SerializeToElement(new { ok = true }));
                case "mod-switch":
                    modStates[args[2]] = args[4] == "yes";
                    return Task.FromResult(JsonSerializer.SerializeToElement(new { ok = true }));
                case "player-status":
                    var mods = new HellForgeMods(
                        modStates.Select(kv => new HellForgeMod(kv.Key, kv.Key, kv.Value, Path.Combine(root, "mods", kv.Key), ["client"], "1.0.0")).ToList(),
                        [], null);
                    var state = new ForgePlayerState(
                        new(root, "0.5.0-beta", "25480438", true, true, false, true, true, null, null),
                        Ready,
                        "fixture",
                        new(true, true, "Imported"),
                        mods);
                    return Task.FromResult(JsonSerializer.SerializeToElement(state));
                default:
                    return Task.FromResult(JsonSerializer.SerializeToElement(new { ok = true }));
            }
        }

        public ValueTask DisposeAsync() => ValueTask.CompletedTask;
    }
}

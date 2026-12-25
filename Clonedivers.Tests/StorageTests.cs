using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Clonedivers;

namespace Clonedivers.Tests;

internal static class StorageTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        var area = Path.Combine(root, "storage"); Directory.CreateDirectory(area);
        HostSettings(Path.Combine(area, "host"), check);
        await InterruptedPack(Path.Combine(area, "pack"), check);
        await RecoveryGuards(Path.Combine(area, "recovery-guards"), check);
        await FinishAfterSteamUpdate(Path.Combine(area, "finish"), check);
        FullPackVerification(Path.Combine(area, "full-pack"), check);
        await StateFuzz(area, check);
        Space(check);
        await Installers(Path.Combine(area, "installers"), check);
        await Appearance(Path.Combine(area, "appearance"), check);
        await ToggleReuse(Path.Combine(area, "toggle"), check);
    }
    static bool Refuses<T>(Action operation) where T : Exception
    {
        try { operation(); return false; }
        catch (T) { return true; }
    }

    static void HostSettings(string root, Action<bool, string> check)
    {
        var path = HostMutatorConfig.GetFilePath(root);
        var mods = Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var options = new HostMutatorOptions { HeavySeaf = "heavy" };
        void Save() => HostMutatorConfig.Write(root, options);
        const string legacy = """{"theaterPreset":"clone-wars","corpseTurboReaper":true,"corpseDelaySeconds":0}""";
        File.WriteAllText(path, legacy);
        check(HostMutatorConfig.Read(root) is { TheaterPreset: "clone-wars", CorpseDelaySeconds: null, CorpseTurboReaper: false }
            && File.ReadAllText(path) == legacy, "Legacy Clone Wars reads match native natural decay without rewriting the file");
        foreach (var selector in new[] { "\"theaterPreset\":\"level12-ultrakill\"", "\"chaosIntensity\":\"clone-wars\"", "\"chaosIntensity\":\"ultrakill\"" })
        {
            File.WriteAllText(path, "{" + selector + ",\"corpseDelaySeconds\":0,\"corpseTurboReaper\":true}");
            check(HostMutatorConfig.Read(root) is { CorpseDelaySeconds: null, CorpseTurboReaper: false }, "Legacy native theater normalization via " + selector);
        }
        foreach (var control in new[] {
            options with { TheaterPreset = "standard", CorpseDelaySeconds = 0, CorpseTurboReaper = true },
            options with { TheaterPreset = "clone-wars", CorpseDelaySeconds = 1, CorpseTurboReaper = true },
            options with { TheaterPreset = "clone-wars", CorpseDelaySeconds = 0, CorpseTurboReaper = false },
            options with { TheaterPreset = "clone-wars", CorpseDelaySeconds = 0 } })
        {
            File.WriteAllText(path, JsonSerializer.Serialize(control));
            check(HostMutatorConfig.Read(root) == control, "Non-legacy corpse overrides round-trip unchanged");
        }
        File.WriteAllText(path, legacy[..^1] + ",\"updatedUtc\":\"invalid\"}");
        check(Refuses<InvalidDataException>(() => HostMutatorConfig.Read(root)), "Legacy normalization cannot bypass timestamp validation");
        foreach (var corrupt in new[] { "", "{", """{"format":1,"Format":1}""", "null", "{}\0", """{"heavySeaf":"bad"}""", new string(' ', 65537) })
        {
            File.WriteAllText(path, corrupt);
            check(Refuses<InvalidDataException>(Save) && File.ReadAllText(path) == corrupt, "Invalid host snapshot preserved, length " + corrupt.Length);
        }
        byte[] malformed = [.. "{\"future\":\""u8, 0xff, .. "\"}"u8];
        File.WriteAllBytes(path, malformed);
        check(Refuses<InvalidDataException>(Save) && File.ReadAllBytes(path).SequenceEqual(malformed),
            "Malformed UTF-8 cannot be silently replaced inside an unknown host setting");
        static string Extended(int depth) => "{\"future\":" + new string('[', depth) + "42" + new string(']', depth) + "}";
        File.WriteAllText(path, Extended(16));
        check(Refuses<InvalidDataException>(() => HostMutatorConfig.Read(root)) && Refuses<InvalidDataException>(Save) &&
            File.ReadAllText(path) == Extended(16), "Native depth 17 extension blocks reads and writes without losing settings");
        File.WriteAllText(path, Extended(15));
        Save();
        var leaf = HostMutatorConfig.Read(root).Extra!["future"];
        for (int i = 0; i < 15; i++) leaf = leaf[0];
        check(leaf.GetInt32() == 42, "Native depth 16 extension survives host settings round-trip");
        File.WriteAllText(path, """{"format":1,"heavySeaf":"constant","future":{"level":42}}""", Encoding.UTF8);
        check(HostMutatorConfig.Read(root).HeavySeaf == "constant", "Host settings accept a UTF-8 BOM");
        var original = File.ReadAllBytes(path);
        using (File.Open(path, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            check(Refuses<IOException>(Save), "A locked host file is never treated as missing");
        File.SetAttributes(path, FileAttributes.ReadOnly);
        try { check(Refuses<UnauthorizedAccessException>(Save), "Read-only host settings block atomic replacement"); }
        finally { File.SetAttributes(path, FileAttributes.Normal); }
        check(original.SequenceEqual(File.ReadAllBytes(path)) && !mods.EnumerateFiles("*.tmp").Any(),
            "Failed host updates preserve exact bytes and leave no partial files");

        Parallel.For(0, 24, new ParallelOptions { MaxDegreeOfParallelism = 4 }, i =>
        {
            HostMutatorConfig.Write(root, options with { HeavySeaf = i % 2 == 0 ? "constant" : "heavy" });
            if (HostMutatorConfig.Read(root).HeavySeaf is not ("constant" or "heavy"))
                throw new IOException("Reader observed an incomplete host update");
        });
        using var json = JsonDocument.Parse(File.ReadAllBytes(path));
        check(json.RootElement.GetProperty("future").GetProperty("level").GetInt32() == 42 && !mods.EnumerateFiles("*.tmp").Any(),
            "Concurrent host snapshots retain unknown nested settings and expose only complete versions");
    }

    sealed class FailingRead(byte[] source) : MemoryStream(source)
    {
        public override int Read(byte[] buffer, int offset, int count) => Position == 0
            ? base.Read(buffer, offset, Math.Min(count, 3)) : throw new IOException("Injected after three bytes");
    }

    static async Task InterruptedPack(string area, Action<bool, string> check)
    {
        var game = Path.Combine(area, "common", "fixture");
        var data = Directory.CreateDirectory(Path.Combine(game, "data")).FullName;
        var planPath = Path.Combine(area, "plan.json");
        var receipt = Path.Combine(area, "receipt.json");
        var acf = SteamAcf.AcfPath(game);
        File.WriteAllText(acf, "\"buildid\" \"101\"");
        var stamp = File.GetLastWriteTimeUtc(acf);
        byte[] bytes = Encoding.UTF8.GetBytes("fixture payload");
        var sha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
        const string name = "a.patch_0";
        PackFile[] wanted = [
            new() { Name = name, Size = bytes.Length, Sha256 = sha },
            new() { Name = name + ".stream", Size = bytes.Length, Sha256 = sha },
            new() { Name = name + ".gpu_resources", Size = 0, Sha256 = PackFile.EmptySha }
        ];
        var donor = Path.Combine(data, name);
        var stream = donor + ".stream";
        var gpu = donor + ".gpu_resources";
        File.WriteAllBytes(donor, bytes);
        async Task<UpdatePlan> Plan(bool active = true) => Pack.Plan(game, wanted,
            await Pack.InventoryAsync(game, wanted, new HashCache(), true, null, default), new HashSet<string>(), active);
        ApplyResult Apply(UpdatePlan plan) => Pack.Apply(game, plan, planPath, "fixture", null, null, "101", verified: true, receiptPath: receipt);
        ApplyResult? Replay() => Pack.Replay(game, planPath, null, null, receipt);
        var first = await Plan();
        var copy = first.Actions.Single(a => a.Op == PlanOp.Copy);
        using (var failing = new FailingRead(bytes))
            check(Refuses<IOException>(() => Pack.CopyStaged(failing, copy.To, copy.Size)) && new FileInfo(copy.To).Length == 3,
                "Mid-stream failure writes only a staged prefix");
        var failed = Apply(first);
        check(failed.Interrupted && failed.VerifiedUtc == null && File.Exists(planPath) && !File.Exists(receipt) &&
            !File.Exists(stream) && !File.Exists(gpu), "A staged collision prevents publication of every companion");
        File.WriteAllBytes(copy.To, new byte[bytes.Length]);
        check(Replay() is { Interrupted: false } && File.ReadAllBytes(stream).SequenceEqual(bytes) && new FileInfo(gpu).Length == 0 &&
            InstallReceipt.Load(receipt, game)?.MatchesLayout(game) == true, "Replay rejects same-length damaged stages and restores exact zero/nonzero companions");

        var park = await Plan(false);
        File.WriteAllBytes(stream, bytes[..2]);
        check(Apply(park).Interrupted && File.Exists(planPath) && !File.Exists(Path.Combine(game, "mods_off", name)),
            "A companion truncated after inventory cannot be finalized");
        check(Replay() is { Interrupted: false, TargetActive: false } && !File.Exists(donor),
            "Park replay uses the verified surviving twin");
        var restore = await Plan();
        var oldCheck = Game.IsRunningCheck;
        int calls = 0;
        try
        {
            Game.IsRunningCheck = () =>
            {
                if (++calls == 2)
                {
                    File.WriteAllText(acf, "\"buildid\" \"102\"");
                    File.SetLastWriteTimeUtc(acf, stamp);
                }
                return false;
            };
            check(Refuses<InvalidOperationException>(() => Apply(restore)) && File.Exists(planPath) && !File.Exists(donor),
                "A same-timestamp Steam build change before finalization leaves recovery pending");
        }
        finally { Game.IsRunningCheck = oldCheck; }
        var pending = File.ReadAllBytes(planPath);
        File.Delete(acf);
        check(Refuses<InvalidOperationException>(() => Replay()) && File.ReadAllBytes(planPath).SequenceEqual(pending),
            "A missing previously observed Steam manifest is not an offline installation");
        var replanned = await Plan();
        check(Refuses<InvalidOperationException>(() => Apply(replanned)) && File.ReadAllBytes(planPath).SequenceEqual(pending) &&
            !File.Exists(donor), "Direct launcher Apply cannot overwrite the observed build when recovery re-plans without Steam metadata");
        foreach (var badBuild in new[] { "\"buildid\" \"102\"", "\"buildid\" \"101\"\n\"TargetBuildID\" \"102\"", "truncated" })
        {
            File.WriteAllText(acf, badBuild);
            check(Refuses<InvalidOperationException>(() => Replay()) && pending.SequenceEqual(File.ReadAllBytes(planPath)),
                "Replay refuses an incompatible Steam build without rewriting the plan");
        }
        File.WriteAllText(acf, "\"buildid\" \"101\"");
        File.SetAttributes(receipt, FileAttributes.ReadOnly);
        try { check(Refuses<UnauthorizedAccessException>(() => Replay()) && File.Exists(planPath), "A failed receipt commit retains the recovery plan"); }
        finally { File.SetAttributes(receipt, FileAttributes.Normal); }
        check(Replay() is { Interrupted: false } && Replay() == null && File.ReadAllBytes(stream).SequenceEqual(bytes) &&
            new FileInfo(gpu).Length == 0 && !ModFiles.HasStagedFiles(game), "Restore replay commits once after the receipt becomes writable");
        var noop = await Plan();
        File.WriteAllText(gpu, "unexpected");
        check(Apply(noop).Interrupted && File.Exists(planPath) && InstallReceipt.Load(receipt, game)?.MatchesLayout(game) == false,
            "An empty GPU companion that grew after planning invalidates even a no-op update");
        check(Replay() is { Interrupted: false } && new FileInfo(gpu).Length == 0,
            "Replay replaces an unexpected nonempty GPU file with a genuine empty companion");
        var vanilla = Path.Combine(data, "original.bin");
        File.WriteAllText(vanilla, "untouched");
        var invalid = await Plan();
        invalid.Actions.Add(new(PlanOp.Park, vanilla, Path.Combine(game, "mods_old", "original.bin"), 9));
        check(Refuses<InvalidDataException>(() => Apply(invalid)) && !File.Exists(planPath) && File.ReadAllText(vanilla) == "untouched",
            "A plan cannot park unrelated files even within a managed folder");
    }

    static void FullPackVerification(string area, Action<bool, string> check)
    {
        var game = Path.Combine(area, "common", "fixture");
        Directory.CreateDirectory(Path.Combine(game, "data"));
        var planPath = Path.Combine(area, "plan.json");
        var receipt = Path.Combine(area, "receipt.json");
        var files = Enumerable.Range(0, 1104).Select(i => new PackFile
            { Name = $"a.patch_{i}.stream", Sha256 = PackFile.EmptySha, Size = 0 }).ToArray();
        var plan = Pack.Plan(game, files, [], new HashSet<string>());

        // Detect the old per-target handle buildup even on hosts with a high descriptor limit.
        using var process = Process.GetCurrentProcess();
        int baseline = process.HandleCount, calls = 0, atLastCheck = -1;
        var running = Game.IsRunningCheck;
        try
        {
            Game.IsRunningCheck = () =>
            {
                if (++calls == 3) { process.Refresh(); atLastCheck = process.HandleCount; }
                return false;
            };
            var result = Pack.Apply(game, plan, planPath, "full", null, null, verified: true, receiptPath: receipt);
            check(atLastCheck >= 0 && atLastCheck < baseline + 128,
                "Post-verification game check holds no batch of open target handles");
            check(!result.Interrupted && result.Created == files.Length && result.VerifiedUtc != null &&
                InstallReceipt.Load(receipt, game)?.Files.Count == files.Length && !File.Exists(planPath) &&
                !ModFiles.HasStagedFiles(game), "Verified 1,104-file pack publishes every companion beyond the 1,024 descriptor limit");
        }
        finally { Game.IsRunningCheck = running; }
    }

    static async Task FinishAfterSteamUpdate(string area, Action<bool, string> check)
    {
        var game = Path.Combine(area, "common", "fixture");
        Directory.CreateDirectory(Path.Combine(game, "data"));
        var path = Path.Combine(area, "plan.json");
        var receipt = Path.Combine(area, "receipt.json");
        var acf = SteamAcf.AcfPath(game);
        PackFile[] files = [new() { Name = "a.patch_0.stream", Size = 0, Sha256 = PackFile.EmptySha }];
        async Task<UpdatePlan> Plan() => Pack.Plan(game, files,
            await Pack.InventoryAsync(game, files, new HashCache(), true, null, default), new HashSet<string>());
        ApplyResult Apply(UpdatePlan plan, string? approval = null) => Pack.Apply(game, plan, path, "fixture", null, null,
            gameBuild: "101", verified: true, receiptPath: receipt, approvedRecoveryBuild: approval);

        File.WriteAllText(acf, "\"buildid\" \"101\"");
        var first = await Plan();
        var prior = Game.IsRunningCheck;
        try
        {
            int calls = 0;
            Game.IsRunningCheck = () => ++calls == 3;
            check(Apply(first).Interrupted && RecoveryTarget.Read(game, path)?.ObservedSteamBuild == "101",
                "Interrupted Classic install retains its original Steam observation");
        }
        finally { Game.IsRunningCheck = prior; }

        var original = File.ReadAllBytes(path);
        File.WriteAllText(acf, "\"buildid\" \"202\"");
        var finish = await Plan();
        var saved = RecoveryTarget.Read(game, path)!;
        check(Refuses<InvalidOperationException>(() => Pack.Replay(game, path, null, null)) &&
            Refuses<InvalidOperationException>(() => Apply(finish)) && Refuses<IOException>(() => Apply(finish, "101")) &&
            original.SequenceEqual(File.ReadAllBytes(path)) && !File.Exists(receipt),
            "Direct replay, re-inventory and stale consent cannot approve a permanent Steam update");

        var legacy = JsonSerializer.Deserialize<System.Text.Json.Nodes.JsonObject>(original)!;
        legacy.Remove("ObservedSteamBuild");
        File.WriteAllText(path, legacy.ToJsonString());
        var classic = RecoveryTarget.Read(game, path)!;
        check(!classic.ObservedSteamBuildRecorded && Refuses<InvalidOperationException>(() => Apply(finish)) &&
            Refuses<OperationCanceledException>(() => finish.ConfirmRecoveryBuild(classic, classic.GameBuild, _ => false)) &&
            Refuses<OperationCanceledException>(() => finish.ConfirmRecoveryBuild(null, "101", _ => false)) &&
            File.ReadAllText(path) == legacy.ToJsonString() && !File.Exists(receipt),
            "Classic legacy and manifest fallback Finish require consent before adopting an untested build");

        File.WriteAllBytes(path, original);
        var approval = finish.ConfirmRecoveryBuild(saved, saved.GameBuild, build => build == "202");
        File.WriteAllText(acf, "\"buildid\" \"303\"");
        check(Refuses<InvalidOperationException>(() => Apply(finish, approval)) && original.SequenceEqual(File.ReadAllBytes(path)),
            "A second Steam update after Classic confirmation preserves the interrupted plan");
        File.WriteAllText(acf, "\"buildid\" \"202\"");
        check(approval == "202" && !Apply(finish, approval).Interrupted && !File.Exists(path) &&
            InstallReceipt.Load(receipt, game) is { GameBuild: "101", VerifiedUtc: not null } installed && installed.MatchesLayout(game),
            "Fresh Classic approval finishes the saved target without relabeling its tested build");

        legacy["ObservedSteamBuild"] = "202";
        File.WriteAllText(path, legacy.ToJsonString());
        File.WriteAllText(acf, "\"buildid\" \"101\"");
        var tested = await Plan();
        check(tested.ConfirmRecoveryBuild(RecoveryTarget.Read(game, path), "101", _ => throw new Exception("unexpected prompt")) == null &&
            !Apply(tested).Interrupted && !File.Exists(path), "Returning to the tested build allows verified Finish without a prompt");
    }

    static async Task RecoveryGuards(string area, Action<bool, string> check)
    {
        var game = Path.Combine(area, "common", "fixture");
        var data = Directory.CreateDirectory(Path.Combine(game, "data")).FullName;
        var planPath = Path.Combine(area, "plan.json");
        var receipt = Path.Combine(area, "receipt.json");
        var cachePath = Path.Combine(area, "hashes.json");
        var cache = new HashCache();
        var acf = SteamAcf.AcfPath(game);
        const string approved = "\"buildid\" \"202\"";
        File.WriteAllText(acf, approved, Encoding.UTF8);
        var payload = "correct"u8.ToArray();
        var file = new PackFile { Name = "a.patch_1.stream", Size = payload.Length,
            Sha256 = Convert.ToHexString(SHA256.HashData(payload)).ToLowerInvariant() };
        var donor = Path.Combine(data, "a.patch_0.stream");
        var target = Path.Combine(data, file.Name);
        File.WriteAllBytes(donor, payload);
        async Task<UpdatePlan> Plan() => Pack.Plan(game, [file],
            await Pack.InventoryAsync(game, [file], new HashCache(), true, null, default), new HashSet<string>());
        ApplyResult Apply(UpdatePlan plan) => Pack.Apply(game, plan, planPath, "approved", cache, cachePath,
            gameBuild: "101", verified: true, receiptPath: receipt);

        File.Delete(acf);
        var offline = await Plan();
        var prior = Game.IsRunningCheck;
        int checks = 0;
        try
        {
            Game.IsRunningCheck = () =>
            {
                if (++checks == 3) File.WriteAllText(acf, "\"buildid\" \"303\"");
                return false;
            };
            check(Refuses<InvalidOperationException>(() => Apply(offline)) && checks == 3 && File.Exists(planPath) &&
                !File.Exists(target) && !File.Exists(receipt) && !File.Exists(cachePath) && cache.Entries.Count == 0,
                "Steam appearing during offline staging cannot authorize an untested build");
        }
        finally { Game.IsRunningCheck = prior; }
        check(Refuses<InvalidOperationException>(() => Pack.Replay(game, planPath, null, null)) && File.Exists(planPath),
            "Offline recovery cannot adopt newly appearing Steam metadata");
        var savedOffline = File.ReadAllBytes(planPath);
        var online = await Plan();
        check(RecoveryTarget.Read(game, planPath) is { ObservedSteamBuildRecorded: true, ObservedSteamBuild: null } &&
            Refuses<InvalidOperationException>(() => Apply(online)) && savedOffline.SequenceEqual(File.ReadAllBytes(planPath)) &&
            !File.Exists(target) && !File.Exists(receipt), "Launcher re-planning cannot replace a recorded offline observation");

        var oldPlan = JsonSerializer.Deserialize<System.Text.Json.Nodes.JsonObject>(savedOffline)!;
        oldPlan.Remove("ObservedSteamBuild");
        oldPlan["GameBuild"] = HellForgePack.SupportedBuild;
        File.WriteAllText(planPath, oldPlan.ToJsonString());
        check(RecoveryTarget.Read(game, planPath) is { ObservedSteamBuildRecorded: false } &&
            Refuses<InvalidOperationException>(() => Pack.Replay(game, planPath, null, null)) && !File.Exists(target),
            "A legacy recovery plan does not approve an untested Steam build");
        File.WriteAllText(acf, $"\"buildid\" \"{HellForgePack.SupportedBuild}\"");
        var staged = ModFiles.ListStagedFiles(game).Single();
        void CheckUntestedReplay(string label)
        {
            var untested = JsonSerializer.SerializeToUtf8Bytes(oldPlan);
            File.WriteAllBytes(planPath, untested);
            check(RecoveryTarget.Read(game, planPath) is { ObservedSteamBuildRecorded: false } &&
                Refuses<InvalidOperationException>(() => Pack.Replay(game, planPath, null, null, receipt)) &&
                File.ReadAllBytes(planPath).SequenceEqual(untested) && File.ReadAllBytes(staged).SequenceEqual(payload) &&
                !File.Exists(target) && !File.Exists(receipt),
                $"Legacy Classic replay with {label} GameBuild cannot inherit HellForge compatibility");
        }
        oldPlan.Remove("GameBuild");
        CheckUntestedReplay("missing");
        foreach (var (label, build) in new[] { ("null", (string?)null), ("empty", ""), ("whitespace", " \t ") })
        {
            oldPlan["GameBuild"] = build;
            CheckUntestedReplay(label);
        }
        oldPlan["GameBuild"] = HellForgePack.SupportedBuild;
        File.WriteAllText(planPath, oldPlan.ToJsonString());
        check(Pack.Replay(game, planPath, null, null) is { Interrupted: false, VerifiedUtc: not null } &&
            File.ReadAllBytes(target).SequenceEqual(payload) && !File.Exists(planPath),
            "Direct replay accepts the tested Steam build when the legacy plan omitted the observation");
        File.Move(target, donor);
        File.WriteAllText(acf, approved);
        var prepared = await Plan();
        File.WriteAllText(acf, "\"buildid\" \"203\"");
        var afterPrompt = await Plan();
        check(Refuses<IOException>(() => afterPrompt.RequireApprovedBuild("202")) && !File.Exists(planPath) && File.Exists(donor),
            "A plan sampled after a compatibility prompt must still match the build the user approved");
        check(Refuses<InvalidOperationException>(() => Apply(prepared)) && !File.Exists(planPath) && File.Exists(donor),
            "A build change after approval blocks Apply before writing the plan");
        File.WriteAllText(acf, approved);
        var stamp = File.GetLastWriteTimeUtc(donor);
        File.WriteAllText(donor, "damaged");
        File.SetLastWriteTimeUtc(donor, stamp);
        var interrupted = Apply(prepared);
        check(interrupted.Interrupted && interrupted.VerifiedUtc == null && !File.Exists(target) && !File.Exists(receipt) &&
            !File.Exists(cachePath) && cache.Entries.Count == 0 && File.Exists(planPath),
            "Equal-length, equal-timestamp donor mutation cannot publish, verify or cache a renamed companion");
        var saved = File.ReadAllBytes(planPath);
        using (var json = JsonDocument.Parse(saved))
            check(json.RootElement.GetProperty("Actions").EnumerateArray().All(a => !a.TryGetProperty("Sha", out _)) &&
                json.RootElement.GetProperty("TargetFiles")[0].GetProperty("Sha256").GetString() == file.Sha256,
                "Recovery records digests on target files only");
        var legacy = JsonSerializer.Deserialize<System.Text.Json.Nodes.JsonObject>(saved)!;
        legacy["Actions"]![0]!["Sha"] = new string('0', 64);
        File.WriteAllText(planPath, legacy.ToJsonString());
        check(RecoveryTarget.Read(game, planPath)?.Files.Single().Sha256 == file.Sha256,
            "Legacy per-action hashes cannot override the saved target digest");
        File.WriteAllBytes(planPath, saved);
        check(RecoveryTarget.Read(game, planPath) is { GameBuild: "101", ObservedSteamBuild: "202" },
            "Interrupted plan retains the approved Steam build separately from the tested build");
        File.WriteAllBytes(ModFiles.ListStagedFiles(game).Single(), payload);
        File.WriteAllText(acf, "\"buildid\" \"203\"");
        var changed = await Plan();
        check(Refuses<InvalidOperationException>(() => Apply(changed)) && saved.SequenceEqual(File.ReadAllBytes(planPath)),
            "New inventory on a different Steam build cannot replace the original recovery observation");
        File.WriteAllText(acf, approved);
        var recovering = await Plan();
        var running = Game.IsRunningCheck;
        int calls = 0;
        try
        {
            Game.IsRunningCheck = () =>
            {
                if (++calls == 2) File.WriteAllText(acf, "\"buildid\" \"203\"");
                return false;
            };
            check(Refuses<InvalidOperationException>(() => Apply(recovering)) && !File.Exists(target) &&
                RecoveryTarget.Read(game, planPath)?.ObservedSteamBuild == "202" && cache.Entries.Count == 0,
                "A compatibility override does not authorize a Steam change during recovery");
        }
        finally { Game.IsRunningCheck = running; }
        File.WriteAllText(acf, approved);
        var beforeStart = await Plan();
        calls = 0;
        try
        {
            Game.IsRunningCheck = () => ++calls == 3;
            check(Apply(beforeStart) is { Interrupted: true, VerifiedUtc: null, Reason: "Helldivers 2 started during verification" } &&
                calls == 3 && File.Exists(planPath) && !File.Exists(target) && !File.Exists(receipt) && cache.Entries.Count == 0,
                "A game start during hashing stops publication before the first rename");
        }
        finally { Game.IsRunningCheck = running; }
        async Task GameStartDuringFallbackRehash(int startOnPass)
        {
            var ready = await Plan();
            var stage = ready.Actions.Single(a => a.Op == PlanOp.Finalize).From;
            int rehashes = 0;
            bool started = false;
            ready.OnFallbackRehash = bytes => started |= bytes == payload.Length && ++rehashes == startOnPass;
            try
            {
                Game.IsRunningCheck = () => started;
                var result = Apply(ready);
                check(rehashes == startOnPass && result is { Interrupted: true, VerifiedUtc: null,
                    Reason: "Helldivers 2 started during verification" },
                    $"Game start during fallback rehash {startOnPass} interrupts the batch immediately");
                check(File.Exists(planPath) && File.ReadAllBytes(stage).SequenceEqual(payload) && !File.Exists(target) &&
                    !File.Exists(receipt) && !File.Exists(cachePath) && cache.Entries.Count == 0,
                    $"Fallback rehash {startOnPass} leaves the staged payload recoverable and publishes nothing");
            }
            finally { Game.IsRunningCheck = running; }
        }
        await GameStartDuringFallbackRehash(1); // whole-batch check
        await GameStartDuringFallbackRehash(2); // last check before rename
        foreach (bool replace in new[] { false, true })
        {
            var ready = await Plan();
            ready.RequireApprovedBuild("202");
            var stage = ready.Actions.Single(a => a.Op == PlanOp.Finalize).From;
            calls = 0;
            try
            {
                Game.IsRunningCheck = () =>
                {
                    if (++calls == 3)
                    {
                        var originalStamp = File.GetLastWriteTimeUtc(stage);
                        var path = replace ? stage + ".replacement" : stage;
                        File.WriteAllText(path, "damaged");
                        File.SetLastWriteTimeUtc(path, originalStamp);
                        if (replace) File.Move(path, stage, overwrite: true);
                    }
                    return false;
                };
                var failed = Apply(ready);
                check(calls == 3 && failed.Interrupted && failed.VerifiedUtc == null &&
                    failed.Failed.Any(s => s.Contains("changed since SHA-256")) && File.Exists(planPath) && File.Exists(stage) &&
                    !File.Exists(target) && !File.Exists(receipt) && !File.Exists(cachePath) && cache.Entries.Count == 0,
                    $"Final game check {(replace ? "replacement" : "write")} cannot publish or cache same-size damaged bytes");
            }
            finally { Game.IsRunningCheck = running; }
            File.WriteAllBytes(stage, payload);
        }
        var result = Apply(await Plan());
        check(!result.Interrupted && File.ReadAllBytes(target).SequenceEqual(payload) &&
            InstallReceipt.Load(receipt, game)?.GameBuild == "101" && HashCache.Load(cachePath).Entries.Values.Contains(file.Sha256),
            "Unchanged approved build can recover a pack tested on another build and cache verified bytes");

        var noOp = await Plan();
        var beforeReceipt = File.ReadAllBytes(receipt);
        var beforeCache = File.ReadAllBytes(cachePath);
        var targetStamp = File.GetLastWriteTimeUtc(target);
        calls = 0;
        try
        {
            Game.IsRunningCheck = () =>
            {
                if (++calls == 3)
                {
                    File.WriteAllText(target + ".replacement", "damaged");
                    File.SetLastWriteTimeUtc(target + ".replacement", targetStamp);
                    File.Move(target + ".replacement", target, overwrite: true);
                }
                return false;
            };
            var swapped = Apply(noOp);
            check(calls == 3 && swapped.Interrupted && swapped.VerifiedUtc == null &&
                swapped.Failed.Any(s => s.Contains("changed since SHA-256")) && File.Exists(planPath) &&
                File.ReadAllBytes(receipt).SequenceEqual(beforeReceipt) && File.ReadAllBytes(cachePath).SequenceEqual(beforeCache),
                "Same-size in-place replacement after hashing cannot refresh a receipt or cache");
        }
        finally { Game.IsRunningCheck = running; }
        File.WriteAllText(target, "damaged");
        File.SetLastWriteTimeUtc(target, targetStamp);
        var rejected = Apply(noOp);
        check(noOp.IsNoOp && rejected.Interrupted && rejected.VerifiedUtc == null && File.Exists(planPath) &&
            rejected.Failed.Any(s => s.Contains("SHA-256")) && File.ReadAllBytes(receipt).SequenceEqual(beforeReceipt) &&
            File.ReadAllBytes(cachePath).SequenceEqual(beforeCache),
            "A no-op repair rehashes equal-length in-place bytes even when the timestamp is unchanged");
        File.WriteAllBytes(target, payload);

        foreach (var corrupt in new[] { "", "{", "[]", JsonSerializer.Serialize(new { GameDir = game, ObservedSteamBuild = 42 }),
            Encoding.UTF8.GetString(saved).Replace("\"202\"", "\"corrupt\"") })
        {
            File.WriteAllText(planPath, corrupt);
            check(RecoveryTarget.Read(game, planPath) == null && Pack.Replay(game, planPath, null, null) == null &&
                File.ReadAllText(planPath) == corrupt, "Direct replay leaves an unreadable recovery target untouched");
            check(Apply(await Plan()) is { Interrupted: false, VerifiedUtc: not null } && !File.Exists(planPath) &&
                InstallReceipt.Load(receipt, game)?.MatchesLayout(game) == true,
                "Fresh manifest repair replaces a corrupt plan and commits a verified receipt");
        }

        // Append legal whitespace so the only reason for rejection is the byte budget.
        static void Pad(string path, int limit)
        {
            using var writer = new FileStream(path, FileMode.Append, FileAccess.Write);
            var spaces = new byte[65536];
            Array.Fill(spaces, (byte)' ');
            while (writer.Position <= limit)
                writer.Write(spaces, 0, (int)Math.Min(spaces.Length, limit + 1L - writer.Position));
        }
        File.WriteAllBytes(planPath, saved);
        check(Pack.HasPendingUpdate(game, planPath) && RecoveryTarget.Read(game, planPath) != null,
            "Valid saved recovery metadata is visible without staged files");
        var current = await Plan();
        Pad(planPath, FileSafety.MaxPackMetadataBytes);
        check(RecoveryTarget.Read(game, planPath) == null && Pack.Replay(game, planPath, null, null) == null,
            "Oversized recovery target cannot be loaded or replayed");
        check(!Pack.HasPendingUpdate(game, planPath) && Refuses<InvalidDataException>(() => Apply(current)) &&
              new FileInfo(planPath).Length == FileSafety.MaxPackMetadataBytes + 1L,
            "Oversized pending header is not parsed or overwritten during Apply");
        File.Delete(planPath);
        Pad(receipt, FileSafety.MaxPackMetadataBytes);
        check(InstallReceipt.Load(receipt, game) == null, "Oversized valid receipt is refused");
        var acfStamp = File.GetLastWriteTimeUtc(acf);
        Pad(acf, SteamAcf.MaxBytes);
        File.SetLastWriteTimeUtc(acf, acfStamp);
        check(SteamAcf.Read(game) == null && Refuses<InvalidDataException>(() => Apply(current)) && !File.Exists(planPath),
            "Oversized Steam metadata cannot reuse a cached timestamp or start Apply");
    }

    static async Task StateFuzz(string area, Action<bool, string> check)
    {
        var random = new Random(23003);
        var path = Path.Combine(area, "probe.json");
        const string leaf = "9ba626afa44a3aa3.patch_0";
        string Metadata(string name) => JsonSerializer.Serialize(new { format = 2, pack = new {
            version = "1", files = new[] { new { name, size = 0 } }
        } });
        var good = Metadata(leaf);
        var timer = Stopwatch.StartNew();
        File.WriteAllText(path, good, Encoding.UTF8);
        check(ManifestStore.Load(path)?.Pack?.Files.Single().Name == leaf, "BOM-prefixed manifest retains valid metadata");
        string Sized(long first) => JsonSerializer.Serialize(new { format = 2, pack = new {
            files = new[] { first, 1L }.Select((size, i) => new { name = $"9ba626afa44a3aa3.patch_{i}",
                size, sha256 = new string('a', 64), url = "https://example.invalid/pack" })
        } });
        var overflow = Sized(long.MaxValue);
        File.WriteAllText(path, overflow);
        check(ManifestStore.Load(path) == null, "Cache rejects cumulative pack size above Int64.MaxValue");
        ManifestStore.Save(path, Manifest.Parse(Sized(long.MaxValue - 1)));
        bool overflowRejected = false;
        try { ManifestStore.Save(path, Manifest.Parse(overflow)); }
        catch (InvalidDataException) { overflowRejected = true; }
        check(overflowRejected && ManifestStore.Load(path)?.Pack?.TotalSize == long.MaxValue,
            "An overflowing save preserves the previous exact Int64.MaxValue cache");
        File.WriteAllText(path, """[{"Event":"verified","Pack":"76561198012345678","Profile":"full"}]""", Encoding.UTF8);
        check(SupportHistory.Read(path).Single().Pack == null, "History masks account numbers even in version labels");
        string[] malformed = ["", "null", "[]", """{"pack":{"files":[null]}}""", """{"pack":{"files":null}}""",
            """[{"Event":"verified","Pack":"\uD800"}]""", """{"entries":{"x":null}}"""];
        string[] attacks = ["../", @"..\", "C:", @"C:\", @"\\host\share\", "/root/", "logs/", @"a\b\", ":", ".", " "];
        for (int i = 0; i < 44; i++)
        {
            var bad = i < malformed.Length ? malformed[i] : good[..random.Next(good.Length)];
            File.WriteAllText(path, bad, i % 2 == 0 ? Encoding.UTF8 : new UTF8Encoding(false));
            check(ManifestStore.Load(path) == null && SupportHistory.Read(path).Count == 0 && SessionLog.Read(path).Count == 0 &&
                PackArtifactEngine.LoadHashCache(path).IsEmpty && File.ReadAllText(path) == bad,
                $"Corrupt metadata is ignored without modifying source {i}");

            var part = attacks[i % attacks.Length];
            var name = part is "." or " " ? leaf + part : part == ":" ? leaf + ":stream" : part + leaf;
            File.WriteAllText(path, Metadata(name));
            bool rejected = false;
            try { PackArtifactEngine.ValidateArtifactName(name); }
            catch (InvalidDataException) { rejected = true; }
            bool verified = true;
            try { await PackArtifactEngine.VerifyPackFilesAsync(area, [new PackFile { Name = name, Size = 0, Sha256 = PackFile.EmptySha }]); }
            catch (InvalidDataException) { verified = false; }
            check(rejected && !verified && ManifestStore.Load(path) == null, $"Unsafe relative artifact names rejected {i}");
        }
        check(timer.ElapsedMilliseconds < 1500, $"Wave 23 state fuzz 90 cases in {timer.Elapsed.TotalMilliseconds:F2} ms");
    }

    static void Space(Action<bool, string> check)
    {
        foreach (var free in new[] { 50L << 30, (70L << 30) - 1 })
        {
            bool install = false, game = false;
            try { HellForgeSetup.CheckSetupSpace(free, @"Q:\"); }
            catch (IOException e) { install = e.Message.Contains(@"Q:\") && e.Message.Contains("70 GB"); }
            try { HellForgeSetup.CheckGameSpace(free, 0, @"Q:\"); }
            catch (IOException e) { game = e.Message.Contains(@"Q:\") && e.Message.Contains("70 GB"); }
            check(install && game, "both setup checks reject " + free + " bytes and name the drive and 70 GB budget");
        }
        HellForgeSetup.CheckSetupSpace(70L << 30, @"Q:\"); HellForgeSetup.CheckGameSpace(70L << 30, 0, @"Q:\");
        HellForgeSetup.CheckGameSpace(22L << 30, 48L << 30, @"Q:\");
        check(true, "70 GB is sufficient and resumed game bytes count towards the same budget");
    }
    static void FakeInstall(string root)
    {
        Directory.CreateDirectory(Path.Combine(root, "app", "cli")); Directory.CreateDirectory(Path.Combine(root, "mods"));
        File.WriteAllText(Path.Combine(root, "hellforge-install.json"), "{\"schemaVersion\":1,\"buildId\":\"25480438\"}");
        File.WriteAllText(Path.Combine(root, "HellForge.exe"), "fixture"); File.WriteAllText(Path.Combine(root, "app", "cli", "HellForge.Cli.exe"), "fixture");
    }
    static async Task Installers(string area, Action<bool, string> check)
    {
        var body = new byte[] { 1, 2, 3, 4, 5, 6 };
        var artifact = new PackFile { Name = "fixture.exe", Size = body.Length, Sha256 = Convert.ToHexString(SHA256.HashData(body)).ToLowerInvariant(), Url = "https://invalid.example/never" };
        var legacy = Path.Combine(area, "legacy"); Directory.CreateDirectory(legacy);
        var target = Path.Combine(area, "new", "Forge"); var cache = HellForgeSetup.InstallCache(target);
        var old = HellForgeSetup.InstallerPath(legacy, artifact); File.WriteAllBytes(old, body);
        bool unpacked = false;
        var installed = await HellForgeSetup.InstallAsync(target, null, default, artifact: artifact,
            unpack: (installer, staging) => { unpacked = installer == HellForgeSetup.InstallerPath(cache, artifact); FakeInstall(staging); return Task.CompletedTask; },
            spaceCheck: _ => { }, cacheAvailableBytes: _ => long.MaxValue, legacyCache: legacy);
        check(installed == target && unpacked && !File.Exists(old) && File.ReadAllBytes(HellForgeSetup.InstallerPath(cache, artifact)).SequenceEqual(body),
            "default-cache install moves and runs the verified legacy installer without a network request or duplicate copy");
        File.Delete(HellForgeSetup.InstallerPath(cache, artifact)); File.WriteAllBytes(old, body[..3]);
        bool stopped = false;
        try { await HellForgeSetup.InstallAsync(Path.Combine(area, "new", "OtherForge"), null, default, artifact: artifact,
            spaceCheck: _ => { }, cacheAvailableBytes: _ => 0, legacyCache: legacy); }
        catch (IOException) { stopped = true; }
        check(stopped && !File.Exists(old) && File.ReadAllBytes(HellForgeSetup.InstallerPath(cache, artifact)).SequenceEqual(body[..3]),
            "default-cache install moves a legacy partial before capacity preflight so its exact bytes remain resumable");
        File.WriteAllBytes(old, body[..2]);
        await HellForgeSetup.ReuseInstallerAsync(legacy, cache, artifact, default);
        check(!File.Exists(old) && new FileInfo(HellForgeSetup.InstallerPath(cache, artifact)).Length == 3,
            "installer migration keeps the longer target partial and removes the redundant legacy copy");
        File.WriteAllBytes(old, new byte[body.Length]);
        await HellForgeSetup.ReuseInstallerAsync(legacy, cache, artifact, default);
        check(!File.Exists(old) && new FileInfo(HellForgeSetup.InstallerPath(cache, artifact)).Length == 3,
            "a corrupt full legacy installer cannot replace a useful target partial");
        File.WriteAllBytes(old, body);
        await HellForgeSetup.ReuseInstallerAsync(legacy, cache, artifact, default);
        check(!File.Exists(old) && File.ReadAllBytes(HellForgeSetup.InstallerPath(cache, artifact)).SequenceEqual(body),
            "a verified legacy installer replaces a shorter partial without retaining two copies");

        // #4: DefaultRoot cache and remembered last install cache reuse when switching targets.
        var defaultRootCache = HellForgeSetup.InstallCache(Path.Combine(area, "default-root", "HellForge"));
        var emptyLegacy = Path.Combine(area, "empty-legacy"); Directory.CreateDirectory(emptyLegacy);
        var defaultInstaller = HellForgeSetup.InstallerPath(defaultRootCache, artifact);
        Directory.CreateDirectory(defaultRootCache); File.WriteAllBytes(defaultInstaller, body);
        var movedTarget = Path.Combine(area, "moved-drive", "HellForge");
        bool movedUnpacked = false;
        var movedInstalled = await HellForgeSetup.InstallAsync(movedTarget, null, default, artifact: artifact,
            unpack: (installer, staging) => { movedUnpacked = installer == HellForgeSetup.InstallerPath(HellForgeSetup.InstallCache(movedTarget), artifact); FakeInstall(staging); return Task.CompletedTask; },
            spaceCheck: _ => { }, cacheAvailableBytes: _ => long.MaxValue, legacyCache: emptyLegacy, defaultRootCache: defaultRootCache);
        check(movedInstalled == movedTarget && movedUnpacked && !File.Exists(defaultInstaller) &&
            File.ReadAllBytes(HellForgeSetup.InstallerPath(HellForgeSetup.InstallCache(movedTarget), artifact)).SequenceEqual(body),
            "default-cache install reuses an installer from InstallCache(DefaultRoot) when switching to another target");

        var rememberedLegacy = Path.Combine(area, "remembered-legacy"); Directory.CreateDirectory(rememberedLegacy);
        var emptyDefault = Path.Combine(area, "empty-default");
        var firstCustom = Path.Combine(area, "first-custom", "Forge");
        var firstCache = HellForgeSetup.InstallCache(firstCustom);
        Directory.CreateDirectory(firstCache); File.WriteAllBytes(HellForgeSetup.InstallerPath(firstCache, artifact), body);
        try
        {
            await HellForgeSetup.InstallAsync(firstCustom, null, default, artifact: artifact,
                unpack: (_, _) => throw new IOException("simulated stop after cache selection"),
                spaceCheck: _ => { }, cacheAvailableBytes: _ => long.MaxValue, legacyCache: rememberedLegacy, defaultRootCache: emptyDefault);
        }
        catch (IOException) { }
        var firstPartial = HellForgeSetup.InstallerPath(firstCache, artifact);
        File.WriteAllBytes(firstPartial, body[..4]);
        var secondCustom = Path.Combine(area, "second-custom", "Forge");
        bool rememberedStopped = false;
        try
        {
            await HellForgeSetup.InstallAsync(secondCustom, null, default, artifact: artifact,
                spaceCheck: _ => { }, cacheAvailableBytes: _ => 0, legacyCache: rememberedLegacy, defaultRootCache: emptyDefault);
        }
        catch (IOException) { rememberedStopped = true; }
        check(rememberedStopped && !File.Exists(firstPartial) &&
            File.ReadAllBytes(HellForgeSetup.InstallerPath(HellForgeSetup.InstallCache(secondCustom), artifact)).SequenceEqual(body[..4]),
            "default-cache install moves a partial from the remembered last install cache before capacity preflight");

        // #5: Injectable cross-volume copy migration branch (low-space refusal, .migrating cleanup, copy & source removal).
        var crossOld = Path.Combine(area, "cross-old"); Directory.CreateDirectory(crossOld);
        var crossNew = Path.Combine(area, "cross-new"); Directory.CreateDirectory(crossNew);
        var crossSource = HellForgeSetup.InstallerPath(crossOld, artifact);
        var crossTarget = HellForgeSetup.InstallerPath(crossNew, artifact);
        var crossTemp = crossTarget + ".migrating";
        File.WriteAllBytes(crossSource, body);
        bool lowSpaceRejected = false;
        try
        {
            await HellForgeSetup.ReuseInstallerAsync(crossOld, crossNew, artifact, default,
                _ => body.Length + HellForgeSetup.CacheReserve - 1, sameVolume: false);
        }
        catch (IOException) { lowSpaceRejected = true; }
        check(lowSpaceRejected && File.Exists(crossSource) && !File.Exists(crossTarget) && !File.Exists(crossTemp),
            "cross-volume installer migration refuses low space without touching source or leaving .migrating");

        bool copyFailed = false;
        try
        {
            await HellForgeSetup.ReuseInstallerAsync(crossOld, crossNew, artifact, default,
                _ => long.MaxValue, sameVolume: false,
                copyFile: async (_, temp, _, _) => { await File.WriteAllBytesAsync(temp, body[..2]); throw new IOException("simulated cross-volume write failure"); });
        }
        catch (IOException) { copyFailed = true; }
        check(copyFailed && File.Exists(crossSource) && !File.Exists(crossTarget) && !File.Exists(crossTemp),
            "failed cross-volume migration cleans up .migrating and preserves the source file");

        File.WriteAllBytes(crossTemp, [9, 9]);
        await HellForgeSetup.ReuseInstallerAsync(crossOld, crossNew, artifact, default,
            _ => body.Length + HellForgeSetup.CacheReserve, sameVolume: false);
        check(!File.Exists(crossSource) && !File.Exists(crossTemp) && File.ReadAllBytes(crossTarget).SequenceEqual(body),
            "cross-volume installer migration copies verified bytes, cleans up stale .migrating, and removes source");
    }
    static async Task Appearance(string area, Action<bool, string> check)
    {
        var root = Path.Combine(area, "Forge"); FakeInstall(root);
        var commands = new Commands(root); var client = new HellForgeClient(root, commands) { AvailablePackBytes = _ => long.MaxValue, RequireCliQuiescent = () => { } };
        var body = new byte[300000]; body[0] = 7;
        var source = Path.Combine(area, "source"); Directory.CreateDirectory(source); var local = Path.Combine(source, "asset"); File.WriteAllBytes(local, body);
        var hash = Convert.ToHexString(SHA256.HashData(body)).ToLowerInvariant();
        var file = new PackFile { Name = "appearance.patch_0", Size = body.Length, Sha256 = hash };
        var selection = new HellForgePack.Selection("clonedivers", "full", "current", HellForgePack.SupportedBuild, hash, new(), [file]);
        async Task<string> Export(string mode, string version, int age)
        {
            var output = Path.Combine(client.CacheRoot, "exports", mode + "-" + Guid.NewGuid().ToString("N"));
            var selected = selection with { Mode = mode, Version = version };
            await HellForgePack.ExportAsync(new(selected, output, new() { [hash] = local }), false);
            Directory.SetLastWriteTimeUtc(output, DateTime.UtcNow.AddMinutes(age)); return output;
        }
        var obsolete = await Export("clonedivers", "obsolete", -10);
        var current = await Export("clonedivers", "current", -9);
        var newest = await Export("clonedivers", "newest", -8);
        var empireOld = await Export("empire", "old", -7); var empireNewest = await Export("empire", "newest", -6);
        var manual = Path.Combine(client.CacheRoot, "exports", "manual-export"); Directory.CreateDirectory(manual); File.WriteAllText(Path.Combine(manual, "sentinel"), "keep");
        var unfinished = Path.Combine(client.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(unfinished);
        string Backup(string state)
        {
            var folder = Path.Combine(client.CacheRoot, "backups", "20260101-000000-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(folder);
            if (state.Length > 0) File.WriteAllText(Path.Combine(folder, "outcome.json"), JsonSerializer.Serialize(new { outcome = state }));
            return folder;
        }
        var oldApplied = Backup("applied"); var oldRestored = Backup("restored"); var incomplete = Backup("");
        await client.InstallPackAsync(current, selection);
        using var firstIntent = JsonDocument.Parse(File.ReadAllText(client.PackIntentPath)); var firstBackup = firstIntent.RootElement.GetProperty("Backup").GetString()!;
        check(!Directory.Exists(oldApplied) && !Directory.Exists(oldRestored) && Directory.Exists(firstBackup) && Directory.Exists(incomplete),
            "successful apply prunes older completed backups and keeps the current and incomplete backups");
        check(!Directory.Exists(obsolete) && !Directory.Exists(empireOld) && Directory.Exists(current) && Directory.Exists(newest) && Directory.Exists(empireNewest),
            "successful apply keeps installed selections and the newest export per mode while pruning superseded receipts");
        check(File.Exists(Path.Combine(manual, "sentinel")) && Directory.Exists(unfinished), "storage pruning preserves manual folders and unreceipted exports");
        var pendingText = File.ReadAllText(client.PackIntentPath).Replace("\"applied\"", "\"pending\""); File.WriteAllText(client.PackIntentPath, pendingText);
        var pendingBackup = Backup("applied"); var pendingExport = await Export("empire", "superseded", -20);
        client.PrunePackStorage(firstBackup, new(commands.Mods, [], null));
        check(Directory.Exists(pendingBackup) && Directory.Exists(pendingExport), "pending appearance intent prevents all completed-storage pruning");
        File.WriteAllText(client.PackIntentPath, pendingText.Replace("\"pending\"", "\"applied\""));
        commands.FailSwitch = true;
        bool restored = false;
        try { await client.InstallPackAsync(newest, selection with { Version = "newest" }); }
        catch (IOException e) { restored = e.Message.Contains("were restored"); }
        using var restoredIntent = JsonDocument.Parse(File.ReadAllText(client.PackIntentPath)); var restoredBackup = restoredIntent.RootElement.GetProperty("Backup").GetString()!;
        check(restored && restoredIntent.RootElement.GetProperty("State").GetString() == "restored" && Directory.Exists(restoredBackup) && !Directory.Exists(firstBackup) && !Directory.Exists(pendingBackup) && !Directory.Exists(pendingExport),
            "successful automatic restore prunes completed history only after its terminal recovery record and keeps its own backup");
        var blocked = Backup("recovery-needed"); var retained = Backup("applied");
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(!Directory.Exists(retained) && Directory.Exists(blocked),
            "recovery-needed outcome stays kept without preventing cleanup of older completed backups");

        var unknownOutcome = Backup("outcome-unknown");
        var corruptOutcome = Backup(""); File.WriteAllText(Path.Combine(corruptOutcome, "outcome.json"), "{broken");
        var futureBackup = Path.Combine(client.CacheRoot, "backups", "20990101-000000-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(futureBackup);
        File.WriteAllText(Path.Combine(futureBackup, "outcome.json"), JsonSerializer.Serialize(new { outcome = "applied" }));
        var olderCompleted = Backup("applied");
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(Directory.Exists(unknownOutcome) && Directory.Exists(corruptOutcome) && Directory.Exists(futureBackup) && !Directory.Exists(olderCompleted),
            "outcome-unknown, unreadable outcome, and future-timestamped backups stay kept while older completed backups prune");

        // Pending .gameplay.json for this root aborts all pruning globally.
        var gameplayBackup = Path.Combine(client.CacheRoot, "backups", "gameplay-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(gameplayBackup);
        var gameplayIntentPath = client.PackIntentPath + ".gameplay.json";
        File.WriteAllText(gameplayIntentPath, JsonSerializer.Serialize(new {
            Root = client.Root, Catalog = HellForgeGameplayCatalog.Pinned.Id, Backup = gameplayBackup,
            SnapshotSha256 = new string('a', 64), State = "pending", OptionalDefaultsApplied = false
        }));
        var gameplayWaitBackup = Backup("applied");
        var gameplayWaitExport = await Export("empire", "wait-gameplay", -30);
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(client.InterruptedGameplayProblem() != null && Directory.Exists(gameplayWaitBackup) && Directory.Exists(gameplayWaitExport),
            "pending .gameplay.json intent for this root prevents all completed-storage pruning");
        File.Delete(gameplayIntentPath);

        // Second root's pending <hash>.json protects only its own Backup; unreadable/oversized transaction records are skipped.
        var transactionsDir = Path.GetDirectoryName(client.PackIntentPath)!;
        var otherRoot = Path.Combine(area, "OtherForge");
        var otherIdentity = OperatingSystem.IsWindows() ? otherRoot.ToUpperInvariant() : otherRoot;
        var otherHash = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(otherIdentity))).ToLowerInvariant();
        var otherBackup = Backup("applied");
        File.WriteAllText(Path.Combine(transactionsDir, otherHash + ".json"), JsonSerializer.Serialize(new {
            Format = 1, Root = otherRoot, Backup = otherBackup, Mode = "clonedivers",
            BeforeSha256 = new string('b', 64), State = "pending"
        }));
        var corruptTx = Path.Combine(transactionsDir, "corrupt-other.json"); File.WriteAllText(corruptTx, "{broken");
        var oversizedTx = Path.Combine(transactionsDir, "oversized-other.json"); File.WriteAllText(oversizedTx, new string(' ', 20000));
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(Directory.Exists(otherBackup) && !Directory.Exists(gameplayWaitBackup) && !Directory.Exists(gameplayWaitExport),
            "second root pending transaction and corrupt records protect that backup without aborting cleanup for this root");
        File.Delete(corruptTx); File.Delete(oversizedTx);

        // Non-launcher receipted export folder (empire-copy) and corrupt receipt export stay kept while superseded launcher exports prune.
        var empireCopy = Path.Combine(client.CacheRoot, "exports", "empire-copy");
        await HellForgePack.ExportAsync(new(selection with { Mode = "empire", Version = "manual-copy" }, empireCopy, new() { [hash] = local }), false);
        Directory.SetLastWriteTimeUtc(empireCopy, DateTime.UtcNow.AddMinutes(10));
        var corruptExport = Path.Combine(client.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(corruptExport);
        File.WriteAllText(Path.Combine(corruptExport, HellForgePack.ReceiptName), "{broken");
        var supersededEmpire = await Export("empire", "superseded-again", -40);
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(Directory.Exists(empireCopy) && Directory.Exists(empireNewest) && Directory.Exists(corruptExport) && !Directory.Exists(supersededEmpire),
            "non-launcher receipted folder and damaged receipts stay kept while superseded launcher exports prune");

        // Resumable deletion: locked file deletes previous-pack first, preserves outcome.json, and retries cleanly when unlocked; deleting-* retries too.
        var lockedBackup = Backup("applied");
        var lockedPrev = Path.Combine(lockedBackup, "previous-pack"); Directory.CreateDirectory(lockedPrev);
        var lockedPrevFile = Path.Combine(lockedPrev, "pack.patch_0"); File.WriteAllBytes(lockedPrevFile, [1, 2, 3]);
        var lockedBefore = Path.Combine(lockedBackup, "before.json"); File.WriteAllText(lockedBefore, "{}");
        using (new FileStream(lockedBefore, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
        {
            client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
            check(!File.Exists(lockedPrevFile) && File.Exists(Path.Combine(lockedBackup, "outcome.json")),
                "locked backup cleanup deletes previous-pack first while preserving outcome.json for retry");
        }
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(!Directory.Exists(lockedBackup), "subsequent prune finishes deleting previously locked backup");

        var deletingBackup = Path.Combine(client.CacheRoot, "backups", "deleting-20260101-000000-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(deletingBackup, "previous-pack"));
        File.WriteAllText(Path.Combine(deletingBackup, "outcome.json"), """{"outcome":"applied"}""");
        File.WriteAllBytes(Path.Combine(deletingBackup, "previous-pack", "old.patch_0"), [4, 5]);
        var deletingExport = Path.Combine(client.CacheRoot, "exports", "deleting-empire-" + Guid.NewGuid().ToString("N"));
        Directory.Move(await Export("empire", "deleting", -40), deletingExport);
        var outsideSentinelDir = Path.Combine(area, "junction-target"); Directory.CreateDirectory(outsideSentinelDir);
        var outsideSentinel = Path.Combine(outsideSentinelDir, "keep.txt"); File.WriteAllText(outsideSentinel, "untouched");
        var deletingJunctionBackup = Path.Combine(client.CacheRoot, "backups", "deleting-20260101-000000-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(deletingJunctionBackup);
        File.WriteAllText(Path.Combine(deletingJunctionBackup, "outcome.json"), """{"outcome":"applied"}""");
        var junctionPath = Path.Combine(deletingJunctionBackup, "previous-pack");
        bool junctionCreated = TryCreateJunction(junctionPath, outsideSentinelDir);
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(!Directory.Exists(deletingBackup) && !Directory.Exists(deletingExport) && File.Exists(outsideSentinel) &&
            (!OperatingSystem.IsWindows() || junctionCreated && Directory.Exists(deletingJunctionBackup)),
            "PrunePackStorage retries unlinked deleting-* folders and refuses linked deleting-* folders without touching targets");
        if (junctionCreated) Directory.Delete(junctionPath);
        if (Directory.Exists(deletingJunctionBackup)) Directory.Delete(deletingJunctionBackup, true);

        var extras = await Export("empire", "player-files", -40);
        var noFormat = Path.Combine(await Export("empire", "missing-format", -40), HellForgePack.ReceiptName);
        var damaged = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(noFormat))!.AsObject();
        damaged.Remove("Format");
        File.WriteAllText(noFormat, damaged.ToJsonString());
        var ambiguous = Path.Combine(await Export("empire", "duplicate-format", -40), HellForgePack.ReceiptName);
        var repeated = "{\"format\":2," + File.ReadAllText(ambiguous)[1..];
        File.WriteAllText(ambiguous, repeated);
        var personal = Directory.CreateDirectory(Path.Combine(client.CacheRoot, "backups", "personal.bak")).FullName;
        File.WriteAllText(Path.Combine(personal, "sentinel"), "keep");
        File.WriteAllText(Path.Combine(transactionsDir, "obsolete.json"), JsonSerializer.Serialize(new { State = "applied", Backup = personal }));
        var aged = DateTime.UtcNow.AddDays(-1);
        var unknown = new[] { "personal.bak", "deleting-personal", "backups/deleting-personal",
            "exports/deleting-personal", "exports/old.bak", "gameplay/manual", "gameplay/" + HellForgeGameplayCatalog.Pinned.Id + "/imports/manual" }
            .Select(name => Directory.CreateDirectory(Path.Combine(client.CacheRoot, name)).FullName)
            .Append(extras).Append(corruptExport).ToArray();
        foreach (var path in unknown)
        {
            File.WriteAllText(Path.Combine(path, "sentinel"), "keep");
            Directory.SetLastWriteTimeUtc(path, aged);
        }
        Directory.SetLastWriteTimeUtc(manual, aged);
        var edited = Path.Combine(await Export("empire", "edited", -50), file.Name);
        var written = File.GetLastWriteTimeUtc(edited);
        var changed = body.ToArray(); changed[^1] = 1;
        File.WriteAllBytes(edited, changed);
        File.SetLastWriteTimeUtc(edited, written);
        var heldExport = await Export("empire", "held", -60);
        var heldBackup = Backup("applied");
        var downloadLock = Path.Combine(client.CacheRoot, "appearance-downloads", "download.lock");
        using (new FileStream(downloadLock, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
            await ForgeDiskManager.AutoCleanStaleAsync(root);
            ForgeDiskManager.CleanSafeFilesSync(root, reclaimUnpreservedExports: true);
            check(Directory.Exists(heldExport) && Directory.Exists(heldBackup) && ForgeDiskManager.Analyze(root).ReclaimableBytes == 0,
                "the active appearance download lease protects exports and reusable backups from cleanup and reclaim estimates");
        }
        client.PrunePackStorage(restoredBackup, new(commands.Mods, [], null));
        check(File.Exists(edited) && File.ReadAllBytes(edited).SequenceEqual(changed),
            "superseded export cleanup preserves a patch edited in place with its original size and timestamp");
        await ForgeDiskManager.AutoCleanStaleAsync(root);
        await ForgeDiskManager.CleanSafeFilesAsync(root);
        ForgeDiskManager.CleanSafeFilesSync(root, reclaimUnpreservedExports: true);
        check(File.Exists(edited) && File.ReadAllBytes(edited).SequenceEqual(changed) && ForgeDiskManager.Analyze(root).ReclaimableBytes == 0,
            "disk cleanup and reclaim estimates exclude a same-size edited export");
        check(File.Exists(noFormat) && File.ReadAllText(noFormat) == damaged.ToJsonString(),
            "a missing receipt format cannot default to proof of export ownership");
        check(File.Exists(ambiguous) && File.ReadAllText(ambiguous) == repeated,
            "conflicting receipt formats are never evidence of export ownership");
        check(File.Exists(Path.Combine(personal, "sentinel")) && File.ReadAllText(Path.Combine(personal, "sentinel")) == "keep",
            "a terminal transaction path cannot authorize removal of a generic backup name");
        check(!Directory.Exists(heldExport) && !Directory.Exists(heldBackup) && Directory.Exists(unfinished) && Directory.Exists(empireCopy) &&
            unknown.Append(manual).All(path => File.Exists(Path.Combine(path, "sentinel")) &&
                File.ReadAllText(Path.Combine(path, "sentinel")) == "keep") &&
            File.ReadAllText(Path.Combine(corruptExport, HellForgePack.ReceiptName)) == "{broken",
            "storage pruning and ForgeDiskManager preserve manual exports, unknown cache folders, extra files and damaged receipts");

        var progress = new List<(long Done, long Total)>();
        var duplicate = file.Clone(); duplicate.Name = "duplicate.patch_0";
        var plan = new HellForgePack.Plan(selection with { Files = [file, duplicate] }, Path.Combine(area, "progress-export"), new() { [hash] = local });
        await HellForgePack.ExportAsync(plan, false, bytes: new Bytes(progress.Add));
        check(progress.Count > 4 && progress.Any(p => p.Done > 0 && p.Done < body.Length) && progress.Any(p => p.Done > body.Length && p.Done < body.Length * 2) &&
            progress.Last() == ((long)body.Length * 2, (long)body.Length * 2) && progress.All(p => p.Total == body.Length * 2) && progress.Zip(progress.Skip(1)).All(p => p.First.Done <= p.Second.Done),
            "optional public byte callback tracks cumulative local and duplicate assets in chunks through the full export");
    }
    static async Task ToggleReuse(string area, Action<bool, string> check)
    {
        var root = Path.Combine(area, "Forge"); FakeInstall(root);
        var commands = new Commands(root); var client = new HellForgeClient(root, commands) { AvailablePackBytes = _ => long.MaxValue, RequireCliQuiescent = () => { } };
        var source = Path.Combine(area, "source"); Directory.CreateDirectory(source);
        (PackFile File, string Path) MakeAsset(string name, int size, byte seed)
        {
            var data = new byte[size]; data[0] = seed;
            var path = Path.Combine(source, $"{name}.{seed}"); File.WriteAllBytes(path, data);
            var sha = Convert.ToHexString(SHA256.HashData(data)).ToLowerInvariant();
            return (new PackFile { Name = name, Size = data.Length, Sha256 = sha }, path);
        }
        var shared = MakeAsset("shared.patch_0", 1024, 1);
        var fullOnly = MakeAsset("variant.patch_1", 2048, 2);
        var lighterOnly = MakeAsset("variant.patch_1", 1536, 3);
        var fullSelection = new HellForgePack.Selection("clonedivers", "full", "r19", HellForgePack.SupportedBuild, shared.File.Sha256,
            new() { ["droids"] = true, ["covenant"] = false }, [shared.File, fullOnly.File]);
        var lighterSelection = new HellForgePack.Selection("clonedivers", "lighter", "r19", HellForgePack.SupportedBuild, lighterOnly.File.Sha256,
            new() { ["droids"] = true, ["covenant"] = false }, [shared.File, lighterOnly.File]);

        var fullExport = Path.Combine(client.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        await HellForgePack.ExportAsync(new(fullSelection, fullExport, new() { [shared.File.Sha256] = shared.Path, [fullOnly.File.Sha256] = fullOnly.Path }), false);
        await client.InstallPackAsync(fullExport, fullSelection);

        var lighterExport = Path.Combine(client.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        await HellForgePack.ExportAsync(new(lighterSelection, lighterExport, new() { [shared.File.Sha256] = shared.Path, [lighterOnly.File.Sha256] = lighterOnly.Path }), false);
        Directory.SetLastWriteTimeUtc(lighterExport, DateTime.UtcNow.AddMinutes(1));
        await client.InstallPackAsync(lighterExport, lighterSelection);

        var replan = await HellForgePack.PlanAsync(fullSelection, Path.Combine(client.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N")),
            [Path.Combine(root, "mods")]);
        check(!Directory.Exists(fullExport) && replan.Missing.Count == 0 &&
            replan.Local.TryGetValue(fullOnly.File.Sha256, out var backupReuse) &&
            backupReuse.StartsWith(Path.Combine(client.CacheRoot, "backups"), StringComparison.OrdinalIgnoreCase),
            "switching Full to Lighter prunes the older Full export yet re-planning Full reuses backup previous-pack with zero missing bytes");
        await HellForgePack.ExportAsync(replan, false);
        await HellForgePack.VerifyAsync(replan.Output, fullSelection);
        check(true, "re-planned Full export completes offline and verifies from backup previous-pack");

        var inactive = Path.Combine(root, "mods", "empire-" + Guid.NewGuid().ToString("N"));
        var empire = fullSelection with { Mode = "empire" };
        var stagedEmpire = Path.Combine(client.CacheRoot, "exports", Path.GetFileName(inactive));
        await HellForgePack.ExportAsync(new(empire, stagedEmpire,
            new() { [shared.File.Sha256] = shared.Path, [fullOnly.File.Sha256] = fullOnly.Path }), false);
        Directory.Move(stagedEmpire, inactive);
        var disabled = new HellForgeMod(HellForgePack.PackId("empire"), "Empire", false, inactive, []);
        commands.Mods.Add(disabled);
        var registry = Path.Combine(root, "mods", "hellforge-mods.json");
        var settings = JsonSerializer.Serialize(new { disabled = new[] { disabled.Id } });
        File.WriteAllText(registry, settings);
        using var applied = JsonDocument.Parse(File.ReadAllText(client.PackIntentPath));
        var backup = applied.RootElement.GetProperty("Backup").GetString()!;
        const long reserve = 32L << 30;
        client.AvailablePackBytes = _ => reserve;
        client.PrunePackStorage(backup, new(commands.Mods, [], null));
        check(Directory.Exists(backup), "32 GiB free keeps the latest applied backup");
        var modified = Path.Combine(client.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
        await HellForgePack.ExportAsync(new(empire, modified,
            new() { [shared.File.Sha256] = shared.Path, [fullOnly.File.Sha256] = fullOnly.Path }), false);
        var manifest = Path.Combine(modified, "manifest.json");
        var personal = File.ReadAllText(manifest).Replace("EmpireDivers", "PlayerDivers");
        File.WriteAllText(manifest, personal);
        client.AvailablePackBytes = _ => reserve - 1;
        client.PrunePackStorage(backup, new(commands.Mods, [], null));
        check(File.Exists(manifest) && File.ReadAllText(manifest) == personal && File.Exists(Path.Combine(modified, fullOnly.File.Name)),
            "low-space post-apply cleanup preserves an edited generated manifest with the original GUID and options");
        await HellForgePack.VerifyAsync(inactive, empire);
        check(!Directory.Exists(backup) && !Directory.Exists(replan.Output) &&
              commands.Mods.Contains(disabled) && File.ReadAllText(registry) == settings,
              "one byte below 32 GiB reclaims staging and backup while retaining verified disabled Empire");
        client.AvailablePackBytes = _ => long.MaxValue;

        // Completed "restored" backups also contribute previous-pack reuse, while outcome-unknown backups do not.
        var restoredOnly = MakeAsset("restored.patch_2", 1792, 4);
        var unknownOnly = MakeAsset("unknown.patch_3", 1920, 5);
        var restoredBackup = Path.Combine(client.CacheRoot, "backups", "20260101-000001-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(restoredBackup, "previous-pack"));
        File.Copy(restoredOnly.Path, Path.Combine(restoredBackup, "previous-pack", restoredOnly.File.Name));
        File.WriteAllText(Path.Combine(restoredBackup, "outcome.json"), JsonSerializer.Serialize(new { outcome = "restored" }));
        var unknownBackup = Path.Combine(client.CacheRoot, "backups", "20260101-000002-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(unknownBackup, "previous-pack"));
        File.Copy(unknownOnly.Path, Path.Combine(unknownBackup, "previous-pack", unknownOnly.File.Name));
        File.WriteAllText(Path.Combine(unknownBackup, "outcome.json"), JsonSerializer.Serialize(new { outcome = "outcome-unknown" }));
        var probeSelection = new HellForgePack.Selection("clonedivers", "full", "r19", HellForgePack.SupportedBuild, restoredOnly.File.Sha256,
            new(), [restoredOnly.File, unknownOnly.File]);
        var probePlan = await HellForgePack.PlanAsync(probeSelection, Path.Combine(client.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N")), []);
        check(probePlan.Local.ContainsKey(restoredOnly.File.Sha256) && probePlan.Missing.Select(m => m.Sha256).SequenceEqual([unknownOnly.File.Sha256]),
            "PlanAsync reuses previous-pack from restored backups and excludes incomplete or outcome-unknown backups");
    }
    internal static bool TryCreateJunction(string link, string target)
    {
        if (!OperatingSystem.IsWindows()) return false;
        var script = "$ErrorActionPreference = 'Stop'; New-Item -ItemType Junction -Path '" + link.Replace("'", "''") + "' -Target '" + target.Replace("'", "''") + "' | Out-Null";
        var start = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true };
        start.ArgumentList.Add("-NoProfile"); start.ArgumentList.Add("-NonInteractive"); start.ArgumentList.Add("-EncodedCommand");
        start.ArgumentList.Add(Convert.ToBase64String(Encoding.Unicode.GetBytes(script)));
        using var process = Process.Start(start);
        process?.WaitForExit();
        return process?.ExitCode == 0;
    }
    sealed class Bytes(Action<(long Done, long Total)> report) : IProgress<(long Done, long Total)>
    { public void Report((long Done, long Total) value) => report(value); }
    sealed class Commands(string root) : IHellForgeCommands
    {
        internal List<HellForgeMod> Mods = [new(HellForgeClient.DifficultyId, "Difficulty", true, Path.Combine(root, "mods", "difficulty"), [])];
        internal bool FailSwitch;
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            object result;
            switch (args[0])
            {
                case "status": result = new { install = root, hellforge = HellForgeRelease.Version, engine = HellForgeRelease.Engine, modSdk = HellForgeRelease.Sdk, gameBuild = HellForgePack.SupportedBuild, networkBlock = "wfp",
                    ready = new { gameCopy = true, sessionRunner = true }, session = new { running = false }, settings = new { multiplayer = true, localPlayFab = true, sandbox = true } }; break;
                case "mods": result = new { mods = Mods.Select(m => new { id = m.Id, name = m.Name, enabled = m.Enabled, folder = m.Folder, tags = m.Tags, version = m.Version }), problems = Array.Empty<string>() }; break;
                case "mod-add":
                    using (var manifest = JsonDocument.Parse(File.ReadAllText(args[2])))
                    {
                        var id = "pack." + manifest.RootElement.GetProperty("Guid").GetString(); var folder = Path.Combine(root, "mods", "selected"); Directory.CreateDirectory(folder);
                        foreach (var path in Directory.GetFiles(folder)) File.Delete(path);
                        foreach (var path in Directory.GetFiles(Path.GetDirectoryName(args[2])!)) File.Copy(path, Path.Combine(folder, Path.GetFileName(path)));
                        Mods.RemoveAll(m => m.Id == id); Mods.Add(new(id, "Selected", true, folder, [])); result = new { id };
                    }
                    break;
                case "mod-switch":
                    if (FailSwitch) { FailSwitch = false; throw new IOException("fixture appearance switch failure"); }
                    var index = Mods.FindIndex(m => m.Id == args[2]); Mods[index] = Mods[index] with { Enabled = args[4] == "yes" }; result = new { ok = true }; break;
                case "settings": result = new { ok = true }; break;
                default: throw new InvalidOperationException("Unexpected storage fixture command: " + args[0]);
            }
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
    }
}

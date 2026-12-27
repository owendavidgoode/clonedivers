using System.Security.Cryptography;
using System.Text.Json;

namespace Clonedivers;

public static partial class PackArtifactEngine
{
    internal static readonly AsyncLocal<Func<string, Pack.FileSnapshot, Pack.FileSnapshot>?> SnapshotOverride = new();
    static partial void SimulateSnapshot(string path, ref Pack.FileSnapshot? snapshot)
    {
        if (snapshot is { } actual && SnapshotOverride.Value is { } simulate)
            snapshot = simulate(path, actual);
    }
}

internal static class ModeRollbackTests
{
    internal sealed class SnapshotScope : IDisposable
    {
        readonly Func<string, Pack.FileSnapshot, Pack.FileSnapshot>? prior = PackArtifactEngine.SnapshotOverride.Value;
        public SnapshotScope(Func<string, Pack.FileSnapshot, Pack.FileSnapshot> simulate) =>
            PackArtifactEngine.SnapshotOverride.Value = simulate;
        // Preserve the real file ID and timestamps in positive warm-cache controls.
        public static SnapshotScope Journaled() => new((_, actual) =>
            OperatingSystem.IsWindows() && actual.Usn == 0 ? actual with { Usn = 1 } : actual);
        public void Dispose() => PackArtifactEngine.SnapshotOverride.Value = prior;
    }

    internal static async Task Run(string area, Action<bool, string> check)
    {
        await SameSizeEmpireWarmVerificationAsync(Path.Combine(area, "patch-1072"), check);
        await InvalidSnapshots(Path.Combine(area, "invalid-snapshot"), check);
        foreach (var mode in new[] { "clonedivers", "empire", "regular" })
        {
            var root = Path.Combine(area, mode, "Forge");
            Directory.CreateDirectory(Path.Combine(root, "mods"));
            var commands = new Commands(root, mode == "clonedivers" ? "empire" : "clonedivers");
            var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { }, AvailablePackBytes = _ => long.MaxValue };
            var before = commands.Mods.Select(m => (m.Id, m.Enabled)).ToArray();
            IOException? failure = null;
            try
            {
                if (mode == "regular") await client.PrepareRegularAsync();
                else
                {
                    var source = Path.Combine(area, mode, "source");
                    await File.WriteAllTextAsync(source, "mode rollback fixture");
                    var sha = Convert.ToHexString(SHA256.HashData(await File.ReadAllBytesAsync(source))).ToLowerInvariant();
                    var file = new PackFile { Name = "appearance.patch_0", Size = new FileInfo(source).Length, Sha256 = sha };
                    var selected = new HellForgePack.Selection(mode, "full", "fixture", HellForgePack.SupportedBuild, sha, new(), [file]);
                    var export = Path.Combine(area, mode, "export");
                    await HellForgePack.ExportAsync(new(selected, export, new() { [sha] = source }), false);
                    await client.InstallPackAsync(export, selected);
                }
            }
            catch (IOException error) { failure = error; }
            check(failure != null && failure.Message.Contains("restored", StringComparison.OrdinalIgnoreCase), mode + " reports failed apply after successful recovery" +
                (failure != null && !failure.Message.Contains("restored", StringComparison.OrdinalIgnoreCase) ? ": " + failure.Message : ""));
            check(commands.Mods.Select(m => (m.Id, m.Enabled)).SequenceEqual(before), mode + " rollback restores appearance, optional companions and order");
            check(!commands.Multiplayer && !commands.LocalBackend && !commands.SteamUdp, mode + " rollback restores all three settings changed by apply");
            if (!File.Exists(client.PackIntentPath)) { check(false, mode + " recovery intent must exist"); continue; }
            using var intent = JsonDocument.Parse(await File.ReadAllTextAsync(client.PackIntentPath));
            check(intent.RootElement.GetProperty("State").GetString() == "restored", mode + " rollback durably records restored outcome");
        }
        await InstalledSwitchAsync(Path.Combine(area, "installed"), check);
        await InterruptedPackImportAsync(Path.Combine(area, "interrupted-import"), check);
        await IndependentReplacementAsync(Path.Combine(area, "changed-target"), check);
        foreach (var scenario in new[] { "relay-only", "already-enabled", "legacy-status", "restore-not-applied" })
        {
            var root = Path.Combine(area, scenario, "Forge"); Directory.CreateDirectory(Path.Combine(root, "mods"));
            var commands = new Commands(root, "clonedivers")
            {
                Multiplayer = scenario == "relay-only", LocalBackend = scenario == "relay-only",
                SteamUdp = scenario == "already-enabled", EmitSteamUdp = scenario != "legacy-status",
                IgnoreRestoreSteamUdp = scenario == "restore-not-applied"
            };
            var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
            IOException? failure = null;
            try { await client.PrepareRegularAsync(); } catch (IOException error) { failure = error; }
            using var intent = JsonDocument.Parse(await File.ReadAllTextAsync(client.PackIntentPath));
            var state = intent.RootElement.GetProperty("State").GetString();
            switch (scenario)
            {
                case "relay-only":
                    check(failure != null && state == "restored" && commands.Multiplayer && commands.LocalBackend && !commands.SteamUdp,
                        "relay-only drift triggers recovery even when multiplayer/backend already match"); break;
                case "already-enabled":
                    check(state == "restored" && commands.SteamUdp && !commands.Multiplayer && !commands.LocalBackend,
                        "rollback preserves a previously enabled relay preference"); break;
                case "legacy-status":
                    check(state == "restored" && commands.SteamUdp && (await client.StatusAsync()).SteamUdp == null &&
                        commands.SettingsCalls[1].All(arg => arg != "--steam-udp"),
                        "legacy status without relay evidence does not invent a rollback preference"); break;
                case "restore-not-applied":
                    check(failure != null && failure.Message.Contains("recovery needs attention") && state == "pending",
                        "rollback cannot report restored when relay settings acknowledgement did not apply");
                    commands.IgnoreRestoreSteamUdp = false;
                    var recoveryClient = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
                    await MissingSettings(recoveryClient, commands, check);
                    await recoveryClient.RecoverInterruptedPackAsync();
                    using (var recovered = JsonDocument.Parse(await File.ReadAllTextAsync(client.PackIntentPath)))
                        check(!commands.SteamUdp && recovered.RootElement.GetProperty("State").GetString() == "restored",
                            "new client restores relay preference from durable interrupted recovery snapshot");
                    break;
            }
        }
        foreach (var mode in new[] { "clonedivers", "empire", "regular" })
        {
            var root = Path.Combine(area, "interrupted-" + mode, "Forge"); Directory.CreateDirectory(Path.Combine(root, "mods"));
            var commands = new Commands(root, mode == "clonedivers" ? "empire" : "clonedivers") { ThrowUnknownOutcome = true };
            var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { }, AvailablePackBytes = _ => long.MaxValue };
            var before = commands.Mods.Select(m => (m.Id, m.Enabled)).ToArray();
            try
            {
                if (mode == "regular") await client.PrepareRegularAsync();
                else
                {
                    var source = Path.Combine(area, "interrupted-" + mode, "source"); await File.WriteAllTextAsync(source, "fixture");
                    var sha = Convert.ToHexString(SHA256.HashData(await File.ReadAllBytesAsync(source))).ToLowerInvariant();
                    var selected = new HellForgePack.Selection(mode, "full", "fixture", HellForgePack.SupportedBuild, sha, new(),
                        [new PackFile { Name = "appearance.patch_0", Size = new FileInfo(source).Length, Sha256 = sha }]);
                    var export = Path.Combine(area, "interrupted-" + mode, "export");
                    await HellForgePack.ExportAsync(new(selected, export, new() { [sha] = source }), false);
                    await client.InstallPackAsync(export, selected);
                }
                check(false, mode + " fixture must interrupt after saving settings");
            }
            catch (HellForgeCommandOutcomeUnknownException) { }
            var recovery = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
            await InterruptedOrderConflictAsync(recovery, commands, check);
            // A real independent player choice must still prevent automatic recovery.
            var optional = commands.Mods.FindIndex(m => m.Id == HellForgePreset.CleanExit);
            commands.Mods[optional] = commands.Mods[optional] with { Enabled = true };
            InvalidDataException? conflict = null;
            try { await recovery.RecoverInterruptedPackAsync(); } catch (InvalidDataException error) { conflict = error; }
            check(conflict != null && commands.Mods[optional].Enabled, mode + " interrupted recovery preserves an unrelated optional choice");
            commands.Mods[optional] = commands.Mods[optional] with { Enabled = false };
            var companion = commands.Mods.FindIndex(m => m.Id == HellForgePreset.EmpireAtstWriter);
            var priorCompanion = commands.Mods[companion];
            commands.Mods[companion] = priorCompanion with { Version = "player-changed-version" };
            conflict = null;
            try { await recovery.RecoverInterruptedPackAsync(); } catch (InvalidDataException error) { conflict = error; }
            check(conflict != null && commands.Mods[companion].Version == "player-changed-version",
                mode + " interrupted recovery still protects a changed companion version");
            commands.Mods[companion] = priorCompanion;
            // Only the target import can replace a pack. A conflict elsewhere must
            // be detected before removing that import or rolling back any switches.
            foreach (var id in new[] { HellForgeClient.DifficultyId, before[0].Id })
            {
                var index = commands.Mods.FindIndex(m => m.Id == id);
                var prior = commands.Mods[index];
                commands.Mods[index] = prior with { Version = "independent-update" };
                var atConflict = commands.Mods.ToArray();
                var writes = commands.Writes;
                conflict = null;
                try { await recovery.RecoverInterruptedPackAsync(); } catch (InvalidDataException error) { conflict = error; }
                check(conflict != null && commands.Writes == writes && commands.Mods.SequenceEqual(atConflict),
                    mode + " interrupted recovery refuses changed " + id + " before any writes");
                commands.Mods[index] = prior;
            }
            Exception? failed = null;
            try { await recovery.RecoverInterruptedPackAsync(); } catch (InvalidDataException error) { failed = error; }
            check(failed == null && commands.Mods.Select(m => (m.Id, m.Enabled)).SequenceEqual(before) && !commands.SteamUdp,
                mode + " interrupted recovery accepts its own companion toggles and restores the prior selection" + (failed == null ? "" : ": " + failed.Message));
        }
    }

    static async Task IndependentReplacementAsync(string area, Action<bool, string> check)
    {
        foreach (var scenario in new[] { "first install", "replacement", "changed bytes", "changed manifest", "changed receipt", "extra file", "removed", "legacy", "immediate", "late edit" })
        {
            var dir = Path.Combine(area, scenario);
            var root = Path.Combine(dir, "Forge");
            bool hadPack = scenario is "replacement" or "removed" or "immediate" or "late edit";
            var commands = new Commands(root, hadPack ? "empire" : "clonedivers");
            HellForgeClient Client() => new(root, commands) { RequireCliQuiescent = () => { }, AvailablePackBytes = _ => long.MaxValue };
            var client = Client();
            var target = Path.Combine(root, "mods", HellForgePack.PackId("empire"));
            const string name = "appearance.patch_0";
            async Task<HellForgePack.Selection> Export(string folder, string version)
            {
                var source = Path.Combine(dir, "source");
                await File.WriteAllTextAsync(source, version);
                var hash = await HellForgePack.HashAsync(source);
                var selection = new HellForgePack.Selection("empire", "full", version, HellForgePack.SupportedBuild, hash, new(),
                    [new PackFile { Name = name, Size = new FileInfo(source).Length, Sha256 = hash }]);
                await HellForgePack.ExportAsync(new(selection, folder, new() { [hash] = source }), false);
                return selection;
            }
            if (hadPack)
            {
                File.Delete(Path.Combine(target, "sentinel"));
                Directory.Delete(target);
                await Export(target, "old");
            }
            var export = Path.Combine(dir, "incoming");
            var incoming = await Export(export, "launcher");
            commands.AfterImport = () =>
            {
                if (scenario == "immediate")
                {
                    PackArtifactEngine.ClearReadOnlyIfPresent(Path.Combine(target, name));
                    File.WriteAllText(Path.Combine(target, name), "personal");
                    throw new IOException("failed import with a concurrent target edit");
                }
                throw new HellForgeCommandOutcomeUnknownException("Lost mod-add reply");
            };
            try { await client.InstallPackAsync(export, incoming); }
            catch (IOException) { }
            if (scenario == "immediate")
            {
                check(commands.Writes == 1 && File.ReadAllText(Path.Combine(target, name)) == "personal" &&
                    client.InterruptedPackProblem() != null, "immediate appearance rollback refuses independently changed bytes");
                continue;
            }
            var intent = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(client.PackIntentPath))!;
            var snapshot = Path.Combine(intent["Backup"]!.GetValue<string>(), "before.json");
            switch (scenario)
            {
                case "first install":
                case "replacement":
                    PackArtifactEngine.ClearReadOnlyInDirectory(target);
                    Directory.Delete(target, true);
                    await Export(target, "personal");
                    break;
                case "changed bytes":
                    PackArtifactEngine.ClearReadOnlyIfPresent(Path.Combine(target, name));
                    File.WriteAllText(Path.Combine(target, name), "personal");
                    break;
                case "changed manifest": File.AppendAllText(Path.Combine(target, "manifest.json"), " "); break;
                case "changed receipt": File.AppendAllText(Path.Combine(target, HellForgePack.ReceiptName), " "); break;
                case "extra file": File.WriteAllText(Path.Combine(target, "keep"), "personal"); break;
                case "removed": commands.Mods.RemoveAll(m => m.Id == HellForgePack.PackId("empire")); break;
                case "legacy":
                    var saved = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(snapshot))!.AsObject();
                    foreach (var key in saved.Select(p => p.Key).Except(new[] { "mods", "status", "files" }).ToArray()) saved.Remove(key);
                    File.WriteAllText(snapshot, saved.ToJsonString());
                    intent["BeforeSha256"] = await HellForgePack.HashAsync(snapshot);
                    File.WriteAllText(client.PackIntentPath, intent.ToJsonString());
                    break;
            }
            var prior = commands.Mods.ToArray();
            int writes = commands.Writes;
            var files = Directory.GetFiles(target).ToDictionary(p => p, File.ReadAllBytes);
            var pending = File.ReadAllBytes(client.PackIntentPath);
            var recovery = Client();
            if (scenario == "late edit")
                recovery.AvailablePackBytes = _ =>
                {
                    var asset = Path.Combine(target, name);
                    files[asset] = "personal"u8.ToArray();
                    PackArtifactEngine.ClearReadOnlyIfPresent(asset);
                    File.WriteAllBytes(asset, files[asset]);
                    return long.MaxValue;
                };
            bool refused = false;
            try { await recovery.RecoverInterruptedPackAsync(); } catch (InvalidDataException) { refused = true; }
            check(refused && commands.Writes == writes && commands.Mods.SequenceEqual(prior) &&
                files.All(f => File.Exists(f.Key) && File.ReadAllBytes(f.Key).SequenceEqual(f.Value)) &&
                File.Exists(snapshot) && File.ReadAllBytes(client.PackIntentPath).SequenceEqual(pending),
                scenario + " recovery refuses an unproven appearance target before any write and retains the pending backup");
        }
    }

    static async Task BackupBeforeImportAsync(HellForgeClient client, Commands commands, string export,
        HellForgePack.Selection selection, Action<bool, string> check)
    {
        var backups = Path.Combine(client.CacheRoot, "backups");
        var unrelated = Directory.CreateDirectory(Path.Combine(backups, "20260101-000000-" + Guid.NewGuid().ToString("N"))).FullName;
        File.WriteAllText(Path.Combine(unrelated, "sentinel"), "keep");
        bool OnlyUnrelated() => Directory.GetDirectories(backups).SequenceEqual([unrelated]) &&
            File.ReadAllText(Path.Combine(unrelated, "sentinel")) == "keep";
        using var cancel = new CancellationTokenSource();
        int filesCopied = 0;
        var pause = new SyncProgress<OperationProgress>(p =>
        {
            if (p.Stage != "Backing up current appearance" || p.ItemIndex != 2) return;
            filesCopied = Directory.GetFiles(backups, "*", SearchOption.AllDirectories).Length - 1;
            cancel.Cancel();
        });
        bool cancelled = false;
        try { await client.InstallPackAsync(export, selection, pause, cancel.Token); }
        catch (OperationCanceledException) { cancelled = true; }
        check(cancelled && filesCopied == 2 && commands.Writes == 0 && !File.Exists(client.PackIntentPath) && OnlyUnrelated(),
            "cancellation after two backup files reclaims only this attempt before import");

        var change = new SyncProgress<OperationProgress>(p =>
        {
            if (p.Stage == "Backing up current appearance" && p.BytesDone == p.BytesTotal) commands.SwapUnrelated();
        });
        bool rejected = false;
        try { await client.InstallPackAsync(export, selection, change); }
        catch (InvalidOperationException e) { rejected = e.Message.Contains("Nothing was imported"); }
        check(rejected && commands.Writes == 0 && !File.Exists(client.PackIntentPath) && OnlyUnrelated(),
            "a failed appearance checkpoint reclaims its unpublished backup and preserves unrelated incomplete backups");
        commands.SwapUnrelated();

        var stop = new SyncProgress<OperationProgress>(p =>
        {
            if (p.Stage == "Importing pack into HellForge") throw new HellForgeCommandOutcomeUnknownException("interrupted after intent");
        });
        try { await client.InstallPackAsync(export, selection, stop); } catch (HellForgeCommandOutcomeUnknownException) { }
        using var intent = JsonDocument.Parse(File.ReadAllText(client.PackIntentPath));
        var retained = intent.RootElement.GetProperty("Backup").GetString()!;
        await ForgeDiskManager.CleanSafeFilesAsync(client.Root);
        check(commands.Writes == 0 && client.InterruptedPackProblem() != null &&
            File.Exists(Path.Combine(retained, "before.json")) && File.Exists(Path.Combine(retained, "previous-pack", "appearance.patch_0")),
            "interruption after publication retains the original appearance and pending recovery evidence");
        await client.RecoverInterruptedPackAsync();
        check(commands.Writes == 0 && client.InterruptedPackProblem() == null,
            "recovery recognizes the untouched original without issuing a replacement");
    }

    static async Task InterruptedPackImportAsync(string area, Action<bool, string> check)
    {
        var root = Path.Combine(area, "Forge");
        var commands = new Commands(root, "empire");
        var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { }, AvailablePackBytes = _ => long.MaxValue };
        var original = commands.Mods[0] with { Enabled = false };
        commands.Mods[0] = original;
        File.Delete(Path.Combine(original.Folder, "sentinel"));
        Directory.Delete(original.Folder);
        async Task<HellForgePack.Selection> Export(string payload, string folder)
        {
            var source = Path.Combine(area, "source");
            await File.WriteAllTextAsync(source, payload);
            var sha = await HellForgePack.HashAsync(source);
            var selection = new HellForgePack.Selection("empire", "full", "fixture", HellForgePack.SupportedBuild, sha, new(),
                [new PackFile { Name = "appearance.patch_0", Size = new FileInfo(source).Length, Sha256 = sha }]);
            await HellForgePack.ExportAsync(new(selection, folder, new() { [sha] = source }), false);
            return selection;
        }
        await Export("previous", original.Folder);
        var export = Path.Combine(area, "export");
        var replacement = await Export("replacement", export);
        var before = commands.Mods.ToArray();
        await BackupBeforeImportAsync(client, commands, export, replacement, check);
        commands.AfterImport = () => throw new HellForgeCommandOutcomeUnknownException("Lost mod-add reply");
        try { await client.InstallPackAsync(export, replacement); }
        catch (HellForgeCommandOutcomeUnknownException) { }
        var pending = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(client.PackIntentPath))!;
        check(pending["SwitchedByTx"]?.AsArray().Count == 0 && commands.Mods[^1].Id == original.Id && commands.Mods[^1].Enabled,
            "Interrupted full import journals zero switches before configuration");
        var index = commands.Mods.FindIndex(m => m.Id == HellForgePreset.EmpireAtstWriter);
        commands.Mods[index] = commands.Mods[index] with { Enabled = false };
        var recovery = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { }, AvailablePackBytes = _ => long.MaxValue };
        await recovery.RecoverInterruptedPackAsync();
        check(commands.Mods.SequenceEqual(before.Select(m => m.Id == HellForgePreset.EmpireAtstWriter ? m with { Enabled = false } : m)) &&
            File.ReadAllText(Path.Combine(original.Folder, "appearance.patch_0")) == "previous" &&
            commands.OrderWrites == 1 && recovery.InterruptedPackProblem() == null,
            "Full import recovery restores the replaced pack bytes, disabled state and order without undoing a companion edit");
    }

    static async Task InterruptedOrderConflictAsync(HellForgeClient client, Commands commands, Action<bool, string> check)
    {
        commands.SwapUnrelated();
        var swapped = commands.Mods.ToArray();
        int writes = commands.Writes;
        bool rejected = false;
        try { await client.RecoverInterruptedPackAsync(); }
        catch (InvalidDataException) { rejected = true; }
        check(rejected && commands.Writes == writes && commands.Mods.SequenceEqual(swapped) && client.InterruptedPackProblem() != null,
            "Interrupted recovery refuses an unrelated load-order swap before any rollback command");
        commands.SwapUnrelated();
    }

    static async Task SameSizeEmpireWarmVerificationAsync(string area, Action<bool, string> check)
    {
        const string name = "9ba626afa44a3aa3.patch_1072";
        const int size = 12_015_456;
        Directory.CreateDirectory(area);
        var full = HellForgePack.PinnedSelection("empire", "full");
        var lighter = HellForgePack.PinnedSelection("empire", "lighter");
        var a = full.Files.Single(f => f.Name == name).Clone();
        var b = lighter.Files.Single(f => f.Name == name).Clone();
        check(a.Size == size && b.Size == size && a.Sha256 != b.Sha256,
            "Empire full and lighter patch_1072 have equal sizes and distinct pinned hashes");

        // Use the real blobs when bundled. Source-only builds exercise the same collision offline.
        string Payload(PackFile file, byte marker)
        {
            var asset = Path.Combine(AppContext.BaseDirectory, "appearance-assets", file.Sha256);
            if (File.Exists(asset)) return asset;
            var bytes = new byte[size];
            bytes[^1] = marker;
            file.Sha256 = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
            var source = Path.Combine(area, file.Sha256);
            File.WriteAllBytes(source, bytes);
            return source;
        }
        var source = Payload(a, 1);
        var other = Payload(b, 2);
        check(await HellForgePack.HashAsync(source) == a.Sha256 && await HellForgePack.HashAsync(other) == b.Sha256,
            "Both patch_1072 payloads match their respective SHA-256 digests");
        var root = Path.Combine(area, "Forge");
        var commands = new Commands(root, "clonedivers") { Multiplayer = true, LocalBackend = true, SteamUdp = true };
        var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
        var id = HellForgePack.PackId(full.Mode);
        var folder = Path.Combine(root, "mods", id);
        var path = Path.Combine(folder, name);
        var aged = DateTime.UtcNow.AddMinutes(-10);
        full = full with { Files = [a] };
        var stamp = client.VerifyCachePath(full);
        await HellForgePack.ExportAsync(new(full, folder, new() { [a.Sha256] = source }), false);
        commands.Mods.Add(new(id, id, false, folder, []));
        File.SetCreationTimeUtc(path, aged);
        File.SetLastWriteTimeUtc(path, aged);
        long hashed = 0;
        async Task<bool> Verify()
        {
            hashed = 0;
            return await HellForgePack.VerifyInstalledAsync(folder, full, stamp, null, default,
                payloadRead: (_, bytes) => hashed += bytes);
        }
        check(!await Verify() && hashed == size, "Cold patch_1072 verification hashes the entire full payload");
        var snapshot = Pack.FileSnapshot.ForCache(path);
        var reusable = snapshot != null && (!OperatingSystem.IsWindows() || snapshot.Value.Usn != 0);
        check(await Verify() == reusable && hashed == (reusable ? 0 : size),
            $"Unchanged patch_1072 on the real volume (USN={snapshot?.Usn}) hashes {hashed} bytes");
        using var journal = SnapshotScope.Journaled();
        await Verify(); // Establish a journaled layout before changing only its digest.
        var cache = PackArtifactEngine.LoadHashCache(null);
        await PackArtifactEngine.VerifyPackFilesAsync(folder, [a], null, default, cache: cache);
        hashed = 0;
        bool refused = false;
        try
        {
            await PackArtifactEngine.VerifyPackFilesAsync(folder, [b], null, default, cache: cache,
                payloadRead: (_, bytes) => hashed += bytes);
        }
        catch (InvalidDataException) { refused = true; }
        check(refused && hashed == size && cache[path].Sha256 == a.Sha256,
            "A lighter request against the same full file state rehashes all patch_1072 bytes and rejects the mismatch");
        foreach (string? digest in new[] { b.Sha256, null })
        {
            var layout = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(stamp))!;
            var file = layout["Files"]![name]!.AsObject();
            if (digest == null) file.Remove("Sha256");
            else file["Sha256"] = digest;
            File.WriteAllText(stamp, layout.ToJsonString());
            check(!await Verify() && hashed == size,
                $"An intact patch_1072 layout with a {(digest == null ? "missing" : "lighter")} digest rehashes full bytes");
        }
        var timer = System.Diagnostics.Stopwatch.StartNew();
        bool warm = await Verify();
        check(warm && hashed == 0 && timer.Elapsed < TimeSpan.FromSeconds(2),
            $"Unchanged patch_1072 warm verification hashes {hashed} bytes in {timer.Elapsed.TotalMilliseconds:F2} ms");
        using (File.Open(path, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            timer.Restart();
            bool activated = await client.ActivateInstalledPackAsync(full);
            check(activated && commands.Imports == 0 && timer.Elapsed < TimeSpan.FromSeconds(2),
                $"Warm Empire switch completes with patch_1072 locked against reads in {timer.Elapsed.TotalMilliseconds:F2} ms");
        }

        var verified = File.ReadAllText(stamp);
        PackArtifactEngine.ClearReadOnlyIfPresent(path);
        File.Copy(other, path, overwrite: true);
        File.SetCreationTimeUtc(path, aged);
        File.SetLastWriteTimeUtc(path, aged);
        check(new FileInfo(path).Length == size && File.GetCreationTimeUtc(path) == aged && File.GetLastWriteTimeUtc(path) == aged,
            "The lighter replacement preserves full patch_1072 length, creation time and write time");
        bool rejected = false;
        try { await Verify(); } catch (InvalidDataException) { rejected = true; }
        check(rejected && hashed == size && File.ReadAllText(stamp) == verified,
            "Lighter patch_1072 replacing full at identical length and timestamps fails without publishing a stamp");

        if (!OperatingSystem.IsWindows()) return;
        // Model an in-place, same-tick rewrite on a volume without a USN journal.
        // The bytes are real reads. Only the Windows identity and timestamps are held fixed.
        var noJournal = cache[path].Snapshot!.Value with { Usn = 0 };
        cache[path] = cache[path] with { Snapshot = noJournal };
        var layoutWithoutUsn = System.Text.Json.Nodes.JsonNode.Parse(verified)!;
        var fullStamp = layoutWithoutUsn["Files"]![name]!;
        fullStamp["Snapshot"]!["Usn"] = 0;
        var saved = layoutWithoutUsn.ToJsonString();
        File.WriteAllText(stamp, saved);
        using (new SnapshotScope((file, actual) => file == path ? noJournal : actual))
        {
            check(fullStamp["Snapshot"]!.Deserialize<Pack.FileSnapshot>() == PackArtifactEngine.ReadSnapshot(path) &&
                fullStamp["Sha256"]!.GetValue<string>() == a.Sha256 && cache[path].Sha256 == a.Sha256,
                "Full and lighter patch_1072 have identical volume, file ID, length, timestamps and zero USN");
            hashed = 0;
            var actual = await PackArtifactEngine.HashWithMetadataCacheAsync(path, cache,
                progress: new SyncProgress<long>(n => hashed = n), expectedSha256: a.Sha256);
            check(actual == b.Sha256 && hashed == size, "Windows USN=0 metadata cache reads all 12,015,456 lighter bytes");
            rejected = false;
            try { await Verify(); } catch (InvalidDataException e) { rejected = e.Message.Contains(name); }
            check(rejected && hashed == size && File.ReadAllText(stamp) == saved,
                "Windows USN=0 installed verification hashes all patch_1072 bytes and rejects the lighter swap");
            rejected = false;
            try { await HellForgePack.VerifyForLaunchAsync(folder, full, stamp); }
            catch (InvalidDataException e) { rejected = e.Message.Contains(name); }
            check(rejected && File.ReadAllText(stamp) == saved, "Windows USN=0 launch rejects an identical-snapshot lighter swap");
        }
    }

    static async Task InstalledSwitchAsync(string area, Action<bool, string> check)
    {
        using var journal = SnapshotScope.Journaled();
        var root = Path.Combine(area, "Forge");
        var commands = new Commands(root, "clonedivers");
        var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
        var source = Path.Combine(area, "source");
        await File.WriteAllTextAsync(source, "immutable fixture");
        var sha = await HellForgePack.HashAsync(source);
        var file = new PackFile { Name = "appearance.patch_0", Size = new FileInfo(source).Length, Sha256 = sha };
        var clones = new HellForgePack.Selection("clonedivers", "full", "fixture", HellForgePack.SupportedBuild, sha, new(), [file]);
        var empire = clones with { Mode = "empire" };
        check(!await client.ActivateInstalledPackAsync(empire) && commands.Writes == 0, "missing pack falls back without CLI writes");
        foreach (var selection in new[] { clones, empire })
        {
            var id = HellForgePack.PackId(selection.Mode);
            var folder = Path.Combine(root, "mods", id);
            var export = Path.Combine(client.CacheRoot, "exports", selection.Mode);
            await HellForgePack.ExportAsync(new(selection, export, new() { [sha] = source }), false);
            var payload = Path.Combine(export, file.Name);
            var stamps = PackArtifactEngine.LoadHashCache(Path.Combine(client.CacheRoot, PackArtifactEngine.HashCacheFileName));
            check(stamps.TryGetValue(payload, out var entry) && entry.Sha256 == sha, selection.Mode + " export records the inline copy hash");
            Directory.CreateDirectory(folder);
            File.Delete(Path.Combine(folder, "sentinel"));
            foreach (var path in Directory.GetFiles(export)) File.Copy(path, Path.Combine(folder, Path.GetFileName(path)));
            if (selection == empire) commands.Mods.Add(new(id, id, false, folder, []));
            File.SetLastWriteTimeUtc(payload, DateTime.UtcNow.AddMinutes(-2));
            File.SetCreationTimeUtc(payload, DateTime.UtcNow.AddMinutes(-3));
            await HellForgePack.VerifyExportAsync(export, selection, null, default, client.CacheRoot);
            using (File.Open(payload, FileMode.Open, FileAccess.Read, FileShare.None))
                await HellForgePack.VerifyExportAsync(export, selection, null, default, client.CacheRoot);
            PackArtifactEngine.ClearReadOnlyIfPresent(payload);
            await File.WriteAllTextAsync(payload, "IMMUTABLE FIXTURE");
            bool rejected = false;
            try { await HellForgePack.VerifyExportAsync(export, selection, null, default, client.CacheRoot); }
            catch (InvalidDataException) { rejected = true; }
            check(rejected, selection.Mode + " unchanged export avoids a second read and same-length change forces verification");
            var installed = Path.Combine(folder, file.Name);
            File.SetCreationTimeUtc(installed, DateTime.UtcNow.AddMinutes(-3));
            File.SetLastWriteTimeUtc(installed, DateTime.UtcNow.AddMinutes(-2));
        }
        check(!await client.ActivateInstalledPackAsync(empire with { Texture = "lighter" }) && commands.Writes == 0,
            "changed options use the normal import without toggling mods");
        var prior = commands.Mods.ToArray();
        bool restored = false;
        (long Done, long Total) verified = default;
        var bytes = new SyncProgress<(long Done, long Total)>(p => verified = p);
        try { await client.ActivateInstalledPackAsync(empire, bytes: bytes); }
        catch (IOException e) { restored = e.Message.Contains("restored"); }
        check(verified == (file.Size, file.Size), "cold activation reports verification byte progress");
        check(restored && prior.SequenceEqual(commands.Mods) && !commands.SteamUdp, "activation failure restores switches and network settings");
        var empireFolder = commands.Mods.Single(m => m.Id == HellForgePack.PackId(empire.Mode)).Folder;
        var legacy = Path.Combine(client.CacheRoot, "verify-cache.json");
        var current = client.VerifyCachePath(empire);
        File.Move(current, legacy);
        using (File.Open(Path.Combine(empireFolder, file.Name), FileMode.Open, FileAccess.Read, FileShare.None))
        {
            check(await HellForgePack.VerifyForLaunchAsync(empireFolder, empire, current) && File.Exists(current),
                "legacy verification hit persists the per-pack stamp without reading locked payload");
            File.Delete(legacy);
            check(await HellForgePack.VerifyForLaunchAsync(empireFolder, empire, current),
                "per-pack verification remains warm after removing the legacy receipt");
        }
        using var cancel = new CancellationTokenSource();
        commands.CancelSettings = cancel;
        bool cancelled = false;
        try { await client.ActivateInstalledPackAsync(empire, cancel.Token); }
        catch (OperationCanceledException e) { cancelled = e.CancellationToken == cancel.Token; }
        check(cancelled && prior.SequenceEqual(commands.Mods) && !commands.SteamUdp && client.InterruptedPackProblem() == null,
            "activation cancellation propagates after restoring settings, order and switches");
        foreach (var selection in new[] { empire, clones, empire })
            check(await client.ActivateInstalledPackAsync(selection) &&
                commands.Mods.Single(m => m.Id == HellForgePack.PackId(selection.Mode)).Enabled,
                selection.Mode + " activates the previously disabled verified folder");
        await client.PrepareRegularAsync();
        foreach (var selection in new[] { clones, empire })
        {
            var folder = commands.Mods.Single(m => m.Id == HellForgePack.PackId(selection.Mode)).Folder;
            using var held = File.Open(Path.Combine(folder, file.Name), FileMode.Open, FileAccess.Read, FileShare.None);
            check(await client.ActivateInstalledPackAsync(selection), selection.Mode + " stays warm across Regular and other packs even with payload locked");
        }
        check(commands.Imports == 0 && !Directory.EnumerateDirectories(Path.Combine(client.CacheRoot, "backups"), "previous-pack", SearchOption.AllDirectories).Any(),
            "settings-only transactions never copy the old appearance or call mod-add");
        var steadyWrites = commands.Writes;
        check(await client.ActivateInstalledPackAsync(empire) && commands.Writes == steadyWrites,
            "already-active warm selection performs zero mod-switch or settings writes");
        commands.Multiplayer = false;
        commands.SteamUdp = false;
        check(await client.ActivateInstalledPackAsync(clones) && commands.Multiplayer && commands.LocalBackend && commands.SteamUdp,
            "warm switch detects disabled network settings and restores all three");
        commands.DisableDifficultyAfterSwitchesOnce = true;
        bool difficultyRejected = false;
        try { await client.ActivateInstalledPackAsync(empire); }
        catch (IOException e) { difficultyRejected = e.Message.Contains("restored"); }
        check(difficultyRejected && commands.Mods.Single(m => m.Id == HellForgePack.PackId(clones.Mode)).Enabled && client.InterruptedPackProblem() == null,
            "external difficulty disable during warm switch aborts before applied and restores prior mode");
        check(await client.ActivateInstalledPackAsync(empire), "warm switch recovers cleanly after external difficulty interference");
        // Pre-journal status interference (disabling DifficultyId + CleanExit during pre-journal status read) aborts before any writes in both Regular and Star Wars modes
        int cleanExitIdx = commands.Mods.FindIndex(m => m.Id == HellForgePreset.CleanExit);
        commands.Mods[cleanExitIdx] = commands.Mods[cleanExitIdx] with { Enabled = true };
        var preJournalWrites = commands.Writes;
        commands.MutateModsOnSecondStatusOnce = true;
        bool regularPreJournalAborted = false;
        try { await client.PrepareRegularAsync(); }
        catch (InvalidOperationException) { regularPreJournalAborted = true; }
        check(regularPreJournalAborted && commands.Writes == preJournalWrites && client.InterruptedPackProblem() == null,
            "Regular mode aborts before journaling/writes when catalog changes during pre-journal status read");
        foreach (var restoreId in new[] { HellForgeClient.DifficultyId, HellForgePreset.CleanExit })
        {
            var rIdx = commands.Mods.FindIndex(m => m.Id == restoreId);
            commands.Mods[rIdx] = commands.Mods[rIdx] with { Enabled = true };
        }
        preJournalWrites = commands.Writes;
        commands.MutateModsOnSecondStatusOnce = true;
        bool swPreJournalAborted = false;
        try { await client.ActivateInstalledPackAsync(clones); }
        catch (InvalidOperationException) { swPreJournalAborted = true; }
        check(swPreJournalAborted && commands.Writes == preJournalWrites && client.InterruptedPackProblem() == null,
            "Star Wars warm switch aborts before journaling/writes when catalog changes during pre-journal status read");
        commands.Mods[commands.Mods.FindIndex(m => m.Id == HellForgeClient.DifficultyId)] =
            commands.Mods.Single(m => m.Id == HellForgeClient.DifficultyId) with { Enabled = true };
        commands.Mods[cleanExitIdx] = commands.Mods[cleanExitIdx] with { Enabled = false };

        // Native-style batching + status-lease invalidation + partial --ids rollback coverage
        commands.SimulateNativeBatch = true;
        commands.DisableMultiplayerDuringSwitchOnce = true;
        check(await client.ActivateInstalledPackAsync(clones) && commands.Multiplayer && commands.LocalBackend && commands.SteamUdp && commands.MultiIdSwitches > 0,
            "native batch lease invalidation catches mid-switch Multiplayer drop and restores via settings");
        var beforePartial = commands.Mods.ToArray();
        commands.FailPartialMultiSwitchOnce = true;
        bool partialRestored = false;
        try { await client.ActivateInstalledPackAsync(empire); }
        catch (IOException e) { partialRestored = e.Message.Contains("restored"); }
        check(partialRestored && beforePartial.SequenceEqual(commands.Mods) && client.InterruptedPackProblem() == null,
            "partial --ids switch failure rolls back all partially applied switches cleanly");
        commands.SimulateNativeBatch = false;
        check(await client.ActivateInstalledPackAsync(empire), "warm switch to empire succeeds after native batch fault tests");
        await InterruptedSwitchOwnershipAsync(client, commands, clones, check);
        await ConcurrentOrderChangeAsync(client, commands, clones, check);
        await CompanionRemovedDuringSwitchAsync(client, commands, clones, check);
        var writes = commands.Writes;
        var clonesAsset = Path.Combine(commands.Mods[0].Folder, file.Name);
        PackArtifactEngine.ClearReadOnlyIfPresent(clonesAsset);
        await File.WriteAllTextAsync(clonesAsset, "IMMUTABLE FIXTURE");
        check(!await client.ActivateInstalledPackAsync(clones) && commands.Writes == writes,
            "changed installed bytes invalidate the per-pack cache before any switches");
    }

    static async Task InterruptedSwitchOwnershipAsync(HellForgeClient client, Commands commands,
        HellForgePack.Selection target, Action<bool, string> check)
    {
        var before = commands.Mods.ToArray();
        foreach (var scenario in new[] { "sequential", "batch", "second batch", "legacy" })
        {
            commands.SimulateNativeBatch = scenario is "batch" or "second batch";
            static void LoseReply() => throw new HellForgeCommandOutcomeUnknownException("Lost switch reply");
            commands.AfterSwitch = scenario == "second batch" ? () => commands.AfterSwitch = LoseReply : LoseReply;
            bool interrupted = false;
            try { await client.ActivateInstalledPackAsync(target); }
            catch (HellForgeCommandOutcomeUnknownException) { interrupted = true; }
            var intent = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(client.PackIntentPath))!.AsObject();
            var switched = before.Zip(commands.Mods).Where(p => p.First.Enabled != p.Second.Enabled)
                .Select(p => p.First.Id).ToHashSet(StringComparer.Ordinal);
            int expectedSwitches = scenario switch { "batch" => 2, "second batch" => 3, _ => 1 };
            check(interrupted && switched.Count == expectedSwitches &&
                intent["SwitchedByTx"]?.Deserialize<string[]>() is { } ids && switched.SetEquals(ids),
                scenario + " journals all and only the IDs handed to mod-switch before losing its reply");
            if (scenario == "legacy")
            {
                intent.Remove("SwitchedByTx");
                File.WriteAllText(client.PackIntentPath, intent.ToJsonString());
            }
            var external = new[] { HellForgePreset.StarWarsLocalization, HellForgeClient.DifficultyId };
            foreach (var id in external)
            {
                var index = commands.Mods.FindIndex(m => m.Id == id);
                commands.Mods[index] = commands.Mods[index] with { Enabled = false };
            }
            var writes = commands.Writes;
            var restart = new HellForgeClient(client.Root, commands) { RequireCliQuiescent = () => { } };
            if (scenario == "sequential")
            {
                var saved = intent.ToJsonString();
                intent["SwitchedByTx"]!.AsArray().Add(HellForgePreset.CleanExit);
                File.WriteAllText(client.PackIntentPath, intent.ToJsonString());
                bool refused = false;
                try { await restart.RecoverInterruptedPackAsync(); } catch (InvalidDataException) { refused = true; }
                check(refused && commands.Writes == writes, "An unrelated mod in the saved switch list blocks recovery before writes");
                File.WriteAllText(client.PackIntentPath, saved);
            }
            await restart.RecoverInterruptedPackAsync();
            var expected = before.Select(m => scenario != "legacy" && external.Contains(m.Id) ? m with { Enabled = false } : m);
            check(restart.InterruptedPackProblem() == null && commands.Mods.SequenceEqual(expected) &&
                commands.Writes == writes + switched.Count + (scenario == "legacy" ? external.Length : 0),
                scenario == "legacy" ? "Legacy Format 1 recovery without switch IDs still restores the full snapshot" :
                scenario + " restart restores the interrupted switches and leaves untouched localization and difficulty disabled");
            commands.Mods.Clear();
            commands.Mods.AddRange(before);
        }
    }

    static async Task ConcurrentOrderChangeAsync(HellForgeClient client, Commands commands, HellForgePack.Selection target,
        Action<bool, string> check)
    {
        commands.SwapUnrelated();
        var expected = commands.Mods.ToArray();
        commands.SwapUnrelated();
        int writes = commands.Writes;
        bool swapped = false, aborted = false;
        var progress = new SyncProgress<(long Done, long Total)>(_ =>
        {
            if (swapped) return;
            commands.SwapUnrelated();
            swapped = true;
        });
        try { await client.ActivateInstalledPackAsync(target, bytes: progress); }
        catch (InvalidOperationException) { aborted = true; }
        check(aborted && commands.Writes == writes && commands.Mods.SequenceEqual(expected) &&
            client.InterruptedPackProblem() == null, "A load-order change during verification aborts before the first warm write");
        commands.SwapUnrelated();
        int orders = commands.OrderWrites;
        commands.AfterSwitch = commands.SwapUnrelated;
        bool rejected = false;
        try { await client.ActivateInstalledPackAsync(target); }
        catch (IOException e) { rejected = e.InnerException is InvalidDataException; }
        check(rejected && commands.Mods.SequenceEqual(expected) && commands.OrderWrites == orders,
            "Warm switch preserves a mid-switch swap of two unrelated mods without issuing mod-order");
        check(client.InterruptedPackProblem() == null, "An unrelated order edit leaves no pending warm switches");
    }

    static async Task CompanionRemovedDuringSwitchAsync(HellForgeClient client, Commands commands, HellForgePack.Selection target,
        Action<bool, string> check)
    {
        foreach (var id in new[] { HellForgePreset.StarWarsLocalization, HellForgePreset.CleanExit })
        {
            var index = commands.Mods.FindIndex(m => m.Id == id);
            var mod = commands.Mods[index];
            commands.Mods[index] = mod with { Enabled = true };
            var expected = commands.Mods.Where(m => m.Id != id).ToArray();
            commands.AfterSwitch = () => commands.Mods.RemoveAt(index);
            bool rejected = false;
            try { await client.ActivateInstalledPackAsync(target); }
            catch (IOException e) { rejected = e.InnerException is InvalidDataException; }
            check(rejected && commands.Mods.SequenceEqual(expected) && client.InterruptedPackProblem() == null,
                $"Removing {id} mid-switch restores the prior appearance without reinstalling the removed mod");
            commands.Mods.Insert(index, mod);
        }
        var localization = commands.Mods.FindIndex(m => m.Id == HellForgePreset.StarWarsLocalization);
        var original = commands.Mods[localization];
        var before = commands.Mods.ToArray();
        commands.Mods[localization] = original with { Version = "wrong-version" };
        bool stale = false;
        try { await client.ActivateInstalledPackAsync(target); }
        catch (IOException e) { stale = e.InnerException is InvalidDataException; }
        commands.Mods[localization] = original;
        check(stale && commands.Mods.SequenceEqual(before), "Warm activation requires the pinned localization version");
        commands.DamagedId = original.Id;
        bool damaged = false;
        try { await client.ActivateInstalledPackAsync(target); }
        catch (IOException e) { damaged = e.InnerException is InvalidDataException; }
        commands.DamagedId = null;
        check(damaged && commands.Mods.SequenceEqual(before), "Warm activation rejects changed companion bytes at the pinned version");
    }

    static async Task MissingSettings(HellForgeClient client, Commands commands, Action<bool, string> check)
    {
        var originalIntent = await File.ReadAllBytesAsync(client.PackIntentPath);
        var intent = System.Text.Json.Nodes.JsonNode.Parse(originalIntent)!;
        var path = Path.Combine(intent["Backup"]!.GetValue<string>(), "before.json");
        var original = await File.ReadAllBytesAsync(path);
        var writes = commands.Writes;
        try
        {
            foreach (var name in new[] { "Running", "Multiplayer", "LocalBackend", "GameCopyReady", "RunnerReady", "Enabled" })
            {
                var partial = System.Text.Json.Nodes.JsonNode.Parse(original)!;
                var owner = name == "Enabled" ? partial["mods"]!["Mods"]![0]! : partial["status"]!;
                if (!owner.AsObject().Remove(name)) throw new InvalidDataException("Snapshot fixture is missing " + name);
                await File.WriteAllTextAsync(path, partial.ToJsonString());
                intent["BeforeSha256"] = await HellForgePack.HashAsync(path, default);
                var pending = intent.ToJsonString();
                await File.WriteAllTextAsync(client.PackIntentPath, pending);
                bool rejected = false;
                try { await client.RecoverInterruptedPackAsync(); }
                catch (InvalidDataException) { rejected = true; }
                check(rejected && commands.Writes == writes && await File.ReadAllTextAsync(client.PackIntentPath) == pending,
                    $"Recovery refuses missing {name} before any write, even with a matching snapshot digest");
            }
        }
        finally
        {
            await File.WriteAllBytesAsync(path, original);
            await File.WriteAllBytesAsync(client.PackIntentPath, originalIntent);
        }
    }

    static async Task InvalidSnapshots(string root, Action<bool, string> check)
    {
        var commands = new Commands(root, "clonedivers");
        var client = new HellForgeClient(root, commands) { RequireCliQuiescent = () => { } };
        var backup = Directory.CreateDirectory(Path.Combine(client.CacheRoot, "backups", "fixture")).FullName;
        Directory.CreateDirectory(Path.GetDirectoryName(client.PackIntentPath)!);
        var timer = System.Diagnostics.Stopwatch.StartNew();
        foreach (var invalid in new[] { "", "{", "null", "{}", """{"Format":1,"BeforeSha256":null}""" })
        {
            File.WriteAllText(client.PackIntentPath, invalid);
            check(client.InterruptedPackProblem() != null && File.ReadAllText(client.PackIntentPath) == invalid,
                "Corrupt intent blocks launch and remains available for recovery");
        }
        foreach (var data in new[] { "", "{", "null", "{}", """{"Status":null,"Files":[null]}""",
            JsonSerializer.Serialize(new {
                Status = new { Root = root, Build = HellForgePack.SupportedBuild, GameCopyReady = true,
                    RunnerReady = true, Running = false, Multiplayer = false, LocalBackend = false },
                Mods = new { Mods = commands.Mods, Problems = Array.Empty<string>() },
                Files = new[] { new { Relative = "bad:stream", Bytes = 1, Sha256 = new string('a', 64) } }
            }) })
        {
            var path = Path.Combine(backup, "before.json");
            File.WriteAllText(path, data);
            var intent = JsonSerializer.Serialize(new { Format = 1, Root = root, Mode = "clonedivers", State = "pending",
                Backup = backup, BeforeSha256 = await HellForgePack.HashAsync(path, default) });
            File.WriteAllText(client.PackIntentPath, intent, System.Text.Encoding.UTF8);
            bool rejected = false;
            try { await client.RecoverInterruptedPackAsync(); }
            catch (InvalidDataException) { rejected = true; }
            check(rejected && commands.Writes == 0 && File.ReadAllText(client.PackIntentPath) == intent &&
                File.ReadAllText(path) == data, "Invalid snapshot fails before any restore command or state transition");
        }
        check(timer.ElapsedMilliseconds < 1500, $"Wave 23 recovery 11 cases in {timer.Elapsed.TotalMilliseconds:F2} ms");
    }

    internal sealed class Commands : IBatchableHellForgeCommands
    {
        readonly string root;
        internal readonly List<HellForgeMod> Mods = [];
        internal bool Multiplayer, LocalBackend, SteamUdp;
        internal bool EmitSteamUdp = true, IgnoreRestoreSteamUdp, ThrowUnknownOutcome, DisableDifficultyAfterSwitchesOnce;
        internal bool SimulateNativeBatch, MutateModsOnSecondStatusOnce, DisableMultiplayerDuringSwitchOnce, FailPartialMultiSwitchOnce;
        internal int MultiIdSwitches;
        int batchDepth, statusReadsSinceMutationArm;
        JsonElement? cachedBatchStatus;
        internal readonly List<string[]> SettingsCalls = [];
        internal int Writes, Imports, OrderWrites;
        internal Action? AfterSwitch, AfterImport;
        internal string? DamagedId;
        bool failSettings = true;
        internal CancellationTokenSource? CancelSettings;

        public bool SupportsMultiIdSwitch => SimulateNativeBatch;
        public IDisposable BeginBatch()
        {
            if (!SimulateNativeBatch) return NoopScope.Instance;
            batchDepth++;
            return new BatchScope(this);
        }
        public void InvalidateStatusLease() => cachedBatchStatus = null;
        sealed class NoopScope : IDisposable { public static readonly NoopScope Instance = new(); public void Dispose() { } }
        sealed class BatchScope(Commands owner) : IDisposable
        {
            public void Dispose() { if (--owner.batchDepth <= 0) { owner.batchDepth = 0; owner.InvalidateStatusLease(); } }
        }

        internal Commands(string root, string priorMode)
        {
            this.root = root;
            foreach (var (id, enabled) in new[] { (HellForgePack.PackId(priorMode), true),
                (HellForgeClient.DifficultyId, false), (HellForgePreset.CleanExit, false),
                ("unrelated.one", true), ("unrelated.two", true) }
                .Concat(HellForgePreset.AllModeCompanions.Select(id => (id, id == HellForgePreset.EmpireAtstWriter))))
            {
                var folder = Path.Combine(root, "mods", id);
                Directory.CreateDirectory(folder);
                File.WriteAllText(Path.Combine(folder, "sentinel"), id);
                var version = HellForgeGameplayCatalog.Pinned.Artifacts.SingleOrDefault(a => a.Id == id)?.Version ?? "";
                Mods.Add(new(id, id, enabled, folder, [], version));
            }
        }

        internal void SwapUnrelated()
        {
            int a = Mods.FindIndex(m => m.Id == "unrelated.one"), b = Mods.FindIndex(m => m.Id == "unrelated.two");
            (Mods[a], Mods[b]) = (Mods[b], Mods[a]);
        }

        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            if (args[0] is "mod-add" or "mod-remove" or "mod-switch" or "mod-order" or "settings") Writes++;
            object result;
            switch (args[0])
            {
                case "status":
                    if (MutateModsOnSecondStatusOnce)
                    {
                        statusReadsSinceMutationArm++;
                        if (statusReadsSinceMutationArm >= 2)
                        {
                            MutateModsOnSecondStatusOnce = false;
                            statusReadsSinceMutationArm = 0;
                            foreach (var mId in new[] { HellForgeClient.DifficultyId, HellForgePreset.CleanExit })
                            {
                                var mIdx = Mods.FindIndex(m => m.Id == mId);
                                if (mIdx >= 0) Mods[mIdx] = Mods[mIdx] with { Enabled = false };
                            }
                        }
                    }
                    if (SimulateNativeBatch && batchDepth > 0 && cachedBatchStatus is { } leased)
                        return Task.FromResult(leased);
                    var settings = new Dictionary<string, bool> { ["multiplayer"] = Multiplayer, ["localPlayFab"] = LocalBackend, ["sandbox"] = true };
                    if (EmitSteamUdp) settings["steamUdp"] = SteamUdp;
                    result = new { install = root, hellforge = HellForgeRelease.Version, engine = HellForgeRelease.Engine,
                        modSdk = HellForgeRelease.Sdk, gameBuild = HellForgePack.SupportedBuild, networkBlock = "wfp",
                        ready = new { gameCopy = true, sessionRunner = true }, session = new { running = false },
                        settings };
                    if (SimulateNativeBatch && batchDepth > 0)
                        cachedBatchStatus = JsonSerializer.SerializeToElement(result);
                    break;
                case "mods":
                    if (DisableDifficultyAfterSwitchesOnce && Mods.Any(m => m.Id == HellForgePack.PackId("empire") && m.Enabled))
                    {
                        DisableDifficultyAfterSwitchesOnce = false;
                        var diffIdx = Mods.FindIndex(m => m.Id == HellForgeClient.DifficultyId);
                        if (diffIdx >= 0) Mods[diffIdx] = Mods[diffIdx] with { Enabled = false };
                    }
                    result = new { mods = Mods.Select(m => new { id = m.Id, name = m.Name, enabled = m.Enabled,
                        folder = m.Folder, tags = m.Tags, version = m.Version }), problems = Array.Empty<string>() };
                    break;
                case "mod-hash":
                    var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == Path.GetFileName(args[2]));
                    result = new { hash = artifact.Id == DamagedId ? new string('0', 64) : artifact.ContentHash };
                    break;
                case "mod-add":
                    Imports++;
                    using (var manifest = JsonDocument.Parse(File.ReadAllText(args[2])))
                    {
                        var id = "pack." + manifest.RootElement.GetProperty("Guid").GetString();
                        var folder = Path.Combine(root, "mods", id); Directory.CreateDirectory(folder);
                        foreach (var oldFile in Directory.GetFiles(folder)) PackArtifactEngine.DeleteFileClearingReadOnly(oldFile);
                        foreach (var path in Directory.GetFiles(Path.GetDirectoryName(args[2])!)) File.Copy(path, Path.Combine(folder, Path.GetFileName(path)), true);
                        Mods.RemoveAll(m => m.Id == id);
                        Mods.Add(new(id, id, true, folder, [])); result = new { id };
                    }
                    var afterImport = AfterImport;
                    AfterImport = null;
                    afterImport?.Invoke();
                    break;
                case "mod-remove": Mods.RemoveAll(m => m.Id == args[2]); result = new { ok = true }; break;
                case "mod-switch":
                    if (DisableMultiplayerDuringSwitchOnce)
                    {
                        DisableMultiplayerDuringSwitchOnce = false;
                        Multiplayer = false;
                    }
                    if (args[1] == "--ids")
                    {
                        MultiIdSwitches++;
                        var targetOn = args[4] == "yes";
                        var ids = args[2].Split(',');
                        for (int k = 0; k < ids.Length; k++)
                        {
                            var idx = Mods.FindIndex(m => m.Id == ids[k]);
                            Mods[idx] = Mods[idx] with { Enabled = targetOn };
                            if (FailPartialMultiSwitchOnce && k == 0 && ids.Length > 1)
                            {
                                FailPartialMultiSwitchOnce = false;
                                throw new IOException("fixture partial --ids switch failure");
                            }
                        }
                    }
                    else
                    {
                        var index = Mods.FindIndex(m => m.Id == args[2]); Mods[index] = Mods[index] with { Enabled = args[4] == "yes" };
                    }
                    var edit = AfterSwitch;
                    AfterSwitch = null;
                    edit?.Invoke();
                    result = new { ok = true }; break;
                case "mod-order":
                    OrderWrites++;
                    var ordered = args[2].Split(',').Select(id => Mods.Single(m => m.Id == id)).ToArray();
                    Mods.Clear(); Mods.AddRange(ordered); result = new { ok = true }; break;
                case "settings":
                    InvalidateStatusLease();
                    SettingsCalls.Add(args.ToArray());
                    for (int i = 1; i < args.Count; i += 2)
                        switch (args[i])
                        {
                            case "--multiplayer": Multiplayer = args[i + 1] == "yes"; break;
                            case "--local-playfab": LocalBackend = args[i + 1] == "yes"; break;
                            case "--steam-udp": if (!IgnoreRestoreSteamUdp || failSettings) SteamUdp = args[i + 1] == "yes"; break;
                        }
                    if (CancelSettings is { } cancel)
                    {
                        CancelSettings = null;
                        cancel.Cancel();
                        ct.ThrowIfCancellationRequested();
                    }
                    if (failSettings)
                    {
                        failSettings = false;
                        if (ThrowUnknownOutcome) throw new HellForgeCommandOutcomeUnknownException("fixture interrupted after settings saved");
                        throw new IOException("fixture failure after settings saved");
                    }
                    result = new { ok = true }; break;
                default: throw new InvalidOperationException("Unexpected mode rollback fixture command: " + args[0]);
            }
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
    }
}

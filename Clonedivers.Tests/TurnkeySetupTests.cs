using System.Diagnostics;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Clonedivers;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class TurnkeySetupTests
{
    internal static async Task Run(string area, Action<bool, string> check)
    {
        var root = Path.Combine(area, "turnkey", "Forge");
        Directory.CreateDirectory(Path.Combine(root, "app", "cli")); Directory.CreateDirectory(Path.Combine(root, "mods"));
        File.WriteAllText(Path.Combine(root, "HellForge.exe"), "fixture"); File.WriteAllText(Path.Combine(root, "app", "cli", "HellForge.Cli.exe"), "fixture");
        var marker = Path.Combine(root, "hellforge-install.json");
        var layoutCalls = 0;
        Task<JsonElement> Create(IReadOnlyList<string> args, CancellationToken token)
        {
            check(args.SequenceEqual(new[] { "create-install", "--root", root }), "unmarked payload uses the supported create-install contract");
            layoutCalls++; File.WriteAllText(marker, "{\"schemaVersion\":1,\"buildId\":\"25480438\"}"); return Task.FromResult(JsonSerializer.SerializeToElement(new { ok = true }));
        }
        await HellForgeSetup.CreateLayoutAsync(root, default, Create); await HellForgeSetup.CreateLayoutAsync(root, default, Create);
        check(layoutCalls == 1, "resuming an already marked unpack never recreates its layout or profiles");
        var fake = new Commands(root);
        HellForgeClient Client() => new(root, fake) { RequireCliQuiescent = () => { } };
        int downloads = 0, settings = 0, spaces = 0, copies = 0;
        var localSource = "none";
        var localManifest = Path.Combine(area, "Steam", "steamapps", "appmanifest_553850.acf");
        Task<JsonElement> Run(IReadOnlyList<string> args, IProgress<ForgeSetupProgress>? report, CancellationToken token)
        {
            token.ThrowIfCancellationRequested();
            if (args[0] == "discover") return Task.FromResult(JsonSerializer.SerializeToElement(localSource == "none" ? Array.Empty<string>() : new[] { localManifest }));
            if (args[0] == "inspect")
            {
                if (localSource == "unreadable") throw new IOException("local copy unavailable");
                return Task.FromResult(JsonSerializer.SerializeToElement(new { pin = new { buildId = localSource } }));
            }
            if (args[0] == "settings") { settings++; fake.Sandbox = true; return Task.FromResult(JsonSerializer.SerializeToElement(new { ok = true })); }
            if (args[0] == "install-game")
            {
                copies++; fake.Ready = true;
                check(args.SequenceEqual(new[] { "install-game", "--manifest", localManifest, "--destination", Path.Combine(root, "game") }), "a supported local build uses the official read-only Steam-copy contract");
                return Task.FromResult(JsonSerializer.SerializeToElement(new { buildId = HellForgePack.SupportedBuild, destination = Path.Combine(root, "game") }));
            }
            check(args.SequenceEqual(new[] { "steam-download", "--out", Path.Combine(root, "game"), "--sign-in", "qr" }), "game download uses only the pinned CLI QR flow and separate game folder");
            downloads++; fake.Ready = true;
            return Task.FromResult(JsonSerializer.SerializeToElement(new { buildId = HellForgePack.SupportedBuild, destination = Path.Combine(root, "game") }));
        }
        fake.Sandbox = false;
        var prepared = await HellForgeSetup.PrepareGameAsync(root, null, default, Client(), Run, _ => spaces++);
        check(downloads == 1 && settings == 1 && spaces == 1 && prepared.CompatibilityProblem == null && prepared.GameCopyReady,
            "fresh game download enables sandbox and reaches readiness before first-launch network approval");
        check(fake.Calls.Count(c => c[0] == "status") == 5, "game download sync budget: five status calls including final readiness");
        fake.Calls.Clear();
        var ready = await HellForgeSetup.PrepareGameAsync(root, null, default, Client(), Run, _ => spaces++);
        check(ready.GameCopyReady && ready.RunnerReady && fake.Calls.Count(c => c[0] == "status") == 2,
            "ready setup sync budget: two status calls bracket sandbox settings");
        check(downloads == 1 && spaces == 1 && settings == 2, "ready game copies skip download and disk reservation on repeated setup");
        foreach (var reason in new[] { "active", "engine", "runner", "space", "cancel", "failure", "wrong-build", "wrong-destination", "incomplete" })
        {
            fake.Ready = false; fake.Running = reason == "active"; fake.Engine = reason == "engine" ? "unknown" : HellForgeRelease.Engine; fake.Runner = reason != "runner";
            var calls = 0;
            using var cancel = new CancellationTokenSource(); if (reason == "cancel") cancel.Cancel();
            Task<JsonElement> Refuse(IReadOnlyList<string> args, IProgress<ForgeSetupProgress>? report, CancellationToken token)
            {
                if (args[0] == "discover") return Task.FromResult(JsonSerializer.SerializeToElement(Array.Empty<string>()));
                calls++;
                if (reason == "failure") throw new IOException("lost Steam connection");
                fake.Ready = reason != "incomplete";
                return Task.FromResult(JsonSerializer.SerializeToElement(new { buildId = reason == "wrong-build" ? "wrong" : HellForgePack.SupportedBuild,
                    destination = reason == "wrong-destination" ? area : Path.Combine(root, "game") }));
            }
            try
            {
                await HellForgeSetup.PrepareGameAsync(root, null, cancel.Token, Client(), Refuse, _ => { if (reason == "space") throw new IOException("space fixture"); });
                check(false, "game setup must refuse " + reason);
            }
            catch (Exception e) when (e is IOException or InvalidDataException or InvalidOperationException or OperationCanceledException)
            {
                check(reason is "failure" or "wrong-build" or "wrong-destination" or "incomplete" ? calls == 1 : calls == 0,
                    "game setup handles " + reason + " without proceeding to a later mutation");
            }
        }
        fake.Engine = HellForgeRelease.Engine; fake.Runner = true; fake.Running = false; fake.Ready = false;
        await HellForgeSetup.PrepareGameAsync(root, null, default, Client(), Run, _ => { });
        check(fake.Ready && settings == 3, "a retry after download failure reuses the same destination and completes setup");
        foreach (var source in new[] { "25480438", "27243501", "unreadable" })
        {
            fake.Ready = false; localSource = source;
            var previousDownloads = downloads; var previousCopies = copies;
            await HellForgeSetup.PrepareGameAsync(root, null, default, Client(), Run, _ => { }, Path.Combine(area, "Steam"));
            check(fake.Ready && downloads == previousDownloads + (source == "25480438" ? 0 : 1) && copies == previousCopies + (source == "25480438" ? 1 : 0),
                source + " Steam build selects direct copy or the resumable QR download automatically");
        }
        fake.Ready = false;
        int inspections = 0;
        Task<JsonElement> MixedLibraries(IReadOnlyList<string> args, IProgress<ForgeSetupProgress>? report, CancellationToken ct)
        {
            if (args[0] == "discover") return Task.FromResult(JsonSerializer.SerializeToElement(
                new object[] { 42 }.Concat(Enumerable.Repeat("locked.acf", 20)).Append(localManifest)));
            if (args[0] == "inspect")
            {
                inspections++;
                if (args[2] == "locked.acf") throw new UnauthorizedAccessException();
            }
            return Run(args, report, ct);
        }
        localSource = HellForgePack.SupportedBuild;
        var copiesBefore = copies;
        await HellForgeSetup.PrepareGameAsync(root, null, default, Client(), MixedLibraries, _ => { }, Path.Combine(area, "Steam"));
        check(copies == copiesBefore + 1 && inspections == 2, "a malformed entry and duplicate locked manifests cannot crowd out a usable Steam library");
        var resume = Directory.CreateDirectory(Path.Combine(area, "resume-space")).FullName;
        var data = Directory.CreateDirectory(Path.Combine(resume, "data")).FullName;
        File.WriteAllBytes(Path.Combine(data, "0123456789abcdef"), new byte[70]);
        File.WriteAllBytes(Path.Combine(data, "0123456789abcdef.stream.PARTIAL"), new byte[123]);
        check(HellForgeSetup.InspectGameCopy(resume, default) == 70, "recreated partial files cannot inflate the game's completed space credit");
        var step2Area = Directory.CreateDirectory(Path.Combine(area, "step2-credited")).FullName;
        var step2Root = Directory.CreateDirectory(Path.Combine(step2Area, "HellForge")).FullName;
        var step2Game = Directory.CreateDirectory(Path.Combine(step2Root, "game")).FullName;
        var step2App = Directory.CreateDirectory(Path.Combine(step2Root, "app")).FullName;
        var step2Cache = Directory.CreateDirectory(Path.Combine(step2Area, "Clonedivers-HellForge-cache", "installers")).FullName;
        File.WriteAllBytes(Path.Combine(Directory.CreateDirectory(Path.Combine(step2Game, "data")).FullName, "0123456789abcdef.stream"), new byte[1024]);
        File.WriteAllBytes(Path.Combine(step2Game, "downloading.partial"), new byte[4096]);
        File.WriteAllBytes(Path.Combine(Directory.CreateDirectory(Path.Combine(step2App, "cli")).FullName, "HellForge.Cli.exe"), new byte[600]);
        File.WriteAllBytes(Path.Combine(step2App, "scratch.tmp"), new byte[999]);
        File.WriteAllBytes(Path.Combine(step2Cache, "HellForge-Setup.exe"), new byte[518]);
        File.WriteAllBytes(Path.Combine(step2Cache, "HellForge-Setup.exe.migrating"), new byte[777]);
        var pin = HellForgeSetup.Installer;
        pin.Size = 518;
        pin.Sha256 = Convert.ToHexString(SHA256.HashData(new byte[518])).ToLowerInvariant();
        var pinned = HellForgeSetup.InstallerPath(step2Cache, pin);
        async Task<long> Credit() => HellForgeSetup.SetupBudget - (await HellForgeSetup.MeasureCapacityAsync(
            step2Root, HellForgeSetup.SetupPhase.GameCopy, default, artifact: pin)).TargetBytes;
        check(await Credit() == 1024 + 600, "Step 2 ignores a same-size installer with an unpinned name");
        File.WriteAllBytes(pinned, Enumerable.Repeat((byte)1, 518).ToArray());
        check(await Credit() == 1024 + 600, "Step 2 refuses a corrupt full installer even at its pinned path");
        File.WriteAllBytes(pinned, new byte[518]);
        var credited = await Credit();
        check(credited == 1024 + 600 + 518, $"Step 2 space credit counts completed game, unpacked app, and verified same-volume installer cache bytes ({credited}) while ignoring .partial/.tmp/.migrating");
        // Reproduce exact B:\ 824 MB bug: 47.0 GiB free + 22.2 GiB game + 600 MiB app + 518 MiB installer cache = 70.29 GiB total >= 70.0 GiB budget!
        long bFree = 47L << 30;
        long bGameOnly = (long)(22.2 * (1L << 30));
        long bFullCredit = bGameOnly + (600L << 20) + 543_508_916L;
        bool gameOnlyFailed = false;
        try { HellForgeSetup.CheckGameSpace(bFree, bGameOnly, @"B:\"); } catch (IOException) { gameOnlyFailed = true; }
        HellForgeSetup.CheckGameSpace(bFree, bFullCredit, @"B:\");
        check(gameOnlyFailed, @"crediting unpacked HellForge app + same-drive 518 MiB installer eliminates the self-inflicted 824 MB Step 2 space block on B:\");
        await CapacityTests(area, check);
        // Fresh unpacked installation without profiles\default must not throw DirectoryNotFoundException on Step 3 PrepareForCaptureAsync / DisableAutoApply / ImportAsync.
        var freshUnpack = Directory.CreateDirectory(Path.Combine(area, "step3-fresh-unpack", "HellForge")).FullName;
        var freshAccount = new HellForgeAccount(freshUnpack, (bArgs, _) =>
        {
            if (bArgs.Count >= 3 && bArgs[1] == "import")
                File.WriteAllText(Path.Combine(bArgs[2], "profile.json"), """{"id":"starter-imported"}""");
            return Task.FromResult("""{"categories":{"level":{"vanilla":"1,500 XP"}}}""");
        });
        check(!Directory.Exists(Path.Combine(freshUnpack, "profiles", "default")) &&
              !freshAccount.DisableAutoApply() &&
              !Directory.Exists(Path.Combine(freshUnpack, "profiles", "default")),
            "DisableAutoApply on a brand-new unpacked install without profiles\\default succeeds without creating stray directories");
        await freshAccount.PrepareForCaptureAsync(default);
        check(!Directory.Exists(Path.Combine(freshUnpack, "profiles", "default")),
            "PrepareForCaptureAsync on a brand-new unpacked install without profiles\\default does not throw DirectoryNotFoundException");
        var freshSnap = Directory.CreateDirectory(Path.Combine(freshUnpack, "account-snapshot", "default")).FullName;
        var invBytes = Encoding.UTF8.GetBytes("""{"items":[]}""");
        var progBytes = Encoding.UTF8.GetBytes("""{"experience":1500}""");
        File.WriteAllBytes(Path.Combine(freshSnap, "real-inventory.json"), invBytes);
        File.WriteAllBytes(Path.Combine(freshSnap, "progression.json"), progBytes);
        File.WriteAllText(Path.Combine(freshSnap, "snapshot.json"), """{"progression":true}""");
        File.WriteAllText(Path.Combine(freshSnap, "seal.json"), JsonSerializer.Serialize(new
        {
            steamAccount = "76561198000000001",
            capturedUtc = "2026-12-22T19:40:00Z",
            inventorySha256 = Convert.ToHexString(SHA256.HashData(invBytes)),
            progressionSha256 = Convert.ToHexString(SHA256.HashData(progBytes))
        }));
        await freshAccount.ImportAsync(default);
        check(File.Exists(Path.Combine(freshUnpack, "profiles", "default", "profile.json")) &&
              File.Exists(Path.Combine(freshUnpack, "profiles", "default", HellForgeAccount.ReceiptName)),
            "ImportAsync creates profiles\\default and commits profile.json cleanly even when profiles\\default did not exist beforehand");
        await GuidedSetupTests(area, freshSnap, check);
        await LinkTests(root, fake, Client(), check);
        foreach (var free in new[] { 1L << 30, 49L << 30 })
        {
            try { HellForgeSetup.CheckGameSpace(free, 0); check(false, "fresh download needs its space budget"); }
            catch (IOException) { check(true, "insufficient fresh-download space gives a recoverable failure"); }
        }
        HellForgeSetup.CheckGameSpace(3L << 30, 68L << 30);
        check(true, "resume accounts for retained game bytes while preserving a free-space reserve");
        var start = HellForgeSetup.SetupStartInfo(root, ["steam-download", "--out", Path.Combine(root, "game with spaces"), "--sign-in", "qr"]);
        check(!start.UseShellExecute && start.CreateNoWindow && start.StandardErrorEncoding?.CodePage == HellForgeSetup.TerminalEncoding.CodePage && start.ArgumentList.Count == 5,
            "setup uses the CLI's console encoding for QR output without a console or shell argument parsing");
        QrTests(check);
        await ProcessTests(check);
        await RepairTests(root, fake, Client(), check);
        await Step4WizardTests(area, check);
    }

    [System.Runtime.InteropServices.DllImport("kernel32.dll", SetLastError = true)]
    static extern bool DeviceIoControl(Microsoft.Win32.SafeHandles.SafeFileHandle file, uint code,
        IntPtr input, int inputLength, IntPtr output, int outputLength, out int returned, IntPtr overlapped);

    static void SparseFixture(string path, long bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using var file = File.Create(path);
        // FSCTL_SET_SPARSE first. Never allocate the simulated drive contents.
        if (!DeviceIoControl(file.SafeFileHandle, 0x900C4, IntPtr.Zero, 0, IntPtr.Zero, 0, out _, IntPtr.Zero))
            throw new System.ComponentModel.Win32Exception();
        file.SetLength(bytes);
    }

    static async Task CapacityTests(string area, Action<bool, string> check)
    {
        var prefs = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        var free = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES");
        try
        {
            var boundary = Path.Combine(area, "install-boundary");
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(boundary, "prefs.json"));
            var fresh = Path.Combine(boundary, "HellForge");
            var pin = HellForgeSetup.Installer;
            pin.Size = 518;
            pin.Sha256 = Convert.ToHexString(SHA256.HashData(new byte[518])).ToLowerInvariant();
            var freshCache = Directory.CreateDirectory(HellForgeSetup.InstallCache(fresh)).FullName;
            long FreeAfterWrites() => HellForgeSetup.SetupBudget - Directory.EnumerateFiles(boundary, "*", SearchOption.AllDirectories)
                .Sum(file => new FileInfo(file).Length);
            var initial = await HellForgeSetup.MeasureCapacityAsync(fresh, HellForgeSetup.SetupPhase.Install, default, artifact: pin);
            check(initial.TargetBytes == FreeAfterWrites() && initial.TargetBytes == HellForgeSetup.SetupBudget,
                "A fresh install starts with exactly 70 GiB and no prior credit");
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", FreeAfterWrites().ToString());
            var cached = HellForgeSetup.InstallerPath(freshCache, pin);
            try
            {
                await HellForgeSetup.InstallAsync(fresh, new Reports(_ =>
                {
                    File.WriteAllBytes(cached, new byte[400]);
                    throw new OperationCanceledException();
                }), default, artifact: pin, defaultRootCache: freshCache, unpack: (_, _) => throw new InvalidOperationException());
            }
            catch (OperationCanceledException) { }
            var pausedInstall = await HellForgeSetup.MeasureCapacityAsync(fresh, HellForgeSetup.SetupPhase.Install, default, artifact: pin);
            check(new FileInfo(cached).Length == 400 && pausedInstall.TargetBytes == FreeAfterWrites(),
                "An exact-budget retry credits the installer's own cache record and retained download");
            File.WriteAllBytes(cached, new byte[518]);
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", FreeAfterWrites().ToString());
            await HellForgeSetup.InstallAsync(fresh, null, default, artifact: pin, defaultRootCache: freshCache, unpack: (_, staging) =>
            {
                var cli = Directory.CreateDirectory(Path.Combine(staging, "app", "cli")).FullName;
                var native = Directory.CreateDirectory(Path.Combine(cli, "runtimes", "win-x64", "native")).FullName;
                var mod = Directory.CreateDirectory(Path.Combine(staging, "app", "bundled-mods", "editor", "lib")).FullName;
                File.WriteAllText(Path.Combine(staging, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
                File.WriteAllText(Path.Combine(staging, "HellForge.exe"), "launcher");
                File.WriteAllText(Path.Combine(cli, "HellForge.Cli.exe"), "cli");
                File.WriteAllText(Path.Combine(native, "runtime.dll"), "native");
                File.WriteAllText(Path.Combine(mod, "editor.dll"), "shipped");
                return Task.CompletedTask;
            });
            var copyFile = Path.Combine(fresh, "mods", "editor", "lib", "editor.dll");
            var remaining = FreeAfterWrites();
            var afterInstall = await HellForgeSetup.MeasureCapacityAsync(fresh, HellForgeSetup.SetupPhase.GameCopy, default, artifact: pin);
            check(File.ReadAllText(copyFile) == "shipped" && afterInstall.Check(@"B:\", remaining).Error == null &&
                afterInstall.Check(@"B:\", remaining - 1).Error?.Contains(@"Free 1 B more on B:\") == true,
                "Exactly 70 GiB covers every installer write including marker, nested app files, bundled mods, copies, lists and cache");
            File.WriteAllText(copyFile, "changed");
            File.WriteAllText(Path.Combine(fresh, "mods", "editor", "settings.json"), "unrelated");
            var changed = await HellForgeSetup.MeasureCapacityAsync(fresh, HellForgeSetup.SetupPhase.GameCopy, default, artifact: pin);
            check(changed.TargetBytes == remaining + 7, "A changed same-size bundled copy and player settings earn no installed credit");
            File.WriteAllText(Path.Combine(fresh, "app", "bundled-mods", "editor", "lib", "editor.dll"), "changed");
            changed = await HellForgeSetup.MeasureCapacityAsync(fresh, HellForgeSetup.SetupPhase.GameCopy, default, artifact: pin);
            check(changed.TargetBytes == remaining + 14, "Matching edits to both bundled files do not restore their original credit");

            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(area, "capacity-prefs.json"));
            var target = Path.Combine(area, "capacity", "HellForge");
            var cache = HellForgeSetup.InstallCache(target);
            var installer = HellForgeSetup.InstallerPath(cache, HellForgeSetup.Installer);
            const long paused = 400L << 20;
            SparseFixture(installer, paused);
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES",
                (HellForgeSetup.SetupBudget + (1L << 30) / 10 - paused).ToString());
            bool reachedDownload = false;
            try
            {
                await HellForgeSetup.InstallAsync(target, new Reports(_ =>
                {
                    reachedDownload = true;
                    throw new OperationCanceledException();
                }), default, cache: cache, unpack: (_, _) => throw new InvalidOperationException("Unexpected unpack"));
            }
            catch (Exception e) when (e is IOException or OperationCanceledException) { }
            check(reachedDownload && new FileInfo(installer).Length == paused && !Directory.Exists(target),
                "Installer retry with 400 MiB retained and 69.71 GiB free reaches resume without unpacking");
            var split = HellForgeSetup.CapacityFor(HellForgeSetup.SetupPhase.Install, retained: paused,
                cache: @"Q:\cache", root: @"B:\HellForge");
            var cacheNeed = HellForgeSetup.InstallerBytes - paused + HellForgeSetup.CacheReserve;
            check(split.Check(@"B:\", HellForgeSetup.SetupBudget - 1, _ => long.MaxValue).Error?.Contains(@"Free 1 B more on B:\") == true &&
                split.Check(@"B:\", HellForgeSetup.SetupBudget, _ => cacheNeed - 1).Error?.Contains(@"Free 1 B more on Q:\") == true &&
                split.Check(@"B:\", HellForgeSetup.SetupBudget, _ => cacheNeed).Error == null,
                "Split installer cache credits 400 MiB only on Q and clears each drive's exact deficit at its boundary");
            var copy = HellForgeSetup.CapacityFor(HellForgeSetup.SetupPhase.GameCopy, 22L << 30,
                HellForgeSetup.InstallerBytes, @"Q:\cache", @"B:\HellForge");
            check(copy.TargetBytes == 48L << 30 && copy.Check(@"B:\", 48L << 30, _ => 0).Error == null,
                "Game copy on B gets no credit or new cache demand from a verified installer on Q");
            var game = Directory.CreateDirectory(Path.Combine(target, "game")).FullName;
            SparseFixture(Path.Combine(target, "backups", "manual.bin"), 34L << 30);
            SparseFixture(Path.Combine(Path.GetDirectoryName(cache)!, "exports", "backup.bin"), 34L << 30);
            SparseFixture(Path.Combine(target, "profiles", "default", "profile.json"), 1024);
            SparseFixture(Path.Combine(game, "backups", "original.bin"), 1024);
            SparseFixture(Path.Combine(target, "app", "backups", "original.bin"), 1024);
            SparseFixture(Path.Combine(target, "app", "cli", "backups", "original.bin"), 1024);
            SparseFixture(Path.Combine(game, "data", "1111111111111111.patch_0.stream"), 1024);
            SparseFixture(Path.Combine(game, "backup.zip"), 1024);
            SparseFixture(Path.Combine(target, "app", "manual.7z"), 1024);
            SparseFixture(Path.Combine(game, "data", "unfinished.partial"), 1L << 30);
            SparseFixture(Path.Combine(game, "data", "unfinished.tmp"), 1L << 30);
            SparseFixture(Path.Combine(cache, "HellForge-Setup.exe"), 1024);
            var saved = HellForgeSetup.SetupBudget - (await HellForgeSetup.MeasureCapacityAsync(target, HellForgeSetup.SetupPhase.GameCopy, default)).TargetBytes;
            bool rejected = false;
            try { HellForgeSetup.CheckGameSpace(2L << 30, saved, @"B:\"); }
            catch (IOException e) { rejected = e.Message.Contains(@"B:\") && e.Message.Contains("68.0 GB"); }
            check(saved == 0 && rejected, "68 GiB of backups, exports, profiles and incomplete or unrelated files cannot fund the game copy");
            SparseFixture(Path.Combine(game, "data", "backup.bin"), 68L << 30);
            SparseFixture(Path.Combine(game, "bin", "spare.exe"), 1024);
            SparseFixture(Path.Combine(game, "archive.dat"), 1024);
            SparseFixture(Path.Combine(game, "bin", "0123456789abcdef.stream"), 1024);
            SparseFixture(Path.Combine(target, "app", "manual.bin"), 1024);
            SparseFixture(Path.Combine(target, "app", "cli", "backup.dll"), 1024);
            check(HellForgeSetup.InspectSetupCreditedBytes(target, game, default) == 0,
                "An arbitrary 68 GiB game/data/backup.bin and lookalikes in game and app component folders earn no credit");
            File.WriteAllText(Path.Combine(target, "hellforge-install.json"), """{"schemaVersion":1}""");
            File.WriteAllText(Path.Combine(target, "HellForge.exe"), "fixture");
            File.WriteAllText(Path.Combine(target, "app", "cli", "HellForge.Cli.exe"), "fixture");
            var client = new HellForgeClient(target, new Commands(target)) { RequireCliQuiescent = () => { } };
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", (2L << 30).ToString());
            bool attempted = false;
            try
            {
                await HellForgeSetup.PrepareGameAsync(target, null, default, client,
                    (_, _, _) => { attempted = true; throw new IOException("Unexpected game setup command"); }, steamRoot: "fixture");
                check(false, "Unrelated backups cannot start a transfer");
            }
            catch (IOException e)
            {
                check(!attempted && e.Message.Contains("Free 68.0 GB more on " + Path.GetPathRoot(target)),
                    "Game setup rejects 68 GiB of unrelated files before discovery or download");
            }
            try { HellForgeSetup.CheckGameSpace((2L << 30) - 1, long.MaxValue, @"B:\"); check(false, "Minimum working space required"); }
            catch (IOException e) { check(e.Message.Contains("1 B") && e.Message.Contains(@"B:\"), "Even a full copy retains the 2 GiB working reserve"); }
        }
        finally
        {
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefs);
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", free);
        }
    }

    static async Task GuidedSetupTests(string area, string snapshot, Action<bool, string> check)
    {
        var saved = (HellForgeForm.CreateCommands, HellForgeForm.CreateAccount, HellForgeForm.SteamReadyCheck,
            HellForgeForm.OpenManager, HellForgeForm.CaptureBlockCheck, HellForgeForm.ReviewUser, HellForgeClient.DefaultCliQuiescentOverride);
        var prefsPath = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        var previousFree = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES");
        var b = Path.Combine(area, "guided-B", "HellForge");
        var d = Path.Combine(area, "guided-D", "HellForge");
        var fresh = Path.Combine(area, "guided-fresh", "HellForge");
        foreach (var folder in new[] { b, d })
        {
            Directory.CreateDirectory(Path.Combine(folder, "app", "cli"));
            File.WriteAllText(Path.Combine(folder, "hellforge-install.json"), """{"schemaVersion":1}""");
            File.WriteAllText(Path.Combine(folder, "HellForge.exe"), "fixture");
            File.WriteAllText(Path.Combine(folder, "app", "cli", "HellForge.Cli.exe"), "fixture");
        }
        File.WriteAllText(Path.Combine(b, "app", "catalogue-pinned.json"), "{}");
        var first = new Commands(b);
        var second = new Commands(d);
        var running = false;
        int opens = 0, checks = 0;
        WindowsForgeHost Host(string? root = null) => new(new HellForgePreferences { InstallRoot = root ?? b, Mode = "regular",
            AutoPerformanceTier = false, DiscordRpcEnabled = false })
        {
            IsGameProcessRunning = () => running,
            ReadSetupDrives = () => [new(@"D:\", "Fixture", 90L << 30, 100L << 30, true, d),
                new(@"Q:\", "Fresh", 90L << 30, 100L << 30, false, fresh)]
        };
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
        Task Poll(WindowsForgeHost host) => (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", flags)!.Invoke(host, null)!;
        try
        {
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(area, "guided-prefs.json"));
            HellForgeForm.CreateCommands = path => path == b ? first : path == d ? second : throw new IOException("Wrong setup target");
            HellForgeForm.SteamReadyCheck = () => true;
            HellForgeForm.CaptureBlockCheck = () => null;
            HellForgeForm.ReviewUser = () => "fixture";
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) => throw new IOException("Account preview failed"));
            HellForgeForm.OpenManager = _ => opens++;
            HellForgeClient.DefaultCliQuiescentOverride = () => { checks++; throw new IOException("Unrelated CLI still running"); };

            var appBytes = Directory.GetFiles(b, "*", SearchOption.AllDirectories).Sum(path => new FileInfo(path).Length);
            SparseFixture(Path.Combine(b, "game", "data", "1111111111111111"), (23L << 30) - (600L << 20));
            SparseFixture(Path.Combine(b, "app", "backend", "HellForge.LocalBackend.exe"), (600L << 20) - appBytes);
            SparseFixture(HellForgeSetup.InstallerPath(HellForgeSetup.InstallCache(fresh), HellForgeSetup.Installer), 400L << 20);
            void Free(long bytes) => Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", bytes.ToString());
            Free(47L << 30);
            var prefs = new HellForgePreferences { Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false };
            await using (var host = new WindowsForgeHost(prefs)
            {
                IsGameProcessRunning = () => false,
                ReadSetupDrives = () => [
                    new(@"B:\", "Games", 47L << 30, 100L << 30, false, b, true),
                    new(@"Q:\", "Fresh", 30L << 30, 100L << 30, false, fresh)]
            })
            {
                await host.EnterSetupAsync();
                bool Connected() => host.GetSetupState() is { Step: 1, HasInstallation: true, SpaceOk: true, SelectedDriveRoot: @"B:\" } s &&
                    s.InstallFolder == b && s.PrimaryActionLabel == "CONTINUE GAME COPY" && s.Drives.Single(x => x.Root == @"B:\").MeetsBudget;
                check(Connected() && prefs.InstallRoot == null, "Automatic B selection reviews the existing installation before applying the 70 GB gate");
                host.SelectSetupDrive(@"Q:\");
                Free(HellForgeSetup.SetupBudget - (400L << 20) - 1);
                var gameCheck = Game.IsRunningCheck;
                try
                {
                    Game.IsRunningCheck = () => true; // Never start a real install if the UI gate regresses.
                    await host.TriggerSetupPrimaryActionAsync();
                }
                finally { Game.IsRunningCheck = gameCheck; }
                var low = host.GetSetupState();
                check(!low.SpaceOk && !low.PrimaryActionEnabled && low.Detail.Contains(@"Free 1 B more on Q:\") && low.SpaceSummary.Contains(@"Q:\"),
                    "Step 1 names the paused installer's exact drive and shortfall");
                Free(HellForgeSetup.SetupBudget - (400L << 20));
                await Poll(host);
                check(host.GetSetupState() is { Step: 1, SpaceOk: true, PrimaryActionEnabled: true } resumed &&
                    !resumed.Detail.Contains("Free 1 B") && resumed.Drives.Single(x => x.Root == @"Q:\") is { MeetsBudget: true } card &&
                    card.FreeBytes == HellForgeSetup.SetupBudget - (400L << 20),
                    "Freeing space without reselection clears the error, refreshes the card and credits the paused installer");
                Free(47L << 30);
                host.SelectSetupDrive(@"B:\");
                for (int i = 0; i < 100 && !host.GetSetupState().PrimaryActionEnabled; i++) await Task.Delay(10);
                check(Connected(), "Explicit B reselection agrees with automatic B selection at 47 GiB free");
                if (host.GetSetupState().HasInstallation) await host.TriggerSetupPrimaryActionAsync();
                check(prefs.InstallRoot == b && host.GetSetupState().Step == 2 && checks == 1,
                    "Continue reaches the reviewed game copy on B instead of the fresh-install gate");
                checks = 0;
            }

            Free(46L << 30);
            await using (var host = Host())
            {
                await host.EnterSetupAsync();
                check(host.GetSetupState() is { Step: 2, SpaceOk: false } low && low.Detail.Contains("Free 1.0 GB more on"),
                    "Step 2 reports the remaining deficit for an incomplete saved copy: " + host.GetSetupState().Detail);
                Free(47L << 30);
                await Poll(host);
                check(host.GetSetupState() is { Step: 2, SpaceOk: true } ok && !ok.Detail.Contains("Free 1.0 GB"),
                    "Step 2 removes its space error after freeing space without changing folders");
            }
            HellForgeSetup.SetupSpaceException cacheFailure;
            try
            {
                await HellForgeSetup.RequireCacheSpaceAsync(Path.Combine(area, "empty-cache"), [HellForgeSetup.Installer], 0, default, _ => 0);
                throw new InvalidOperationException("Expected an installer cache shortage.");
            }
            catch (HellForgeSetup.SetupSpaceException e) { cacheFailure = e; }
            await using (var host = Host())
            {
                await host.EnterSetupAsync();
                var current = await new HellForgeClient(b, first).StatusAsync();
                host.ApplySessionStatus(current with { Version = "0.4.0-beta" });
                host.UpdateForgeAsync = (_, _, _) => throw cacheFailure;
                Free(0);
                await host.TriggerSetupPrimaryActionAsync();
                check(host.GetSetupState() is { SpaceOk: false } shortCache && shortCache.Detail == cacheFailure.Message,
                    "The installer cache shortage reports its own drive and exact deficit");
                Free(10L << 30);
                await Poll(host);
                check(host.GetSetupState() is { Step: 2, SpaceOk: false } retry &&
                    retry.SpaceSummary.Contains("Free 37.0 GB more on " + Path.GetPathRoot(b)),
                    "Clearing an upgrade cache shortage cannot erase the remaining game-copy requirement");
                host.ReturnToSetupDriveSelection();
                check(host.GetSetupState() is { Step: 1, SpaceOk: false, PrimaryActionEnabled: false },
                    "Returning to Step 1 after a cache failure keeps the under-budget drive blocked");
                Free(47L << 30);
                check(host.GetSetupState() is { SpaceOk: true, PrimaryActionEnabled: true },
                    "Freeing the remaining target space clears both requirements without reselection");
            }
            var context = SynchronizationContext.Current;
            try
            {
                using var wizard = new HellForgeSetupForm(b);
                SynchronizationContext.SetSynchronizationContext(null);
                var space = (Label)typeof(HellForgeSetupForm).GetField("space", flags)!.GetValue(wizard)!;
                Free(46L << 30);
                await wizard.PollAsync();
                check(space.Text.Contains("Free 1.0 GB more on " + Path.GetPathRoot(b)), "Classic shows the same game-copy deficit and drive: " + space.Text);
                Free(47L << 30);
                await wizard.PollAsync();
                check(space.Text.Contains("OK") && !space.Text.Contains("Free 1.0 GB"), "Classic also clears the deficit without reselection");
                var change = (Button)typeof(HellForgeSetupForm).GetField("change", flags)!.GetValue(wizard)!;
                var locate = (Button)typeof(HellForgeSetupForm).GetField("locate", flags)!.GetValue(wizard)!;
                var reply = await first.RunAsync(["status"]);
                var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                first.StatusOverride = gate.Task;
                var pending = wizard.PollAsync();
                check(!pending.IsCompleted && !change.Enabled && !locate.Enabled,
                    "Classic disables both folder changes before awaiting the previous installation's status");
                first.StatusOverride = null;
                gate.SetResult(reply);
                await pending.WaitAsync(TimeSpan.FromSeconds(5));
                check(change.Enabled && locate.Enabled, "Classic restores folder selection when the poll retires");
                var quiescent = HellForgeClient.DefaultCliQuiescentOverride;
                try
                {
                    HellForgeClient.DefaultCliQuiescentOverride = () => throw cacheFailure;
                    Free(0);
                    await ((Task)typeof(HellForgeSetupForm).GetMethod("RunStep2ForgeAndGameAsync", flags)!.Invoke(wizard, null)!);
                    check(space.Text == cacheFailure.Message, "Classic shows the same live installer cache shortage before recovery");
                    Free(10L << 30);
                    await wizard.PollAsync();
                    check(space.Text.Contains("Free 37.0 GB more on " + Path.GetPathRoot(b)),
                        "Classic keeps the real target deficit when the installer cache recovers");
                }
                finally { HellForgeClient.DefaultCliQuiescentOverride = quiescent; }
            }
            finally { SynchronizationContext.SetSynchronizationContext(context); }

            var marker = Path.Combine(d, "hellforge-install.json");
            Free(90L << 30);
            foreach (bool existing in new[] { true, false })
            {
                await using var host = Host();
                await host.EnterSetupAsync();
                host.ReturnToSetupDriveSelection();
                var picked = Path.Combine(area, existing ? "not-Forge" : "OneDrive");
                host.AttachUiCallbacks(_ => Task.FromResult(false), _ => Task.FromResult<string?>(picked), (_, _) => Task.FromResult<string?>(null));
                await host.BrowseSetupFolderAsync(existing);
                check(host.GetSetupState() is { Step: 1, HasInstallation: true, PrimaryActionEnabled: true } selected &&
                    selected.InstallFolder == b && selected.Detail.Contains(existing ? "hellforge-install.json" : "OneDrive"),
                    "Rejected browse keeps the reviewed installation and explains the invalid " + (existing ? "existing folder" : "new target"));
            }
            foreach (var invalid in new[] { "{", "{}", """{"schemaVersion":"1"}""", "[]", """{"schemaVersion":1.2}""" })
            {
                await using var host = Host();
                await host.EnterSetupAsync();
                host.ReturnToSetupDriveSelection();
                File.WriteAllText(marker, invalid);
                bool normalized = false;
                try { HellForgeCommands.ValidateRoot(d); }
                catch (Exception e) { normalized = e is InvalidDataException && e.Message.Contains("hellforge-install.json"); }
                int before = first.Calls.Count + second.Calls.Count;
                host.SelectSetupDrive(@"D:\");
                var state = host.GetSetupState();
                await host.TriggerSetupPrimaryActionAsync();
                check(normalized && state.InstallFolder == d && !state.HasInstallation && !state.PrimaryActionEnabled &&
                    state.Detail.Contains("hellforge-install.json") && before == first.Calls.Count + second.Calls.Count && checks == 0,
                    "Damaged marker disconnects B and blocks Continue on D with no commands: " + invalid);
                File.WriteAllText(marker, """{"schemaVersion":1}""");
                host.SelectSetupDrive(@"D:\");
                for (int i = 0; i < 100 && !host.GetSetupState().PrimaryActionEnabled; i++) await Task.Delay(10);
                check(host.GetSetupState() is { HasInstallation: true, PrimaryActionEnabled: true } repaired && repaired.InstallFolder == d &&
                    !repaired.Detail.Contains("hellforge-install.json"), "Reselecting repaired D clears the marker error: " + invalid);
            }

            await using (var host = Host())
            {
                await host.EnterSetupAsync();
                var selected = Path.Combine(b, "hellforge-install.json");
                var timestamp = File.GetLastWriteTimeUtc(selected);
                File.WriteAllText(selected, """{"schemaVersion":0}""");
                File.SetLastWriteTimeUtc(selected, timestamp);
                await host.TriggerSetupPrimaryActionAsync();
                check(checks == 0 && host.GetSetupState() is { HasInstallation: false, PrimaryActionEnabled: false } damaged &&
                    damaged.Detail.Contains("hellforge-install.json"), "Continue revalidates the marker even if its size and timestamp did not change");
                try { HellForgeCommands.ValidateRoot(b); check(false, "Stale marker validation cannot be reused"); }
                catch (InvalidDataException) { check(true, "Failed revalidation invalidates a stale successful marker check"); }
                await using var reopened = Host();
                int before = first.Calls.Count;
                await reopened.EnterSetupAsync();
                check(reopened.GetSetupState() is { Step: 1, HasInstallation: false, PrimaryActionEnabled: false } savedError &&
                    savedError.InstallFolder == b && savedError.Detail.Contains("hellforge-install.json") && first.Calls.Count == before,
                    "A damaged saved installation cannot reach Step 2 or run a status command");
                File.WriteAllText(selected, """{"schemaVersion":1}""");
            }

            await using (var host = Host())
            {
                var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                first.StatusOverride = gate.Task;
                var entry = host.EnterSetupAsync();
                check(!entry.IsCompleted && !host.GetSetupState().PrimaryActionEnabled,
                    "A saved installation without status cannot be actioned while its first review is outstanding");
                first.StatusOverride = null;
                gate.SetResult(await first.RunAsync(["status"]));
                await entry.WaitAsync(TimeSpan.FromSeconds(5));
                check(host.GetSetupState().PrimaryActionEnabled, "A successful initial review releases the saved-installation action");
            }
            await using (var host = Host())
            {
                await host.EnterSetupAsync();
                var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                first.StatusOverride = gate.Task;
                var pending = Poll(host);
                host.ReturnToSetupDriveSelection();
                host.SelectSetupDrive(@"Q:\");
                var gameCheck = Game.IsRunningCheck;
                try
                {
                    Game.IsRunningCheck = () => true;
                    var click = host.TriggerSetupPrimaryActionAsync();
                    check(click.IsCompleted && !host.GetSetupState().PrimaryActionEnabled,
                        "A fresh drive waits for its own review before Step 2 can run during an abandoned status read");
                    first.StatusOverride = null;
                    gate.SetException(new IOException("Abandoned status failure"));
                    await Task.WhenAll(pending, click).WaitAsync(TimeSpan.FromSeconds(5));
                    check(host.GetSetupState() is { Step: 1, PrimaryActionEnabled: true, HasInstallation: false } reviewed &&
                        reviewed.InstallFolder == fresh && !reviewed.Detail.Contains("Abandoned status failure"),
                        "A failed status read from the previous drive cannot block the reviewed fresh target");
                }
                finally { Game.IsRunningCheck = gameCheck; }
            }

            await using (var host = Host())
            {
                await host.EnterSetupAsync();
                var reply = await first.RunAsync(["status"]);
                var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                first.StatusOverride = gate.Task;
                var poll = Poll(host);
                int before = checks;
                var click = host.TriggerSetupPrimaryActionAsync();
                check(!click.IsCompleted && host.GetSetupState().IsBusy && checks == before,
                    "Step 2 drains its own outstanding status before checking CLI quiescence");
                first.StatusOverride = null;
                gate.SetResult(reply);
                await Task.WhenAll(poll, click).WaitAsync(TimeSpan.FromSeconds(5));
                check(checks == before + 1 && host.GetSetupState().Detail.Contains("Unrelated CLI"),
                    "Step 2 still rejects an unrelated CLI after its poll exits");
                first.Running = true;
                var active = await first.RunAsync(["status"]);
                gate = new(TaskCreationOptions.RunContinuationsAsynchronously);
                first.StatusOverride = gate.Task;
                poll = Poll(host);
                click = host.TriggerSetupPrimaryActionAsync();
                gate.SetResult(active);
                await Task.WhenAll(poll, click).WaitAsync(TimeSpan.FromSeconds(5));
                check(checks == before + 1 && host.GetSetupState().Detail.Contains("End the game"),
                    "Step 2 respects a session that started during the delayed poll");
                first.StatusOverride = null;
                first.Running = false;
            }

            foreach (var fault in new[] { "missing-at-poll", "missing-at-click", "damaged", "status", "runner", "template", "settings-marker", "settings-runner" })
            {
                var install = Path.Combine(area, "step3-" + fault);
                Directory.CreateDirectory(Path.Combine(install, "app", "cli"));
                var mark = Path.Combine(install, "hellforge-install.json");
                File.WriteAllText(mark, """{"schemaVersion":1}""");
                File.WriteAllText(Path.Combine(install, "HellForge.exe"), "fixture");
                File.WriteAllText(Path.Combine(install, "app", "cli", "HellForge.Cli.exe"), "fixture");
                File.WriteAllText(Path.Combine(install, "app", "catalogue-pinned.json"), "{}");
                var profile = Path.Combine(install, "profiles", "default");
                var commands = new Commands(install) { Ready = true };
                var settings = new HellForgePreferences { InstallRoot = install, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false };
                var create = HellForgeForm.CreateCommands;
                int before = opens;
                try
                {
                    HellForgeForm.CreateCommands = path => path == install && !settings.PlayWithoutAccountSync
                        ? commands : throw new IOException("Stop before Step 4");
                    await using var host = new WindowsForgeHost(settings) { IsGameProcessRunning = () => false, ReadSetupDrives = () => [] };
                    host.ApplySessionStatus(await new HellForgeClient(install, commands).StatusAsync());
                    void DamageMarker()
                    {
                        HellForgeCommands.ValidateRoot(install);
                        var timestamp = File.GetLastWriteTimeUtc(mark);
                        File.WriteAllText(mark, """{"schemaVersion":0}""");
                        File.SetLastWriteTimeUtc(mark, timestamp);
                    }
                    if (fault.StartsWith("settings", StringComparison.Ordinal))
                    {
                        if (fault == "settings-marker") DamageMarker();
                        else commands.Runner = false;
                        await host.SyncAccountFromSettingsAsync();
                        check(opens == before && !Directory.Exists(profile) && commands.Calls.All(c => c[0] != "profiles"),
                            "Settings sync revalidates a saved installation before creating or locking a fresh profile: " + fault);
                        continue;
                    }
                    await host.EnterSetupAsync();
                    check(host.GetSetupState() is { Step: 3, CanSkipAccountSync: true }, "Ready starter offers Skip before " + fault);
                    if (fault == "template")
                    {
                        Directory.CreateDirectory(profile);
                        commands.Template = "unlock-all";
                    }
                    else if (fault == "runner") commands.Runner = false;
                    else if (fault == "damaged") DamageMarker();
                    else if (fault == "status") commands.StatusOverride = Task.FromException<JsonElement>(new IOException("Status unavailable"));
                    else File.Delete(mark);
                    if (fault == "missing-at-poll")
                    {
                        await Poll(host);
                        check(host.GetSetupState() is { GameCopyReady: false, CanSkipAccountSync: false, PrimaryActionLabel: "RETRY ACCOUNT CHECK" },
                            "A missing marker clears Step 3 readiness instead of leaving Skip active");
                    }
                    var priorCalls = commands.Calls.Count;
                    await host.SkipSetupAccountSyncAsync();
                    var state = host.GetSetupState();
                    if (fault == "damaged")
                        check(commands.Calls.Count == priorCalls, "Skip revalidates a same-timestamp damaged marker before running any command");
                    check(!settings.PlayWithoutAccountSync && !state.PackReady && state.Step == 3 && opens == before &&
                        (fault == "template" ? commands.Calls.Any(c => c[0] == "profiles") && state.Detail.Contains("test template")
                            : !Directory.Exists(profile) && commands.Calls.All(c => c[0] != "profiles")),
                        "Skip checks current installation, readiness and supported profile before saving: " + fault);
                    if (fault is "missing-at-click" or "status")
                    {
                        check(!state.GameCopyReady && !state.CanSkipAccountSync && state.PrimaryActionLabel == "RETRY ACCOUNT CHECK",
                            "Skip immediately withdraws stale readiness on a failed " + fault + " check");
                        commands.StatusOverride = null;
                        if (!File.Exists(mark)) File.WriteAllText(mark, """{"schemaVersion":1}""");
                        await host.TriggerSetupPrimaryActionAsync();
                        check(host.GetSetupState() is { GameCopyReady: true, CanSkipAccountSync: true } && !Directory.Exists(profile),
                            "Account retry rereads the repaired installation without creating a profile: " + fault);
                    }
                }
                finally { HellForgeForm.CreateCommands = create; opens = before; }
            }

            first.Ready = true;
            await using (var host = Host())
            {
                host.ApplySessionStatus(await new HellForgeClient(b, first).StatusAsync());
                await host.EnterSetupAsync();
                running = true;
                check(host.GetSetupState() is { PrimaryActionEnabled: false, CanSkipAccountSync: false } busy &&
                    busy.Detail.Contains("Close"), "Step 3 explains why Sync and Skip are unavailable while HD2 runs");
                running = false;
                check(host.GetSetupState() is { PrimaryActionEnabled: true, CanSkipAccountSync: true },
                    "Step 3 restores starter actions when HD2 exits");
                running = true;
                await host.TriggerSetupPrimaryActionAsync();
                await host.SkipSetupAccountSyncAsync();
                check(opens == 0 && host.GetSetupState() is { Step: 3, CanSkipAccountSync: false } blocked &&
                    blocked.Detail.Contains("Close"), "Step 3 rechecks HD2 at click time without starting sync or skipping");
                running = false;
                var profile = Path.Combine(b, "profiles", "default");
                first.Runner = false;
                await Poll(host);
                check(host.GetSetupState() is { PrimaryActionLabel: "RETRY ACCOUNT CHECK", CanSkipAccountSync: false } unavailable &&
                    unavailable.Detail.Contains("runner", StringComparison.OrdinalIgnoreCase),
                    "Step 3 reports lost game readiness and blocks both account actions");
                first.Runner = true;
                first.StatusOverride = Task.FromException<JsonElement>(new IOException("Status unavailable"));
                await Poll(host);
                check(host.GetSetupState() is { PrimaryActionLabel: "RETRY ACCOUNT CHECK", CanSkipAccountSync: false, Detail: "Status unavailable" },
                    "Step 3 exposes a routine status failure instead of offering Sync and Skip");
                first.StatusOverride = null;
                int reads = first.Calls.Count(c => c[0] == "status");
                await host.TriggerSetupPrimaryActionAsync();
                check(first.Calls.Count(c => c[0] == "status") == reads + 1 && opens == 0 && host.GetSetupState().CanSkipAccountSync && !Directory.Exists(profile),
                    "Successful status retry restores actions without creating or capturing a profile");
                _ = host.GetSetupState();
                await host.TriggerSetupPrimaryActionAsync();
                check(opens == 1 && Directory.Exists(profile) && File.Exists(Path.Combine(profile, "profile.lock")) &&
                    !File.Exists(Path.Combine(profile, "profile.json")), "Step 3 creates a fresh default folder before profiles and profile.lock");
                first.Template = "unlock-all";
                _ = host.GetSetupState();
                await host.TriggerSetupPrimaryActionAsync();
                check(opens == 1 && host.GetSetupState().Detail.Contains("test template"),
                    "Step 3 still refuses an unsupported default profile template");
                var capture = Directory.CreateDirectory(Path.Combine(b, "account-snapshot", "default")).FullName;
                foreach (var file in Directory.GetFiles(snapshot)) File.Copy(file, Path.Combine(capture, Path.GetFileName(file)));
                await Poll(host);
                var failure = host.GetSetupState();
                check(!failure.CanSkipAccountSync && failure.PrimaryActionEnabled && failure.Detail.Contains("Account preview failed") &&
                    failure.PrimaryActionLabel.Contains("RETRY"), "Step 3 shows the failed preview and offers a review retry");
                reads = first.Calls.Count(c => c[0] == "status");
                await host.TriggerSetupPrimaryActionAsync();
                check(first.Calls.Count(c => c[0] == "status") == reads + 1 && opens == 1 && host.GetSetupState().Step == 3,
                    "Retrying a failed preview immediately rechecks status without starting account capture");
                File.WriteAllText(Path.Combine(capture, "snapshot.json"), "{");
                await Poll(host);
                check(opens == 1 && host.GetSetupState() is { PrimaryActionLabel: "OPEN HELLFORGE TO SYNC", CanSkipAccountSync: false } broken &&
                    broken.Detail.Contains("new sync"), "An unreadable local capture still offers an explicit new sync without starting it");
            }

            second.Ready = true;
            Directory.CreateDirectory(Path.Combine(d, "app", "capture"));
            File.WriteAllText(HellForgeAccountSync.ProxyPath(d), "fixture");
            await using (var host = Host(d))
            {
                var client = new HellForgeClient(d, second);
                var status = await client.StatusAsync();
                var profile = Path.Combine(d, "profiles", "default");
                HellForgeSetup.EnsureFreshProfileDirectory(d, status with { HasRun = true });
                check(!Directory.Exists(profile), "Step 3 cannot recreate a missing character folder after a previous session");
                var snapshotDir = Directory.CreateDirectory(Path.Combine(d, "account-snapshot", "default")).FullName;
                var seal = Path.Combine(snapshotDir, "seal.json");
                File.WriteAllText(seal, "{}");
                HellForgeSetup.EnsureFreshProfileDirectory(d, status);
                check(!Directory.Exists(profile) && File.ReadAllText(seal) == "{}", "Step 3 leaves a previous account capture untouched");
                File.Delete(seal);
                host.ApplySessionStatus(status);
                host.CaptureAccountAsync = async (root, _, ct) =>
                {
                    await client.RequireAccountProfileAsync(ct);
                    await HellForgeForm.CreateAccount(root).PrepareForCaptureAsync(ct);
                    throw new IOException("Stopped before capture");
                };
                await host.EnterSetupAsync();
                _ = host.GetSetupState();
                await host.TriggerSetupPrimaryActionAsync();
                check(host.GetSetupState().Detail == "Stopped before capture" && File.Exists(Path.Combine(profile, "profile.lock")) &&
                    !File.Exists(Path.Combine(profile, "profile.json")), "Direct Step 3 sync prepares the lock directory even without a starter catalogue");
            }
        }
        finally
        {
            (HellForgeForm.CreateCommands, HellForgeForm.CreateAccount, HellForgeForm.SteamReadyCheck,
                HellForgeForm.OpenManager, HellForgeForm.CaptureBlockCheck, HellForgeForm.ReviewUser, HellForgeClient.DefaultCliQuiescentOverride) = saved;
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefsPath);
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_FREE_BYTES", previousFree);
        }
    }

    static async Task LinkTests(string root, Commands fake, HellForgeClient client, Action<bool, string> check)
    {
        var game = Path.Combine(root, "game");
        var nested = Path.Combine(game, "hidden", "nested"); Directory.CreateDirectory(nested);
        File.SetAttributes(Path.Combine(game, "hidden"), FileAttributes.Directory | FileAttributes.Hidden);
        var outside = Path.Combine(Path.GetDirectoryName(root)!, "outside game"); Directory.CreateDirectory(outside);
        var sentinel = Path.Combine(outside, "keep.dat"); File.WriteAllText(sentinel, "must survive setup");
        var missing = Path.Combine(outside, "missing.dat");
        foreach (var kind in new[] { "junction", "partial", "dangling partial" })
        {
            var link = Path.Combine(nested, kind == "junction" ? "data" : "game.dll.partial");
            bool CreateLink()
            {
                if (kind == "junction")
                {
                    var script = "$ErrorActionPreference = 'Stop'; New-Item -ItemType Junction -Path '" + link.Replace("'", "''") + "' -Target '" + outside.Replace("'", "''") + "' | Out-Null";
                    var start = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true };
                    start.ArgumentList.Add("-NoProfile"); start.ArgumentList.Add("-NonInteractive"); start.ArgumentList.Add("-EncodedCommand");
                    start.ArgumentList.Add(Convert.ToBase64String(Encoding.Unicode.GetBytes(script)));
                    using var process = Process.Start(start)!; process.WaitForExit();
                    check(process.ExitCode == 0, "game destination junction fixture is created");
                    if (process.ExitCode != 0) throw new IOException("Could not create the game junction fixture.");
                    return true;
                }
                try { File.CreateSymbolicLink(link, kind == "partial" ? sentinel : missing); return true; }
                catch (Exception e) when (e is UnauthorizedAccessException || e is IOException && (e.HResult & 0xffff) is 5 or 1314)
                { Console.WriteLine("  SKIP  " + kind + " fixture requires Windows symbolic-link privileges: " + e.Message); return false; }
            }
            void RemoveLink() { if (kind == "junction") Directory.Delete(link); else File.Delete(link); }
            if (!CreateLink()) continue;
            RemoveLink();
            foreach (var local in new[] { true, false })
                foreach (var late in new[] { false, true })
                {
                    fake.Ready = false; var mutations = 0; var linked = false; var spaces = 0;
                    Task<JsonElement> Run(IReadOnlyList<string> args, IProgress<ForgeSetupProgress>? progress, CancellationToken ct)
                    {
                        if (args[0] == "discover")
                        {
                            if (late) linked = CreateLink();
                            return Task.FromResult(JsonSerializer.SerializeToElement(local ? new[] { "fixture manifest" } : Array.Empty<string>()));
                        }
                        if (args[0] == "inspect") return Task.FromResult(JsonSerializer.SerializeToElement(new { pin = new { buildId = HellForgePack.SupportedBuild } }));
                        mutations++; throw new IOException("Setup must reject links before invoking " + args[0]);
                    }
                    try
                    {
                        if (!late) linked = CreateLink();
                        await HellForgeSetup.PrepareGameAsync(root, null, default, client, Run, _ => spaces++, "fixture Steam root");
                        check(false, "game setup must refuse " + kind);
                    }
                    catch (InvalidDataException e)
                    {
                        check(linked && mutations == 0 && spaces == (late ? 1 : 0) && e.Message.Contains(link) && e.Message.Contains("Remove the link"),
                            (local ? "install-game" : "steam-download") + " refuses " + kind + (late ? " created during discovery" : " before disk inspection"));
                    }
                    finally { if (linked) RemoveLink(); }
                    check(File.ReadAllText(sentinel) == "must survive setup" && !File.Exists(missing), "refused destination links leave outside and dangling targets untouched");
                }
        }
        fake.Ready = true;
    }

    static void QrTests(Action<bool, string> check)
    {
        var reports = new List<ForgeSetupProgress>(); var parser = new SteamSetupOutput(new Reports(reports.Add));
        // Each half-block variant at row 4, inside a four-module quiet zone.
        var rows = Enumerable.Repeat(new string('\u2588', 29), 15).ToArray();
        rows[2] = new string('\u2588', 4) + " \u2580\u2584\u2588" + new string('\u2588', 21);
        foreach (var row in rows) parser.Line("\u001b[97;40m" + row + "\u001b[0m");
        parser.Line("Open the Steam app on your phone, tap the Steam Guard shield, then the QR scanner, and scan this code.");
        check(reports.Count == 1 && reports[0].QrRows!.SequenceEqual(rows), "pinned CLI ANSI half-block payload becomes one in-app QR approval");
        using var qr = SteamSetupOutput.RenderQr(rows);
        var scale = qr.Width / 29;
        check(qr.GetPixel(4 * scale, 4 * scale).ToArgb() == Color.Black.ToArgb() && qr.GetPixel(5 * scale, 4 * scale).ToArgb() == Color.White.ToArgb() &&
            qr.GetPixel(5 * scale, 5 * scale).ToArgb() == Color.Black.ToArgb() && qr.GetPixel(6 * scale, 4 * scale).ToArgb() == Color.Black.ToArgb() &&
            qr.GetPixel(6 * scale, 5 * scale).ToArgb() == Color.White.ToArgb() && qr.GetPixel(0, 0).ToArgb() == Color.White.ToArgb(),
            "QR reconstruction preserves inversion, both half-blocks and the white quiet zone at integer scale");
        parser.Line("Signed in."); parser.Line("45%: 10 of 22 MB (2 MB downloaded, 8 MB copied from Steam's install)");
        check(reports[^2].Message == "Signed in." && reports[^1].Done == 45 && reports[^1].Total == 100 && reports[^1].CanCancel,
            "sign-in completion clears approval and download output supplies pausable percentage progress");
        parser.Line("https://s.team/q/secret"); parser.Line("\u001b[invalid");
        check(!parser.Failure.Contains("secret") && reports.Count == 3, "QR URLs and escape sequences never enter setup diagnostics");
        try { var bad = new SteamSetupOutput(null); bad.Line("\u001b[97;40m" + rows[0] + "\u001b[0m"); bad.Line("next"); check(false, "partial QR must fail"); }
        catch (InvalidDataException) { check(true, "an incomplete QR requests retry instead of displaying an unscannable challenge"); }
    }

    static async Task ProcessTests(Action<bool, string> check)
    {
        var reports = new List<ForgeSetupProgress>();
        var start = HellForgeTests.PipeFixtureStart("--turnkey-stream"); start.StandardErrorEncoding = HellForgeSetup.TerminalEncoding;
        var json = await HellForgeSetup.ReadSetupProcessAsync(start, new Reports(reports.Add), default);
        check(json.GetProperty("ok").GetBoolean() && reports.Any(p => p.Done == 50) && reports.Any(p => p.QrRows is { Length: 15 }), "real fake-CLI pipes preserve terminal QR modules and stream progress with the final stdout acknowledgement");
        try { await HellForgeSetup.ReadSetupProcessAsync(HellForgeTests.PipeFixtureStart("--hellforge-pipe-error"), null, default); check(false, "failed setup process must fail"); }
        catch (IOException error) { check(error.Message.Contains("fixture failure") && error.Message.Contains("retry"), "nonzero setup exit retains a bounded diagnostic and recovery instructions"); }
        using var cancel = new CancellationTokenSource();
        int pid = 0;
        var cancelled = HellForgeSetup.ReadSetupProcessAsync(HellForgeTests.PipeFixtureStart("--turnkey-wait"), new Reports(p => { if (int.TryParse(p.Message, out pid)) cancel.Cancel(); }), cancel.Token);
        try { await cancelled; check(false, "paused setup must cancel"); }
        catch (OperationCanceledException)
        {
            bool exited; try { using var process = Process.GetProcessById(pid); exited = process.HasExited; } catch (ArgumentException) { exited = true; }
            check(pid > 0 && exited, "pause confirms the owned CLI has exited before a download can be resumed");
        }
        foreach (var command in new[] { "install-game", "steam-download" })
        {
            check(HellForgeSetup.SetupCommandTimeout(command) == TimeSpan.FromHours(24), command + " gets a full-day budget for copy, hashing and resume");
            var copyReports = new List<ForgeSetupProgress>();
            var copy = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            copy.ArgumentList.Add("-NoProfile"); copy.ArgumentList.Add("-NonInteractive"); copy.ArgumentList.Add("-EncodedCommand");
            copy.ArgumentList.Add(Convert.ToBase64String(Encoding.Unicode.GetBytes("[Console]::Error.WriteLine('Copied 55% (12345 of 22445 MB, 180 s)'); [Console]::Out.WriteLine('{\"ok\":true}')")));
            var copied = await HellForgeSetup.RunSetupProcessAsync(command, copy, new Reports(copyReports.Add), default);
            check(copied.GetProperty("ok").GetBoolean() && copyReports is [{ Done: 55, Total: 100, CanCancel: true }],
                command + " streams pinned install-game copy progress and reads the fake CLI acknowledgement");
            using var pause = new CancellationTokenSource(); int copyPid = 0;
            try
            {
                await HellForgeSetup.RunSetupProcessAsync(command, HellForgeTests.PipeFixtureStart("--turnkey-wait"),
                    new Reports(p => { if (int.TryParse(p.Message, out copyPid)) pause.Cancel(); }), pause.Token);
                check(false, command + " must remain cancellable within its long budget");
            }
            catch (OperationCanceledException)
            {
                bool exited; try { using var process = Process.GetProcessById(copyPid); exited = process.HasExited; } catch (ArgumentException) { exited = true; }
                check(copyPid > 0 && exited, command + " pause stops its owned fake CLI despite the long timeout budget");
            }
        }
        check(HellForgeSetup.SetupCommandTimeout("inspect") == TimeSpan.FromMinutes(2), "short setup commands retain their bounded two-minute budget");
        using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(8));
        try { await HellForgeSetup.ReadSetupProcessAsync(HellForgeTests.PipeFixtureStart("--hellforge-preview-errors"), null, limit.Token); check(false, "oversized streaming output must fail"); }
        catch (InvalidDataException) { check(true, "oversized streaming lines terminate the owned CLI without a blocked pipe"); }
    }

    static async Task RepairTests(string root, Commands fake, HellForgeClient client, Action<bool, string> check)
    {
        var file = Path.Combine(root, "mods", "hellforge-mods.json");
        foreach (var issue in new[] { "difficulty", "options", "order", "sharing", "overlap" })
        {
            fake.Mods.Clear();
            foreach (var id in HellForgeGameplayCatalog.Pinned.Order)
            {
                var required = HellForgePreset.Required.FirstOrDefault(r => r.Id == id);
                var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.FirstOrDefault(a => a.Id == id);
                var modName = required.Name ?? artifact?.Name ?? "Vanilla Plus";
                var modVersion = required.Version ?? artifact?.Version ?? "";
                var folder = Path.Combine(root, "mods", id);
                SeedModFolderOnDisk(folder, id, modName, modVersion);
                fake.Mods.Add(new(id, modName, true, folder, [], modVersion, Archive: null));
            }
            var dogs = fake.Mods.FindIndex(m => m.Id == HellForgePreset.GuardDogs);
            fake.Mods[dogs] = fake.Mods[dogs] with { Options = [new("Smarter Guard Dogs and Sentries", true), new("Guard Dogs", true), new("Sentries", true), new("Intelligence", true), new("Safety", true), new("Sentry Safety", issue == "options"), new("SEAF Safety", false), new("Targeting Laser", issue == "options"), new("Targeting Marker", issue == "options")] };
            if (issue == "difficulty") { var index = fake.Mods.FindIndex(m => m.Id == HellForgeClient.DifficultyId); fake.Mods[index] = fake.Mods[index] with { Enabled = false }; }
            if (issue == "order") fake.Mods.Reverse();
            if (issue == "overlap")
            {
                var beaconsFolder = Path.Combine(root, "mods", "beacons");
                SeedModFolderOnDisk(beaconsFolder, "pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91", "Reinforcement Beacons Fixed", "");
                fake.Mods.Add(new("pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91", "Reinforcement Beacons Fixed", true, beaconsFolder, [], Archive: null));
            }
            File.WriteAllText(file, JsonSerializer.Serialize(new { format = 1, share = issue == "sharing", unrelated = "keep" }));
            check(HellForgePreset.Problem(await client.ModsAsync(), checkOrder: true) != null, issue + " drift is detected as a repairable setup state");
            fake.Calls.Clear(); await client.InstallGameplayAsync(client.GameplayCache);
            check(HellForgePreset.Problem(await client.ModsAsync(), checkOrder: true) == null && fake.Calls.All(c => c[0] != "mod-add" && c[0] != "play") && File.ReadAllText(file).Contains("keep"),
                issue + " repairs through the existing transaction and CLI without reimporting verified mods or launching");
            fake.Calls.Clear(); await client.InstallGameplayAsync(client.GameplayCache);
            check(fake.Calls.All(c => c[0] is "status" or "mods" or "mod-hash"), issue + " repair is idempotent on retry");
        }
        await OptionalTests(root, fake, client, check);
    }

    static async Task OptionalTests(string root, Commands fake, HellForgeClient client, Action<bool, string> check)
    {
        var catalog = HellForgeGameplayCatalog.Pinned;
        var optionalSpecs = catalog.Artifacts.Select((artifact, index) => (artifact, index)).Where(x => x.artifact.Optional).ToArray();
        Directory.CreateDirectory(client.GameplayCache);
        for (int i = 0; i < optionalSpecs.Length; i++)
        {
            var (pinned, index) = optionalSpecs[i];
            var fixture = Path.Combine(client.GameplayCache, $"optional-fixture-{i}.zip");
            using (var zip = ZipFile.Open(fixture, ZipArchiveMode.Create))
            using (var writer = new StreamWriter(zip.CreateEntry("hellforge-mod.json").Open()))
                writer.Write(JsonSerializer.Serialize(new { id = pinned.Id, name = pinned.Name, version = pinned.Version, gameplay = pinned.Id is HellForgePreset.ChaosInvasions or HellForgePreset.DoubledStratagems, coop = "per-player" }));
            var artifact = pinned with { Bytes = new FileInfo(fixture).Length, Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(fixture))).ToLowerInvariant() };
            File.Move(fixture, Path.Combine(client.GameplayCache, artifact.FileName));
            catalog.Artifacts[index] = artifact; // isolated import fixture; production pins are restored below
        }
        var record = client.PackIntentPath + ".gameplay.json";
        var backup = Path.Combine(client.CacheRoot, "backups", "gameplay-test");
        Directory.CreateDirectory(backup);
        void WriteRecord(string catalogId, string state = "applied", bool? defaultsApplied = null, string[]? optionalDefaults = null)
        {
            var payload = new Dictionary<string, object?> { ["Root"] = client.Root, ["Catalog"] = catalogId, ["Backup"] = backup, ["SnapshotSha256"] = new string('a', 64), ["State"] = state };
            if (defaultsApplied is { } applied) payload["OptionalDefaultsApplied"] = applied;
            if (optionalDefaults != null) payload["OptionalDefaults"] = optionalDefaults;
            File.WriteAllText(record, JsonSerializer.Serialize(payload));
        }
        try
        {
            var cleanExit = catalog.Artifacts.Single(a => a.Id == HellForgePreset.CleanExit);
            var leafWriter = catalog.Artifacts.Single(a => a.Id == HellForgePreset.LegoCompactLeafWriter);
            var yoda = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireLegoYoda);
            var atst = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireAtstWriter);
            var tieSwitch = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireTieSwitch);
            var cameraPullback = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireCameraPullback);
            var walkerHud = catalog.Artifacts.Single(a => a.Id == HellForgePreset.TitanfallWalkerHud);
            var swLoc = catalog.Artifacts.Single(a => a.Id == HellForgePreset.StarWarsLocalization);
            var dedicatedMelee = catalog.Artifacts.Single(a => a.Id == HellForgePreset.DedicatedMeleeSlot);
            var chaos = catalog.Artifacts.Single(a => a.Id == HellForgePreset.ChaosInvasions);
            var doubled = catalog.Artifacts.Single(a => a.Id == HellForgePreset.DoubledStratagems);
            var newSinceR3 = HellForgePreset.Optional.Where(id => id != cleanExit.Id).ToHashSet(StringComparer.Ordinal);
            var newInR5 = new[] { atst.Id, tieSwitch.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id) || HellForgePreset.IsConflictingAlternative(m));
            foreach (var oldCatalog in new[] { "build25480438-r1", "build25480438-r2" })
            {
                WriteRecord(oldCatalog);
                check((await client.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(HellForgePreset.Optional),
                    "an " + oldCatalog + " installation offers all six optional defaults once");
            }
            fake.Ready = true;
            check((await client.PlayRegularAsync()).GetProperty("event").GetString() == "started", "optional mods are absent from launch requirements before first r5 setup");
            fake.Calls.Clear(); await client.InstallGameplayAsync(client.GameplayCache);
            check(HellForgePreset.Optional.All(id => fake.Mods.Single(m => m.Id == id).Enabled) && fake.Calls.Count(c => c[0] == "mod-add") == HellForgePreset.Optional.Length &&
                HellForgePreset.Problem(await client.ModsAsync(), checkOrder: true) == null, "r5 setup imports, verifies, enables and orders all six optional mods by default");
            fake.DriftedContentId = chaos.Id;
            check((await client.MissingGameplayAsync()).Select(a => a.Id).SequenceEqual([chaos.Id]),
                "an already-offered enabled current-version Chaos package is repaired when its content hash changes within the same catalog");
            var chaosIndex = fake.Mods.FindIndex(m => m.Id == chaos.Id);
            fake.Mods[chaosIndex] = fake.Mods[chaosIndex] with { Enabled = false };
            check((await client.MissingGameplayAsync()).Count == 0,
                "content drift does not reinstall a deliberately disabled optional package");
            fake.Mods[chaosIndex] = fake.Mods[chaosIndex] with { Enabled = true };
            fake.DriftedContentId = null;
            var listed = await client.ModsAsync();
            var clientLast = listed with { Mods = [.. listed.Mods.Where(m => !HellForgePreset.Optional.Contains(m.Id)), .. listed.Mods.Where(m => HellForgePreset.Optional.Contains(m.Id)).Reverse()] };
            check(HellForgePreset.Problem(clientLast, checkOrder: true) == null,
                "the real CLI's listing, which puts client-only optional mods after every gameplay mod in any relative order, satisfies the pinned order");
            foreach (var id in HellForgePreset.Optional)
            {
                var optional = fake.Mods.FindIndex(m => m.Id == id);
                fake.Mods[optional] = fake.Mods[optional] with { Enabled = false, Version = "player-version" };
            }
            var difficulty = fake.Mods.FindIndex(m => m.Id == HellForgeClient.DifficultyId);
            fake.Mods[difficulty] = fake.Mods[difficulty] with { Enabled = false };
            fake.Calls.Clear(); await client.InstallGameplayAsync(client.GameplayCache);
            check(HellForgePreset.Optional.All(id => !fake.Mods.Single(m => m.Id == id).Enabled) &&
                fake.Calls.All(c => c[0] != "mod-add" && !(c[0] == "mod-switch" && HellForgePreset.Optional.Contains(c[2]))),
                "required-mod repair preserves disabled or player-replaced optional mods");
            fake.Mods.RemoveAll(m => m.Id == yoda.Id || m.Id == chaos.Id);
            var restarted = new HellForgeClient(root, fake) { RequireCliQuiescent = () => { } };
            check((await restarted.MissingGameplayAsync()).Count == 0 && HellForgePreset.Problem(await restarted.ModsAsync(), checkOrder: true) == null,
                "removing optional gameplay and client mods while keeping disabled optionals survives a fresh client and leaves the required preset ready");
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            check((await restarted.MissingGameplayAsync()).Count == 0 && HellForgePreset.Problem(await restarted.ModsAsync(), checkOrder: true) == null,
                "removing all six optional mods survives a fresh client and leaves the required preset ready");
            fake.Ready = true;
            check((await restarted.PlayRegularAsync()).GetProperty("event").GetString() == "started", "optional removal still reaches the normal verified launch entry point");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(fake.Calls.All(c => c[0] is "status" or "mods" or "mod-hash"), "repeated setup after optional removal is a no-op");
            fake.Mods.Reverse();
            check(HellForgePreset.Problem(await restarted.ModsAsync(), checkOrder: true)?.Contains("order") == true,
                "missing optional mods do not hide required mod-order drift");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(HellForgePreset.Optional.All(id => fake.Mods.All(m => m.Id != id)) &&
                fake.Calls.All(c => c[0] != "mod-add" && !(c[0] == "mod-order" && HellForgePreset.Optional.Any(id => c[2].Split(',').Contains(id)))) &&
                HellForgePreset.Problem(await restarted.ModsAsync(), checkOrder: true) == null, "order repair excludes removed optional IDs and keeps them removed");
            difficulty = fake.Mods.FindIndex(m => m.Id == HellForgeClient.DifficultyId);
            fake.Mods[difficulty] = fake.Mods[difficulty] with { Enabled = false };
            fake.FailPackOnce = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "repair failure must restore the previous selection"); }
            catch (IOException error) { check(error.Message.Contains("previous mod selection was restored"), "required-mod repair failure rolls back through the normal transaction"); }
            check(restarted.InterruptedGameplayProblem() == null && (await restarted.MissingGameplayAsync()).Count == 0 &&
                HellForgePreset.Optional.All(id => fake.Mods.All(m => m.Id != id)),
                "repair rollback retains the completed optional-default choices");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(fake.Calls.All(c => c[0] != "mod-add") && HellForgePreset.Optional.All(id => fake.Mods.All(m => m.Id != id)),
                "retry after rollback keeps removed optional mods removed");

            // Upgrading from r3 preserves prior Clean Exit choices while offering the five new optional mods once.
            WriteRecord("build25480438-r3");
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(newSinceR3),
                "an r3 installation with removed Clean Exit offers only the five newly added optional defaults");
            fake.FailPackOnce = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "failed r3->r5 upgrade must roll back"); }
            catch (IOException error) { check(error.Message.Contains("previous mod selection was restored"), "failed r3->r5 upgrade rolls back newly imported optional mods"); }
            check(fake.Mods.All(m => !HellForgePreset.Optional.Contains(m.Id)) &&
                (await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(newSinceR3),
                "r3->r5 upgrade rollback keeps removed Clean Exit removed and still offers the five new optionals on retry");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(newSinceR3.All(id => fake.Mods.Single(m => m.Id == id).Enabled) && fake.Mods.All(m => m.Id != cleanExit.Id) &&
                fake.Calls.Count(c => c[0] == "mod-add") == newSinceR3.Count,
                "r3->r5 upgrade installs and enables all five post-r3 optional mods while preserving removed Clean Exit");

            // Upgrading from r4 upgrades enabled 0.0.9/0.1.2/0.2.0 defaults to 0.1.0/0.2.0/0.3.0 and offers AT-ST + TIE Switch while preserving disabled/removed optionals.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            string MakeOldDir(GameplayArtifact item, string ver)
            {
                var dir = Path.Combine(root, "mods", item.Id + "-" + ver);
                Directory.CreateDirectory(dir);
                File.WriteAllText(Path.Combine(dir, "hellforge-mod.json"), JsonSerializer.Serialize(new { id = item.Id, name = item.Name, version = ver, gameplay = item.Id == chaos.Id, coop = "per-player" }));
                return dir;
            }
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.0.9"), ["code"], "0.0.9"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.1.2"), ["code"], "0.1.2"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.2.0"), ["gameplay", "code"], "0.2.0"));
            WriteRecord("build25480438-r4", "applied", true, [cleanExit.Id, leafWriter.Id, yoda.Id, chaos.Id]);
            var expectedR4Upgrade = new[] { leafWriter.Id, chaos.Id, atst.Id, tieSwitch.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR4Upgrade),
                "an r4 installation upgrades enabled 0.0.9/0.2.0 optionals and offers AT-ST, TIE Switch, Camera Pullback, Walker HUD, Star Wars Localization, Dedicated Melee, and Doubled Stratagems while keeping disabled Yoda 0.1.2 and removed Clean Exit opted out");
            // Simulate an interrupted r4->r8 upgrade (lost configuration acknowledgement after confirmed imports) followed by RecoverGameplayAsync() and a fresh r8 retry.
            fake.LoseFirstModPack = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "lost r4->r8 acknowledgement must throw"); }
            catch (HellForgeCommandOutcomeUnknownException) { }
            check(restarted.InterruptedGameplayProblem() != null, "interrupted r4->r8 upgrade leaves recovery pending");
            await new HellForgeClient(root, fake) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
            var postRecovery = new HellForgeClient(root, fake) { RequireCliQuiescent = () => { } };
            check(postRecovery.InterruptedGameplayProblem() == null &&
                fake.Mods.Single(m => m.Id == leafWriter.Id) is { Enabled: true, Version: "0.0.9" } &&
                fake.Mods.Single(m => m.Id == chaos.Id) is { Enabled: true, Version: "0.2.0" } &&
                (await postRecovery.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR4Upgrade),
                "RecoverGameplayAsync after an interrupted r4->r8 upgrade restores 0.0.9/0.2.0 and still offers the enabled retired-default upgrades on retry");
            fake.Calls.Clear(); await postRecovery.InstallGameplayAsync(postRecovery.GameplayCache);
            check(fake.Mods.Single(m => m.Id == leafWriter.Id) is { Enabled: true, Version: "0.2.13" } &&
                fake.Mods.Single(m => m.Id == chaos.Id) is { Enabled: true, Version: "0.5.107" } &&
                fake.Mods.Single(m => m.Id == atst.Id) is { Enabled: true, Version: "0.2.14" } &&
                newInR5.All(id => fake.Mods.Single(m => m.Id == id).Enabled) &&
                fake.Mods.Single(m => m.Id == yoda.Id) is { Enabled: false, Version: "0.1.2" } &&
                fake.Mods.All(m => m.Id != cleanExit.Id) &&
                fake.Calls.Count(c => c[0] == "mod-add") == expectedR4Upgrade.Count,
                "r4->r33 retry after RecoverGameplayAsync imports 0.2.13/0.2.26/0.5.107 upgrades and new AT-ST/TIE Switch/Camera Pullback/Walker HUD/Star Wars Localization/Dedicated Melee defaults while leaving disabled Yoda 0.1.2 and removed Clean Exit untouched");

            // Upgrading from r5 upgrades enabled 0.1.0 LEGO leaf writer and AT-ST writer while offering Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee and preserving disabled/removed optionals.
            var r5OptionalIds = new[] { cleanExit.Id, leafWriter.Id, yoda.Id, atst.Id, tieSwitch.Id, chaos.Id };
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.1.0"), ["code"], "0.1.0"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.1.0"), ["code"], "0.1.0"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.2.0"), ["code"], "0.2.0"));
            WriteRecord("build25480438-r5", "applied", true, r5OptionalIds);
            var expectedR5Upgrade = new[] { leafWriter.Id, atst.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR5Upgrade),
                "an r5 installation upgrades enabled 0.1.0 LEGO leaf writer and AT-ST writer and offers Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r6 upgrades enabled 0.2.0 LEGO leaf writer and AT-ST writer while offering Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee + Doubled Stratagems and preserving disabled/removed optionals.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.2.0"), ["code"], "0.2.0"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.2.0"), ["code"], "0.2.0"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.2.0"), ["code"], "0.2.0"));
            WriteRecord("build25480438-r6", "applied", true, r5OptionalIds);
            var expectedR6Upgrade = new[] { leafWriter.Id, atst.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR6Upgrade),
                "an r6 installation upgrades enabled 0.2.0 LEGO leaf writer and AT-ST writer and offers Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r7 upgrades enabled AT-ST 0.2.1 -> 0.2.7 and Chaos 0.3.0 -> 0.5.2 while offering Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee + Doubled Stratagems and preserving disabled/removed optionals.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.2.1"), ["code"], "0.2.1"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.3.0"), ["gameplay", "code"], "0.3.0"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.2.0"), ["code"], "0.2.0"));
            WriteRecord("build25480438-r7", "applied", true, r5OptionalIds);
            var expectedR7Upgrade = new[] { atst.Id, chaos.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR7Upgrade),
                "an r7 installation upgrades enabled AT-ST 0.2.1 and Chaos 0.3.0 and offers Camera Pullback + Walker HUD + Star Wars Localization + Dedicated Melee + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r8 (v2.1.0/v2.1.1) must upgrade enabled Chaos 0.3.3 -> 0.5.2 and Camera Pullback 0.1.2 -> 0.1.6 and offer Walker HUD + Star Wars Localization + Doubled Stratagems while respecting disabled optionals.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.3.3"), ["code"], "0.3.3"));
            fake.Mods.Add(new(cameraPullback.Id, cameraPullback.Name, true, MakeOldDir(cameraPullback, "0.1.2"), ["code"], "0.1.2"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, false, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.2"), ["code"], "1.5.2-clonedivers.2"));
            WriteRecord("build25480438-r8", "applied", true, null);
            var expectedR8Upgrade = new[] { chaos.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR8Upgrade),
                "an r8 (v2.1.0/v2.1.1) installation upgrades enabled Chaos 0.3.3 and Camera Pullback 0.1.2 and offers Walker HUD + Star Wars Localization + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r9 (v2.1.2) must upgrade all 5 enabled r9->r17 optionals and offer Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.2.1"), ["code"], "0.2.1"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, true, MakeOldDir(yoda, "0.2.0"), ["code"], "0.2.0"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.2.2"), ["code"], "0.2.2"));
            fake.Mods.Add(new(cameraPullback.Id, cameraPullback.Name, true, MakeOldDir(cameraPullback, "0.1.3"), ["code"], "0.1.3"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.3.4"), ["code"], "0.3.4"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, false, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.2"), ["code"], "1.5.2-clonedivers.2"));
            WriteRecord("build25480438-r9", "applied", true, null);
            var expectedR9Upgrade = new[] { leafWriter.Id, yoda.Id, atst.Id, cameraPullback.Id, walkerHud.Id, chaos.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR9Upgrade),
                "an r9 (v2.1.2) installation upgrades all 5 enabled code mods and offers Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r10 (v2.1.3) must upgrade enabled Clean Exit 0.2.0 -> 0.2.1 and Star Wars Localization 0.1.0 -> 0.2.0 and offer Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(cleanExit.Id, cleanExit.Name, true, MakeOldDir(cleanExit, "0.2.0"), ["code"], "0.2.0"));
            fake.Mods.Add(new(swLoc.Id, swLoc.Name, true, MakeOldDir(swLoc, "0.1.0"), ["code"], "0.1.0"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, false, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.2"), ["code"], "1.5.2-clonedivers.2"));
            WriteRecord("build25480438-r10", "applied", true, null);
            var expectedR10Upgrade = new[] { cleanExit.Id, swLoc.Id, walkerHud.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR10Upgrade),
                "an r10 (v2.1.3) installation upgrades enabled Clean Exit 0.2.0 -> 0.2.1 and Star Wars Localization 0.1.0 -> 0.2.0 and offers Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r11 (v2.1.4) must upgrade enabled Empire TIE Switch 0.3.0 -> 0.4.0 and offer Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, true, MakeOldDir(tieSwitch, "0.3.0"), ["code"], "0.3.0"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, false, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.2"), ["code"], "1.5.2-clonedivers.2"));
            WriteRecord("build25480438-r11", "applied", true, null);
            var expectedR11Upgrade = new[] { tieSwitch.Id, walkerHud.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR11Upgrade),
                "an r11 (v2.1.4) installation upgrades enabled Empire TIE Switch 0.3.0 -> 0.4.0 and offers Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r12 (v2.1.5) must upgrade all 6 enabled r12->r17 optionals and offer Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.2.2"), ["code"], "0.2.2"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, true, MakeOldDir(yoda, "0.2.1"), ["code"], "0.2.1"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.2.3"), ["code"], "0.2.3"));
            fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, true, MakeOldDir(tieSwitch, "0.3.1"), ["code"], "0.3.1"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, true, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.2"), ["code"], "1.5.2-clonedivers.2"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.3.5"), ["code"], "0.3.5"));
            fake.Mods.Add(new(cleanExit.Id, cleanExit.Name, false, MakeOldDir(cleanExit, "0.2.1"), ["code"], "0.2.1"));
            WriteRecord("build25480438-r12", "applied", true, null);
            var expectedR12Upgrade = new[] { leafWriter.Id, yoda.Id, atst.Id, tieSwitch.Id, walkerHud.Id, dedicatedMelee.Id, chaos.Id, doubled.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR12Upgrade),
                "an r12 (v2.1.5) installation upgrades all 6 enabled code mods and offers Walker HUD + Doubled Stratagems while keeping disabled/removed optionals opted out");

            // Upgrading from r15 (v2.2.2) must upgrade enabled r15->r17 SDK-20 optionals and offer new Walker HUD while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.2.3"), ["code"], "0.2.3"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, "0.2.5"), ["code"], "0.2.5"));
            fake.Mods.Add(new(cameraPullback.Id, cameraPullback.Name, true, MakeOldDir(cameraPullback, "0.1.4"), ["code"], "0.1.4"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, true, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.3"), ["code"], "1.5.2-clonedivers.3"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.1"), ["gameplay", "code"], "0.5.1"));
            fake.Mods.Add(new(cleanExit.Id, cleanExit.Name, true, MakeOldDir(cleanExit, cleanExit.Version), ["code"], cleanExit.Version));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.2.2"), ["code"], "0.2.2"));
            WriteRecord("build25480438-r15", "applied", true, HellForgePreset.Optional.Where(id => id != walkerHud.Id).ToArray());
            var expectedR15Upgrade = new[] { leafWriter.Id, atst.Id, cameraPullback.Id, walkerHud.Id, dedicatedMelee.Id, chaos.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR15Upgrade),
                "an r15 (v2.2.2) installation upgrades all 5 enabled SDK-20 optionals and offers Walker HUD while keeping unchanged Clean Exit 0.2.1 and disabled/removed optionals untouched");

            // Same-catalog build25480438-r17 installations must upgrade retired intra-r17 enabled defaults (Chaos 0.5.2, Dedicated Melee .5, Leaf Writer 0.2.4, Star Wars Localization 0.2.1) across rollback + retry while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(cleanExit.Id, cleanExit.Name, true, MakeOldDir(cleanExit, cleanExit.Version), ["code"], cleanExit.Version));
            fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, "0.2.4"), ["code"], "0.2.4"));
            fake.Mods.Add(new(yoda.Id, yoda.Name, false, MakeOldDir(yoda, "0.2.2"), ["code"], "0.2.2"));
            fake.Mods.Add(new(atst.Id, atst.Name, true, MakeOldDir(atst, atst.Version), ["code"], atst.Version));
            fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, true, MakeOldDir(tieSwitch, tieSwitch.Version), ["code"], tieSwitch.Version));
            fake.Mods.Add(new(cameraPullback.Id, cameraPullback.Name, true, MakeOldDir(cameraPullback, cameraPullback.Version), ["code"], cameraPullback.Version));
            fake.Mods.Add(new(swLoc.Id, swLoc.Name, true, MakeOldDir(swLoc, "0.2.1"), ["code"], "0.2.1"));
            fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, true, MakeOldDir(dedicatedMelee, "1.5.2-clonedivers.5"), ["code"], "1.5.2-clonedivers.5"));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.2"), ["gameplay", "code"], "0.5.2"));
            WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
            var expectedSameR17Upgrade = new[] { leafWriter.Id, swLoc.Id, dedicatedMelee.Id, chaos.Id }.ToHashSet(StringComparer.Ordinal);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedSameR17Upgrade),
                "an applied build25480438-r17 installation upgrades enabled retired intra-r17 optionals (Chaos 0.5.2, Dedicated Melee .5, Leaf Writer 0.2.4, Star Wars Localization 0.2.1) while keeping disabled Yoda and removed Walker HUD opted out");
            fake.FailPackOnce = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "failed intra-r17 optional upgrade must roll back"); }
            catch (IOException error) { check(error.Message.Contains("previous mod selection was restored"), "failed intra-r17 optional upgrade rolls back cleanly"); }
            check(fake.Mods.Single(m => m.Id == chaos.Id) is { Enabled: true, Version: "0.5.2" } &&
                fake.Mods.Single(m => m.Id == dedicatedMelee.Id) is { Enabled: true, Version: "1.5.2-clonedivers.5" } &&
                fake.Mods.Single(m => m.Id == leafWriter.Id) is { Enabled: true, Version: "0.2.4" } &&
                fake.Mods.Single(m => m.Id == swLoc.Id) is { Enabled: true, Version: "0.2.1" } &&
                fake.Mods.Single(m => m.Id == yoda.Id) is { Enabled: false, Version: "0.2.2" } &&
                fake.Mods.All(m => m.Id != walkerHud.Id) &&
                (await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(expectedSameR17Upgrade),
                "intra-r17 upgrade rollback restores retired intra-r17 versions and still offers all four upgrades on retry while keeping disabled/removed optionals opted out");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(fake.Mods.Single(m => m.Id == chaos.Id) is { Enabled: true, Version: "0.5.107" } &&
                fake.Mods.Single(m => m.Id == dedicatedMelee.Id) is { Enabled: true, Version: "1.5.2-clonedivers.18" } &&
                fake.Mods.Single(m => m.Id == leafWriter.Id) is { Enabled: true, Version: "0.2.13" } &&
                fake.Mods.Single(m => m.Id == swLoc.Id) is { Enabled: true, Version: "0.2.26" } &&
                fake.Mods.Single(m => m.Id == yoda.Id) is { Enabled: false, Version: "0.2.2" } &&
                fake.Mods.All(m => m.Id != walkerHud.Id) &&
                fake.Calls.Count(c => c[0] == "mod-add") == expectedSameR17Upgrade.Count &&
                (await restarted.MissingGameplayAsync()).Count == 0,
                $"intra-r17 upgrade retry installs {chaos.Version}/{dedicatedMelee.Version}/{leafWriter.Version}/{swLoc.Version} while preserving disabled Yoda and removed Walker HUD");

            // Legacy r17 applied defaults include Walker HUD (but not Doubled Stratagems): removing HUD remains an opt-out under r24 while Doubled Stratagems is offered once.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.22"), ["gameplay", "code"], "0.5.22"));
            fake.Mods.Add(new(cameraPullback.Id, cameraPullback.Name, true, MakeOldDir(cameraPullback, "0.1.6"), ["code"], "0.1.6"));
            fake.Mods.Add(new(walkerHud.Id, walkerHud.Name, false, MakeOldDir(walkerHud, "0.1.0"), ["code"], "0.1.0"));
            WriteRecord("build25480438-r17", "applied", true);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                    .SetEquals(new[] { chaos.Id, cameraPullback.Id, doubled.Id }),
                "r17->r24 offers enabled Chaos/camera upgrades and Doubled Stratagems while preserving disabled HUD and all previously removed optional defaults");

            // Upgrading from r18 (v2.3.2) auto-upgrades enabled Chaos 0.5.42 and Empire TIE Switch 0.4.0 and offers Doubled Stratagems while keeping disabled/removed optionals opted out.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.42"), ["gameplay", "code"], "0.5.42"));
            fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, true, MakeOldDir(tieSwitch, "0.4.0"), ["code"], "0.4.0"));
            fake.Mods.Add(new(walkerHud.Id, walkerHud.Name, false, MakeOldDir(walkerHud, "0.1.2"), ["code"], "0.1.2"));
            WriteRecord("build25480438-r18", "applied", true);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                    .SetEquals(new[] { chaos.Id, tieSwitch.Id, doubled.Id }),
                "r18->r24 upgrades enabled Chaos 0.5.42 and TIE Switch 0.4.0 and offers Doubled Stratagems while preserving disabled HUD and all previously removed optional defaults");
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.49"), ["gameplay", "code"], "0.5.49"));
            fake.Mods.Add(new(walkerHud.Id, walkerHud.Name, false, MakeOldDir(walkerHud, "0.1.2"), ["code"], "0.1.2"));
            WriteRecord("build25480438-r20", "applied", true);
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                    .SetEquals(new[] { chaos.Id, doubled.Id }),
                "r20->r24 upgrades enabled Chaos 0.5.49 and offers Doubled Stratagems while preserving disabled HUD and all previously removed optional defaults");

            foreach (var revision in new[] { "build25480438-r19", "build25480438-r20", "build25480438-r21" })
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                fake.Mods.Add(new(chaos.Id, chaos.Name, enabled, MakeOldDir(chaos, "0.5.51"), ["gameplay", "code"], "0.5.51"));
                fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, enabled, MakeOldDir(tieSwitch, "0.4.2"), ["code"], "0.4.2"));
                WriteRecord(revision, "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(enabled ? new[] { chaos.Id, tieSwitch.Id, doubled.Id } : new[] { doubled.Id }),
                    $"{revision} upgrades enabled Chaos 0.5.51/TIE 0.4.2, offers Doubled Stratagems, and preserves disabled or removed defaults (enabled={enabled})");
            }

            // Only the previous integrated r23 packages are recognized. Preserve private versions and opt-outs.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (walkerHud, "0.1.6"), (cameraPullback, "0.1.9"), (swLoc, "0.2.6"),
                    (dedicatedMelee, "1.5.2-clonedivers.8"), (chaos, "0.5.59") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"same-catalog r23 updates the five recognized packages only while enabled (enabled={enabled})");
                fake.Mods.RemoveAll(m => m.Id == chaos.Id);
                fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.60"), ["gameplay", "code"], "0.5.60"));
                check((await restarted.MissingGameplayAsync()).All(a => a.Id != chaos.Id),
                    "same-catalog repair leaves the private Chaos 0.5.60 version untouched");
            }

            // Upgrade only the previous integrated pair. Never adopt a scratch build as a default.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (swLoc, "0.2.7"), (chaos, "0.5.61") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"r23 recognizes the integrated localization and Chaos updates only when enabled (enabled={enabled})");
                fake.Mods.RemoveAll(m => m.Id == chaos.Id);
                fake.Mods.Add(new(chaos.Id, chaos.Name, true, MakeOldDir(chaos, "0.5.62"), ["gameplay", "code"], "0.5.62"));
                check((await restarted.MissingGameplayAsync()).All(a => a.Id != chaos.Id),
                    "same-catalog repair does not replace the private Chaos 0.5.62 build");
            }

            // Versions can coincide across unrelated mods. Only replace a previous default of that ID.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (swLoc, "0.2.8"), (dedicatedMelee, "1.5.2-clonedivers.9"), (chaos, "0.5.64"),
                    (atst, "0.2.8"), (walkerHud, "0.1.8") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"r23 recognizes enabled prior caption, picker, air and walker builds while preserving opt-outs (enabled={enabled})");
            }

            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                fake.Mods.Add(new(chaos.Id, chaos.Name, enabled, MakeOldDir(chaos, "0.5.65"), ["code"], "0.5.65"));
                const string oldSlot = "1.5.2-clonedivers.10";
                fake.Mods.Add(new(dedicatedMelee.Id, dedicatedMelee.Name, enabled, MakeOldDir(dedicatedMelee, oldSlot), ["code"], oldSlot));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                var previousIds = (await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal);
                check(previousIds.Contains(chaos.Id) == enabled && previousIds.Contains(dedicatedMelee.Id) == enabled,
                    $"r23 updates the .65 field diagnostic and .10 melee slot only while enabled (enabled={enabled})");
            }

            // These four integrated r23 defaults share version numbers with unrelated packages.
            // Resolve by mod ID as well as version, including opt-outs on an already applied catalog.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (leafWriter, "0.2.5"), (yoda, "0.2.4"), (walkerHud, "0.1.7"), (chaos, "0.5.63") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"r23 upgrades the four identified prior defaults only when enabled (enabled={enabled})");
            }
            foreach (var version in new[] { "0.2.6", "0.2.7", "0.2.8", "0.2.9" })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                fake.Mods.Add(new(leafWriter.Id, leafWriter.Name, true, MakeOldDir(leafWriter, version), ["code"], version));
                WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, HellForgePreset.Optional);
                check((await restarted.MissingGameplayAsync()).All(a => a.Id != leafWriter.Id),
                    $"same-catalog repair leaves private Leaf Writer {version} untouched");
            }

            // Keep the r22 optional set intact across r24 while offering Doubled Stratagems once, including previously removed defaults.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (cleanExit, "0.3.0"), (tieSwitch, "0.4.3"), (walkerHud, "0.1.5"),
                    (dedicatedMelee, "1.5.2-clonedivers.7"), (chaos, "0.5.53"), (yoda, "0.2.3"), (cameraPullback, "0.1.8"),
                    (HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == HellForgePreset.StarWarsLocalization), "0.2.3") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord("build25480438-r22", "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id).Append(doubled.Id)),
                    $"r22 to r31 repairs only enabled old defaults, offers Doubled Stratagems, and preserves removals (enabled={enabled})");
            }

            // r23 to r31 upgrades enabled 0.2.8 Yoda and 0.2.17 Star Wars Localization and offers Doubled Stratagems 0.2.1 while preserving opt-outs.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (yoda, "0.2.8"), (swLoc, "0.2.17") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord("build25480438-r23", "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id).Append(doubled.Id)),
                    $"r23 to r31 upgrades only enabled 0.2.8/0.2.17 defaults, offers Doubled Stratagems, and preserves opt-outs and removals (enabled={enabled})");
            }

            // r24 to r31 upgrades enabled r24 optional defaults (including Doubled Stratagems 0.1.3 -> 0.2.1) while preserving disabled/removed Doubled Stratagems opt-outs.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (yoda, "0.3.1"), (tieSwitch, "0.4.5"), (swLoc, "0.2.19"), (chaos, "0.5.92"), (doubled, "0.1.3") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord("build25480438-r24", "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"r24 to r31 upgrades only enabled r24 optional defaults and does not re-offer disabled/removed Doubled Stratagems (enabled={enabled})");
            }

            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (cleanExit, "0.3.2"), (leafWriter, "0.2.12"), (yoda, "0.3.2"),
                    (atst, "0.2.11"), (tieSwitch, "0.4.6"), (cameraPullback, "0.1.11"), (walkerHud, "0.1.11"),
                    (swLoc, "0.2.20"), (dedicatedMelee, "1.5.2-clonedivers.15"), (chaos, "0.5.93"), (doubled, "0.1.4") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord("build25480438-r25", "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"r25 to r31 upgrades only enabled defaults across all eleven optional mods (enabled={enabled})");
            }

            foreach (var receiptId in new[] { "build25480438-r26", "build25480438-r27", "build25480438-r28", "build25480438-r29", "build25480438-r30", HellForgeGameplayCatalog.Pinned.Id })
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = receiptId == "build25480438-r26"
                    ? new[] { (cleanExit, "0.3.3"), (swLoc, "0.2.22"), (chaos, "0.5.99"), (doubled, "0.1.5") }
                    : receiptId == "build25480438-r27"
                        ? new[] { (cleanExit, "0.3.4"), (atst, "0.2.12"), (cameraPullback, "0.1.12"), (swLoc, "0.2.23"), (dedicatedMelee, "1.5.2-clonedivers.17"), (chaos, "0.5.100"), (doubled, "0.2.0") }
                        : receiptId == "build25480438-r29"
                            ? new[] { (cameraPullback, "0.1.14"), (swLoc, "0.2.25") }
                            : receiptId == "build25480438-r30"
                                ? new[] { (cleanExit, "0.3.7"), (cameraPullback, "0.1.15"), (chaos, "0.5.104") }
                                : new[] { (cleanExit, "0.3.5"), (atst, "0.2.13"), (cameraPullback, "0.1.13"), (swLoc, "0.2.24"), (chaos, "0.5.101") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                WriteRecord(receiptId, "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id)),
                    $"{receiptId} only upgrades enabled prior defaults, preserving disabled and removed mods (enabled={enabled})");
            }

            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            foreach (var (mod, version) in new[] { (swLoc, "0.2.21"), (chaos, "0.5.98"), (doubled, "0.1.6"), (dedicatedMelee, "1.5.2-clonedivers.16") })
                fake.Mods.Add(new(mod.Id, mod.Name, true, MakeOldDir(mod, version), ["code"], version));
            WriteRecord("build25480438-r28", "applied", true);
            check((await restarted.MissingGameplayAsync()).Count == 0,
                "r31 leaves private intermediate builds and removed defaults alone on upgrade");

            // A recorded r21 install may contain a mix of enabled, disabled, removed and custom versions.
            foreach (var enabled in new[] { true, false })
            {
                fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
                var previous = new[] { (cleanExit, "0.2.1"), (atst, "0.2.7"), (cameraPullback, "0.1.7"),
                    (walkerHud, "0.1.2"), (chaos, "0.5.52") };
                foreach (var (mod, version) in previous)
                    fake.Mods.Add(new(mod.Id, mod.Name, enabled, MakeOldDir(mod, version), ["code"], version));
                fake.Mods.Add(new(tieSwitch.Id, tieSwitch.Name, true, MakeOldDir(tieSwitch, "9.9.9"), ["code"], "9.9.9"));
                WriteRecord("build25480438-r21", "applied", true);
                check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal)
                        .SetEquals(previous.Where(_ => enabled).Select(pair => pair.Item1.Id).Append(doubled.Id)),
                    $"r21 to r31 upgrades only enabled defaults, offers Doubled Stratagems, and preserves alternate versions and opt-outs (enabled={enabled})");
            }

            // Upgrading from an earlier record with partial OptionalDefaults offers newly added optionals while preserving prior opt-outs and player-kept versions across rollback.
            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            fake.Mods.Add(new(yoda.Id, yoda.Name, true, MakeOldDir(yoda, "0.1.2"), ["code"], "0.1.2"));
            WriteRecord(HellForgeGameplayCatalog.Pinned.Id, "applied", true, [cleanExit.Id, yoda.Id, atst.Id, tieSwitch.Id, cameraPullback.Id, walkerHud.Id, swLoc.Id, dedicatedMelee.Id]);
            var partialNew = new[] { leafWriter.Id, chaos.Id, doubled.Id };
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(partialNew),
                "an applied r5 record with partial OptionalDefaults offers newly added optional defaults while keeping prior opt-outs and kept Yoda 0.1.2");
            fake.FailPackOnce = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "failed partial-OptionalDefaults r5 upgrade must roll back"); }
            catch (IOException error) { check(error.Message.Contains("previous mod selection was restored"), "failed partial-OptionalDefaults r5 upgrade rolls back cleanly"); }
            check(fake.Mods.Single(m => m.Id == yoda.Id) is { Enabled: true, Version: "0.1.2" } &&
                (await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(partialNew),
                "same-catalog r5 rollback with partial OptionalDefaults keeps already-offered enabled Yoda 0.1.2 skipped");
            fake.Calls.Clear(); await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(partialNew.All(id => fake.Mods.Single(m => m.Id == id).Enabled) &&
                fake.Mods.Single(m => m.Id == yoda.Id) is { Enabled: true, Version: "0.1.2" } &&
                fake.Mods.All(m => m.Id != cleanExit.Id && m.Id != atst.Id && m.Id != tieSwitch.Id) &&
                fake.Calls.Count(c => c[0] == "mod-add") == partialNew.Length,
                "partial-OptionalDefaults r5 retry installs and enables newly offered optionals while preserving kept Yoda 0.1.2 and removed prior optionals");

            fake.Mods.RemoveAll(m => HellForgePreset.Optional.Contains(m.Id));
            File.Delete(record); fake.FailPackOnce = true;
            try { await restarted.InstallGameplayAsync(restarted.GameplayCache); check(false, "failed clean no-intent r5 install must roll back"); }
            catch (IOException error) { check(error.Message.Contains("previous mod selection was restored"), "failed clean no-intent r5 install rolls back cleanly"); }
            check((await restarted.MissingGameplayAsync()).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(HellForgePreset.Optional),
                "clean no-intent r5 rollback leaves appliedDefaults empty so all six optional defaults remain offered on retry");

            foreach (var id in HellForgePreset.Optional)
            {
                fake.Mods.RemoveAll(m => m.Id == id);
                fake.Mods.Add(new(id, id, false, Path.Combine(root, "mods", id), ["code"], "player-version"));
            }
            File.Delete(record); fake.Calls.Clear();
            await restarted.InstallGameplayAsync(restarted.GameplayCache);
            check(HellForgePreset.Optional.All(id => !fake.Mods.Single(m => m.Id == id).Enabled) && fake.Calls.All(c => c[0] != "mod-add"),
                "first r5 setup also respects already disabled optional mods");
        }
        finally { foreach (var (pinned, index) in optionalSpecs) catalog.Artifacts[index] = pinned; }
    }

    static void SeedModFolderOnDisk(string folder, string id, string name, string version)
    {
        Directory.CreateDirectory(folder);
        if (id.StartsWith("pack.", StringComparison.Ordinal))
        {
            File.WriteAllText(Path.Combine(folder, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = id["pack.".Length..], Name = name }));
            File.WriteAllBytes(Path.Combine(folder, "0000000000000001.patch_0"), [1, 2, 3, 4]);
        }
        else
        {
            File.WriteAllText(Path.Combine(folder, "hellforge-mod.json"), JsonSerializer.Serialize(new { id, name, version }));
        }
    }

    static async Task Step4WizardTests(string area, Action<bool, string> check)
    {
        var wizRoot = Path.Combine(area, "step4-wizard", "Forge");
        Directory.CreateDirectory(Path.Combine(wizRoot, "app", "cli"));
        Directory.CreateDirectory(Path.Combine(wizRoot, "mods"));
        File.WriteAllText(Path.Combine(wizRoot, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        File.WriteAllText(Path.Combine(wizRoot, "HellForge.exe"), "fixture");
        File.WriteAllText(Path.Combine(wizRoot, "app", "cli", "HellForge.Cli.exe"), "fixture");
        File.WriteAllText(Path.Combine(wizRoot, "mods", "hellforge-mods.json"), """{"format":1,"share":false}""");

        var fake = new Commands(wizRoot) { Ready = true };
        foreach (var id in HellForgeGameplayCatalog.Pinned.Order)
        {
            var required = HellForgePreset.Required.FirstOrDefault(r => r.Id == id);
            var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.FirstOrDefault(a => a.Id == id);
            var folder = Path.Combine(wizRoot, "mods", id);
            var modName = required.Name ?? artifact?.Name ?? "Vanilla Plus";
            var modVersion = required.Version ?? artifact?.Version ?? "";
            SeedModFolderOnDisk(folder, id, modName, modVersion);
            var mod = new HellForgeMod(id, modName, true, folder, ["gameplay"], modVersion, Archive: null);
            if (id == HellForgePreset.GuardDogs)
                mod = mod with { Options = [new("Smarter Guard Dogs and Sentries", true), new("Guard Dogs", true), new("Sentries", true), new("Intelligence", true), new("Safety", true), new("Sentry Safety", false), new("SEAF Safety", false), new("Targeting Laser", false), new("Targeting Marker", false)] };
            fake.Mods.Add(mod);
        }
        var client = new HellForgeClient(wizRoot, fake) { RequireCliQuiescent = () => { } };
        var backup = Path.Combine(client.CacheRoot, "backups", "gameplay-step4");
        Directory.CreateDirectory(backup);
        Directory.CreateDirectory(Path.GetDirectoryName(client.PackIntentPath)!);
        var heldBackOptional = fake.Mods.Single(m => m.Id == HellForgePreset.DedicatedMeleeSlot);
        fake.Mods.Remove(heldBackOptional);
        void MarkGameplayApplied()
        {
            if (fake.Mods.All(m => m.Id != heldBackOptional.Id)) fake.Mods.Add(heldBackOptional);
            File.WriteAllText(client.PackIntentPath + ".gameplay.json", JsonSerializer.Serialize(new
            {
                Root = client.Root,
                Catalog = HellForgeGameplayCatalog.Pinned.Id,
                Backup = backup,
                SnapshotSha256 = new string('a', 64),
                State = "applied",
                OptionalDefaultsApplied = true,
                OptionalDefaults = HellForgePreset.Optional
            }));
        }

        var bytes0 = Encoding.UTF8.GetBytes("step4-verified-blob-0");
        var bytes1 = Encoding.UTF8.GetBytes("step4-verified-blob-1");
        var sha0 = Convert.ToHexString(SHA256.HashData(bytes0)).ToLowerInvariant();
        var sha1 = Convert.ToHexString(SHA256.HashData(bytes1)).ToLowerInvariant();
        var fixtureSelection = new HellForgePack.Selection("clonedivers", "reduced512", "2026.11.19-r20-fixture", HellForgePack.SupportedBuild,
            new string('c', 64), new() { ["commandos"] = false, ["droids"] = true, ["covenant"] = false },
            [
                new PackFile { Name = "9ba626afa44a3aa3.patch_0", Size = bytes0.Length, Sha256 = sha0, Url = "https://example.invalid/0" },
                new PackFile { Name = "9ba626afa44a3aa3.patch_1", Size = bytes1.Length, Sha256 = sha1, Url = "https://example.invalid/1" }
            ]);

        var prevCreate = HellForgeForm.CreateCommands;
        var prevSync = SynchronizationContext.Current;
        HellForgeForm.CreateCommands = _ => fake;
        try
        {
            const System.Reflection.BindingFlags fields = System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic;
            var prefs = new HellForgePreferences { InstallRoot = wizRoot, Mode = "clonedivers", DeltaSquad = false, Texture = "reduced512" };
            int stageCalls = 0;
            int exportCalls = 0;
            bool pauseFirstExport = true;
            bool sawPauseEnabledDuringGameplayStage = false;
            bool sawPauseEnabledDuringDownload = false;
            Progress<string>? pausedReport = null;
            bool sawWorkingDisabledDuringImport = false;
            HellForgePack.Plan? observedSecondPlan = null;
            HellForgeSetupForm? wiz = null;

            fake.FailAppearanceImportOnce = true;
            fake.OnAppearanceAdd = () =>
            {
                var cancelBtn = (Button)typeof(HellForgeSetupForm).GetField("cancel", fields)!.GetValue(wiz!)!;
                sawWorkingDisabledDuringImport = !cancelBtn.Enabled && cancelBtn.Text == "Working…" && cancelBtn.AccessibleName == "Working…";
            };

            wiz = new HellForgeSetupForm(wizRoot, preview: false, preferences: prefs)
            {
                SelectionOverride = () => fixtureSelection,
                StageGameplayOverride = (_, missing, report, ct, _) =>
                {
                    stageCalls++;
                    var cancelBtn = (Button)typeof(HellForgeSetupForm).GetField("cancel", fields)!.GetValue(wiz!)!;
                    sawPauseEnabledDuringGameplayStage = missing.Count == 1 && cancelBtn.Enabled && cancelBtn.Text == "Pause download" && cancelBtn.AccessibleName == "Pause download";
                    if (stageCalls == 1)
                    {
                        pausedReport = (Progress<string>)report!;
                        if (cancelBtn.Enabled)
                            typeof(Control).GetMethod("OnClick", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.Invoke(cancelBtn, [EventArgs.Empty]);
                        ct.ThrowIfCancellationRequested();
                    }
                    if (stageCalls == 2) throw new IOException("Simulated gameplay mirror error");
                    MarkGameplayApplied();
                    return Task.CompletedTask;
                },
                ExportPackOverride = async (plan, _, _, ct, _) =>
                {
                    exportCalls++;
                    var cancelBtn = (Button)typeof(HellForgeSetupForm).GetField("cancel", fields)!.GetValue(wiz!)!;
                    sawPauseEnabledDuringDownload = cancelBtn.Enabled && cancelBtn.Text == "Pause download" && cancelBtn.AccessibleName == "Pause download";
                    Directory.CreateDirectory(plan.Output);
                    foreach (var (sha, src) in plan.Local)
                    {
                        var targetName = plan.Selection.Files.Single(f => f.Sha256 == sha).Name;
                        File.Copy(src, Path.Combine(plan.Output, targetName), overwrite: true);
                    }
                    if (pauseFirstExport)
                    {
                        pauseFirstExport = false;
                        // Write first missing file cleanly, then invoke cancel's Click handler (PerformClick is a no-op on hidden unshown forms) so plan.Output stays on disk as a partial export.
                        await File.WriteAllBytesAsync(Path.Combine(plan.Output, "9ba626afa44a3aa3.patch_0"), bytes0, ct);
                        if (cancelBtn.Enabled)
                            typeof(Control).GetMethod("OnClick", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)!.Invoke(cancelBtn, [EventArgs.Empty]);
                        ct.ThrowIfCancellationRequested();
                    }
                    observedSecondPlan = plan;
                    await File.WriteAllBytesAsync(Path.Combine(plan.Output, "9ba626afa44a3aa3.patch_1"), bytes1, ct);
                    await File.WriteAllTextAsync(Path.Combine(plan.Output, "manifest.json"),
                        JsonSerializer.Serialize(new { ManifestVersion = 2, Name = "Clonedivers", Guid = "e9f12495-c8e7-49f8-89d3-53538a9e9939", Options = Array.Empty<object>() }), ct);
                    await File.WriteAllTextAsync(Path.Combine(plan.Output, HellForgePack.ReceiptName),
                        JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = plan.Selection }, HellForgePack.Json), ct);
                }
            };
            SynchronizationContext.SetSynchronizationContext(null); // no message pump in this isolated fixture
            using (wiz)
            {
                var step = typeof(HellForgeSetupForm).GetField("step", fields)!;
                var nextBtn = (Button)typeof(HellForgeSetupForm).GetField("next", fields)!.GetValue(wiz)!;
                var cancelBtn = (Button)typeof(HellForgeSetupForm).GetField("cancel", fields)!.GetValue(wiz)!;
                var detailLbl = (Label)typeof(HellForgeSetupForm).GetField("detail", fields)!.GetValue(wiz)!;

                step.SetValue(wiz, Enum.ToObject(step.FieldType, 2));
                fake.StatusOverride = Task.FromCanceled<JsonElement>(new CancellationToken(true));
                await wiz.ContinueAsync();
                check(detailLbl.Text.Contains("Download paused") && nextBtn.Text == "RETRY GAME SETUP",
                    "Step 2 cancellation offers game setup retry");
                var gameStatus = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                fake.StatusOverride = gameStatus.Task;
                var gameRetry = wiz.ContinueAsync();
                check(!gameRetry.IsCompleted && !nextBtn.Enabled && detailLbl.Text == "Checking HellForge and the game copy…",
                    "Step 2 replaces the pause notice while the first retry status is still pending");
                gameStatus.SetCanceled();
                await gameRetry;
                fake.StatusOverride = null;

                step.SetValue(wiz, Enum.ToObject(step.FieldType, 4));
                await wiz.PollAsync();
                await wiz.PollAsync();
                check(stageCalls == 1 && sawPauseEnabledDuringGameplayStage &&
                    detailLbl.Text.Contains("Download paused. Click INSTALL PACK & FINISH", StringComparison.Ordinal) &&
                    nextBtn.Text == "INSTALL PACK & FINISH" && cancelBtn.Enabled && cancelBtn.Text == "Close",
                    "Step 4 gameplay-stage pause sets INSTALL PACK & FINISH pause notice and halts PollAsync auto-restart");

                var readyStatus = await fake.RunAsync(["status"]);
                var packStatus = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                fake.StatusOverride = packStatus.Task;
                var packRetry = wiz.ContinueAsync();
                check(!packRetry.IsCompleted && !nextBtn.Enabled && detailLbl.Text == "Checking HellForge and your selected loadout…",
                    "Step 4 replaces the pause notice while the first retry status is still pending");
                fake.StatusOverride = null;
                packStatus.SetResult(readyStatus);
                await packRetry;
                await wiz.PollAsync();
                check(stageCalls == 2 && detailLbl.Text == "Simulated gameplay mirror error" && nextBtn.Text == "INSTALL PACK & FINISH",
                    "Step 4 gameplay-stage failure preserves error notice and halts PollAsync auto-restart");
                var delivered = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                pausedReport!.ProgressChanged += (_, _) => delivered.TrySetResult();
                ((IProgress<string>)pausedReport).Report("Late status from the paused download");
                await delivered.Task.WaitAsync(TimeSpan.FromSeconds(5));
                check(detailLbl.Text == "Simulated gameplay mirror error",
                    "a queued progress callback from the paused attempt cannot hide the retry result");

                await wiz.ContinueAsync();
                var firstPlan = (HellForgePack.Plan)typeof(HellForgeSetupForm).GetField("pendingPackPlan", fields)!.GetValue(wiz)!;
                check(stageCalls == 3 && exportCalls == 0 && firstPlan.Missing.Count == 2 && nextBtn.Text.StartsWith("DOWNLOAD PACK", StringComparison.Ordinal) &&
                    cancelBtn.Enabled && cancelBtn.Text == "Close" && cancelBtn.AccessibleName == "Close",
                    "Step 4 primary button after gameplay-stage pause/failure plans missing appearance files and stops at DOWNLOAD PACK without starting unapproved downloads");

                await wiz.ContinueAsync();
                check(exportCalls == 1 && sawPauseEnabledDuringDownload && Directory.Exists(firstPlan.Output) &&
                    detailLbl.Text.Contains("Pack download paused", StringComparison.Ordinal) &&
                    nextBtn.Text.StartsWith("DOWNLOAD PACK", StringComparison.Ordinal) &&
                    cancelBtn.Enabled && cancelBtn.Text == "Close",
                    "Step 4 enables Pause download with matching AccessibleName during export and preserves pause notice + partial export folder");

                Directory.SetLastWriteTimeUtc(firstPlan.Output, DateTime.UtcNow.AddDays(-1));
                await ForgeDiskManager.AutoCleanStaleAsync(wizRoot);
                check(File.Exists(Path.Combine(firstPlan.Output, "9ba626afa44a3aa3.patch_0")),
                    "Step 4 verified bytes survive startup cleanup after an overnight pause");

                // Second attempt: replans into a fresh output folder reusing verified patch_0, finishes export, then hits simulated InstallPackAsync failure.
                var pollStatus = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
                fake.StatusOverride = pollStatus.Task;
                var poll = wiz.PollAsync();
                var exportRetry = wiz.ContinueAsync();
                check(!poll.IsCompleted && !exportRetry.IsCompleted && !nextBtn.Enabled && detailLbl.Text == "Checking setup status…",
                    "Step 4 clears the export pause notice even while draining an earlier poll");
                fake.StatusOverride = null;
                pollStatus.SetResult(readyStatus);
                await Task.WhenAll(poll, exportRetry);
                check(exportCalls == 2 && observedSecondPlan != null && observedSecondPlan.Output != firstPlan.Output &&
                    observedSecondPlan.Local.Count == 1 && observedSecondPlan.Missing.Count == 1 &&
                    sawWorkingDisabledDuringImport && detailLbl.Text.Contains("appearance change did not finish", StringComparison.Ordinal),
                    "Step 4 retry after pause replans into a fresh output folder reusing partial verified bytes and disables cancel (Working…) during import");

                // Third attempt: FindPreparedAsync reuses the completed export from attempt 2 without calling ExportPackOverride again!
                await wiz.ContinueAsync();
                check(exportCalls == 2 && nextBtn.Text == "FINISH & RETURN TO LAUNCHER" &&
                    fake.Mods.Any(m => m.Id == HellForgePack.PackId("clonedivers") && m.Enabled),
                    $"Step 4 retry after post-export import failure reuses the verified export via FindPreparedAsync and finishes setup (exportCalls={exportCalls}, next='{nextBtn.Text}', detail='{detailLbl.Text}')");
            }
        }
        finally { HellForgeForm.CreateCommands = prevCreate; SynchronizationContext.SetSynchronizationContext(prevSync); }
    }

    sealed class Reports(Action<ForgeSetupProgress> report) : IProgress<ForgeSetupProgress> { public void Report(ForgeSetupProgress value) => report(value); }
    sealed class Commands(string root) : IHellForgeCommands
    {
        public bool Ready, Running, Sandbox = true, Runner = true;
        public string Engine = HellForgeRelease.Engine;
        public string Template = "starter";
        public bool FailPackOnce, LoseFirstModPack, FailAppearanceImportOnce;
        public string? DriftedContentId;
        public Action? OnAppearanceAdd;
        public Task<JsonElement>? StatusOverride;
        public List<HellForgeMod> Mods = [];
        public List<string[]> Calls = [];
        static (string Id, string Version) ReadModOrPackTarget(string path)
        {
            if (path.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
            {
                using var zip = ZipFile.OpenRead(path);
                if (zip.GetEntry("hellforge-mod.json") is { } entry)
                {
                    using var stream = entry.Open();
                    using var doc = JsonDocument.Parse(stream);
                    return (doc.RootElement.GetProperty("id").GetString()!, doc.RootElement.TryGetProperty("version", out var v) ? v.GetString() ?? "" : "");
                }
                if (zip.GetEntry("manifest.json") is { } packEntry)
                {
                    using var stream = packEntry.Open();
                    using var doc = JsonDocument.Parse(stream);
                    return ("pack." + doc.RootElement.GetProperty("Guid").GetString()!, "");
                }
                throw new InvalidDataException("Fixture archive holds neither hellforge-mod.json nor manifest.json.");
            }
            var manifest = Path.Combine(path, "hellforge-mod.json");
            if (!File.Exists(manifest)) throw new FileNotFoundException($"HellForge: Could not find file '{manifest}'.");
            using var folderDoc = JsonDocument.Parse(File.ReadAllText(manifest));
            return (folderDoc.RootElement.GetProperty("id").GetString()!, folderDoc.RootElement.TryGetProperty("version", out var fv) ? fv.GetString() ?? "" : "");
        }
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested(); Calls.Add(args.ToArray()); object result = new { ok = true };
            switch (args[0])
            {
                case "status" when StatusOverride != null: return StatusOverride;
                case "profiles":
                    result = new { profiles = Directory.Exists(Path.Combine(root, "profiles", "default"))
                        ? new[] { new { name = "default", template = Template } } : [] };
                    break;
                case "status": result = new { install = root, hellforge = HellForgeRelease.Version, engine = Engine, modSdk = HellForgeRelease.Sdk, gameBuild = HellForgePack.SupportedBuild, networkBlock = "firewall",
                    ready = new { gameCopy = Ready, sessionRunner = Runner }, session = new { running = Running }, settings = new { multiplayer = true, localPlayFab = true, sandbox = Sandbox } }; break;
                case "mods": result = new { mods = Mods.Select(m => new { id = m.Id, name = m.Name, enabled = m.Enabled, folder = m.Folder, archive = m.Archive, tags = m.Tags, version = m.Version, options = m.Options?.Select(o => new { name = o.Name, on = o.On }) }), problems = Array.Empty<string>() }; break;
                case "mod-hash":
                {
                    var hashed = ReadModOrPackTarget(args[2]);
                    var pinned = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == hashed.Id);
                    result = new { hash = hashed.Id == DriftedContentId ? new string('0', 64) : hashed.Version == pinned.Version
                        ? pinned.ContentHash
                        : Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(hashed.Id + ":" + hashed.Version))).ToLowerInvariant() };
                    break;
                }
                case "mod-add":
                    if (Path.GetFileName(args[2]).Equals("manifest.json", StringComparison.OrdinalIgnoreCase))
                    {
                        OnAppearanceAdd?.Invoke();
                        if (FailAppearanceImportOnce) { FailAppearanceImportOnce = false; throw new IOException("fixture pack import failure"); }
                        var packSrc = Path.GetDirectoryName(args[2])!;
                        using var packDoc = JsonDocument.Parse(File.ReadAllText(args[2]));
                        var packId = "pack." + packDoc.RootElement.GetProperty("Guid").GetString();
                        var packFolder = Path.Combine(root, "mods", "selected");
                        Directory.CreateDirectory(packFolder);
                        foreach (var oldFile in Directory.GetFiles(packFolder)) PackArtifactEngine.DeleteFileClearingReadOnly(oldFile);
                        foreach (var p in Directory.EnumerateFiles(packSrc)) File.Copy(p, Path.Combine(packFolder, Path.GetFileName(p)), true);
                        Mods.RemoveAll(m => m.Id == packId);
                        Mods.Add(new(packId, "Selected pack", true, packFolder, ["pack"], Archive: null));
                        result = new { id = packId, installed = packFolder };
                        break;
                    }
                    var added = ReadModOrPackTarget(args[2]);
                    var optional = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == added.Id);
                    var modFolder = Path.Combine(root, "mods", optional.Id);
                    if (Directory.Exists(modFolder)) Directory.Delete(modFolder, true);
                    Directory.CreateDirectory(modFolder);
                    if (optional.Id.StartsWith("pack.", StringComparison.Ordinal))
                    {
                        ZipFile.ExtractToDirectory(args[2], modFolder);
                        Mods.RemoveAll(m => m.Id == optional.Id);
                        Mods.Add(new(optional.Id, optional.Name, false, modFolder, ["pack"], "", Archive: null));
                    }
                    else
                    {
                        File.WriteAllText(Path.Combine(modFolder, "hellforge-mod.json"),
                            JsonSerializer.Serialize(new { id = optional.Id, name = optional.Name, version = added.Version, gameplay = optional.Id is HellForgePreset.ChaosInvasions or HellForgePreset.DoubledStratagems, coop = "per-player" }));
                        Mods.RemoveAll(m => m.Id == optional.Id);
                        Mods.Add(new(optional.Id, optional.Name, false, modFolder, ["code"], added.Version, Archive: null));
                    }
                    break;
                case "mod-remove": Mods.RemoveAll(m => m.Id == args[2]); break;
                case "settings": break;
                case "play": result = new { @event = "started" }; break;
                case "mod-switch": { var index = Mods.FindIndex(m => m.Id == args[2]); Mods[index] = Mods[index] with { Enabled = args[4] == "yes" }; break; }
                case "mod-order": { var order = args[2].Split(','); Mods = order.Select(id => Mods.Single(m => m.Id == id)).ToList(); break; }
                case "mod-pack":
                    if (LoseFirstModPack) { LoseFirstModPack = false; throw new HellForgeCommandOutcomeUnknownException("Fixture lost the r4->r5 configuration acknowledgement."); }
                    if (FailPackOnce) { FailPackOnce = false; throw new IOException("fixture configuration failure"); }
                    if (args[3] == "--all") break;
                    var dog = Mods.FindIndex(m => m.Id == args[2]);
                    Mods[dog] = Mods[dog] with { Options = Mods[dog].Options!.Select(o => o.Name == args[4] ? o with { On = args[6] == "yes" } : o).ToArray() }; break;
                default: throw new InvalidOperationException("Unexpected turnkey fixture command " + args[0]);
            }
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
    }
}

using System.Diagnostics;
using Clonedivers;

namespace Clonedivers.Tests;

internal static class AccountSyncTests
{
    internal static async Task Run(string area, Action<bool, string> check)
    {
        var group = new AccountSyncRequests();
        var waiting = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        int started = 0;
        Task Start(CancellationToken ct) { Interlocked.Increment(ref started); return waiting.Task.WaitAsync(ct); }
        var owner = group.RunAsync("install-a/user-a", Start, default);
        var joined = group.RunAsync("install-a/user-a", Start, default);
        using var quit = new CancellationTokenSource();
        var leaving = group.RunAsync("install-a/user-a", Start, quit.Token);
        quit.Cancel();
        try { await leaving; } catch (OperationCanceledException) { }
        check(started == 1 && !owner.IsCompleted && !joined.IsCompleted && leaving.IsCanceled,
            "a second click shares one sync and cancelling a waiter preserves the owner's request");
        var other = group.RunAsync("install-a/user-b", Start, default);
        var otherRoot = group.RunAsync("install-b/user-a", Start, default);
        waiting.SetResult();
        await Task.WhenAll(owner, joined, other, otherRoot);
        check(started == 3, "different accounts and installations never share sync results");
        try { await group.RunAsync("install-a/user-a", _ => throw new IOException("retry"), default); }
        catch (IOException) { }
        await group.RunAsync("install-a/user-a", Start, default);
        check(started == 4, "a failed sync and a completed sync are never reused by a retry");
        var start = HellForgeAccountSync.CaptureStartInfo("C:/Forge folder/capture.exe", "C:/Stage folder", "C:/Logs folder", "C:/Snapshots/seal.key", 123, "S-1-5-21-1");
        check(start.UseShellExecute && start.Verb == "runas" && start.WindowStyle == ProcessWindowStyle.Hidden &&
            start.ArgumentList.Contains("--close-game"),
            "direct sync uses the official elevated capture and requests normal-game cleanup");
        check(start.ArgumentList[start.ArgumentList.IndexOf("--output") + 1] == Path.Combine("C:/Stage folder", "real-inventory.json") &&
            start.ArgumentList[start.ArgumentList.IndexOf("--grant-sid") + 1] == "S-1-5-21-1",
            "capture arguments preserve paths with spaces and grant the initiating user access");
        check(start.ArgumentList[start.ArgumentList.IndexOf("--timeout-min") + 1] == "5",
            "Steam launch waits have an official bounded capture timeout");
        var cleanup = HellForgeAccountSync.CleanupStartInfo("C:/Forge folder/capture.exe");
        check(cleanup.Verb == "runas" && cleanup.UseShellExecute && cleanup.ArgumentList.SequenceEqual(["--cleanup"]),
            "cleanup elevates only the official cleanup operation");
        foreach (var (code, block) in new[] { (0, "Account sync cleanup is pending."), (1, (string?)null) })
        {
            bool refused = false;
            try { HellForgeAccountSync.VerifyCleanup(code, block); } catch (IOException) { refused = true; }
            check(refused, "cleanup requires both successful exit and a clear capture probe");
        }
        HellForgeAccountSync.VerifyCleanup(0, null);
        foreach (var (code, expected) in new[] {
            (unchecked((int)0x80070020), OperatingSystem.IsWindows()),
            (unchecked((int)0x80070021), OperatingSystem.IsWindows()),
            (11, OperatingSystem.IsLinux()), (unchecked((int)0x80070005), false) })
        {
            var error = new IOException("fixture", code);
            var outcome = await WarbondOutcome.ReviewAsync(_ => throw new IOException("profile.lock", error), default);
            check(HellForgeAccount.IsSharingViolation(error) == expected &&
                outcome.Status == (expected ? WarbondStatus.Deferred : WarbondStatus.Failed),
                $"account and Warbond recovery agree on platform lock code {code:x8}");
        }
        check(HellForgeAccountSync.CleanupTimeout == TimeSpan.FromSeconds(90) &&
            HellForgeAccountSync.CaptureTimeout == TimeSpan.FromSeconds(390), "cleanup and five-minute capture have bounded grace periods");
        bool timedOut = false;
        try { await HellForgeAccountSync.WaitForProxyAsync(() => false, TimeSpan.Zero); }
        catch (TimeoutException e) { timedOut = e.Message.Contains("cleanup"); }
        check(timedOut, "a hung elevated proxy times out with cleanup guidance");
        await HellForgeAccountSync.WaitForProxyAsync(() => true, TimeSpan.Zero);
        int ticks = 0;
        Task Tick(int ms, CancellationToken ct)
        {
            if (ms != 250) throw new InvalidOperationException("Bad cleanup poll interval");
            ticks++;
            return Task.CompletedTask;
        }
        await HellForgeAccountSync.WaitForTeardownAsync(() => ticks < 3, () => ticks < 5 ? "pending" : null, default, Tick);
        check(ticks == 5, "successful capture waits for both HD2 exit and networking cleanup");
        ticks = 0;
        bool blocked = false;
        try { await HellForgeAccountSync.WaitForTeardownAsync(() => false, () => "pending", default, Tick); }
        catch (IOException) { blocked = true; }
        check(blocked && ticks == 60, "a persistent cleanup block still prevents promotion after fifteen seconds");
        var running = AccountSyncTracker.Evaluate(false, "Account sync is still running. Let HellForge finish capture cleanup.",
            false, true, false, false, true, true);
        var pending = AccountSyncTracker.Evaluate(false, "Account sync cleanup is pending.", false, false, false, false, false, true);
        check(!running.NeedsCleanupAction && running.Steps[1].Active && pending.NeedsCleanupAction &&
            pending.PrimaryActionLabel == "CLEAN UP SYNC", "a running capture mentioning cleanup never offers premature cleanup");
        var manager = AccountSyncTracker.Evaluate(false, "Account sync cleanup is pending.", false, false, false, false, false);
        check(pending.Steps[2] is { Active: true, Completed: false } && pending.Steps[2].Subtitle.Contains("administrator") &&
            manager.Steps[2].Active && manager.Steps[2].Subtitle.Contains("Profile") && manager.Steps[2].Title.Contains("HellForge"),
            "active cleanup row gives the specific elevated or manager action");
        var elapsed = TimeSpan.FromSeconds(69);
        var waitingUpdate = HellForgeAccountSync.WaitingUpdate(elapsed, false, false, false);
        check(waitingUpdate.Detail.Contains("1:09") && waitingUpdate.Detail.Contains("Steam") &&
            HellForgeAccountSync.WaitingUpdate(elapsed, false, false, true).Detail.Contains("automatic cleanup"),
            "Steam offline and failed handoff show elapsed time and safe timeout guidance");
        AccountSyncPhase[] phases = [AccountSyncPhase.OpenHellForge, waitingUpdate.Phase,
            HellForgeAccountSync.WaitingUpdate(elapsed, false, true, false).Phase,
            AccountSyncPhase.VerifySeal, AccountSyncPhase.ReadyToImport];
        for (int i = 0; i < phases.Length; i++)
        {
            var live = AccountSyncTracker.Evaluate(false, null, false, false, true, true, true, true, phases[i]);
            check(live.Steps[i].Active && live.Steps.Count(step => step.Active) == 1 && live.Steps.Count(step => step.Completed) == i,
                $"live sync phase {i + 1} supersedes stale imported state");
        }
        var root = Path.Combine(area, "direct-account-sync-" + Guid.NewGuid().ToString("N"));
        CheckProxy(root, check);
        CheckPruning(root, check);
        check(HellForgeWarbonds.IsManagerForRoot(root, Path.Combine(root, "HellForge.exe")) &&
            HellForgeWarbonds.IsManagerForRoot(root, Path.Combine(root, "app", "HellForge.Launcher.exe")) &&
            !HellForgeWarbonds.IsManagerForRoot(root, Path.Combine(root + "-other", "HellForge.exe")) &&
            !HellForgeWarbonds.IsManagerForRoot(root, Path.Combine(root, "HellForge.CaptureProxy.exe")) &&
            !HellForgeWarbonds.IsManagerForRoot(root, null), "only readable same-install manager paths qualify for graceful close");
        const long gb = 1L << 30;
        check(!Ui.WindowsForgeHost.ConfirmDownload(3 * gb, 3 * gb) && !Ui.WindowsForgeHost.ConfirmDownload(3 * gb, gb) &&
            !Ui.WindowsForgeHost.ConfirmDownload(0, 50) && Ui.WindowsForgeHost.ConfirmDownload(0, 2 * gb) &&
            Ui.WindowsForgeHost.ConfirmDownload(gb, 2 * gb) && Ui.WindowsForgeHost.ConfirmDownload(null, 50),
            "Home consumes the clicked preview, prompts on an unexpected large plan and preserves explicit Apply confirmation");
        var snapshots = Path.Combine(root, "account-snapshot");
        var target = Path.Combine(snapshots, "default");
        var stage = Path.Combine(snapshots, "clonedivers-sync-fixture");
        Directory.CreateDirectory(target); Directory.CreateDirectory(stage);
        string[] files = ["real-inventory.json", "progression.json", "seal.json", "snapshot.json"];
        foreach (var file in files) File.WriteAllText(Path.Combine(target, file), "previous:" + file);
        File.WriteAllText(Path.Combine(stage, "real-inventory.json"), "{\"items\":[]}");
        File.WriteAllText(Path.Combine(stage, "progression.json"), "{\"experience\":42}");
        File.WriteAllText(Path.Combine(stage, "seal.json"), "{}");
        var readiness = Path.Combine(stage, "capture-state.json");
        foreach (var pendingState in new[] { "", "{", "null", "[]", """{"pid":null}""", """{"pid":"123"}""" })
        {
            File.WriteAllText(readiness, pendingState);
            check(!HellForgeAccountSync.IsListening(stage, 123), "incomplete proxy readiness keeps waiting: " + pendingState);
        }
        using (File.Open(readiness, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            check(!HellForgeAccountSync.IsListening(stage, 123), "a locked readiness record does not interrupt proxy supervision");
        File.WriteAllText(readiness, "{\"pid\":123,\"sealed\":false}");
        check(HellForgeAccountSync.IsListening(stage, 123) && !HellForgeAccountSync.IsListening(stage, 456), "Steam opens only for this capture process's readiness record");
        File.Delete(Path.Combine(stage, "capture-state.json"));
        check(!HellForgeAccountSync.IsListening(stage, 123), "deleted capture state is not a readiness record");
        foreach (var name in files.Take(3))
        {
            var path = Path.Combine(stage, name);
            var original = File.ReadAllBytes(path);
            foreach (var broken in new[] { "", "{", "[]" })
            {
                File.WriteAllText(path, broken);
                bool refused = false;
                try { await HellForgeAccountSync.PromoteAsync(root, stage, (_, _, _) => throw new Exception("partial verified"), default); }
                catch (InvalidDataException e) { refused = HellForgeForm.FailureSummary(e.ToString()) == HellForgeAccountSync.IncompleteCapture; }
                check(refused && files.All(f => File.ReadAllText(Path.Combine(target, f)) == "previous:" + f),
                    "incomplete " + name + " cannot replace the prior capture");
            }
            File.WriteAllBytes(path, original);
            using var lockedPart = File.Open(path, FileMode.Open, FileAccess.ReadWrite, FileShare.None);
            try { await HellForgeAccountSync.PromoteAsync(root, stage, (_, _, _) => throw new Exception("locked capture verified"), default); check(false, "locked capture accepted"); }
            catch (IOException e) { check(HellForgeForm.FailureSummary(e.ToString()) == HellForgeAccountSync.CaptureBusy,
                "locked " + name + " offers a retry without replacing the previous capture"); }
        }
        bool rejected = false;
        try { await HellForgeAccountSync.PromoteAsync(root, stage, (_, _, _) => throw new InvalidDataException("seal rejected"), default); }
        catch (InvalidDataException) { rejected = true; }
        check(rejected && files.All(f => File.ReadAllText(Path.Combine(target, f)) == "previous:" + f), "failed official seal verification preserves every previous snapshot file");
        bool changed = false;
        try
        {
            await HellForgeAccountSync.PromoteAsync(root, stage, (_, _, _) =>
            {
                File.WriteAllText(Path.Combine(stage, "seal.json"), "{\"changed\":true}");
                return Task.CompletedTask;
            }, default);
        }
        catch (InvalidDataException) { changed = true; }
        check(changed && files.All(f => File.ReadAllText(Path.Combine(target, f)) == "previous:" + f),
            "a capture changed during official verification cannot replace the previous snapshot");
        bool checkedSibling = false;
        Task Verify(string install, string profile, CancellationToken ct)
        {
            checkedSibling = install == root && profile == Path.Combine(root, "profiles", "clonedivers-sync-fixture");
            return Task.CompletedTask;
        }
        Directory.CreateDirectory(Path.Combine(target, "snapshot.json.sync-tmp"));
        bool failedWrite = false;
        try { await HellForgeAccountSync.PromoteAsync(root, stage, Verify, default); }
        catch (IOException) { failedWrite = true; }
        catch (UnauthorizedAccessException) { failedWrite = true; }
        check(failedWrite && checkedSibling && files.All(f => File.ReadAllText(Path.Combine(target, f)) == "previous:" + f),
            "promotion failure after partial writes restores the complete previous snapshot");
        Directory.Delete(Path.Combine(target, "snapshot.json.sync-tmp"));
        var id = Guid.NewGuid().ToString("N");
        var locked = Directory.CreateDirectory(Path.Combine(snapshots, "clonedivers-sync-" + id));
        foreach (var file in files.Take(3)) File.Copy(Path.Combine(stage, file), Path.Combine(locked.FullName, file));
        var recovery = Path.Combine(snapshots, "clonedivers-restore-" + id);
        foreach (var file in files)
        {
            using var reader = File.Open(Path.Combine(target, file), FileMode.Open, FileAccess.Read, FileShare.Read);
            bool busy = false;
            try { await HellForgeAccountSync.PromoteAsync(root, locked.FullName, Verify, default); }
            catch (IOException e) { busy = e.Message == HellForgeAccountSync.CaptureBusy; }
            check(busy && !Directory.Exists(recovery) && !Directory.Exists(Path.Combine(locked.FullName, "previous-snapshot")) &&
                !Directory.EnumerateFileSystemEntries(target, "*.sync-tmp").Any() &&
                files.All(f => File.ReadAllText(Path.Combine(target, f)) == "previous:" + f),
                "a shared reader of " + file + " blocks publication before backup or replacement, without recovery");
        }
        // Force a real rollback failure separately. File.Copy carries the read-only attribute
        // onto the first replacement, then a blocked second file forces rollback over it.
        bool warned = false;
        var first = Path.Combine(target, files[0]);
        var source = Path.Combine(locked.FullName, files[0]);
        var obstruction = Path.Combine(target, files[1] + ".sync-tmp");
        Directory.CreateDirectory(obstruction);
        File.SetAttributes(source, FileAttributes.ReadOnly);
        try
        {
            try { await HellForgeAccountSync.PromoteAsync(root, locked.FullName, Verify, default); }
            catch (IOException e) { warned = e.Message.Contains(recovery); }
        }
        finally
        {
            File.SetAttributes(source, FileAttributes.Normal);
            File.SetAttributes(first, FileAttributes.Normal);
            Directory.Delete(obstruction);
        }
        HellForgeAccountSync.CleanAttempts(snapshots, Path.Combine(root, "logs"), locked.Name, 0);
        check(warned && !Directory.Exists(locked.FullName) &&
            files.All(f => File.ReadAllText(Path.Combine(recovery, f)) == "previous:" + f),
            "failed rollback keeps the previous snapshot outside disposable staging and reports its path");
        if (warned) File.Copy(Path.Combine(recovery, files[0]), first, true);

        // Reuse the same attempt name so the existing recovery directory blocks relocation.
        // A shared reader on the second temporary file forces a sharing violation after the first move.
        locked.Create();
        foreach (var file in files.Take(3)) File.Copy(Path.Combine(stage, file), Path.Combine(locked.FullName, file));
        var retained = Path.Combine(locked.FullName, "previous-snapshot");
        File.WriteAllText(obstruction, "busy");
        File.SetAttributes(source, FileAttributes.ReadOnly);
        IOException? failure = null;
        try
        {
            using var reader = File.OpenRead(obstruction);
            await HellForgeAccountSync.PromoteAsync(root, locked.FullName, Verify, default);
        }
        catch (IOException e) { failure = e; }
        finally
        {
            File.SetAttributes(source, FileAttributes.Normal);
            File.SetAttributes(first, FileAttributes.Normal);
            File.Delete(obstruction);
        }
        check(failure?.InnerException is AggregateException { InnerExceptions.Count: 3 } errors &&
            errors.InnerExceptions[0] is IOException write && HellForgeAccount.IsSharingViolation(write) &&
            failure.Message.Contains(retained) && !failure.Message.Contains("unchanged") &&
            File.ReadAllText(first) != "previous:" + files[0],
            "failed publication, rollback and relocation report the retained backup rather than ordinary contention");
        bool BackupIntact() => files.All(f => File.Exists(Path.Combine(retained, f)) &&
            File.ReadAllText(Path.Combine(retained, f)) == "previous:" + f);
        HellForgeAccountSync.CleanAttempts(snapshots, Path.Combine(root, "logs"), locked.Name, 0);
        check(BackupIntact(), "immediate attempt cleanup preserves every unrecovered snapshot file");
        if (Directory.Exists(locked.FullName)) Directory.SetLastWriteTimeUtc(locked.FullName, DateTime.UtcNow.AddDays(-2));
        HellForgeAccountSync.CleanAttempts(snapshots, Path.Combine(root, "logs"), "clonedivers-sync-" + Guid.NewGuid().ToString("N"), 0);
        check(BackupIntact(), "later stale-attempt pruning preserves the unresolved rollback backup");
        File.Copy(Path.Combine(recovery, files[0]), first, true);
        var next = Path.Combine(snapshots, "clonedivers-sync-next"); Directory.CreateDirectory(next);
        foreach (var file in files.Take(3)) File.Copy(Path.Combine(stage, file), Path.Combine(next, file));
        var updates = new List<HellForgeAccountSync.Update>();
        await HellForgeAccountSync.PromoteAsync(root, next, (_, _, _) => Task.CompletedTask, default,
            new SyncProgress<HellForgeAccountSync.Update>(updates.Add));
        check(updates.Select(u => u.FileIndex).SequenceEqual(new[] { 1, 2, 3, 0 }) &&
            updates[2].Detail.Contains(Pack.FormatBytes(files.Take(3).Sum(f => new FileInfo(Path.Combine(next, f)).Length))) &&
            updates[3].Detail.Contains("seal"), "capture verification reports actual bytes per file before the independent seal check");
        check(files.Take(3).All(f => File.ReadAllText(Path.Combine(target, f)) == File.ReadAllText(Path.Combine(next, f))) &&
            File.ReadAllText(Path.Combine(target, "snapshot.json")).Contains("\"progression\":true") &&
            files.All(f => File.ReadAllText(Path.Combine(next, "previous-snapshot", f)) == "previous:" + f),
            "successful verified promotion works after capture-state removal and backs up all previous files");
        var profiles = Path.Combine(root, "profiles");
        Directory.CreateDirectory(Path.Combine(profiles, HellForgeAccount.Profile));
        var account = new HellForgeAccount(root, (_, _) => throw new Exception("Cancelled staging must not dispatch preview"));
        foreach (bool review in new[] { true, false })
        {
            using var cancelStaging = new CancellationTokenSource();
            using var callerFree = new ManualResetEventSlim();
            int callerThread = 0, stagingThread = 0, reports = 0;
            bool writerBlocked = false;
            var staging = Task.Factory.StartNew(() =>
            {
                SynchronizationContext.SetSynchronizationContext(new SynchronizationContext());
                callerThread = Environment.CurrentManagedThreadId;
                var progress = new SyncProgress<OperationProgress>(p =>
                {
                    stagingThread = Environment.CurrentManagedThreadId;
                    reports++;
                    if (p.ItemIndex != 1) return;
                    if (!callerFree.Wait(TimeSpan.FromSeconds(5))) throw new TimeoutException("Staging blocked the caller.");
                    try { using var writer = account.Lease(); }
                    catch (IOException) { writerBlocked = true; }
                    cancelStaging.Cancel();
                });
                var operation = review ? account.ReadAsync(cancelStaging.Token, forSync: true, progress)
                    : account.ImportAsync(cancelStaging.Token, progress);
                callerFree.Set();
                return operation;
            }, CancellationToken.None, TaskCreationOptions.LongRunning, TaskScheduler.Default).Unwrap();
            try { await staging; } catch (OperationCanceledException) { }
            var action = review ? "preflight" : "import";
            check(staging.IsCanceled && reports == 1 && stagingThread != callerThread && writerBlocked,
                action + " stages off the dedicated caller thread and cancels between file reports before preview");
            using var released = account.Lease();
            check(!Directory.EnumerateDirectories(snapshots, ".clonedivers-*").Any() &&
                !Directory.EnumerateDirectories(profiles, ".clonedivers-*").Any(),
                action + " removes both staging directories and releases the lease on cancellation");
        }
        var previousOwner = account.ReviewOwner("user-a");
        var inventory = Path.Combine(target, "real-inventory.json");
        var stamp = File.GetLastWriteTimeUtc(inventory);
        File.WriteAllText(inventory, File.ReadAllText(inventory).Replace("items", "other", StringComparison.Ordinal));
        File.SetLastWriteTimeUtc(inventory, stamp);
        check(previousOwner != null && previousOwner != account.ReviewOwner("user-a") &&
              account.ReviewOwner("user-a") != account.ReviewOwner("user-b") &&
              account.ReviewOwner(null) == null && account.ReviewOwner("0") == null,
              "independent cache identities detect same-size captures, account switches and unavailable identity");
        File.Delete(Path.Combine(next, "progression.json"));
        bool partial = false;
        try { await HellForgeAccountSync.PromoteAsync(root, next, (_, _, _) => throw new Exception("must not verify partial capture"), default); }
        catch (InvalidDataException) { partial = true; }
        check(partial, "inventory-only capture cannot replace a complete account snapshot");
        var ui = AccountSyncTracker.Evaluate(false, null, false, false, false, false, false, directSync: true);
        check(ui.PrimaryActionLabel == "SYNC HD2 ACCOUNT", "Windows setup offers direct sync instead of sending the player through HellForge menus");
    }

    static void CheckProxy(string root, Action<bool, string> check)
    {
        var capture = Directory.CreateDirectory(Path.Combine(root, "app", "capture")).FullName;
        check(!HellForgeAccountSync.Available(root), "only an absent proxy selects the manager fallback");
        foreach (var file in new[] { "HellForge.CaptureProxy.exe", "HellForge.CaptureProxy.dll", "HellForge.CaptureProxy.deps.json",
            "HellForge.CaptureProxy.runtimeconfig.json", "hostfxr.dll", "hostpolicy.dll", "coreclr.dll" })
            File.WriteAllText(Path.Combine(capture, file), "fixture");
        bool Refused(string path, string reason)
        {
            var handles = new List<FileStream>();
            try { HellForgeAccountSync.VerifyProxy(path, handles); return false; }
            catch (InvalidDataException e) { return e.Message.Contains(reason); }
            finally { foreach (var file in handles) file.Dispose(); }
        }
        check(HellForgeAccountSync.Available(root) && Refused(root, "Repair HellForge"),
            "proxy lookalikes fail integrity verification instead of falling back or elevating");
        var alias = root + "-link";
        var entry = Path.Combine(capture, "extra");
        var target = Directory.CreateDirectory(Path.Combine(root, "outside")).FullName;
        try
        {
            check(StorageTests.TryCreateJunction(alias, root) && Refused(alias, "linked"), "proxy rejects a linked ancestor");
            check(StorageTests.TryCreateJunction(entry, target) && Refused(root, "linked"), "proxy rejects linked capture entries");
        }
        finally
        {
            if (Directory.Exists(entry)) Directory.Delete(entry);
            if (Directory.Exists(alias)) Directory.Delete(alias);
        }
        var expected = Directory.EnumerateFileSystemEntries(capture).ToHashSet(StringComparer.Ordinal);
        var planted = Path.Combine(capture, "unexpected.dll");
        File.WriteAllText(planted, "fixture");
        try { HellForgeAccountSync.CheckCapturePaths(root, expected, target); check(false, "unexpected capture file accepted"); }
        catch (InvalidDataException) { check(true, "new capture file during elevation blocks promotion"); }
        File.Delete(planted);
        int proxyPolls = 0;
        HellForgeAccountSync.SuperviseAbortedProxyAsync(
            () => ++proxyPolls >= 3,
            () => throw new System.ComponentModel.Win32Exception(5),
            TimeSpan.FromSeconds(5)).GetAwaiter().GetResult();
        check(proxyPolls >= 3, "post-elevation path failure supervises proxy until exit even when non-elevated kill is denied");
        var liveStageName = "clonedivers-sync-" + Guid.NewGuid().ToString("N");
        var liveSnapRoot = Path.Combine(root, "timeout-snaps");
        var liveLogRoot = Path.Combine(root, "timeout-logs");
        var liveStageDir = Directory.CreateDirectory(Path.Combine(liveSnapRoot, liveStageName)).FullName;
        var liveLogDir = Directory.CreateDirectory(Path.Combine(liveLogRoot, liveStageName)).FullName;
        Directory.SetLastWriteTimeUtc(liveStageDir, DateTime.UtcNow.AddDays(-3));
        Directory.SetLastWriteTimeUtc(liveLogDir, DateTime.UtcNow.AddDays(-3));
        for (int k = 0; k < 5; k++)
        {
            var newer = "clonedivers-sync-" + Guid.NewGuid().ToString("N");
            Directory.CreateDirectory(Path.Combine(liveSnapRoot, newer));
            Directory.CreateDirectory(Path.Combine(liveLogRoot, newer));
        }
        HellForgeAccountSync.CleanAttempts(liveSnapRoot, liveLogRoot, liveStageName, exitCode: null, keepEvidence: true, keepStage: true);
        check(Directory.Exists(liveStageDir) && Directory.Exists(liveLogDir), "timeout with still-running proxy preserves current stage and evidence even past 3-item retention and 24h cutoff");
        var unstartedProc = new System.Diagnostics.Process();
        var lockProbePath = Path.Combine(root, "retain-probe.bin");
        File.WriteAllText(lockProbePath, "locked");
        var lockStream = File.OpenRead(lockProbePath);
        int pidPolls = 0;
        var retainTask = HellForgeAccountSync.RetainUntilProxyExit(
            unstartedProc, 999999, [lockStream],
            pidProbe: _ => ++pidPolls < 3,
            blockProbe: () => null);
        retainTask.GetAwaiter().GetResult();
        check(pidPolls == 3 && !lockStream.CanRead, "RetainUntilProxyExit falls back to PID liveness polling when WaitForExitAsync throws and disposes handles only after exit");

        var cleanupLockStream = File.OpenRead(lockProbePath);
        var proxyRunning = true;
        var holdCleanupBlock = true;
        using var polledWhileUnblocked = new ManualResetEventSlim(false);
        var retainedCleanup = HellForgeAccountSync.DisposeOrRetainProxy(
            new System.Diagnostics.Process(),
            [cleanupLockStream],
            proxyProbe: () =>
            {
                if (!Volatile.Read(ref holdCleanupBlock)) polledWhileUnblocked.Set();
                return Volatile.Read(ref proxyRunning);
            },
            blockProbe: () => Volatile.Read(ref holdCleanupBlock) ? "hosts active" : null);
        Volatile.Write(ref holdCleanupBlock, false);
        check(polledWhileUnblocked.Wait(TimeSpan.FromSeconds(5)) && retainedCleanup != null && cleanupLockStream.CanRead,
              "DisposeOrRetainProxy keeps capture file locks open while proxyProbe reports process running even after block clears");
        Volatile.Write(ref proxyRunning, false);
        retainedCleanup!.GetAwaiter().GetResult();
        check(!cleanupLockStream.CanRead,
              "DisposeOrRetainProxy releases capture file locks after proxy exit is confirmed and block clears within bounded cleanup window");

        try
        {
            static Task LaunchUnconfirmedWithoutLocalRef(string probePath)
            {
                var stream = File.OpenRead(probePath);
                return HellForgeAccountSync.DisposeOrRetainProxy(
                    new System.Diagnostics.Process(),
                    [stream],
                    proxyProbe: null,
                    blockProbe: () => null)!;
            }
            LaunchUnconfirmedWithoutLocalRef(lockProbePath).GetAwaiter().GetResult();
            GC.Collect();
            GC.WaitForPendingFinalizers();
            GC.Collect();
            bool writeBlocked = false;
            try { using var _ = File.Open(lockProbePath, FileMode.Open, FileAccess.Write, FileShare.ReadWrite); }
            catch (IOException) { writeBlocked = true; }
            check(writeBlocked,
                  "DisposeOrRetainProxy permanently roots unconfirmed proxy file locks in the production static bag against GC so writes stay denied");
        }
        finally
        {
            HellForgeAccountSync.ReleaseUnconfirmedProxyLocksForTests();
        }

        var nullProcStream = File.OpenRead(lockProbePath);
        check(HellForgeAccountSync.DisposeOrRetainProxy(null, [nullProcStream]) == null && !nullProcStream.CanRead,
              "DisposeOrRetainProxy disposes capture file locks immediately when proxy never started");
        try
        {
            check(StorageTests.TryCreateJunction(alias, target), "capture directory link fixture");
            try { HellForgeAccountSync.CheckCapturePaths(root, expected, target, alias); check(false, "linked evidence accepted"); }
            catch (InvalidDataException) { check(true, "linked evidence blocks promotion"); }
        }
        finally { if (Directory.Exists(alias)) Directory.Delete(alias); }

        var stockRoot = Environment.GetEnvironmentVariable("CLONEDIVERS_STOCK_HF05_ROOT");
        if (OperatingSystem.IsWindows() && !string.IsNullOrWhiteSpace(stockRoot) && Directory.Exists(Path.Combine(stockRoot, "app", "capture")))
        {
            var stockHandles = new List<FileStream>();
            try
            {
                HellForgeAccountSync.VerifyProxy(stockRoot, stockHandles);
                check(stockHandles.Count == 191, "stock 0.5.0-beta app/capture passes VerifyProxy with 191 locked files");
            }
            finally { foreach (var file in stockHandles) file.Dispose(); }
        }
    }

    static void CheckPruning(string root, Action<bool, string> check)
    {
        var snapshots = Path.Combine(root, "account-snapshot");
        var logs = Path.Combine(root, "logs");
        string Create(int hours)
        {
            var name = "clonedivers-sync-" + Guid.NewGuid().ToString("N");
            foreach (var parent in new[] { snapshots, logs })
            {
                var dir = Directory.CreateDirectory(Path.Combine(parent, name));
                File.WriteAllText(Path.Combine(dir.FullName, "data"), "fixture");
                dir.LastWriteTimeUtc = DateTime.UtcNow.AddHours(-hours);
            }
            return name;
        }
        foreach (int? code in new int?[] { null, 0, 7 })
        {
            var name = Create(0);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, name, code);
            check(!Directory.Exists(Path.Combine(snapshots, name)) && Directory.Exists(Path.Combine(logs, name)) == (code == 7),
                "snapshot staging is removed and only nonzero exits keep evidence: " + (code?.ToString() ?? "UAC cancelled"));
        }
        var timedOut = Create(0);
        HellForgeAccountSync.CleanAttempts(snapshots, logs, timedOut, null, keepEvidence: true);
        check(!Directory.Exists(Path.Combine(snapshots, timedOut)) && Directory.Exists(Path.Combine(logs, timedOut)),
            "timed-out sync attempt removes snapshot staging while keeping evidence logs");
        var stale = Create(25);
        var unrelated = Directory.CreateDirectory(Path.Combine(snapshots, "clonedivers-sync-not-a-guid"));
        HellForgeAccountSync.CleanAttempts(snapshots, logs, Create(0), 0);
        check(!Directory.Exists(Path.Combine(snapshots, stale)) && !Directory.Exists(Path.Combine(logs, stale)) && unrelated.Exists,
            "24-hour cleanup preserves unrelated folders");
        var oldest = Create(6);
        Create(5); Create(4);
        var survivingOldestLog = Create(3);
        HellForgeAccountSync.CleanAttempts(snapshots, logs, Create(0), 0);
        check(Directory.GetDirectories(snapshots).Length == 4 && Directory.GetDirectories(logs).Length == 3 &&
            Directory.Exists(Path.Combine(logs, survivingOldestLog)) &&
            !Directory.Exists(Path.Combine(snapshots, oldest)) && !Directory.Exists(Path.Combine(logs, oldest)),
            "pruning keeps at most three recent sync directories in each parent");
        var failedCurrent = Create(0);
        HellForgeAccountSync.CleanAttempts(snapshots, logs, failedCurrent, 7);
        check(Directory.GetDirectories(logs).Length == 3 &&
            Directory.Exists(Path.Combine(logs, failedCurrent)) &&
            !Directory.Exists(Path.Combine(logs, survivingOldestLog)),
            "failed capture counts retained current evidence toward the three-directory limit and evicts the oldest surviving log");
        var oldestBeforeTimeout = new DirectoryInfo(logs).GetDirectories().OrderBy(d => d.LastWriteTimeUtc).First();
        oldestBeforeTimeout.LastWriteTimeUtc = DateTime.UtcNow.AddHours(-2);
        var timedOutAtQuota = Create(0);
        HellForgeAccountSync.CleanAttempts(snapshots, logs, timedOutAtQuota, null, keepEvidence: true);
        check(Directory.GetDirectories(logs).Length == 3 &&
            Directory.Exists(Path.Combine(logs, timedOutAtQuota)) &&
            !Directory.Exists(oldestBeforeTimeout.FullName),
            "full-quota timed-out capture retains timeout evidence and evicts the oldest surviving log");
        foreach (bool newerExitsFirst in new[] { false, true })
        {
            foreach (var existing in new DirectoryInfo(logs).GetDirectories())
                existing.LastWriteTimeUtc = DateTime.UtcNow.AddHours(-5);

            var liveVeryOld = Create(10);
            var veryOldAlive = true;
            var veryOldTask = HellForgeAccountSync.DisposeOrRetainProxy(
                new System.Diagnostics.Process(),
                [],
                proxyProbe: () => Volatile.Read(ref veryOldAlive),
                blockProbe: () => null,
                onConfirmedExit: () => HellForgeAccountSync.CleanAttempts(snapshots, logs, liveVeryOld, null, keepEvidence: true, keepStage: false),
                stageName: liveVeryOld);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, liveVeryOld, null, keepEvidence: true, keepStage: veryOldTask != null);

            var liveOlder = Create(1);
            var olderAlive = true;
            var olderTask = HellForgeAccountSync.DisposeOrRetainProxy(
                new System.Diagnostics.Process(),
                [],
                proxyProbe: () => Volatile.Read(ref olderAlive),
                blockProbe: () => null,
                onConfirmedExit: () => HellForgeAccountSync.CleanAttempts(snapshots, logs, liveOlder, null, keepEvidence: true, keepStage: false),
                stageName: liveOlder);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, liveOlder, null, keepEvidence: true, keepStage: olderTask != null);

            var liveNewer = Create(0);
            var newerAlive = true;
            var newerTask = HellForgeAccountSync.DisposeOrRetainProxy(
                new System.Diagnostics.Process(),
                [],
                proxyProbe: () => Volatile.Read(ref newerAlive),
                blockProbe: () => null,
                onConfirmedExit: () => HellForgeAccountSync.CleanAttempts(snapshots, logs, liveNewer, null, keepEvidence: true, keepStage: false),
                stageName: liveNewer);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, liveNewer, null, keepEvidence: true, keepStage: newerTask != null);

            check(Directory.Exists(Path.Combine(snapshots, liveVeryOld)) &&
                Directory.Exists(Path.Combine(logs, liveVeryOld)) &&
                Directory.Exists(Path.Combine(snapshots, liveOlder)) &&
                Directory.Exists(Path.Combine(logs, liveOlder)) &&
                Directory.Exists(Path.Combine(snapshots, liveNewer)) &&
                Directory.Exists(Path.Combine(logs, liveNewer)),
                "overlapping cleanup preserves all active stage and evidence directories while proxies are live");

            if (newerExitsFirst)
            {
                Volatile.Write(ref newerAlive, false);
                newerTask!.GetAwaiter().GetResult();
                check(!Directory.Exists(Path.Combine(snapshots, liveNewer)) &&
                    Directory.Exists(Path.Combine(logs, liveNewer)) &&
                    Directory.Exists(Path.Combine(snapshots, liveOlder)) &&
                    Directory.Exists(Path.Combine(logs, liveOlder)),
                    "newer proxy exit cleans its staging while older still-live proxy retains stage and evidence");
                Volatile.Write(ref olderAlive, false);
                olderTask!.GetAwaiter().GetResult();
            }
            else
            {
                Volatile.Write(ref olderAlive, false);
                olderTask!.GetAwaiter().GetResult();
                check(!Directory.Exists(Path.Combine(snapshots, liveOlder)) &&
                    Directory.Exists(Path.Combine(logs, liveOlder)) &&
                    Directory.Exists(Path.Combine(snapshots, liveNewer)) &&
                    Directory.Exists(Path.Combine(logs, liveNewer)),
                    "older proxy exit cleans its staging while newer still-live proxy retains stage and evidence");
                Volatile.Write(ref newerAlive, false);
                newerTask!.GetAwaiter().GetResult();
            }

            Volatile.Write(ref veryOldAlive, false);
            veryOldTask!.GetAwaiter().GetResult();

            check(!Directory.Exists(Path.Combine(snapshots, liveVeryOld)) &&
                !Directory.Exists(Path.Combine(snapshots, liveOlder)) &&
                !Directory.Exists(Path.Combine(snapshots, liveNewer)) &&
                Directory.Exists(Path.Combine(logs, liveOlder)) &&
                Directory.Exists(Path.Combine(logs, liveNewer)) &&
                Directory.GetDirectories(logs).Length == 3,
                "confirmed background proxy exit deletes preserved snapshot staging and retains recent evidence regardless of exit order: " + (newerExitsFirst ? "newer-first" : "older-first"));
        }

        foreach (var mode in new[] { "bg-first", "fg-first", "concurrent" })
        {
            foreach (var existing in new DirectoryInfo(logs).GetDirectories())
                Directory.Delete(existing.FullName, recursive: true);
            var histOld = Create(4);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, histOld, 7);
            var histMid = Create(3);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, histMid, 7);
            var priorTimedOut = Create(2);
            var priorAlive = true;
            var priorTask = HellForgeAccountSync.DisposeOrRetainProxy(
                new System.Diagnostics.Process(),
                [],
                proxyProbe: () => Volatile.Read(ref priorAlive),
                blockProbe: () => null,
                onConfirmedExit: () => HellForgeAccountSync.CleanAttempts(snapshots, logs, priorTimedOut, null, keepEvidence: true, keepStage: false),
                stageName: priorTimedOut);
            HellForgeAccountSync.CleanAttempts(snapshots, logs, priorTimedOut, null, keepEvidence: true, keepStage: priorTask != null);

            var fgSuccessName = "clonedivers-sync-" + Guid.NewGuid().ToString("N");
            HellForgeAccountSync.RegisterActiveStage(fgSuccessName);
            Directory.CreateDirectory(Path.Combine(snapshots, fgSuccessName));
            Directory.CreateDirectory(Path.Combine(logs, fgSuccessName));

            if (mode == "bg-first")
            {
                Volatile.Write(ref priorAlive, false);
                priorTask!.GetAwaiter().GetResult();
                check(Directory.Exists(Path.Combine(snapshots, fgSuccessName)) &&
                    Directory.Exists(Path.Combine(logs, fgSuccessName)),
                    "delayed prior timeout exit protects registered foreground provisional directories mid-run");
                HellForgeAccountSync.CleanAttempts(snapshots, logs, fgSuccessName, 0);
            }
            else if (mode == "fg-first")
            {
                HellForgeAccountSync.CleanAttempts(snapshots, logs, fgSuccessName, 0);
                Volatile.Write(ref priorAlive, false);
                priorTask!.GetAwaiter().GetResult();
            }
            else
            {
                Volatile.Write(ref priorAlive, false);
                Parallel.Invoke(
                    () => priorTask!.GetAwaiter().GetResult(),
                    () => HellForgeAccountSync.CleanAttempts(snapshots, logs, fgSuccessName, 0));
            }

            check(!Directory.Exists(Path.Combine(snapshots, fgSuccessName)) &&
                !Directory.Exists(Path.Combine(logs, fgSuccessName)) &&
                !Directory.Exists(Path.Combine(snapshots, priorTimedOut)) &&
                Directory.GetDirectories(logs).Length == 3 &&
                Directory.Exists(Path.Combine(logs, priorTimedOut)) &&
                Directory.Exists(Path.Combine(logs, histMid)) &&
                Directory.Exists(Path.Combine(logs, histOld)),
                "atomic foreground unregistration + pruning preserves all three committed historical failure logs: " + mode);
        }
    }
}

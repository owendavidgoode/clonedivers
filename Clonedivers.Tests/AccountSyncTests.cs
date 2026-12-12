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
        var root = Path.Combine(area, "direct-account-sync");
        var snapshots = Path.Combine(root, "account-snapshot");
        var target = Path.Combine(snapshots, "default");
        var stage = Path.Combine(snapshots, "clonedivers-sync-fixture");
        Directory.CreateDirectory(target); Directory.CreateDirectory(stage);
        string[] files = ["real-inventory.json", "progression.json", "seal.json", "snapshot.json"];
        foreach (var file in files) File.WriteAllText(Path.Combine(target, file), "previous:" + file);
        File.WriteAllText(Path.Combine(stage, "real-inventory.json"), "{\"items\":[]}");
        File.WriteAllText(Path.Combine(stage, "progression.json"), "{\"experience\":42}");
        File.WriteAllText(Path.Combine(stage, "seal.json"), "{}");
        File.WriteAllText(Path.Combine(stage, "capture-state.json"), "{\"pid\":123,\"sealed\":false}");
        check(HellForgeAccountSync.IsListening(stage, 123) && !HellForgeAccountSync.IsListening(stage, 456), "Steam opens only for this capture process's readiness record");
        File.Delete(Path.Combine(stage, "capture-state.json"));
        check(!HellForgeAccountSync.IsListening(stage, 123), "deleted capture state is not a readiness record");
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
        // Keep the first attempt's backup as evidence; use a fresh capture for the successful retry.
        var next = Path.Combine(snapshots, "clonedivers-sync-next"); Directory.CreateDirectory(next);
        foreach (var file in files.Take(3)) File.Copy(Path.Combine(stage, file), Path.Combine(next, file));
        await HellForgeAccountSync.PromoteAsync(root, next, (_, _, _) => Task.CompletedTask, default);
        check(files.Take(3).All(f => File.ReadAllText(Path.Combine(target, f)) == File.ReadAllText(Path.Combine(next, f))) &&
            File.ReadAllText(Path.Combine(target, "snapshot.json")).Contains("\"progression\":true") &&
            files.All(f => File.ReadAllText(Path.Combine(next, "previous-snapshot", f)) == "previous:" + f),
            "successful verified promotion works after capture-state removal and backs up all previous files");
        var account = new HellForgeAccount(root);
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
}

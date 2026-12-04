namespace Clonedivers.Tests;

static class UpdateRecoveryTests
{
    internal static void Run(string root, Action<bool, string> check)
    {
        (string exe, string update, string old) Fixture(string name, string? current, string? update, string backup)
        {
            var directory = Path.Combine(root, name);
            Directory.CreateDirectory(directory);
            var paths = SelfUpdate.Paths(Path.Combine(directory, "Clonedivers.exe"));
            if (current != null) File.WriteAllText(paths.exe, current);
            if (update != null) File.WriteAllText(paths.update, update);
            File.WriteAllText(paths.old, backup);
            return paths;
        }
        static bool Refused((string exe, string update, string old) paths)
        {
            try { SelfUpdate.Swap(paths.exe, paths.update, paths.old, TimeSpan.Zero); return false; }
            catch (IOException) { return true; }
            catch (InvalidDataException) { return true; }
            catch (UnauthorizedAccessException) { return true; }
        }
        var interrupted = Fixture("interrupted", null, "downloaded-next", "only-recovery-copy");
        var interruptedRefused = Refused(interrupted);
        check(interruptedRefused && !File.Exists(interrupted.exe) && File.Exists(interrupted.old) &&
            File.ReadAllText(interrupted.old) == "only-recovery-copy" && File.ReadAllText(interrupted.update) == "downloaded-next",
            "a missing current executable preserves the only previous-launcher recovery copy");

        var missing = Fixture("missing-update", "current", null, "previous");
        var missingRefused = Refused(missing);
        check(missingRefused && File.ReadAllText(missing.exe) == "current" && File.Exists(missing.old) &&
            File.ReadAllText(missing.old) == "previous", "a missing download cannot discard the existing rollback executable");

        var empty = Fixture("empty-update", "current", "", "previous");
        var emptyRefused = Refused(empty);
        check(emptyRefused && File.ReadAllText(empty.exe) == "current" && File.ReadAllText(empty.old) == "previous" &&
            File.Exists(empty.update), "an empty download cannot replace the launcher or consume its rollback copy");

        var emptyCurrent = Fixture("empty-current", "", "downloaded-next", "only-valid-recovery-copy");
        var emptyCurrentRefused = Refused(emptyCurrent);
        check(emptyCurrentRefused && File.ReadAllText(emptyCurrent.exe) == "" &&
            File.ReadAllText(emptyCurrent.old) == "only-valid-recovery-copy" &&
            File.ReadAllText(emptyCurrent.update) == "downloaded-next",
            "an empty current launcher preserves the valid previous executable and download");

        var success = Fixture("successful-update", "current", "downloaded-next", "previous");
        SelfUpdate.Swap(success.exe, success.update, success.old, TimeSpan.Zero);
        check(File.ReadAllText(success.exe) == "downloaded-next" && File.ReadAllText(success.old) == "current" &&
            !File.Exists(success.update), "a successful swap retains the exact replaced launcher as rollback");

        var locked = Fixture("locked-update", "current", "downloaded-next", "previous");
        using (var hold = new FileStream(locked.update, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            var lockedRefused = Refused(locked);
            check(lockedRefused && File.ReadAllText(locked.exe) == "current" && File.ReadAllText(locked.update) == "downloaded-next" &&
                File.Exists(locked.old) && File.ReadAllText(locked.old) == "previous",
                "a second-move sharing failure restores the current launcher, previous rollback and download");
        }
        var lockedCurrent = Fixture("locked-current", "current", "downloaded-next", "previous");
        using (var hold = new FileStream(lockedCurrent.exe, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            var lockedRefused = Refused(lockedCurrent);
            check(lockedRefused && File.ReadAllText(lockedCurrent.exe) == "current" &&
                File.ReadAllText(lockedCurrent.update) == "downloaded-next" &&
                File.Exists(lockedCurrent.old) && File.ReadAllText(lockedCurrent.old) == "previous",
                "a first-move sharing failure preserves the existing previous-launcher rollback");
        }

        var noPrevious = Fixture("no-previous", "current", "downloaded-next", "unused");
        File.Delete(noPrevious.old);
        SelfUpdate.Swap(noPrevious.exe, noPrevious.update, noPrevious.old, TimeSpan.Zero);
        check(File.ReadAllText(noPrevious.exe) == "downloaded-next" && File.ReadAllText(noPrevious.old) == "current" &&
            !File.Exists(noPrevious.update), "an update without a prior rollback still retains the replaced current executable");

        var lockedPrevious = Fixture("locked-previous", "current", "downloaded-next", "previous");
        using (var hold = new FileStream(lockedPrevious.old, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            check(Refused(lockedPrevious) && File.ReadAllText(lockedPrevious.exe) == "current" &&
                File.ReadAllText(lockedPrevious.old) == "previous" && File.ReadAllText(lockedPrevious.update) == "downloaded-next",
                "a locked previous rollback refuses the update without changing any executable");
        }
        check(!Directory.EnumerateFiles(root, "*.retained", SearchOption.AllDirectories).Any(),
            "completed swaps and recovered sharing failures leave no temporary retained rollback files");

        var cleanupRace = Fixture("cleanup-race", "current", "downloaded-next", "previous");
        var retry = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        Task cleanup;
        using (var hold = new FileStream(cleanupRace.old, FileMode.Open, FileAccess.Read, FileShare.Read))
            cleanup = SelfUpdate.CleanupOldAsync(cleanupRace.exe, _ => retry.Task);
        SelfUpdate.Swap(cleanupRace.exe, cleanupRace.update, cleanupRace.old, TimeSpan.Zero);
        retry.SetResult();
        cleanup.GetAwaiter().GetResult();
        check(File.ReadAllText(cleanupRace.exe) == "downloaded-next" && File.Exists(cleanupRace.old) &&
            File.ReadAllText(cleanupRace.old) == "current",
            "delayed startup cleanup cannot delete a new update's rollback executable");

        var cleanupSuccess = Fixture("cleanup-success", "current", "downloaded-next", "previous");
        SelfUpdate.CleanupOldAsync(cleanupSuccess.exe).GetAwaiter().GetResult();
        check(!File.Exists(cleanupSuccess.old) && File.ReadAllText(cleanupSuccess.exe) == "current" &&
            File.ReadAllText(cleanupSuccess.update) == "downloaded-next" &&
            !Directory.EnumerateFiles(root, "*.cleanup", SearchOption.AllDirectories).Any(),
            "startup cleanup removes only its captured previous executable and leaves no cleanup file on success");
    }
}

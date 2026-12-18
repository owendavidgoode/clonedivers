using System.Text.Json;

namespace Clonedivers.Tests;

internal static class CacheLocationTests
{
    internal static void Run(Action<bool, string> check)
    {
        var area = Directory.CreateTempSubdirectory("clonedivers-cache-location-").FullName;
        var priorPreferences = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        var prefs = Path.Combine(area, "preferences.json");
        var root = Path.Combine(area, "install", "Forge");
        var cache = Path.Combine(area, "canonical", "cache");
        Directory.CreateDirectory(root);
        Directory.CreateDirectory(Path.Combine(root, "app", "cli"));
        File.WriteAllText(Path.Combine(root, "hellforge-install.json"), "{\"schemaVersion\":1}");
        File.WriteAllText(Path.Combine(root, "app", "cli", "HellForge.Cli.exe"), "fixture only");
        File.WriteAllText(Path.Combine(root, "HellForge.exe"), "fixture only");
        Directory.CreateDirectory(cache);
        Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefs);
        void Refuses(Action action, string label)
        {
            try { action(); check(false, label); }
            catch (Exception e) when (e is InvalidDataException or ArgumentException) { check(true, label); }
        }
        try
        {
            new HellForgePreferences().Save();
            check(HellForgeCacheLocation.Resolve(root) == Path.Combine(area, "install", "Clonedivers-HellForge-cache"), "unset cache override preserves sibling default");
            var preferences = HellForgePreferences.Load();
            preferences.CacheLocations[root] = cache;
            preferences.Save();
            check(HellForgePreferences.Load().CacheLocations[root] == cache, "cache override persists through normal preference save/load");
            check(new HellForgeClient(root).CacheRoot == cache, "client uses persisted canonical cache");
            check(ForgeDiskManager.GetCacheRoot(root) == cache, "disk manager shares canonical cache resolver");
            check(HellForgeSetup.InstallCache(root) == Path.Combine(cache, "installers"), "installer shares canonical cache resolver");
            check(new HellForgeAccount(root).LeasePath.StartsWith(cache + Path.DirectorySeparatorChar), "account lease shares canonical cache resolver");
            check(UltrakillRuntimeProfile.GetBackupDirectory(root).StartsWith(cache + Path.DirectorySeparatorChar), "runtime backups share canonical cache resolver");
            if (OperatingSystem.IsWindows())
                check(HellForgeCacheLocation.Resolve(root.ToUpperInvariant()) == cache, "Windows install identity ignores letter case");
            var unrelated = Path.Combine(area, "other", "Forge");
            check(HellForgeCacheLocation.Resolve(unrelated) == Path.Combine(area, "other", "Clonedivers-HellForge-cache"), "override is limited to its installation");
            foreach (var invalid in new[] { "relative-cache", Path.GetPathRoot(cache)!, root, Path.Combine(root, "cache"), Path.GetDirectoryName(root)!, " " + cache, @"\\server\share\cache", "//server/share/cache", "//?/C:/cache", "//./C:/cache" })
                Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = invalid }), "rejects invalid/overlapping cache: " + invalid);
            if (OperatingSystem.IsWindows())
                Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = cache, [root.ToUpperInvariant()] = cache }), "duplicate Windows installation aliases are rejected");
            Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = null! }), "explicit null override fails closed");
            var file = Path.Combine(area, "file-cache"); File.WriteAllText(file, "fixture");
            Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = file }), "regular file cannot be cache directory");
            // Actual relocation paths are read-only optional witnesses; never create or modify them.
            if (OperatingSystem.IsWindows() && Directory.Exists(@"C:\Users\goode\Clonedivers-QA\export-cache") &&
                (File.GetAttributes(@"D:\Clonedivers-HellForge-cache") & FileAttributes.ReparsePoint) != 0)
            {
                var actual = @"C:\Users\goode\Clonedivers-QA\export-cache";
                check(HellForgeCacheLocation.Resolve(@"D:\HellForge", new Dictionary<string, string> { [@"D:\HellForge"] = actual }) == actual, "actual canonical moved cache passes unchanged guards");
                Refuses(() => HellForgeCacheLocation.Resolve(@"D:\HellForge", new Dictionary<string, string> { [@"D:\HellForge"] = @"D:\Clonedivers-HellForge-cache" }), "actual historical cache junction is rejected");
                Refuses(() => HellForgeCacheLocation.Resolve(@"D:\HellForge", new Dictionary<string, string> { [@"D:\HellForge"] = @"D:\Clonedivers-HellForge-cache\exports\new-cache" }), "linked ancestor is rejected even when leaf does not exist");
                Refuses(() => HostMutatorConfig.GetFilePath(@"D:\Clonedivers-HellForge-cache\exports\fixture"),
                    "Host option paths reject a linked ancestor before directory creation");
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", @"D:\Clonedivers-HellForge-cache\nonexistent-review-preferences.json");
                Refuses(() => HellForgeCacheLocation.Resolve(root), "linked preferences ancestor is rejected before fallback");
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefs);
            }
            // Relocated cache transactions: completed records must not block launch, pending records preserve recovery, external non-backups paths stay rejected.
            var client = new HellForgeClient(root);
            var oldCache = Path.Combine(area, "old-cache");
            var oldPackBackup = Path.Combine(oldCache, "backups", "20261203T000000Z");
            var oldGameplayBackup = Path.Combine(oldCache, "backups", "gameplay-20261203T000000Z");
            Directory.CreateDirectory(Path.GetDirectoryName(client.PackIntentPath)!);
            var zeroSha = new string('a', 64);
            File.WriteAllText(client.PackIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = oldPackBackup, Mode = "clonedivers", BeforeSha256 = zeroSha, State = "applied" }));
            check(client.InterruptedPackProblem() is null, "completed pack transaction from relocated cache does not block launch");
            File.WriteAllText(client.PackIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = Path.Combine(area, "evil", "20261203T000000Z"), Mode = "clonedivers", BeforeSha256 = zeroSha, State = "applied" }));
            check(client.InterruptedPackProblem() is not null, "non-backups external pack transaction path is still rejected");
            var relocatedPackDir = Path.Combine(cache, "backups", "20261203T000000Z");
            Directory.CreateDirectory(relocatedPackDir);
            File.WriteAllText(Path.Combine(relocatedPackDir, "before.json"), "{}");
            File.WriteAllText(client.PackIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = oldPackBackup, Mode = "clonedivers", BeforeSha256 = zeroSha, State = "pending" }));
            check(client.InterruptedPackProblem()?.Contains(relocatedPackDir, StringComparison.OrdinalIgnoreCase) == true, "pending pack transaction remaps to relocated backup for recovery");
            File.WriteAllText(Path.Combine(relocatedPackDir, "outcome.json"), """{"outcome":"applied"}""");
            ForgeDiskManager.CleanSafeFilesSync(root);
            check(File.Exists(Path.Combine(relocatedPackDir, "before.json")), "Relocated pending backup survives cleanup despite a stale completed outcome");
            File.Delete(client.PackIntentPath);
            var gameplayIntentPath = client.PackIntentPath + ".gameplay.json";
            File.WriteAllText(gameplayIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = oldGameplayBackup, Catalog = "build25480438-r17", SnapshotSha256 = zeroSha, State = "applied" }));
            check(client.InterruptedGameplayProblem() is null, "completed gameplay transaction from relocated cache does not block launch");
            File.WriteAllText(gameplayIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = Path.Combine(area, "evil", "gameplay-20261203T000000Z"), Catalog = "build25480438-r17", SnapshotSha256 = zeroSha, State = "applied" }));
            check(client.InterruptedGameplayProblem() is not null, "non-backups external gameplay transaction path is still rejected");
            var relocatedGameplayDir = Path.Combine(cache, "backups", "gameplay-20261203T000000Z");
            Directory.CreateDirectory(relocatedGameplayDir);
            File.WriteAllText(gameplayIntentPath, JsonSerializer.Serialize(new { Format = 1, Root = root, Backup = oldGameplayBackup, Catalog = "build25480438-r17", SnapshotSha256 = zeroSha, State = "pending" }));
            check(client.InterruptedGameplayProblem()?.Contains("Recover", StringComparison.OrdinalIgnoreCase) == true, "pending gameplay transaction preserves recovery after cache relocation");
            File.Delete(gameplayIntentPath);
            var transactions = Path.GetDirectoryName(client.PackIntentPath)!;
            Directory.Delete(transactions);
            File.WriteAllText(transactions, "not a directory");
            check(ForgeDiskManager.Analyze(root).ReclaimableBytes == 0 && ForgeDiskManager.CleanSafeFilesSync(root) == 0 &&
                File.Exists(Path.Combine(relocatedPackDir, "before.json")), "An unreadable transaction tree blocks deletion of recovery material");
            File.Delete(transactions);
            Directory.CreateDirectory(transactions);

            Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = Path.Combine(file, "child") }),
                "A regular file cannot stand in for a cache ancestor");
            Refuses(() => HellForgeCacheLocation.Resolve(root, new Dictionary<string, string> { [root] = Path.Combine(cache, "..", "other") }),
                "Parent traversal cannot bypass a linked or overlapping cache ancestor");
            check(HellForgeCacheLocation.Resolve(root + Path.DirectorySeparatorChar) == cache &&
                  HellForgeCacheLocation.Resolve(Path.Combine(root, ".")) == cache, "Trailing separators and a current-directory suffix keep cache identity");
            check(ForgeDiskManager.ReportBytes((Int128)long.MaxValue + 1) == long.MaxValue &&
                  ForgeDiskManager.ReportBytes(ulong.MaxValue) == long.MaxValue &&
                  ForgeDiskManager.ReportBytes(-1) == 0, "Disk reports clamp unsigned volume sizes and signed totals without wrapping");

            var moved = Path.Combine(area, "moved");
            File.WriteAllText(Path.Combine(cache, "a.blob"), "first");
            var last = Path.Combine(cache, "z.blob");
            File.WriteAllText(last, "last");
            var originalPrefs = File.ReadAllBytes(prefs);
            void FailedMove(Func<string, long> capacity, string message)
            {
                bool refused = false;
                try { HellForgeCacheLocation.Relocate(root, moved, default, capacity); }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { refused = true; }
                check(refused && File.ReadAllBytes(prefs).SequenceEqual(originalPrefs) && !Directory.Exists(moved) &&
                    !Directory.EnumerateDirectories(area, ".relocate-*").Any() && File.ReadAllText(Path.Combine(cache, "a.blob")) == "first",
                    message);
            }
            FailedMove(_ => 1, "Insufficient capacity leaves the current cache and preferences intact");
            FailedMove(_ => -1, "A negative free-space reading fails closed");
            FailedMove(_ => throw new IOException("Unavailable mount"), "Inaccessible destination leaves no staging tree");
            using (File.Open(last, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                FailedMove(_ => long.MaxValue, "A locked final blob rolls back the entire staged cache");
            File.SetAttributes(prefs, FileAttributes.ReadOnly);
            try { FailedMove(_ => long.MaxValue, "A failed preferences commit rolls back a verified destination"); }
            finally { File.SetAttributes(prefs, FileAttributes.Normal); }
            Refuses(() => HellForgeCacheLocation.Relocate(root, Path.Combine(cache, "recursive"), default), "Cannot relocate a cache inside itself");
            using (var cancel = new CancellationTokenSource())
            {
                bool canceled = false;
                try { HellForgeCacheLocation.Relocate(root, moved, cancel.Token, _ => { cancel.Cancel(); return long.MaxValue; }); }
                catch (OperationCanceledException) { canceled = true; }
                check(canceled && !Directory.Exists(moved) && !Directory.EnumerateDirectories(area, ".relocate-*").Any() &&
                      File.ReadAllBytes(prefs).SequenceEqual(originalPrefs), "Cancellation before the first blob leaves no partial relocation");
            }
            HellForgeCacheLocation.Relocate(root, moved, default);
            check(HellForgeCacheLocation.Resolve(root) == moved && File.ReadAllText(Path.Combine(moved, "z.blob")) == "last" &&
                File.Exists(Path.Combine(moved, "backups", "20261203T000000Z", "before.json")) && File.ReadAllText(last) == "last",
                "Verified relocation switches only after all blobs and pending backup bytes are present and preserves rollback source");
            HellForgeCacheLocation.Relocate(root, moved + Path.DirectorySeparatorChar, default);
            check(HellForgeCacheLocation.Resolve(root) == moved, "Repeating a relocation using a directory alias is a no-op");

            File.WriteAllText(prefs, "{ invalid");
            try { HellForgeCacheLocation.Resolve(root); check(false, "malformed preferences fail closed"); }
            catch (JsonException) { check(true, "malformed preferences fail closed"); }
        }
        finally
        {
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", priorPreferences);
            // Retain this tiny fixture for review; no live cache paths were written.
            Console.WriteLine("Cache test fixture: " + area);
        }
    }
}

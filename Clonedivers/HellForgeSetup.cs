using System.Diagnostics;
using System.Security.Cryptography;
using System.Text.Json;

namespace Clonedivers;

internal sealed record ForgeSetupProgress(string Message, long Done = 0, long Total = 0, bool CanCancel = false, string[]? QrRows = null);

/// <summary>Bootstrap the pinned author installer and drive the official game downloader.</summary>
internal static partial class HellForgeSetup
{
    internal const string InstallerUrl = "https://github.com/SkyeShade/HellForge/releases/download/v0.5.0-beta/HellForge-Setup.exe";
    internal const string InstallerSha256 = "9b145622d56afe191724b5af00553f6ffe0ec641dd429fd7839cc4e0b01c677f";
    internal const long InstallerBytes = 543508916;
    internal static string DefaultRoot => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "HellForge");
    internal static string SeparateDefaultRoot()
    {
        var baseRoot = DefaultRoot;
        if (!Directory.Exists(baseRoot) && !File.Exists(baseRoot)) return baseRoot;
        try
        {
            if (Directory.Exists(baseRoot) && !Directory.EnumerateFileSystemEntries(baseRoot).Any()) return baseRoot;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        var user = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        var preferred = Path.Combine(user, "HellForge-Clonedivers");
        if (!Directory.Exists(preferred) && !File.Exists(preferred)) return preferred;
        for (int i = 2; i < 100; i++)
        {
            var candidate = Path.Combine(user, $"HellForge-Clonedivers-{i}");
            if (!Directory.Exists(candidate) && !File.Exists(candidate)) return candidate;
        }
        return preferred;
    }
    static long ReadDriveBytes(string path) => LocalDriveCatalog.TestFreeBytesOverride()
        ?? new DriveInfo(Path.GetPathRoot(Path.GetFullPath(path))!).AvailableFreeSpace;

    internal static long? AvailableDriveBytes(string path)
    {
        try { return ReadDriveBytes(path); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException or System.Security.SecurityException) { return null; }
    }
    internal static string CacheRoot => HellForgePreferences.CustomPreferencesPath() is { } prefs
        ? Path.Combine(Path.GetDirectoryName(prefs)!, "installers")
        : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Clonedivers", "installers");
    internal static string InstallCache(string target) => Path.Combine(HellForgeCacheLocation.Resolve(target), "installers");
    internal static PackFile Installer => new() { Name = "HellForge-Setup.exe", Url = InstallerUrl, Size = InstallerBytes, Sha256 = InstallerSha256 };
    internal static bool SupportsVersion(string version) => HellForgeRelease.Supports(version);

    internal static void EnsureFreshProfileDirectory(string root, HellForgeStatus? status)
    {
        if (status is not { HasRun: false, Running: false, GameCopyReady: true, RunnerReady: true, RecoveryProblem: null, CompatibilityProblem: null } ||
            !string.Equals(status.Root, root, StringComparison.OrdinalIgnoreCase)) return;
        var profile = FileSafety.Child(FileSafety.Child(root, "profiles"), HellForgeAccount.Profile);
        if (Directory.Exists(profile)) return;
        if (File.Exists(profile)) throw new InvalidDataException("A file blocks the Forge profile folder.");
        // Only supply the missing parent of profile.lock. The CLI still has to
        // report a supported default profile before capture can start.
        using var lease = new HellForgeAccount(root).Lease();
        var snapshot = FileSafety.Child(FileSafety.Child(root, "account-snapshot"), HellForgeAccount.Profile);
        if (File.Exists(snapshot) || Directory.Exists(snapshot) && Directory.EnumerateFileSystemEntries(snapshot).Any()) return;
        FileSafety.RejectLinkedAncestors(profile);
        Directory.CreateDirectory(profile);
    }

    internal static string ValidateTarget(string value, IEnumerable<string>? cloudRoots = null)
    {
        if (string.IsNullOrWhiteSpace(value) || !Path.IsPathFullyQualified(value)) throw new InvalidDataException("Choose a full local folder path for Forge.");
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(value));
        if (root.StartsWith(@"\\", StringComparison.Ordinal) || Path.GetDirectoryName(root) is null)
            throw new InvalidDataException("Choose a folder on a local drive, outside Steam and OneDrive.");
        for (var directory = new DirectoryInfo(root); directory != null; directory = directory.Parent)
        {
            FileSafety.RejectLink(directory.FullName);
            if (directory.Name.Equals("steamapps", StringComparison.OrdinalIgnoreCase) || directory.Name.Equals("OneDrive", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Forge needs its own folder outside Steam and OneDrive.");
            if (File.Exists(Path.Combine(directory.FullName, "hellforge-install.json")))
                throw new InvalidDataException("Forge is already installed at or above this folder. Use existing Forge instead of installing another copy inside it.");
        }
        cloudRoots ??= new[] { "OneDrive", "OneDriveConsumer", "OneDriveCommercial" }.Select(Environment.GetEnvironmentVariable).OfType<string>();
        if (cloudRoots.Where(r => !string.IsNullOrWhiteSpace(r)).Any(r => Within(root, Path.TrimEndingDirectorySeparator(Path.GetFullPath(r)))))
            throw new InvalidDataException("Choose a Forge folder outside your cloud-synced folders.");
        if (File.Exists(root)) throw new InvalidDataException("That location is a file. Choose a folder for Forge.");
        return root;
    }

    static bool Within(string path, string parent) => path.Equals(parent, StringComparison.OrdinalIgnoreCase) || path.StartsWith(parent + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    internal static string RequireNewTarget(string root)
    {
        root = ValidateTarget(root);
        if (Directory.Exists(root) && Directory.EnumerateFileSystemEntries(root).Any())
            throw new InvalidDataException("That folder already contains files. Use the existing Forge installation or choose an empty folder; setup will not replace it.");
        return root;
    }

    internal const long SetupBudget = LocalDriveCatalog.DefaultBudgetBytes;
    internal enum SetupPhase { Install, GameCopy, Ready }

    // Keep the measured requirements, never a cached free-space reading or error.
    internal sealed record SetupCapacity(long TargetBytes, string? Cache = null, long CacheBytes = 0)
    {
        internal (string Summary, string? Error) Check(string drive, long? free, Func<string, long?>? cacheAvailable = null)
        {
            static string Shortfall(long bytes) => bytes >= 1L << 30 ? $"{Math.Ceiling(bytes * 10d / (1L << 30)) / 10:0.0} GB"
                : bytes >= 1L << 20 ? $"{Math.Ceiling(bytes / (double)(1L << 20))} MB" : $"{bytes:N0} B";
            if (free is long targetFree && targetFree < TargetBytes)
            {
                var action = $"Free {Shortfall(TargetBytes - targetFree)} more on {drive}";
                return (action, $"{action} for the 70 GB Forge setup budget. {Pack.FormatBytes(targetFree)} available. Saved files are kept for resume.");
            }
            if (Cache != null && (cacheAvailable ?? AvailableDriveBytes)(Cache) is long cacheFree && cacheFree < CacheBytes)
            {
                var action = $"Free {Shortfall(CacheBytes - cacheFree)} more on {Path.GetPathRoot(Cache)}";
                return (action, $"{action} for the Forge installer cache at {Cache}. Then retry setup.");
            }
            return (free is long bytes ? $"{drive} · {Pack.FormatBytes(bytes)} free · OK" : $"Space on {drive} checked during setup", null);
        }

        internal void Require(string drive, long? free, Func<string, long?>? cacheAvailable = null)
        {
            if (Check(drive, free, cacheAvailable).Error is { } error) throw new SetupSpaceException(this, error);
        }
    }

    internal sealed class SetupSpaceException(SetupCapacity capacity, string message) : IOException(message)
    {
        // A cache move or upgrade checked only the cache. Keep the selected drive's
        // measured requirement independent so it survives (or can still be measured).
        internal (SetupCapacity? Target, SetupCapacity? CacheOnly) Requirements(SetupCapacity? reviewed) =>
            capacity.TargetBytes == 0 ? (reviewed, capacity) : (capacity, null);
    }

    static bool SameVolume(string? root, string? cache) => root != null && cache != null &&
        string.Equals(Path.GetPathRoot(root), Path.GetPathRoot(cache), PlatformPaths.Comparison);

    internal static SetupCapacity CapacityFor(SetupPhase phase, long installed = 0, long retained = 0,
        string? cache = null, string? root = null, long installerBytes = InstallerBytes)
    {
        if (phase == SetupPhase.Ready) return new(0);
        long credit = Math.Clamp(installed, 0, SetupBudget);
        if (SameVolume(root, cache) && (phase == SetupPhase.Install || retained == installerBytes)) credit += retained;
        var target = Math.Max(2L << 30, SetupBudget - credit);
        return phase == SetupPhase.Install ? new(target, cache, checked(installerBytes - retained + CacheReserve)) : new(target);
    }

    internal static async Task<SetupCapacity> MeasureCapacityAsync(string root, SetupPhase phase, CancellationToken ct,
        string? cache = null, PackFile? artifact = null)
    {
        if (phase == SetupPhase.Ready) return CapacityFor(phase);
        long installed = phase == SetupPhase.GameCopy
            ? await Task.Run(() => InspectSetupCreditedBytes(root, FileSafety.Child(root, "game"), ct), ct) : 0;
        cache ??= InstallCache(root);
        artifact ??= Installer;
        var retained = phase == SetupPhase.Install || SameVolume(root, cache)
            ? Math.Max(0, await RetainedInstallerAsync(InstallerPath(cache, artifact), artifact, ct)) : 0;
        // SaveLastInstallCache runs before downloading, so its bytes also count on an installer retry.
        if (SameVolume(root, CacheRoot) && string.Equals(ReadLastInstallCache(CacheRoot), cache, PlatformPaths.Comparison))
            installed += System.Text.Encoding.UTF8.GetByteCount(cache);
        return CapacityFor(phase, installed, retained, cache, root, artifact.Size);
    }

    internal static void CheckSetupSpace(long free, string drive) => CapacityFor(SetupPhase.Install).Require(drive, free);

    internal const long CacheReserve = 8L * 1024 * 1024; // backup inventory, recovery record and working space
    internal static string InstallerPath(string cache, PackFile artifact)
    {
        FileSafety.ValidateFile(artifact, named: false);
        HellForgeGameplayCatalog.RejectLinks(cache);
        return FileSafety.Child(cache, "HellForge-Setup-" + artifact.Sha256 + ".exe");
    }

    static async Task<long> RetainedInstallerAsync(string path, PackFile artifact, CancellationToken ct)
    {
        if (!File.Exists(path)) return -1;
        var length = new FileInfo(path).Length;
        return length > artifact.Size || length == artifact.Size &&
            !string.Equals(await HellForgePack.HashAsync(path, ct), artifact.Sha256, StringComparison.OrdinalIgnoreCase) ? -1 : length;
    }

    internal static async Task ReuseInstallerAsync(string oldCache, string cache, PackFile artifact, CancellationToken ct,
        Func<string, long?>? availableBytes = null, bool? sameVolume = null,
        Func<string, string, long, CancellationToken, Task>? copyFile = null)
    {
        var source = InstallerPath(oldCache, artifact); var target = InstallerPath(cache, artifact);
        if (Path.GetFullPath(source).Equals(Path.GetFullPath(target), StringComparison.OrdinalIgnoreCase) || !File.Exists(source)) return;
        HellForgeGameplayCatalog.RejectLinks(source); HellForgeGameplayCatalog.RejectLinks(target);
        using var lease = new FileStream(FileSafety.Child(oldCache, "forge-setup.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var retained = await RetainedInstallerAsync(source, artifact, ct);
        var current = await RetainedInstallerAsync(target, artifact, ct);
        ct.ThrowIfCancellationRequested();
        if (retained < 0 || current >= retained) { File.Delete(source); return; }
        Directory.CreateDirectory(cache);
        if (sameVolume ?? SameVolume(source, target))
            File.Move(source, target, overwrite: true);
        else
        {
            new SetupCapacity(0, cache, retained + CacheReserve).Require(Path.GetPathRoot(cache)!, null, availableBytes);
            var temporary = target + ".migrating"; HellForgeGameplayCatalog.RejectLinks(temporary);
            try
            {
                File.Delete(temporary);
                await (copyFile != null ? copyFile(source, temporary, retained, ct) : HellForgePack.CopyLocalAsync(source, temporary, retained, ct));
                if (await HellForgePack.HashAsync(source, ct) != await HellForgePack.HashAsync(temporary, ct)) throw new IOException("Retained installer changed while moving its cache. Retry setup.");
                File.Move(temporary, target, overwrite: true); File.Delete(source);
            }
            finally { if (File.Exists(temporary)) File.Delete(temporary); }
        }
    }
    static string? ReadLastInstallCache(string stateCache)
    {
        try
        {
            var record = FileSafety.Child(stateCache, "last-install-cache.txt");
            HellForgeGameplayCatalog.RejectLinks(record);
            if (!File.Exists(record) || new FileInfo(record).Length > 4096) return null;
            var path = File.ReadAllText(record).Trim();
            if (string.IsNullOrWhiteSpace(path) || !Path.IsPathFullyQualified(path)) return null;
            path = Path.TrimEndingDirectorySeparator(Path.GetFullPath(path));
            HellForgeGameplayCatalog.RejectLinks(path);
            return path;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
            return null;
        }
    }
    static void SaveLastInstallCache(string stateCache, string cache)
    {
        var record = FileSafety.Child(stateCache, "last-install-cache.txt");
        var temp = record + ".tmp";
        HellForgeGameplayCatalog.RejectLinks(record); HellForgeGameplayCatalog.RejectLinks(temp);
        Directory.CreateDirectory(stateCache);
        try
        {
            File.WriteAllText(temp, Path.TrimEndingDirectorySeparator(Path.GetFullPath(cache)));
            File.Move(temp, record, overwrite: true);
        }
        finally
        {
            try { if (File.Exists(temp)) File.Delete(temp); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
    }
    internal static async Task RequireCacheSpaceAsync(string cache, IEnumerable<PackFile> artifacts, long backupBytes, CancellationToken ct,
        Func<string, long?>? availableBytes = null)
    {
        cache = Path.GetFullPath(cache);
        long needed = checked(backupBytes + CacheReserve);
        foreach (var artifact in artifacts.DistinctBy(a => a.Sha256, StringComparer.OrdinalIgnoreCase))
        {
            ct.ThrowIfCancellationRequested();
            var path = InstallerPath(cache, artifact);
            long retained = Math.Max(0, await RetainedInstallerAsync(path, artifact, ct));
            needed = checked(needed + artifact.Size - retained);
        }
        new SetupCapacity(0, cache, needed).Require(Path.GetPathRoot(cache)!, null, availableBytes);
    }

    internal static async Task<string> DownloadAsync(string cache, IProgress<ForgeSetupProgress>? progress, CancellationToken ct, PackFile? artifact = null)
    {
        artifact ??= Installer;
        HellForgeGameplayCatalog.RejectLinks(cache); Directory.CreateDirectory(cache);
        var path = InstallerPath(cache, artifact);
        progress?.Report(new("Downloading Forge…", CanCancel: true));
        await Pack.DownloadAsync(artifact, path, new DownloadProgress(progress), ct);
        return path;
    }

    sealed class DownloadProgress(IProgress<ForgeSetupProgress>? progress) : IProgress<(long done, long total)>
    {
        public void Report((long done, long total) p) => progress?.Report(new("Downloading Forge…", p.done, p.total, true));
    }

    internal static async Task<string> InstallAsync(string target, IProgress<ForgeSetupProgress>? progress, CancellationToken ct,
        string? cache = null, PackFile? artifact = null, Func<string, string, Task>? unpack = null, Action<string>? spaceCheck = null,
        Func<string, long?>? cacheAvailableBytes = null, string? legacyCache = null, string? defaultRootCache = null)
    {
        target = RequireNewTarget(target);
        if (Game.IsRunning()) throw new InvalidOperationException("Close HD2 before installing Forge. Your current session has not been changed.");
        bool defaultCache = cache == null;
        cache ??= InstallCache(target); artifact ??= Installer;
        HellForgeGameplayCatalog.RejectLinks(cache); Directory.CreateDirectory(cache);
        using var setupLock = new FileStream(FileSafety.Child(cache, "forge-setup.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        if (defaultCache)
        {
            var stateCache = legacyCache ?? CacheRoot;
            var candidates = new List<string> { stateCache, defaultRootCache ?? InstallCache(DefaultRoot) };
            if (ReadLastInstallCache(stateCache) is { } remembered) candidates.Add(remembered);
            foreach (var previous in candidates.Select(p => Path.TrimEndingDirectorySeparator(Path.GetFullPath(p))).Distinct(StringComparer.OrdinalIgnoreCase))
                await ReuseInstallerAsync(previous, cache, artifact, ct, cacheAvailableBytes);
        }
        var capacity = await MeasureCapacityAsync(target, SetupPhase.Install, ct, cache, artifact);
        spaceCheck?.Invoke(target);
        capacity.Require(Path.GetPathRoot(target)!, spaceCheck == null ? ReadDriveBytes(target) : null, cacheAvailableBytes);
        if (defaultCache) SaveLastInstallCache(legacyCache ?? CacheRoot, cache);
        var installer = await DownloadAsync(cache, progress, ct, artifact);
        ct.ThrowIfCancellationRequested();
        if (Game.IsRunning()) throw new InvalidOperationException("HD2 started while downloading. Close it, then retry; the verified installer is saved.");
        RequireNewTarget(target);
        // Lock verified executable bytes against replacement through process exit.
        using var pinned = new FileStream(installer, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (pinned.Length != artifact.Size || !Convert.ToHexString(await SHA256.HashDataAsync(pinned, ct)).Equals(artifact.Sha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Forge installer verification failed. It was not started.");
        ct.ThrowIfCancellationRequested();
        var parent = Path.GetDirectoryName(target)!;
        FileSafety.RejectLink(parent); Directory.CreateDirectory(parent);
        var staging = Path.Combine(parent, Path.GetFileName(target) + ".clonedivers-install-" + Guid.NewGuid().ToString("N"));
        progress?.Report(new("Installing Forge… Please wait for this step to finish."));
        try
        {
            // Official --unpack does not open a window, copy a game, change networking or authenticate.
            await (unpack ?? UnpackAsync)(installer, staging);
            await CreateLayoutAsync(staging, ct);
            HellForgeRelease.SyncShippedBundledMods(staging);
            HellForgeCommands.ValidateRoot(staging);
            using (var marker = JsonDocument.Parse(File.ReadAllText(Path.Combine(staging, "hellforge-install.json"))))
                if (marker.RootElement.GetProperty("buildId").GetString() != HellForgePack.SupportedBuild)
                    throw new InvalidDataException("Installer produced a different game build. Existing installations were not changed.");
            await Task.Run(() => RecordInstalledFiles(staging, ct), ct);
            RequireNewTarget(target);
            if (Directory.Exists(target)) Directory.Delete(target); // only a rechecked empty chosen folder; never recursive
            Directory.Move(staging, target);
        }
        catch (Exception error)
        {
            throw new IOException("Forge installation did not finish. Your existing installations were not replaced. Retry setup; any unfinished files are retained at " + staging + ". " + error.Message, error);
        }
        progress?.Report(new("Forge installed. Getting its supported game copy next."));
        return HellForgeCommands.ValidateRoot(target);
    }

    internal static ProcessStartInfo UnpackStartInfo(string installer, string folder) => new(installer)
    {
        UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Path.GetDirectoryName(installer)!,
        RedirectStandardOutput = true, RedirectStandardError = true, ArgumentList = { "--unpack", folder }
    };

    internal static async Task UnpackAsync(string installer, string folder)
    {
        using var process = Process.Start(UnpackStartInfo(installer, folder)) ?? throw new IOException("Official Forge installer did not start.");
        using var timeout = new CancellationTokenSource(TimeSpan.FromMinutes(5));
        var output = HellForgeCommands.ReadBoundedOutputAsync(process.StandardOutput, 16384, false, timeout.Token);
        var error = HellForgeCommands.ReadBoundedOutputAsync(process.StandardError, 16384, false, timeout.Token);
        var failed = new TaskCompletionSource<Exception>(TaskCreationOptions.RunContinuationsAsynchronously);
        async Task Observe(Task task) { try { await task; } catch (Exception e) { failed.TrySetResult(e); } }
        var readOut = Observe(output); var readError = Observe(error);
        try
        {
            var exited = process.WaitForExitAsync(timeout.Token);
            if (await Task.WhenAny(exited, failed.Task) == failed.Task) throw await failed.Task;
            await exited; await output; var why = await error;
            if (process.ExitCode != 0) throw new IOException("Official installer failed (exit " + process.ExitCode + "). " + why.Trim());
        }
        catch { await HellForgeCommands.StopOwnedCliAsync(process); throw; }
        finally { timeout.Cancel(); await Task.WhenAll(readOut, readError); }
    }
}

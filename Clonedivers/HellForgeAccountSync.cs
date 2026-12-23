using System.Collections.Concurrent;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.Json;

namespace Clonedivers;

// A later poll may withdraw an action, but it must never turn a check or import into a new capture.
internal enum SetupSyncAction { Check, ManagerCleanup, ElevatedCleanup, Import, OpenManager, Capture, DirectSync }

/// <summary>Windows coordinator for the installed official capture proxy. Never manufactures or verifies a seal itself.</summary>
public static class HellForgeAccountSync
{
    static readonly string[] SnapshotFiles = ["real-inventory.json", "progression.json", "seal.json", "snapshot.json"];
    static readonly ConcurrentBag<IDisposable> UnconfirmedProxyLocks = [];
    static readonly HashSet<string> ActiveProxyStages = new(StringComparer.Ordinal);
    static readonly object PruneSync = new();

    internal sealed record Update(AccountSyncPhase Phase, string Detail, int FileIndex = 0, int FileCount = 0);
    const int TimeoutMinutes = 5;
    internal static readonly TimeSpan CleanupTimeout = TimeSpan.FromSeconds(90);
    internal static readonly TimeSpan CaptureTimeout = TimeSpan.FromMinutes(TimeoutMinutes) + CleanupTimeout;
    // v0.5.0-beta Windows self-contained app/capture, including the apphost, deps,
    // runtimeconfig, managed assemblies, hostfxr, hostpolicy and coreclr (191 files).
    const string CaptureManifestSha256 = "BA55822A48032F73E5C2BC40431B4EC5EDE87552B8A7B0832BCA5E4E18C9C740";

    internal static string ProxyPath(string root)
    {
        foreach (var dir in Ancestors(root)) FileSafety.RejectLink(dir);
        return FileSafety.Child(FileSafety.Child(FileSafety.Child(root, "app"), "capture"), "HellForge.CaptureProxy.exe");
    }

    internal static bool Available(string root)
    {
        try { _ = File.GetAttributes(ProxyPath(root)); return true; }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return false; }
        // Only absence permits the manager fallback. The action validates the path again
        // and surfaces any access/link failure rather than throwing from UI rendering.
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException) { return true; }
    }

    internal static SetupSyncAction CleanupAction(bool direct) =>
        direct ? SetupSyncAction.ElevatedCleanup : SetupSyncAction.ManagerCleanup;

    internal static async Task<bool> CleanupOrOpenManagerAsync(string root, SetupSyncAction action, CancellationToken ct,
        Func<string, CancellationToken, Task>? cleanup = null)
    {
        // A missing proxy can downgrade an elevated action. Its appearance cannot grant consent.
        if (action is not (SetupSyncAction.ManagerCleanup or SetupSyncAction.ElevatedCleanup)) return false;
        if (action == SetupSyncAction.ManagerCleanup || !Available(root)) { HellForgeForm.OpenManager(root); return false; }
        await (cleanup ?? CleanupAsync)(root, ct);
        return true;
    }

    internal static ProcessStartInfo CleanupStartInfo(string proxy) => new(proxy)
    {
        Verb = "runas", UseShellExecute = true, WindowStyle = ProcessWindowStyle.Hidden,
        ArgumentList = { "--cleanup" }
    };

    public static Task CleanupAsync(string root, CancellationToken ct) => Task.Run(async () =>
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException();
        ct.ThrowIfCancellationRequested();
        root = HellForgeCommands.ValidateRoot(root);
        var proxy = ProxyPath(root);
        var status = await new HellForgeClient(root, HellForgeForm.CreateCommands(root)).StatusAsync(ct);
        using var lease = new HellForgeAccount(root).Lease();
        if (status.Running || Game.IsRunning() || HellForgeAccount.SessionShimsActive(root) || HellForgeWarbonds.ManagerWindowOpen())
            throw new InvalidOperationException(AccountSyncTracker.CleanupBusy);
        if (!AccountSyncTracker.CleanupPending(HellForgeAccount.CaptureBlock()))
            throw new InvalidOperationException("Cleanup requires an idle game and an interrupted capture.");
        var handles = new List<FileStream>();
        Process? process = null;
        try
        {
            process = StartElevated(root, CleanupStartInfo(proxy), VerifyProxy(root, handles), ct);
            await WaitForProxyAsync(() => process.HasExited, CleanupTimeout);
            VerifyCleanup(process.ExitCode, HellForgeAccount.CaptureBlock());
        }
        catch (IOException error) when (HellForgeAccount.IsSharingViolation(error))
        {
            throw new IOException(AccountSyncTracker.CleanupBusy, error);
        }
        finally { _ = DisposeOrRetainProxy(process, handles, proxy); }
    }, ct);

    internal static void VerifyCleanup(int exitCode, string? block)
    {
        if (exitCode != 0 || block != null)
            throw new IOException($"Networking cleanup could not be confirmed (code {exitCode}). Retry cleanup before launching.");
    }

    internal static HashSet<string> VerifyProxy(string root, List<FileStream> handles)
    {
        var folder = Path.GetDirectoryName(ProxyPath(root))!;
        var manifest = new StringBuilder();
        var entries = Directory.EnumerateFileSystemEntries(folder).ToHashSet(StringComparer.Ordinal);
        foreach (var path in entries.Order(StringComparer.Ordinal))
        {
            FileSafety.RejectLink(path);
            if (Directory.Exists(path)) throw new InvalidDataException("Unexpected capture folder. Repair HellForge before syncing.");
            var stream = File.OpenRead(path);
            handles.Add(stream); // Deny writes and replacement through the elevation prompt.
            manifest.Append(Path.GetFileName(path)).Append(' ').Append(Convert.ToHexString(SHA256.HashData(stream))).Append('\n');
        }
        if (Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(manifest.ToString()))) != CaptureManifestSha256)
            throw new InvalidDataException("The account capture files do not match HellForge 0.5.0-beta. Repair HellForge before syncing.");
        return entries;
    }

    internal static void CheckCapturePaths(string root, HashSet<string> entries, params string[] directories)
    {
        foreach (var directory in directories)
        {
            foreach (var path in Ancestors(directory)) FileSafety.RejectLink(path);
            if (!Directory.Exists(directory)) throw new IOException("Missing account capture directory.");
        }
        var folder = Path.GetDirectoryName(ProxyPath(root))!;
        if (!entries.SetEquals(Directory.EnumerateFileSystemEntries(folder)))
            throw new InvalidDataException("The capture directory changed during account sync. Repair HellForge before syncing.");
    }

    static Process StartElevated(string root, ProcessStartInfo start, HashSet<string> entries, CancellationToken ct, params string[] directories)
    {
        try
        {
            CheckCapturePaths(root, entries, directories);
            start.FileName = ProxyPath(root);
            ct.ThrowIfCancellationRequested();
            return Process.Start(start) ?? throw new IOException("The official capture did not start.");
        }
        catch (Win32Exception e) when (e.NativeErrorCode == 1223)
        { throw new InvalidOperationException("Administrator access was cancelled. Click again to retry.", e); }
    }

    internal static async Task SuperviseAbortedProxyAsync(Func<bool> exited, Action? tryKill, TimeSpan timeout)
    {
        try { if (!exited()) tryKill?.Invoke(); }
        catch (Exception e) when (e is Win32Exception or InvalidOperationException) { }
        if (!exited()) await WaitForProxyAsync(exited, timeout);
    }

    internal static async Task WaitForProxyAsync(Func<bool> exited, TimeSpan timeout, Action<TimeSpan>? poll = null)
    {
        var clock = Stopwatch.StartNew();
        while (!exited())
        {
            if (clock.Elapsed >= timeout)
                throw new TimeoutException("HellForge account sync timed out. Let the proxy finish, then check sync cleanup before retrying.");
            poll?.Invoke(clock.Elapsed);
            await Task.Delay(500);
        }
    }

    internal static Task RunTrackedAsync(string root, IProgress<Update> progress, CancellationToken ct) => Task.Run(async () =>
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Use the native HellForge account sync on this platform.");
        ct.ThrowIfCancellationRequested();
        root = HellForgeCommands.ValidateRoot(root);
        await CaptureAsync(root, ActiveAccount(), progress, ct);
    }, ct);

    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    static int ActiveAccount()
    {
        var raw = Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam\ActiveProcess", "ActiveUser", null);
        return raw is int id && id != 0 ? id : throw new InvalidOperationException("Steam has no signed-in account.");
    }

    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    static async Task CaptureAsync(string root, int id, IProgress<Update> progress, CancellationToken ct)
    {
        var proxy = ProxyPath(root);
        var client = new HellForgeClient(root, HellForgeForm.CreateCommands(root));
        var status = await client.RequireIdleAsync(ct);
        if (status.RecoveryProblem != null || HellForgeSetup.UpgradeProblem(root) != null)
            throw new InvalidOperationException("Recover your interrupted pack change before syncing your account.");
        if (!HellForgeForm.SteamReadyCheck()) throw new InvalidOperationException("Sign in to Steam before syncing your account.");
        if (!File.Exists(proxy)) throw new FileNotFoundException("The installed HellForge account capture is missing. Repair HellForge first.", proxy);
        await client.RequireAccountProfileAsync(ct);
        var account = HellForgeForm.CreateAccount(root);
        using var lease = account.Lease();
        await account.PrepareUnderLeaseAsync(ct);
        await HellForgeWarbonds.CloseIdleManagerAsync(root, status, ct);
        if (Game.IsRunning() || HellForgeWarbonds.ManagerWindowOpen() || HellForgeAccount.SessionShimsActive(root))
            throw new InvalidOperationException("Close HD2 and HellForge before syncing your account.");
        if (HellForgeAccount.CaptureBlock() is { } block) throw new InvalidOperationException(block);
        if (ActiveAccount() != id) throw new InvalidOperationException("The active Steam account changed. Start sync again.");
        ulong steamAccount = 76561197960265728UL + unchecked((uint)id);
        var name = StagePrefix + Guid.NewGuid().ToString("N");
        var snapshots = FileSafety.Child(root, "account-snapshot");
        var logs = FileSafety.Child(root, "logs");
        var stage = FileSafety.Child(snapshots, name);
        var evidence = FileSafety.Child(logs, name);
        int? exitCode = null;
        bool keepEvidence = false;
        var handles = new List<FileStream>();
        Process? process = null;
        RegisterActiveStage(name);
        try
        {
            Directory.CreateDirectory(stage);
            Directory.CreateDirectory(evidence);
            using var identity = WindowsIdentity.GetCurrent();
            var start = CaptureStartInfo(proxy, stage, evidence, FileSafety.Child(snapshots, "seal.key"), steamAccount,
                identity.User?.Value);
            progress.Report(new(AccountSyncPhase.OpenHellForge, "Approve the Windows administrator prompt to sync your HD2 account."));
            var entries = VerifyProxy(root, handles);
            process = StartElevated(root, start, entries, ct, stage, evidence);
            try
            {
                CheckCapturePaths(root, entries, stage, evidence);
            }
            catch
            {
                keepEvidence = true;
                try { await SuperviseAbortedProxyAsync(() => process.HasExited, () => process.Kill(entireProcessTree: true), CaptureTimeout); }
                finally
                {
                    if (process.HasExited)
                    {
                        exitCode = process.ExitCode;
                        try { await WaitForTeardownAsync(Game.IsRunning, HellForgeAccount.CaptureBlock, CancellationToken.None); }
                        catch (IOException) { }
                    }
                }
                throw;
            }
            bool opened = false, seenGame = false;
            Exception? launchError = null;
            // Cancellation stops the Steam handoff, but the proxy still needs time to restore networking.
            try
            {
                await WaitForProxyAsync(() => process.HasExited, CaptureTimeout, elapsed =>
                {
                    if (!opened && launchError == null && !ct.IsCancellationRequested && IsListening(evidence, process.Id))
                    {
                        try
                        {
                            Process.Start(new ProcessStartInfo("steam://rungameid/" + GameLocator.SteamAppId) { UseShellExecute = true })?.Dispose();
                            opened = true;
                        }
                        catch (Exception e) when (e is Win32Exception or InvalidOperationException or IOException or UnauthorizedAccessException)
                        { launchError = e; }
                    }
                    var running = Game.IsRunning();
                    seenGame |= running;
                    progress.Report(WaitingUpdate(elapsed, running, seenGame, launchError != null || ct.IsCancellationRequested));
                });
            }
            catch (TimeoutException)
            {
                keepEvidence = true;
                throw;
            }
            exitCode = process.ExitCode;
            progress.Report(new(AccountSyncPhase.WaitingForCleanup, "Checking that HD2 closed and networking was restored…"));
            if (exitCode == 0)
                await WaitForTeardownAsync(Game.IsRunning, HellForgeAccount.CaptureBlock, ct);
            else if (HellForgeAccount.CaptureBlock() != null)
                throw new IOException("Capture cleanup is incomplete. Use Clean Up Sync before retrying.");
            ct.ThrowIfCancellationRequested();
            if (launchError != null) throw new IOException("Steam could not start HD2. Check Steam and retry sync.", launchError);
            if (exitCode != 0)
                throw new IOException($"Account capture ended with code {exitCode}. Retry Sync. Details in {evidence}");
            if (ActiveAccount() != id) throw new InvalidOperationException("The active Steam account changed during sync. Start sync again.");
            progress.Report(new(AccountSyncPhase.VerifySeal, "Verifying your captured account with HellForge…"));
            CheckCapturePaths(root, entries, stage, evidence);
            await PromoteAsync(root, stage, VerifyStagedAsync, CancellationToken.None, progress);
            progress.Report(new(AccountSyncPhase.ReadyToImport, "Importing your account and opening owned Warbonds…"));
        }
        finally
        {
            bool retained = DisposeOrRetainProxy(
                process,
                handles,
                proxy,
                stageName: name,
                onConfirmedExit: () => CleanAttempts(snapshots, logs, name, exitCode, keepEvidence, keepStage: false)) != null;
            CleanAttempts(snapshots, logs, name, exitCode, keepEvidence, keepStage: retained);
        }
    }

    internal static void ReleaseUnconfirmedProxyLocksForTests()
    {
        lock (PruneSync) ActiveProxyStages.Clear();
        while (UnconfirmedProxyLocks.TryTake(out var disposable))
            disposable.Dispose();
    }

    internal static void RegisterActiveStage(string? stageName)
    {
        if (string.IsNullOrWhiteSpace(stageName)) return;
        lock (PruneSync) ActiveProxyStages.Add(stageName);
    }

    internal static Task? DisposeOrRetainProxy(Process? process, IReadOnlyList<IDisposable> handles,
        string? proxyPath = null, Func<bool>? proxyProbe = null, Func<string?>? blockProbe = null,
        Action? onConfirmedExit = null, string? stageName = null)
    {
        if (process == null)
        {
            foreach (var handle in handles) handle.Dispose();
            return null;
        }
        bool proxyAlive = true;
        int? proxyPid = null;
        try { proxyPid = process.Id; }
        catch (Exception e) when (e is InvalidOperationException or Win32Exception) { }
        try { proxyAlive = !process.HasExited; }
        catch (Exception e) when (e is InvalidOperationException or Win32Exception) { proxyAlive = true; }
        if (proxyAlive)
        {
            RegisterActiveStage(stageName);
            proxyProbe ??= !string.IsNullOrWhiteSpace(proxyPath) ? () => IsProxyExecutableRunning(proxyPath) : null;
            return RetainUntilProxyExit(process, proxyPid, handles, pidProbe: null, blockProbe, proxyProbe, onConfirmedExit, stageName);
        }
        process.Dispose();
        foreach (var handle in handles) handle.Dispose();
        return null;
    }

    internal static bool IsPidRunning(int pid)
    {
        try { using var p = Process.GetProcessById(pid); return true; }
        catch (ArgumentException) { return false; }
        catch (Exception e) when (e is Win32Exception or InvalidOperationException) { return true; }
    }

    internal static bool IsProxyExecutableRunning(string proxyPath)
    {
        var stem = Path.GetFileNameWithoutExtension(proxyPath);
        if (string.IsNullOrWhiteSpace(stem)) return true;
        try
        {
            var procs = Process.GetProcessesByName(stem);
            try { return procs.Length > 0; }
            finally { foreach (var p in procs) p.Dispose(); }
        }
        catch (Exception e) when (e is Win32Exception or InvalidOperationException or PlatformNotSupportedException)
        {
            return true;
        }
    }

    internal static Task RetainUntilProxyExit(Process process, int? pid, IReadOnlyList<IDisposable> handles,
        Func<int, bool>? pidProbe = null, Func<string?>? blockProbe = null, Func<bool>? proxyProbe = null,
        Action? onConfirmedExit = null, string? stageName = null) => Task.Run(async () =>
    {
        pidProbe ??= IsPidRunning;
        blockProbe ??= HellForgeAccount.CaptureBlock;
        bool exitConfirmed = false;
        try
        {
            try { await process.WaitForExitAsync(); exitConfirmed = true; }
            catch (SystemException) { }

            if (!exitConfirmed && pid is int targetPid)
            {
                while (pidProbe(targetPid)) await Task.Delay(500);
                exitConfirmed = true;
            }
            else if (!exitConfirmed && proxyProbe != null)
            {
                while (proxyProbe()) await Task.Delay(500);
                exitConfirmed = true;
            }

            if (exitConfirmed)
            {
                for (int i = 0; i < 60 && blockProbe() != null; i++) await Task.Delay(250);
            }
        }
        finally
        {
            if (exitConfirmed)
            {
                foreach (var handle in handles) handle.Dispose();
                process.Dispose();
                if (onConfirmedExit != null)
                {
                    try { onConfirmedExit(); }
                    catch
                    {
                        if (!string.IsNullOrWhiteSpace(stageName))
                            lock (PruneSync) ActiveProxyStages.Remove(stageName);
                    }
                }
                else if (!string.IsNullOrWhiteSpace(stageName))
                {
                    lock (PruneSync) ActiveProxyStages.Remove(stageName);
                }
            }
            else
            {
                foreach (var handle in handles) UnconfirmedProxyLocks.Add(handle);
                UnconfirmedProxyLocks.Add(process);
            }
        }
    });

    internal static async Task WaitForTeardownAsync(Func<bool> running, Func<string?> block, CancellationToken ct,
        Func<int, CancellationToken, Task>? delay = null)
    {
        delay ??= Task.Delay;
        for (int attempt = 0; running() || block() != null; attempt++)
        {
            if (attempt >= 60)
                throw new IOException("Account capture finished, but HD2 or capture cleanup is still active. Finish cleanup before importing.");
            await delay(250, ct);
        }
    }

    const string StagePrefix = "clonedivers-sync-";
    const string PendingSnapshot = ".snapshot-pending";

    internal static void CleanAttempts(string snapshots, string logs, string name, int? exitCode, bool keepEvidence = false, bool keepStage = false)
    {
        lock (PruneSync)
        {
            if (!keepStage)
                ActiveProxyStages.Remove(name);
            Prune(snapshots, liveProxyCurrent: keepStage, retainCurrent: false);
            Prune(logs, liveProxyCurrent: keepStage, retainCurrent: keepEvidence || exitCode is not null and not 0);
        }

        void Prune(string parent, bool liveProxyCurrent, bool retainCurrent)
        {
            try
            {
                foreach (var dir in Ancestors(parent)) FileSafety.RejectLink(dir);
                var cutoff = DateTime.UtcNow.AddHours(-24);
                var attempts = new DirectoryInfo(parent).EnumerateDirectories(StagePrefix + "*")
                    .Where(d => d.Name.StartsWith(StagePrefix, StringComparison.Ordinal) &&
                        Guid.TryParseExact(d.Name[StagePrefix.Length..], "N", out _) &&
                        !d.Attributes.HasFlag(FileAttributes.ReparsePoint))
                    .OrderByDescending(d => d.LastWriteTimeUtc).ToArray();
                int retained = 0;
                foreach (var dir in attempts)
                {
                    bool isCurrent = dir.Name == name;
                    if ((isCurrent && liveProxyCurrent) || ActiveProxyStages.Contains(dir.Name))
                        continue;
                    if ((!isCurrent || retainCurrent) && dir.LastWriteTimeUtc >= cutoff && retained < 3)
                    {
                        retained++;
                        continue;
                    }
                    try
                    {
                        var path = FileSafety.Child(parent, dir.Name);
                        if (parent == snapshots && Directory.EnumerateFileSystemEntries(path, PendingSnapshot).Any()) continue;
                        Directory.Delete(path, recursive: true);
                    }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
    }

    internal static Update WaitingUpdate(TimeSpan elapsed, bool running, bool seenGame, bool failed)
    {
        if (seenGame && !running) return new(AccountSyncPhase.WaitingForCleanup, $"HD2 closed. Waiting for HellForge to restore networking… {elapsed:m\\:ss} elapsed.");
        var hint = failed ? "Waiting for automatic cleanup. Keep the launcher open."
            : running ? "Pass the HD2 title screen. HellForge will close HD2 after capture."
            : "Waiting for HD2. Check Steam sign-in and update prompts.";
        return new(AccountSyncPhase.LaunchHd2AndPassTitle, $"{hint} {elapsed:m\\:ss} elapsed · {TimeoutMinutes} min timeout.");
    }

    internal static ProcessStartInfo CaptureStartInfo(string proxy, string stage, string evidence, string key, ulong account, string? sid)
    {
        var start = new ProcessStartInfo(proxy) { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden };
        foreach (var value in new[] { "--output", Path.Combine(stage, "real-inventory.json"), "--progression", Path.Combine(stage, "progression.json"),
            "--evidence", evidence, "--seal-key", key, "--steam-account", account.ToString(CultureInfo.InvariantCulture), "--close-game", "--timeout-min", TimeoutMinutes.ToString(CultureInfo.InvariantCulture) })
            start.ArgumentList.Add(value);
        if (!string.IsNullOrWhiteSpace(sid)) { start.ArgumentList.Add("--grant-sid"); start.ArgumentList.Add(sid); }
        return start;
    }

    internal const string IncompleteCapture = "The HD2 capture is incomplete. Retry account sync.";
    internal const string CaptureBusy = "Close HellForge and HD2, then retry sync. Your previous capture is unchanged.";

    internal static bool IsListening(string evidence, int pid)
    {
        try
        {
            var file = FileSafety.Child(evidence, "capture-state.json");
            if (!File.Exists(file) || new FileInfo(file).Length > 64 * 1024) return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(file));
            return doc.RootElement.ValueKind == JsonValueKind.Object &&
                doc.RootElement.TryGetProperty("pid", out var value) && value.ValueKind == JsonValueKind.Number &&
                value.TryGetInt32(out var seen) && seen == pid;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { return false; }
    }

    internal static async Task PromoteAsync(string root, string stage, Func<string, string, CancellationToken, Task> verify, CancellationToken ct,
        IProgress<Update>? progress = null)
    {
        var parent = FileSafety.Child(root, "account-snapshot");
        var name = Path.GetFileName(stage);
        if (!name.StartsWith(StagePrefix, StringComparison.Ordinal) ||
            !string.Equals(Path.GetFullPath(stage), FileSafety.Child(parent, name), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The captured account must be staged inside this installation.");
        foreach (var dir in Ancestors(stage)) FileSafety.RejectLink(dir);
        var verifiedHashes = new Dictionary<string, string>();
        long checkedBytes = 0;
        int itemCount = 0;
        foreach (var part in SnapshotFiles.Take(3))
        {
            ct.ThrowIfCancellationRequested();
            try
            {
                using var stream = File.OpenRead(FileSafety.Child(stage, part));
                var limit = part == "seal.json" ? 64 * 1024 : 64 * 1024 * 1024;
                if (stream.Length == 0 || stream.Length > limit)
                    throw new InvalidDataException(IncompleteCapture);
                verifiedHashes[part] = Convert.ToHexString(SHA256.HashData(stream));
                checkedBytes += stream.Length;
                stream.Position = 0;
                using var data = JsonDocument.Parse(stream);
                if (data.RootElement.ValueKind != JsonValueKind.Object)
                    throw new InvalidDataException(IncompleteCapture);
                if (part == "real-inventory.json")
                {
                    if (!data.RootElement.TryGetProperty("items", out var items) || items.ValueKind != JsonValueKind.Array)
                        throw new InvalidDataException(IncompleteCapture);
                    itemCount = items.GetArrayLength();
                }
            }
            catch (Exception e) when (e is JsonException or FileNotFoundException or DirectoryNotFoundException)
            { throw new InvalidDataException(IncompleteCapture, e); }
            catch (Exception e) when (e is UnauthorizedAccessException || e is IOException io && HellForgeAccount.IsSharingViolation(io))
            { throw new IOException(CaptureBusy, e); }
            progress?.Report(new(AccountSyncPhase.VerifySeal,
                $"Checked {verifiedHashes.Count} of 3 capture files · {Pack.FormatBytes(checkedBytes)}", verifiedHashes.Count, 3));
        }
        ct.ThrowIfCancellationRequested();
        // A temporary profile name points the official verifier at this sibling snapshot and the SAME installation seal key.
        // No default snapshot or player profile is changed before this succeeds.
        progress?.Report(new(AccountSyncPhase.VerifySeal, "Confirming the account seal with HellForge…"));
        await verify(root, FileSafety.Child(FileSafety.Child(root, "profiles"), name), ct);
        if (verifiedHashes.Any(pair => Hash(FileSafety.Child(stage, pair.Key)) != pair.Value))
            throw new InvalidDataException("The capture changed during verification. Sync again.");
        File.WriteAllText(FileSafety.Child(stage, "snapshot.json"), JsonSerializer.Serialize(new
        { capturedUtc = DateTimeOffset.UtcNow, items = itemCount, progression = true }));
        verifiedHashes["snapshot.json"] = Hash(FileSafety.Child(stage, "snapshot.json"));
        ct.ThrowIfCancellationRequested();
        var target = FileSafety.Child(parent, HellForgeAccount.Profile);
        var backup = FileSafety.Child(stage, "previous-snapshot");
        try { PublishSnapshot(stage, target, backup, verifiedHashes); }
        catch (Exception e) when (e is UnauthorizedAccessException || e is IOException io && HellForgeAccount.IsSharingViolation(io))
        { throw new IOException(CaptureBusy, e); }
    }

    static void PublishSnapshot(string stage, string target, string backup, Dictionary<string, string> verifiedHashes)
    {
        Directory.CreateDirectory(target);
        // A shared reader permits backup but can block replacement. Check all four before changing any.
        foreach (var file in SnapshotFiles)
        {
            var old = FileSafety.Child(target, file);
            if (File.Exists(old)) File.Open(old, FileMode.Open, FileAccess.ReadWrite, FileShare.None).Dispose();
        }
        Directory.CreateDirectory(backup);
        foreach (var file in SnapshotFiles)
        {
            var old = FileSafety.Child(target, file);
            if (File.Exists(old)) File.Copy(old, FileSafety.Child(backup, file), false);
        }
        // Protect the rollback copy before the first destructive write. Cleanup may run in a later process.
        var pending = FileSafety.Child(stage, PendingSnapshot);
        File.Open(pending, FileMode.CreateNew, FileAccess.Write, FileShare.None).Dispose();
        bool retainBackup = false;
        int replaced = 0;
        try
        {
            foreach (var file in SnapshotFiles)
            {
                var temporary = FileSafety.Child(target, file + ".sync-tmp");
                try
                {
                    File.Copy(FileSafety.Child(stage, file), temporary, true);
                    if (Hash(temporary) != verifiedHashes[file]) throw new InvalidDataException("The capture changed before installation. Sync again.");
                    File.Move(temporary, FileSafety.Child(target, file), true);
                    replaced++;
                }
                finally { if (File.Exists(temporary)) File.Delete(temporary); }
            }
        }
        catch (Exception writeError)
        {
            try
            {
                // A reader can arrive after the probe. Never roll back an untouched, locked target.
                foreach (var file in SnapshotFiles.Take(replaced))
                {
                    var old = FileSafety.Child(backup, file);
                    if (File.Exists(old)) File.Copy(old, FileSafety.Child(target, file), true);
                    else File.Delete(FileSafety.Child(target, file));
                }
            }
            catch (Exception restoreError)
            {
                // Keep relocation errors inside the recovery failure, never classify them as ordinary contention.
                retainBackup = true;
                string recovery;
                try
                {
                    recovery = FileSafety.Child(Path.GetDirectoryName(stage)!, "clonedivers-restore-" + Path.GetFileName(stage)[StagePrefix.Length..]);
                    Directory.Move(backup, recovery);
                    retainBackup = false;
                }
                catch (Exception moveError)
                {
                    throw new IOException("Account snapshot restore failed. Keep this backup for recovery before syncing again: " + backup,
                        new AggregateException(writeError, restoreError, moveError));
                }
                throw new IOException("Account snapshot restore needs attention. Backup: " + recovery,
                    new AggregateException(writeError, restoreError));
            }
            throw;
        }
        finally
        {
            if (!retainBackup)
            {
                try { File.Delete(pending); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { } // Retain the stage if cleanup is blocked.
            }
        }
    }

    static async Task VerifyStagedAsync(string root, string profile, CancellationToken ct)
    {
        var backend = FileSafety.Child(FileSafety.Child(FileSafety.Child(root, "app"), "backend"), "HellForge.LocalBackend.exe");
        var start = new ProcessStartInfo(backend) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (var arg in new[] { "profile", "import-preview", profile, "starter" }) start.ArgumentList.Add(arg);
        using var doc = JsonDocument.Parse(await HellForgeAccount.RunBackendProcessAsync(start, false, ct));
        if (!doc.RootElement.TryGetProperty("categories", out var categories) || !categories.TryGetProperty("level", out var level) ||
            !level.TryGetProperty("vanilla", out var xp) || xp.ValueKind != JsonValueKind.String || xp.GetString() is null or "not captured")
            throw new InvalidDataException("HellForge could not verify complete account progression. Sync again.");
    }

    static IEnumerable<string> Ancestors(string path)
    {
        for (var dir = new DirectoryInfo(path); dir != null; dir = dir.Parent) yield return dir.FullName;
    }

    static string Hash(string path)
    {
        using var file = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(file));
    }
}

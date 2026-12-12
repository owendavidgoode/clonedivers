using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text.Json;

namespace Clonedivers;

/// <summary>Windows coordinator for the installed official capture proxy. Never manufactures or verifies a seal itself.</summary>
public static class HellForgeAccountSync
{
    static readonly string[] SnapshotFiles = ["real-inventory.json", "progression.json", "seal.json", "snapshot.json"];

    static readonly AccountSyncRequests Requests = new();

    public static async Task RunAsync(string root, IProgress<string>? progress = null, CancellationToken ct = default)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Use the native HellForge account sync on this platform.");
        ct.ThrowIfCancellationRequested();
        root = HellForgeCommands.ValidateRoot(root);
        var account = ActiveAccount();
        var scope = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)).ToUpperInvariant() + "\n" + account.ToString(CultureInfo.InvariantCulture);
        await Requests.RunAsync(scope, token => CaptureAsync(root, account, progress, token), ct);
    }

    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    static int ActiveAccount()
    {
        var raw = Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam\ActiveProcess", "ActiveUser", null);
        return raw is int id && id != 0 ? id : throw new InvalidOperationException("Steam has no signed-in account.");
    }

    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    static async Task CaptureAsync(string root, int id, IProgress<string>? progress, CancellationToken ct)
    {
        foreach (var dir in Ancestors(root)) FileSafety.RejectLink(dir);
        if (Game.IsRunning() || HellForgeWarbonds.ManagerWindowOpen() || HellForgeAccount.SessionShimsActive(root))
            throw new InvalidOperationException("Close HD2 and HellForge before syncing your account.");
        if (HellForgeAccount.CaptureBlock() is { } block) throw new InvalidOperationException(block);
        var status = await new HellForgeClient(root).StatusAsync(ct);
        if (status.Running) throw new InvalidOperationException("Finish the running Forge session before syncing.");
        if (!HellForgeForm.SteamReadyCheck()) throw new InvalidOperationException("Sign in to Steam before syncing your account.");
        if (ActiveAccount() != id) throw new InvalidOperationException("The active Steam account changed. Start sync again.");
        ulong steamAccount = 76561197960265728UL + unchecked((uint)id);
        var proxy = FileSafety.Child(FileSafety.Child(FileSafety.Child(root, "app"), "capture"), "HellForge.CaptureProxy.exe");
        if (!File.Exists(proxy)) throw new FileNotFoundException("The installed HellForge account capture is missing. Repair HellForge first.", proxy);
        var name = "clonedivers-sync-" + Guid.NewGuid().ToString("N");
        var snapshots = FileSafety.Child(root, "account-snapshot");
        var stage = FileSafety.Child(snapshots, name);
        var evidence = FileSafety.Child(FileSafety.Child(root, "logs"), name);
        Directory.CreateDirectory(stage);
        Directory.CreateDirectory(evidence);
        using var lease = new HellForgeAccount(root).Lease();
        ct.ThrowIfCancellationRequested();
        using var identity = WindowsIdentity.GetCurrent();
        var start = CaptureStartInfo(proxy, stage, evidence, FileSafety.Child(snapshots, "seal.key"), steamAccount,
            identity.User?.Value);
        progress?.Report("Approve the Windows administrator prompt to sync your HD2 account.");
        Process process;
        try { process = await Task.Run(() => Process.Start(start) ?? throw new IOException("The official capture did not start."), ct); }
        catch (Win32Exception e) when (e.NativeErrorCode == 1223)
        { throw new InvalidOperationException("Account sync was cancelled at the administrator prompt. Click Sync to retry.", e); }
        using (process)
        {
            bool opened = false;
            // Once elevated, let the official proxy finish its own game/network cleanup, even if the UI closes.
            while (!process.HasExited)
            {
                if (!opened && IsListening(evidence, process.Id))
                {
                    Process.Start(new ProcessStartInfo("steam://rungameid/" + GameLocator.SteamAppId) { UseShellExecute = true })?.Dispose();
                    opened = true;
                    progress?.Report("Pass the normal HD2 title screen. HellForge will close the game after capturing your account.");
                }
                await Task.Delay(500);
            }
            if (process.ExitCode != 0)
                throw new IOException($"Account capture ended with code {process.ExitCode}. Retry Sync; details: {evidence}");
        }
        // capture-state.json is deliberately deleted at shutdown. Exit 0 plus the official backend verifier is authoritative.
        if (Game.IsRunning() || HellForgeAccount.CaptureBlock() is not null)
            throw new IOException("Account capture finished, but HD2 or capture cleanup is still active. Finish cleanup before importing.");
        if (ActiveAccount() != id) throw new InvalidOperationException("The active Steam account changed during sync. Start sync again.");
        progress?.Report("Verifying your captured account with HellForge…");
        await PromoteAsync(root, stage, VerifyStagedAsync, CancellationToken.None);
        progress?.Report("Account capture verified. Importing your account…");
    }

    internal static ProcessStartInfo CaptureStartInfo(string proxy, string stage, string evidence, string key, ulong account, string? sid)
    {
        var start = new ProcessStartInfo(proxy) { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden };
        foreach (var value in new[] { "--output", Path.Combine(stage, "real-inventory.json"), "--progression", Path.Combine(stage, "progression.json"),
            "--evidence", evidence, "--seal-key", key, "--steam-account", account.ToString(CultureInfo.InvariantCulture), "--close-game" })
            start.ArgumentList.Add(value);
        if (!string.IsNullOrWhiteSpace(sid)) { start.ArgumentList.Add("--grant-sid"); start.ArgumentList.Add(sid); }
        return start;
    }

    internal static bool IsListening(string evidence, int pid)
    {
        var file = FileSafety.Child(evidence, "capture-state.json");
        try
        {
            if (!File.Exists(file) || new FileInfo(file).Length > 64 * 1024) return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(file));
            return doc.RootElement.TryGetProperty("pid", out var value) && value.TryGetInt32(out var seen) && seen == pid;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { return false; }
    }

    internal static async Task PromoteAsync(string root, string stage, Func<string, string, CancellationToken, Task> verify, CancellationToken ct)
    {
        var parent = FileSafety.Child(root, "account-snapshot");
        var name = Path.GetFileName(stage);
        if (!name.StartsWith("clonedivers-sync-", StringComparison.Ordinal) ||
            !string.Equals(Path.GetFullPath(stage), FileSafety.Child(parent, name), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The captured account must be staged inside this installation.");
        foreach (var dir in Ancestors(stage)) FileSafety.RejectLink(dir);
        foreach (var file in SnapshotFiles.Take(3))
        {
            var path = FileSafety.Child(stage, file);
            var limit = file == "seal.json" ? 64 * 1024 : 64 * 1024 * 1024;
            if (!File.Exists(path) || new FileInfo(path).Length > limit) throw new InvalidDataException("The capture is incomplete or oversized. Sync again.");
        }
        var verifiedHashes = SnapshotFiles.Take(3).ToDictionary(f => f, f => Hash(FileSafety.Child(stage, f)));
        using var inventory = JsonDocument.Parse(File.ReadAllText(FileSafety.Child(stage, "real-inventory.json")));
        using var progression = JsonDocument.Parse(File.ReadAllText(FileSafety.Child(stage, "progression.json")));
        if (!inventory.RootElement.TryGetProperty("items", out var items) || items.ValueKind != JsonValueKind.Array || progression.RootElement.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException("The capture is missing inventory or progression.");
        // A temporary profile name points the official verifier at this sibling snapshot and the SAME installation seal key.
        // No default snapshot or player profile is changed before this succeeds.
        await verify(root, FileSafety.Child(FileSafety.Child(root, "profiles"), name), ct);
        if (verifiedHashes.Any(pair => Hash(FileSafety.Child(stage, pair.Key)) != pair.Value))
            throw new InvalidDataException("The capture changed during verification. Sync again.");
        File.WriteAllText(FileSafety.Child(stage, "snapshot.json"), JsonSerializer.Serialize(new
        { capturedUtc = DateTimeOffset.UtcNow, items = items.GetArrayLength(), progression = true }));
        verifiedHashes["snapshot.json"] = Hash(FileSafety.Child(stage, "snapshot.json"));
        ct.ThrowIfCancellationRequested();
        var target = FileSafety.Child(parent, HellForgeAccount.Profile);
        var backup = FileSafety.Child(stage, "previous-snapshot");
        Directory.CreateDirectory(target);
        Directory.CreateDirectory(backup);
        foreach (var file in SnapshotFiles)
        {
            var old = FileSafety.Child(target, file);
            if (File.Exists(old)) File.Copy(old, FileSafety.Child(backup, file), false);
        }
        try
        {
            foreach (var file in SnapshotFiles)
            {
                var temporary = FileSafety.Child(target, file + ".sync-tmp");
                File.Copy(FileSafety.Child(stage, file), temporary, true);
                if (Hash(temporary) != verifiedHashes[file]) throw new InvalidDataException("The capture changed before installation. Sync again.");
                File.Move(temporary, FileSafety.Child(target, file), true);
            }
        }
        catch
        {
            foreach (var file in SnapshotFiles)
            {
                var old = FileSafety.Child(backup, file);
                if (File.Exists(old)) File.Copy(old, FileSafety.Child(target, file), true);
                else File.Delete(FileSafety.Child(target, file));
            }
            throw;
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

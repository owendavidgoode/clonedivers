using System.Diagnostics;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace Clonedivers;

public sealed record HellForgeAccountState(bool Captured, bool Imported, string Message);

/// <summary>One-way account import using the installed engine's sealed-snapshot verifier and profile commands.</summary>
public sealed class HellForgeAccount
{
    public const string Profile = "default";
    internal const string ReceiptName = "clonedivers-account-import.json";
    internal const string PendingName = "clonedivers-account-import.pending.json";

    public static bool IsSupportedAccountTemplate(string? template) => template is "starter" or "live-like";
    public static bool TemplateEarnsWarbonds(string? template) =>
        template == null || !(template.Contains("unlock-all", StringComparison.Ordinal) || template == "live-like");

    // File.Exists also returns false for inaccessible files, which must not count as absent.
    static bool Absent(string path)
    {
        try { File.GetAttributes(path); return false; }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return true; }
    }

    public static bool CanPlayWithoutSync(string? root)
    {
        if (string.IsNullOrWhiteSpace(root)) return false;
        try
        {
            var normalized = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
            var app = Path.Combine(normalized, "app");
            if (!File.Exists(Path.Combine(app, "catalogue-default", "progression-data.json")) &&
                !File.Exists(Path.Combine(app, "catalogue-pinned.json"))) return false;
            var account = new HellForgeAccount(normalized);
            // A starter is allowed only before any capture or import.
            return Absent(FileSafety.Child(account.profile, ReceiptName)) &&
                   Absent(FileSafety.Child(account.profile, PendingName)) &&
                   Absent(FileSafety.Child(account.profile, ReceiptName + ".v1.bak")) &&
                   SnapshotFiles.All(name => Absent(FileSafety.Child(account.snapshot, name))) &&
                   account.LatestNativeImport() == null;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            return false;
        }
    }

    public static string ReadProfileTemplateFromDir(string profileDir)
    {
        try
        {
            var launcherPath = FileSafety.Child(profileDir, "launcher.json");
            if (!File.Exists(launcherPath) || new FileInfo(launcherPath).Length > 64 * 1024) return "starter";
            using var doc = JsonDocument.Parse(File.ReadAllText(launcherPath));
            if (doc.RootElement.ValueKind == JsonValueKind.Object &&
                doc.RootElement.TryGetProperty("template", out var prop) &&
                prop.ValueKind == JsonValueKind.String &&
                prop.GetString() is { } t && IsSupportedAccountTemplate(t))
                return t;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidDataException) { }
        return "starter";
    }

    public string ReadProfileTemplate() => ReadProfileTemplateFromDir(profile);
    public bool HasPendingJournal()
    {
        try { return File.Exists(Checked(profile, PendingName, 64 * 1024)); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { return true; }
    }
    sealed record Receipt(
        [property: JsonPropertyName("policy")] string Policy,
        [property: JsonPropertyName("capture")] string Capture,
        [property: JsonPropertyName("importedUtc")] DateTimeOffset ImportedUtc,
        [property: JsonPropertyName("account")] string? Account = null,
        [property: JsonPropertyName("capturedUtc")] DateTimeOffset? CapturedUtc = null);
    sealed record Pending(string Phase, Receipt Receipt, string? BeforeProfileHash, DateTimeOffset? RestoreAtStartUtc = null,
        string? ObservedCapture = null, DateTimeOffset? ObservedCapturedUtc = null,
        string[]? TransientCaptures = null, DateTimeOffset? UncertainSealFloorUtc = null, DateTime? UncertainWriteUtc = null,
        string? Stage = null, Receipt? PriorReceipt = null, string? ResultHash = null,
        Dictionary<string, string>? Backups = null, string? PolicyHash = null, string? RestoreSetHash = null);
    internal sealed record VerifiedCapture(string Key, string Account, DateTimeOffset CapturedUtc, DateTime SealWrittenUtc,
        string Template, string? ProfileHash, string? MetadataHash);
    sealed record RestorePoint(DateTimeOffset Utc, DateTime WrittenUtc, string SetHash, bool BackedUpStagedProfile);
    internal Func<DateTimeOffset> UtcNow { get; init; } = () => DateTimeOffset.UtcNow;
    readonly string root, profile, snapshot;
    readonly Func<IReadOnlyList<string>, CancellationToken, Task<string>> backend;

    public static string? CaptureBlock()
    {
        var captures = OperatingSystem.IsLinux() ? Process.GetProcesses() : Process.GetProcessesByName("HellForge.CaptureProxy");
        try
        {
            foreach (var process in captures)
                try { if (!process.HasExited && (!OperatingSystem.IsLinux() || process.ProcessName.StartsWith("HellForge.Capt", StringComparison.Ordinal)))
                    return "Account sync is still running. Finish the normal HD2 login and let HellForge finish capture cleanup before launching."; }
                catch (InvalidOperationException) { }
        }
        finally { foreach (var process in captures) process.Dispose(); }
        var customHosts = HellForgePreferences.CustomPreferencesPath() != null
            ? Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_HOSTS") : null;
        var hosts = !string.IsNullOrWhiteSpace(customHosts) ? Path.GetFullPath(customHosts.Trim())
            : OperatingSystem.IsLinux() ? "/etc/hosts" : Path.Combine(Environment.SystemDirectory, "drivers", "etc", "hosts");
        if (!string.IsNullOrWhiteSpace(customHosts)) FileSafety.RejectLink(hosts);
        if (File.Exists(hosts) && File.ReadLines(hosts).Any(line => line.Contains("# HellForge-CaptureProxy", StringComparison.OrdinalIgnoreCase)))
            return "Account sync cleanup is pending. Open HellForge > Profile > Account sync > Clean up before launching.";
        return null;
    }

    /// <summary>True while HellForge has swapped game/bin DLLs (e.g. steam_api64.dll) for session SDK shims.</summary>
    public static bool SessionShimsActive(string root, DateTime? utcNow = null)
    {
        if (string.IsNullOrWhiteSpace(root)) return false;
        try
        {
            var normalized = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
            var cloudOrig = Path.Combine(normalized, "game", "bin", "steam_api64_hellforge.dll");
            if (File.Exists(cloudOrig)) return true;

            var shims = Path.Combine(normalized, "temp", "sdk-shim-originals");
            if (!Directory.Exists(shims)) return false;
            var files = Directory.GetFiles(shims);
            if (files.Length == 0) return false;

            // PlaySession.SwapStandIns uses File.Copy (preserving original Nov 4 mtime) and RestoreStandIns leaves
            // temp/sdk-shim-originals on disk. When game/bin/steam_api64.dll exists, compare byte length & SHA-256 directly.
            var savedSteam = Path.Combine(shims, "steam_api64.dll");
            var liveSteam = Path.Combine(normalized, "game", "bin", "steam_api64.dll");
            if (File.Exists(savedSteam) && File.Exists(liveSteam))
            {
                var savedInfo = new FileInfo(savedSteam);
                var liveInfo = new FileInfo(liveSteam);
                if (savedInfo.Length != liveInfo.Length) return true;
                // Both files normally remain after cleanup. Avoid two whole DLL allocations per idle refresh.
                static byte[] HashFile(string path)
                {
                    using var stream = File.OpenRead(path);
                    return SHA256.HashData(stream);
                }
                var savedHash = HashFile(savedSteam);
                var liveHash = HashFile(liveSteam);
                return !savedHash.AsSpan().SequenceEqual(liveHash);
            }

            // Fallback for bare test fixtures without game/bin/steam_api64.dll: check 3-minute freshness window.
            var newestUtc = files.Max(File.GetLastWriteTimeUtc);
            var now = utcNow ?? DateTime.UtcNow;
            return now - newestUtc < TimeSpan.FromMinutes(3);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
    }

    internal static bool IsTransientReviewError(Exception error, string root)
    {
        if (error is TimeoutException) return true;
        if (!string.IsNullOrWhiteSpace(root) && SessionShimsActive(root)) return true;
        var msg = error.Message ?? "";
        return msg.Contains("supported build's own steam_api64.dll", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("still running in the Wine prefix", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("Another launcher is reviewing", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("being used by another process", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("process cannot access the file", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("profile.lock", StringComparison.OrdinalIgnoreCase) ||
               msg.Contains("timed out", StringComparison.OrdinalIgnoreCase);
    }

    public bool HasAutoApplyEnabled()
    {
        try
        {
            var path = Checked(profile, "account-import.json", 64 * 1024);
            if (!File.Exists(path)) return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(path));
            return doc.RootElement.ValueKind == JsonValueKind.Object &&
                doc.RootElement.TryGetProperty("autoApply", out var flag) &&
                flag.ValueKind == JsonValueKind.True;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException) { return false; }
    }

    /// <summary>Turns off HellForge's native autoApply before Clonedivers opens Sync so native imports cannot race ahead of Clonedivers' freshness check.</summary>
    public bool DisableAutoApply()
    {
        using var operation = Lease();
        return DisableAutoApplyCore();
    }

    bool DisableAutoApplyCore()
    {
        FileSafety.RejectLinkedAncestors(profile);
        FileSafety.RejectLink(profile);
        if (File.Exists(profile)) throw new InvalidDataException("A file blocks the Forge profile folder.");
        if (!Directory.Exists(profile)) return false;
        using var native = LockProfile();
        var path = Checked(profile, "account-import.json", 64 * 1024);
        if (!File.Exists(path)) return false;
        JsonObject? obj;
        try { obj = JsonNode.Parse(File.ReadAllText(path)) as JsonObject; }
        catch (JsonException) { return false; }
        if (obj == null || obj["autoApply"]?.GetValueKind() != JsonValueKind.True) return false;
        RequireCaptureIdle();
        obj["autoApply"] = false;
        var temporary = Checked(profile, "account-import.json.tmp", 64 * 1024);
        File.WriteAllText(temporary, obj.ToJsonString(HellForgePack.Json));
        File.Move(temporary, path, true);
        return true;
    }

    public HellForgeAccount(string root, Func<IReadOnlyList<string>, CancellationToken, Task<string>>? backend = null)
    {
        this.root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        profile = FileSafety.Child(FileSafety.Child(this.root, "profiles"), Profile);
        snapshot = FileSafety.Child(FileSafety.Child(this.root, "account-snapshot"), Profile);
        this.backend = backend ?? RunBackendAsync;
    }

    internal string LeasePath
    {
        get
        {
            var identity = OperatingSystem.IsWindows() ? root.ToUpperInvariant() : root;
            var key = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(identity + ":" + Profile))).ToLowerInvariant();
            return Path.Combine(HellForgeCacheLocation.Resolve(root), "accounts", key + ".lock");
        }
    }
    internal FileStream Lease(bool review = false)
    {
        var path = LeasePath;
        FileSafety.RejectLink(path);
        for (var directory = new DirectoryInfo(Path.GetDirectoryName(path)!); directory != null; directory = directory.Parent) FileSafety.RejectLink(directory.FullName);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        try { return new FileStream(path, FileMode.OpenOrCreate, review ? FileAccess.Read : FileAccess.ReadWrite, review ? FileShare.Read : FileShare.None); }
        catch (IOException error) { throw new IOException("Another launcher is reviewing, importing or launching this Forge account. Wait for it to finish; no account changes were started here.", error); }
    }

    // Take after Lease(). The staged backend locks only its private profile.
    FileStream LockProfile(bool importing = false)
    {
        try
        {
            var lockPath = FileSafety.Child(profile, "profile.lock");
            FileSafety.RejectLinkedAncestors(profile);
            if (File.Exists(profile)) throw new InvalidDataException("A file blocks the Forge profile folder.");
            if (importing) Directory.CreateDirectory(profile);
            return new(lockPath, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        }
        catch (IOException error) when (IsSharingViolation(error))
        {
            // The caller holds the account lease. Only promise a saved capture after checking it.
            var message = importing ? LocalCaptureIntact() ? AccountSyncTracker.ImportBusy : AccountSyncTracker.CloseForImport
                : "Close HellForge and Helldivers 2, then retry account sync.";
            throw new IOException(message, error);
        }
    }

    internal static bool IsSharingViolation(IOException error) => OperatingSystem.IsWindows()
        ? (error.HResult & 0xffff) is 32 or 33
        : OperatingSystem.IsLinux() && error.HResult == 11; // EAGAIN

    string Checked(string folder, string name, long limit = 64 * 1024 * 1024)
    {
        var path = FileSafety.Child(folder, name);
        if (File.Exists(path) && new FileInfo(path).Length > limit) throw new InvalidDataException("Account import file is oversized.");
        return path;
    }

    // A cache key is only a partition for reusing an already verified UI review. Include the
    // sealed capture bytes so an equal-size replacement with a preserved mtime is still new.
    // A missing platform identity must never inherit the previous user's review or pending work.
    internal string? ReviewOwner(string? user)
    {
        if (string.IsNullOrWhiteSpace(user) || user.Trim() == "0") return null;
        var identity = (OperatingSystem.IsWindows() ? root.ToUpperInvariant() : root) + "\n" +
                       user.Trim() + "\n" + (CaptureKey() ?? "absent");
        return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(identity)));
    }

    internal string? TryReviewOwner(string? user)
    {
        try { return ReviewOwner(user); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
        { return null; }
    }

    string? CaptureKey() => CaptureKey(snapshot, out _);

    string? CaptureKey(string folder, out byte[]? sealBytes)
    {
        sealBytes = null;
        var metadata = Checked(folder, "snapshot.json", 64 * 1024);
        var inventory = Checked(folder, "real-inventory.json");
        var progression = Checked(folder, "progression.json");
        var seal = Checked(folder, "seal.json", 64 * 1024);
        if (!new[] { metadata, inventory, progression, seal }.All(File.Exists)) return null;
        using var meta = File.OpenRead(metadata);
        using var items = File.OpenRead(inventory);
        using var progress = File.OpenRead(progression);
        using var identity = File.OpenRead(seal);
        return CaptureKey(meta, items, progress, identity, out sealBytes);
    }

    static string? CaptureKey(Stream metadata, Stream inventory, Stream progression, Stream seal, out byte[]? sealBytes)
    {
        sealBytes = null;
        using var info = JsonDocument.Parse(metadata);
        if (!HasProgression(info.RootElement)) return null;
        // This identifies a capture; it never substitutes for the official backend's account/PC seal verification.
        sealBytes = ReadSeal(seal);
        return CaptureKeyFromHashes(SHA256.HashData(inventory), SHA256.HashData(progression), SHA256.HashData(sealBytes));
    }

    static bool HasProgression(JsonElement metadata) => metadata.ValueKind == JsonValueKind.Object &&
        metadata.TryGetProperty("progression", out var flag) && flag.ValueKind == JsonValueKind.True;

    static byte[] ReadSeal(Stream seal)
    {
        var length = seal.Length;
        if (length > 64 * 1024) throw new InvalidDataException("Account seal is oversized.");
        var bytes = new byte[length];
        seal.ReadExactly(bytes);
        return bytes;
    }

    internal static string CaptureKeyFromHashes(byte[] inventory, byte[] progression, byte[] seal)
    {
        byte[] combined = [.. inventory, .. progression, .. seal];
        return Convert.ToHexString(SHA256.HashData(combined)).ToLowerInvariant();
    }

    const string ImportPrefix = ".clonedivers-import-";
    const string PreviewPrefix = ".clonedivers-preview-";
    static readonly string[] SnapshotFiles = ["snapshot.json", "real-inventory.json", "progression.json", "seal.json"];
    static bool StageName(string name, string prefix) => name.StartsWith(prefix, StringComparison.Ordinal) &&
        Guid.TryParseExact(name.AsSpan(prefix.Length), "N", out _);

    string StagePath(string parent, string name) => FileSafety.Child(FileSafety.Child(root, parent), name);

    static void RemoveStage(string path)
    {
        FileSafety.RejectLink(path);
        if (!Directory.Exists(path)) return;
        // Validate the entire tree before recursive deletion. Never traverse a link.
        var stack = new Stack<string>();
        stack.Push(path);
        while (stack.TryPop(out var folder))
            foreach (var entry in Directory.EnumerateFileSystemEntries(folder))
            {
                FileSafety.RejectLink(entry);
                if (Directory.Exists(entry)) stack.Push(entry);
            }
        if (!OperatingSystem.IsWindows()) File.SetUnixFileMode(path, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
        Directory.Delete(path, true);
    }

    // Exclusive lease only. Shared previews use unique names and remove only their own files.
    Pending? CleanStaged(Pending? pending, RestorePoint? restore)
    {
        if (pending is { Phase: "started", Stage: not null } && !RestoredSince(pending, restore))
        {
            if (ProfileHash() != pending.BeforeProfileHash || ReadReceipt() != pending.PriorReceipt)
                throw new InvalidDataException("The character changed during an interrupted import. Review the profile backups.");
            File.Delete(Checked(profile, PendingName));
            pending = null;
        }
        foreach (var parent in new[] { "profiles", "account-snapshot" })
        {
            var directory = FileSafety.Child(root, parent);
            if (!Directory.Exists(directory)) continue;
            foreach (var path in Directory.EnumerateDirectories(directory, ".clonedivers-*"))
            {
                var name = Path.GetFileName(path);
                if ((StageName(name, ImportPrefix) || StageName(name, PreviewPrefix)) && name != pending?.Stage)
                    RemoveStage(path);
            }
        }
        return pending;
    }

    // The backend derives its snapshot from the profile's parent and leaf. The
    // paired directories hold independent copies, never links to the live files.
    sealed class Stage(HellForgeAccount account, bool importing) : IDisposable
    {
        public readonly string Name = (importing ? ImportPrefix : PreviewPrefix) + Guid.NewGuid().ToString("N");
        public string ProfilePath => account.StagePath("profiles", Name);
        public string SnapshotPath => account.StagePath("account-snapshot", Name);
        public DateTime SealWrittenUtc { get; private set; }
        public string? BeforeHash { get; private set; }
        public bool KeepResult;
        readonly List<FileStream> pins = [];
        const UnixFileMode Private = UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute;

        public void Prepare(CancellationToken ct, IProgress<OperationProgress>? progress)
        {
            foreach (var folder in new[] { ProfilePath, SnapshotPath })
            {
                if (OperatingSystem.IsWindows()) Directory.CreateDirectory(folder);
                else Directory.CreateDirectory(folder, Private);
            }
            long copied = 0;
            int index = 0;
            foreach (var name in SnapshotFiles)
            {
                ct.ThrowIfCancellationRequested();
                var limit = name is "seal.json" or "snapshot.json" ? 64 * 1024 : 64 * 1024 * 1024;
                using var source = File.OpenRead(account.Checked(account.snapshot, name, limit));
                if (name == "seal.json") SealWrittenUtc = File.GetLastWriteTimeUtc(source.SafeFileHandle);
                var copy = FileSafety.Child(SnapshotPath, name);
                using (var target = new FileStream(copy, FileMode.CreateNew, FileAccess.Write)) source.CopyTo(target);
                if (OperatingSystem.IsWindows()) pins.Add(File.OpenRead(copy));
                else File.SetUnixFileMode(copy, UnixFileMode.UserRead);
                copied += source.Position;
                progress?.Report(new("Preparing account files", $"{Pack.FormatBytes(copied)} copied for verification",
                    ++index, SnapshotFiles.Length));
            }
            ct.ThrowIfCancellationRequested();
            if (!OperatingSystem.IsWindows()) File.SetUnixFileMode(SnapshotPath, Private & ~UnixFileMode.UserWrite);
            var character = account.Checked(account.profile, "profile.json");
            if (File.Exists(character)) File.Copy(character, FileSafety.Child(ProfilePath, "profile.json"));
            BeforeHash = account.ProfileHash(ProfilePath);
        }

        public void Dispose()
        {
            foreach (var pin in pins) pin.Dispose();
            RemoveStage(SnapshotPath);
            if (!KeepResult) RemoveStage(ProfilePath);
        }
    }

    static JsonDocument ParseSeal(byte[] bytes)
    {
        using var reader = new StreamReader(new MemoryStream(bytes, writable: false));
        return JsonDocument.Parse(reader.ReadToEnd());
    }

    // JsonDocument can accept an unpaired surrogate escape and throw only when
    // the identity or a payload hash is decoded.
    static bool IsSealDecodingError(Exception e) =>
        e is InvalidOperationException or DecoderFallbackException or FormatException;

    static (ulong Id, DateTimeOffset Utc) SealIdentity(JsonElement seal)
    {
        try
        {
            if (seal.ValueKind != JsonValueKind.Object ||
                !seal.TryGetProperty("steamAccount", out var owner) || owner.ValueKind != JsonValueKind.String ||
                !ulong.TryParse(owner.GetString(), NumberStyles.None, CultureInfo.InvariantCulture, out var id) || id == 0 ||
                !seal.TryGetProperty("capturedUtc", out var captured) || captured.ValueKind != JsonValueKind.String ||
                !captured.TryGetDateTimeOffset(out var utc) || utc == default)
                throw new InvalidDataException("The verified account capture has incomplete identity metadata. Sync again.");
            return (id, utc);
        }
        catch (Exception e) when (IsSealDecodingError(e))
        {
            throw new InvalidDataException("The account seal contains invalid identity data. Sync again.", e);
        }
    }

    // Classic enters on the UI thread. Yield without capturing its context, but
    // keep callers already on a worker (including nested inspections) inline.
    static ConfiguredTaskAwaitable SwitchToWorker() => Task.CompletedTask.ConfigureAwait(
        Thread.CurrentThread.IsThreadPoolThread ? ConfigureAwaitOptions.None : ConfigureAwaitOptions.ForceYielding);

    async Task<VerifiedCapture?> InspectAsync(CancellationToken ct, Stage? import = null, IProgress<OperationProgress>? progress = null)
    {
        await SwitchToWorker();
        ct.ThrowIfCancellationRequested();
        Checked(profile, "profile.json");
        if (SnapshotFiles.Any(name => !File.Exists(Checked(snapshot, name)))) return null;
        using var previewStage = import == null ? new Stage(this, false) : null;
        var stage = import ?? previewStage!;
        stage.Prepare(ct, progress);
        progress?.Report(new("Verifying account", "Checking the sealed inventory and progression…", IsIndeterminate: true));
        ct.ThrowIfCancellationRequested();
        var key = CaptureKey(stage.SnapshotPath, out var bytes);
        if (key == null || bytes == null) return null;
        var template = ReadProfileTemplate();
        ct.ThrowIfCancellationRequested();
        using var preview = JsonDocument.Parse(await backend(["profile", "import-preview", stage.ProfilePath, template], ct));
        ct.ThrowIfCancellationRequested();
        if (!preview.RootElement.TryGetProperty("categories", out var categories) || categories.ValueKind != JsonValueKind.Object ||
            !categories.TryGetProperty("level", out var level) || !level.TryGetProperty("vanilla", out var experience) ||
            experience.ValueKind != JsonValueKind.String || experience.GetString() is null or "not captured")
            throw new InvalidDataException("HellForge returned an incomplete account review. Sync again to capture progression.");
        // The identity and timestamp must come from the same bytes as the reviewed digest.
        using var seal = ParseSeal(bytes);
        var (id, utc) = SealIdentity(seal.RootElement);
        if (CaptureKey() != key || CaptureKey(stage.SnapshotPath, out _) != key)
            throw new InvalidDataException("The account capture changed during verification. Retry after sync finishes.");
        var account = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes("Clonedivers account v1:" + id.ToString(CultureInfo.InvariantCulture)))).ToLowerInvariant();
        return new(key, account, utc, stage.SealWrittenUtc, template, stage.BeforeHash,
            HashFile(Checked(stage.SnapshotPath, "snapshot.json", 64 * 1024)));
    }

    // Caller holds the exclusive account lease across verification and profile replacement.
    internal async Task<(Action Recheck, VerifiedCapture Capture)> VerifyWarbondOwnerAsync(string expectedCapture, CancellationToken ct)
    {
        var receipt = ReadReceipt() ?? throw new InvalidDataException("Import your HD2 account before opening owned Warbonds.");
        var capture = await InspectAsync(ct) ?? throw new InvalidDataException("Sync your complete HD2 account before opening owned Warbonds.");
        void RequireImportedCapture()
        {
            if (capture.Key != expectedCapture || ReadReceipt() != receipt || !State(capture, receipt, ReadPending()).Imported)
                throw new InvalidDataException("The verified capture does not match this character's import. Review account sync before opening Warbonds.");
        }
        RequireImportedCapture();
        return (RequireImportedCapture, capture);
    }

    // Only the immediate display review may reuse the untouched Warbond preview.
    // Re-read receipt, journal and restores under the review lease. Writes and launch always inspect independently.
    internal HellForgeAccountState? ReviewUnchanged(VerifiedCapture capture, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        using var review = Lease(review: true);
        if (capture.ProfileHash == null || capture.ProfileHash != ProfileHash() || capture.Template != ReadProfileTemplate() ||
            capture.Key != CaptureKey() || capture.MetadataHash != HashFile(Checked(snapshot, "snapshot.json", 64 * 1024))) return null;
        return State(capture, ReadReceipt(), ReadPending());
    }

    Receipt? ReadReceipt()
    {
        var path = Checked(profile, ReceiptName, 64 * 1024);
        if (!File.Exists(path)) return null;
        var receipt = JsonSerializer.Deserialize<Receipt>(File.ReadAllText(path), HellForgePack.Json);
        if (receipt == null || !FileSafety.IsSha256(receipt.Capture) || receipt.ImportedUtc == default || receipt.CapturedUtc == DateTimeOffset.MinValue ||
            receipt.Policy is not ("one-way-v1" or "one-way-v2") ||
            receipt.Account != null && !FileSafety.IsSha256(receipt.Account) || receipt.Policy == "one-way-v2" && receipt.Account == null)
            throw new InvalidDataException("The account import receipt is incomplete. Restore its backup before continuing.");
        return receipt;
    }

    Pending? ReadPending()
    {
        var path = Checked(profile, PendingName, 64 * 1024);
        if (!File.Exists(path)) return null;
        using var stream = File.OpenRead(path);
        var pending = JsonSerializer.Deserialize<Pending>(stream, HellForgePack.Json);
        if (pending?.Receipt == null || pending.Phase is not ("started" or "committed") || pending.Receipt.CapturedUtc == DateTimeOffset.MinValue ||
            pending.ObservedCapture != null && (pending.Phase != "started" || !FileSafety.IsSha256(pending.ObservedCapture)) ||
            pending.TransientCaptures is { } samples && (pending.Phase != "started" || samples.Length is 0 or > 64 || samples.Any(key => !FileSafety.IsSha256(key))) ||
            pending.UncertainSealFloorUtc is { } floor && (pending.Phase != "started" || floor == default) ||
            pending.UncertainWriteUtc is { } written && (written == default || written.Kind != DateTimeKind.Utc || pending.UncertainSealFloorUtc == null) ||
            pending.ObservedCapturedUtc != null && (pending.Phase != "started" || pending.ObservedCapturedUtc == DateTimeOffset.MinValue ||
                pending.ObservedCapture == null && pending.UncertainSealFloorUtc == null) ||
            !FileSafety.IsSha256(pending.Receipt.Capture) || !FileSafety.IsSha256(pending.Receipt.Account) || pending.Receipt.ImportedUtc == default)
            throw new InvalidDataException("The pending account import record is incomplete. Review HellForge's profile backups before continuing.");
        var hasOutputs = pending.ResultHash != null || pending.Backups != null || pending.PolicyHash != null;
        if (pending.RestoreSetHash != null && (pending.Stage == null || pending.RestoreAtStartUtc == null || !FileSafety.IsSha256(pending.RestoreSetHash)) ||
            pending.Stage == null && (hasOutputs || pending.PriorReceipt != null) ||
            pending.Stage != null && (!StageName(pending.Stage, ImportPrefix) ||
            pending.Receipt.CapturedUtc == null || pending.Receipt.Policy != "one-way-v1" ||
            pending.BeforeProfileHash != null && !FileSafety.IsSha256(pending.BeforeProfileHash) ||
            pending.PriorReceipt != null && (pending.PriorReceipt.Account != pending.Receipt.Account ||
                pending.Receipt.CapturedUtc <= (pending.PriorReceipt.CapturedUtc ?? pending.PriorReceipt.ImportedUtc)) ||
            pending.Phase == "committed" && (!FileSafety.IsSha256(pending.ResultHash) || !FileSafety.IsSha256(pending.PolicyHash) || pending.Backups == null ||
                pending.Backups.Any(b => !b.Key.EndsWith("-import.json", StringComparison.Ordinal) || !FileSafety.IsSha256(b.Value))) ||
            pending.Phase == "started" && hasOutputs))
            throw new InvalidDataException("Invalid staged account import record. Review the profile backups.");
        return pending;
    }

    RestorePoint? LatestRestore(Pending? pending)
    {
        var folder = FileSafety.Child(profile, "backups");
        if (!Directory.Exists(folder)) return null;
        // A clock rollback can add a restore without advancing the maximum filename date.
        // Keep that maximum for replay checks and identify the full set for staged recovery.
        var files = new SortedDictionary<DateTimeOffset, string>();
        var count = 0;
        foreach (var file in Directory.EnumerateFiles(folder, "*-restore.json"))
        {
            if (++count > 1024) throw new InvalidDataException("Too many profile restore records to review safely.");
            FileSafety.RejectLink(file);
            var name = Path.GetFileNameWithoutExtension(file);
            if (name.Length == 27 && DateTimeOffset.TryParseExact(name[..19], "yyyyMMdd-HHmmss-fff", CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out var utc))
                files[utc] = Path.GetFileName(file);
        }
        if (files.Count == 0) return null;
        var (latest, nameOfLatest) = files.Last();
        var written = File.GetLastWriteTimeUtc(FileSafety.Child(folder, nameOfLatest));
        var setHash = HashBytes(JsonSerializer.SerializeToUtf8Bytes(files.Keys));

        // Older stages recorded only the maximum date. A backdated restore saves
        // the then-live character under a different name, even if its mtime also rolled back.
        bool backedUp = false;
        if (pending is { Stage: not null, RestoreSetHash: null } && pending.RestoreAtStartUtc == latest && files.Count > 1)
        {
            var moved = pending.Phase == "committed" && !File.Exists(Checked(StagePath("profiles", pending.Stage), "profile.json"));
            var expected = moved ? pending.ResultHash : pending.BeforeProfileHash;
            backedUp = expected != null && ProfileHash() is { } live && live != expected &&
                files.Any(file => file.Key != latest && HashFile(Checked(folder, file.Value)) == expected);
        }
        return new(latest, written, setHash, backedUp);
    }
    DateTimeOffset? LatestNativeImport()
    {
        var folder = FileSafety.Child(profile, "backups"); if (!Directory.Exists(folder)) return null;
        DateTimeOffset? latest = null; int count = 0;
        foreach (var file in Directory.EnumerateFiles(folder, "*-import.json"))
        {
            if (++count > 1024) throw new InvalidDataException("Too many native import records to review safely.");
            FileSafety.RejectLink(file); var name = Path.GetFileNameWithoutExtension(file);
            if (name.Length == 26 && DateTimeOffset.TryParseExact(name[..19], "yyyyMMdd-HHmmss-fff", CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out var utc) && (latest == null || utc > latest)) latest = utc;
        }
        return latest;
    }

    void RequireIdentity(Receipt receipt, VerifiedCapture capture)
    {
        if (receipt.Account != null && receipt.Account != capture.Account)
            throw new InvalidDataException("This Forge character belongs to another Steam account. Switch back to its owner; no progress will be merged or replaced.");
        if (receipt.Account == null && receipt.Capture != capture.Key)
            throw new InvalidDataException("This older import receipt must be linked using its original capture before a new capture can be merged. Restore the matching receipt/snapshot backup; no profile was changed.");
        if (receipt.Capture == capture.Key && receipt.CapturedUtc is { } saved && saved != capture.CapturedUtc)
            throw new InvalidDataException("The account receipt timestamp does not match its sealed capture.");
        if (!File.Exists(Checked(profile, "profile.json")))
            throw new InvalidDataException("Your imported Forge character is missing. Restore its profile backup; a starter character will not be created over it.");
    }

    static bool Superseded(Receipt receipt, VerifiedCapture capture)
    {
        // Old bound receipts lack a seal time. Until the next verified import,
        // require a distinct capture to postdate the recorded import.
        return receipt.Capture != capture.Key && capture.CapturedUtc <= (receipt.CapturedUtc ?? receipt.ImportedUtc);
    }

    static bool RestoreChanged(Pending pending, RestorePoint? restore) =>
        restore?.Utc != pending.RestoreAtStartUtc || restore?.BackedUpStagedProfile == true ||
        pending.RestoreSetHash != null && pending.RestoreSetHash != restore?.SetHash;

    static bool RestoredSince(Pending pending, RestorePoint? restore)
    {
        if (restore == null) return false;
        if (pending.Stage != null) return RestoreChanged(pending, restore);
        if (restore.Utc <= pending.RestoreAtStartUtc) return false;
        if (pending.Phase == "committed") return restore.Utc > pending.Receipt.ImportedUtc;
        // Older started journals may have only the import time. Never use the
        // journal file's modification time, which changes on pre-commit rollback.
        var order = pending.UncertainWriteUtc ?? (pending.UncertainSealFloorUtc ?? pending.Receipt.ImportedUtc).UtcDateTime;
        return restore.WrittenUtc > order && (pending.UncertainSealFloorUtc != null || restore.Utc > pending.Receipt.ImportedUtc);
    }

    HellForgeAccountState State(VerifiedCapture capture, Receipt? receipt, Pending? pending, bool forSync = false) =>
        State(capture, receipt, pending, LatestRestore(pending), forSync);

    bool UnprovenAfterInterruption(Pending pending, VerifiedCapture capture, RestorePoint? restore)
    {
        // A crash can leave only the dispatch record, with no observed replacement.
        // Without a restore the interrupted-import branch below blocks recovery.
        if (pending.Stage != null || pending.Phase != "started" || restore == null) return false;
        // Moving an old seal preserves its write time. Copying the bytes changes
        // that time, but cannot advance the verified seal timestamp.
        return capture.SealWrittenUtc <= restore.WrittenUtc ||
            capture.CapturedUtc <= pending.Receipt.ImportedUtc || capture.CapturedUtc <= pending.UncertainSealFloorUtc ||
            capture.CapturedUtc > UtcNow();
    }

    HellForgeAccountState State(VerifiedCapture capture, Receipt? receipt, Pending? pending, RestorePoint? restore, bool forSync = false)
    {
        var restored = restore?.Utc;
        var restoredPending = pending != null && RestoredSince(pending, restore);
        if (pending is { Stage: not null })
        {
            if (pending.Receipt.Account != capture.Account || receipt != pending.PriorReceipt && receipt != pending.Receipt)
                throw new InvalidDataException("The pending import belongs to another account or character.");
            // A newer restore supersedes the staged result, but not its owner or capture watermark.
            if (!restoredPending)
                return new(true, false, pending.Phase == "committed" ? "Apply HD2 import to finish saving the verified character."
                    : "The staged import was interrupted. Retry import to start again.");
        }
        if (receipt == null && pending == null && LatestNativeImport() is { } native && capture.CapturedUtc <= native)
            return new(false, false, "This character already has an official Forge import. Sync a fresh HD2 capture before linking it to Clonedivers; its earned Forge progress will be kept and an old capture will not be replayed." +
                (HasAutoApplyEnabled() ? " HellForge auto-apply is enabled; click Sync account again and Clonedivers will turn auto-apply off before capturing." : ""));
        if (receipt != null) RequireIdentity(receipt, capture);
        if (pending != null) RequireIdentity(pending.Receipt, capture);
        // Completing bookkeeping must never move the last consumed seal backwards.
        if (receipt != null && pending is { Phase: "committed" } && pending.Receipt != receipt &&
            (pending.Receipt.CapturedUtc ?? pending.Receipt.ImportedUtc) <= (receipt.CapturedUtc ?? receipt.ImportedUtc))
            throw new InvalidDataException("The committed import journal conflicts with a newer receipt. Review your profile backups.");
        if (capture.CapturedUtc <= restored || receipt != null && Superseded(receipt, capture) ||
            pending != null && (Superseded(pending.Receipt, capture) ||
                (restoredPending && (pending.Receipt.Capture == capture.Key || capture.CapturedUtc <= pending.RestoreAtStartUtc)) ||
                pending.ObservedCapture == capture.Key ||
                pending.TransientCaptures?.Contains(capture.Key) == true || capture.CapturedUtc <= pending.ObservedCapturedUtc ||
                UnprovenAfterInterruption(pending, capture, restore)))
        {
            const string stale = "This capture predates a restore or a newer import. Sync a fresh HD2 capture. Check your system clock if this persists.";
            if (forSync && (pending == null || restoredPending))
                return new(false, false, stale);
            throw new InvalidDataException(stale);
        }
        if (pending != null && !restoredPending)
        {
            // A committed journal only lacks bookkeeping, even after a newer sync; an unknown outcome is never guessed.
            if (pending.Phase == "started") throw new InvalidDataException(pending.Receipt.Capture != capture.Key
                ? "An unfinished account import refers to another capture. Restore a reviewed profile backup in HellForge, then capture your account again before importing."
                : "An earlier account import was interrupted. Restore a reviewed profile backup in HellForge, then sync your account again; the unfinished import will not be replayed automatically.");
            if (receipt != pending.Receipt)
                return new(true, false, "Your account import committed, but its receipt was not saved. Apply HD2 import to finish bookkeeping without importing the account again.");
        }
        if (receipt?.Capture == capture.Key)
            return new(true, true, "HD2 account imported. All three modes share your Forge character. Forge progress saves here; later HD2 syncs merge forward. Super Credits stay in HD2.");
        return new(true, false, "Your HD2 capture is ready. Apply the import to bring over your account; HellForge backs up the local character first.");
    }

    public Task<HellForgeAccountState> ReadAsync(CancellationToken ct = default, bool forSync = false) =>
        ReadAsync(ct, forSync, null);

    // Only an explicit fresh-sync click may replace a damaged local capture.
    // A failed verifier with intact files must never launch Steam instead.
    internal Task<HellForgeAccountState> ReviewBeforeCaptureAsync(CancellationToken ct) =>
        ReadAsync(ct, forSync: true, progress: null, allowDamagedCapture: true);

    internal async Task<HellForgeAccountState> ReadAsync(CancellationToken ct, bool forSync, IProgress<OperationProgress>? progress,
        bool allowDamagedCapture = false)
    {
        await SwitchToWorker();
        ct.ThrowIfCancellationRequested();
        using var review = Lease(review: true);
        VerifiedCapture? capture;
        try { capture = await InspectAsync(ct, progress: progress); }
        catch (Exception e) when (allowDamagedCapture && e is (JsonException or InvalidDataException))
        {
            foreach (var name in SnapshotFiles) FileSafety.Child(snapshot, name);
            if (LocalCaptureIntact()) throw;
            return new(false, false, "The saved capture is incomplete. Sync your HD2 account again.");
        }
        return capture != null ? State(capture, ReadReceipt(), ReadPending(), forSync)
            : new(false, false, MissingCaptureMessage());
    }

    // StartAsync already holds the exclusive lease. Never use a cached display review here.
    internal async Task RequireImportedForLaunchAsync(CancellationToken ct)
    {
        var capture = await InspectAsync(ct) ?? throw new InvalidDataException(MissingCaptureMessage());
        var pending = ReadPending();
        if (pending?.Phase == "started")
            throw new InvalidDataException("An account import was interrupted. Review the character before launching.");
        var state = State(capture, ReadReceipt(), pending);
        if (!state.Imported) throw new InvalidOperationException(state.Message);
    }

    // Retry routing only. Intact files still require official verification. If another
    // operation holds the lease, leave retry available until we can inspect the files.
    internal static Task<HellForgeAccountState?> UnusableCaptureAfterFailureAsync(string root) => Task.Run<HellForgeAccountState?>(() =>
    {
        try
        {
            var account = new HellForgeAccount(root);
            using var review = account.Lease(review: true);
            if (account.LocalCaptureIntact()) return null;
            return new(false, false, "No verified capture is available to import. Start a new sync to continue.");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { return null; }
    });

    bool LocalCaptureIntact()
    {
        try
        {
            using var metadata = JsonDocument.Parse(File.ReadAllBytes(Checked(snapshot, "snapshot.json", 64 * 1024)));
            if (!HasProgression(metadata.RootElement)) return false;
            using var seal = ParseSeal(File.ReadAllBytes(Checked(snapshot, "seal.json", 64 * 1024)));
            SealIdentity(seal.RootElement);
            return Matches("real-inventory.json", "inventorySha256", inventory: true) &&
                   Matches("progression.json", "progressionSha256", inventory: false);

            bool Matches(string name, string hashField, bool inventory)
            {
                if (!seal.RootElement.TryGetProperty(hashField, out var hash) || hash.ValueKind != JsonValueKind.String)
                    return false;
                var bytes = File.ReadAllBytes(Checked(snapshot, name));
                if (!Convert.ToHexString(SHA256.HashData(bytes)).Equals(hash.GetString(), StringComparison.OrdinalIgnoreCase))
                    return false;
                using var payload = JsonDocument.Parse(bytes);
                return payload.RootElement.ValueKind == JsonValueKind.Object &&
                       (!inventory || payload.RootElement.TryGetProperty("items", out var items) && items.ValueKind == JsonValueKind.Array);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException ||
                                  IsSealDecodingError(e))
        {
            return false;
        }
    }

    string MissingCaptureMessage()
    {
        var missing = SnapshotFiles.Where(name => !File.Exists(Checked(snapshot, name))).ToArray();
        return "No complete HD2 capture for profile default in " + root + ". " +
            (missing.Length == 0 ? "The capture does not include verified progression. " : "Missing capture files: " + string.Join(", ", missing) + ". ") +
            "Use Sync HD2 account, then HellForge > Profile > Account sync > Sync Inventory. Pass the HD2 title screen and close the game; Clonedivers will finish the requested import after cleanup.";
    }

    void WriteJson(string name, object value) =>
        WriteAtomic(name, JsonSerializer.SerializeToUtf8Bytes(value, HellForgePack.Json));

    void WriteAtomic(string name, byte[] bytes)
    {
        if (bytes.Length > 64 * 1024) throw new InvalidDataException("The account record is oversized.");
        var path = Checked(profile, name, 64 * 1024);
        var temporary = Checked(profile, name + ".tmp", 64 * 1024);
        File.WriteAllBytes(temporary, bytes);
        File.Move(temporary, path, true);
    }

    public async Task BindLegacyReceiptAsync(CancellationToken ct = default)
    {
        ct.ThrowIfCancellationRequested();
        using var operation = Lease();
        await BindBeforeCaptureAsync(ct);
    }

    static void RequireCaptureIdle()
    {
        if (CaptureBlock() is { } block) throw new InvalidOperationException(block);
    }

    // Called with the exclusive account lease, before the only matching seal can be replaced.
    async Task BindBeforeCaptureAsync(CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        RequireCaptureIdle();
        if (ReadReceipt() is not { Account: null } receipt) return;
        var capture = await InspectAsync(ct);
        if (capture == null || capture.Key != receipt.Capture)
            throw new InvalidDataException("Restore the original verified HD2 snapshot to link this older receipt before syncing again.");
        // A post-import restore requires a fresh capture, but the original seal
        // still proves ownership. Binding never grants permission to replay it.
        RequireIdentity(receipt, capture);
        if (ReadPending() is { } pending && !State(capture, receipt, pending).Imported)
            throw new InvalidDataException("Resolve the pending import before linking this older receipt.");
        BindLegacy(receipt, capture);
    }

    internal async Task PrepareForCaptureAsync(CancellationToken ct)
    {
        using var operation = Lease();
        await PrepareUnderLeaseAsync(ct);
    }

    internal async Task PrepareUnderLeaseAsync(CancellationToken ct)
    {
        await BindBeforeCaptureAsync(ct);
        DisableAutoApplyCore();
    }
    void BindLegacy(Receipt receipt, VerifiedCapture capture)
    {
        // The independent seal preview may have overlapped a native capture.
        RequireCaptureIdle();
        var backup = Checked(profile, ReceiptName + ".v1.bak", 64 * 1024);
        if (!File.Exists(backup)) File.Copy(Checked(profile, ReceiptName, 64 * 1024), backup);
        // Extend the receipt without changing its import-policy tag, so the retained1.8.7 fallback still reads it.
        WriteJson(ReceiptName, receipt with { Account = capture.Account, CapturedUtc = capture.CapturedUtc });
    }

    string? ProfileHash(string? folder = null) => HashFile(Checked(folder ?? profile, "profile.json"));

    static string? HashFile(string path)
    {
        if (!File.Exists(path)) return null;
        using var stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    static string HashBytes(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    Dictionary<string, string> StageBackups(string stagedProfile)
    {
        var folder = FileSafety.Child(stagedProfile, "backups");
        var hashes = new Dictionary<string, string>();
        if (!Directory.Exists(folder)) return hashes;
        foreach (var path in Directory.EnumerateFileSystemEntries(folder))
        {
            var name = Path.GetFileName(path);
            if (!name.EndsWith("-import.json", StringComparison.Ordinal) || Directory.Exists(path))
                throw new InvalidDataException("Unexpected account backup output.");
            var hash = HashFile(Checked(folder, name)) ?? throw new InvalidDataException("Missing staged account backup.");
            var target = Checked(FileSafety.Child(profile, "backups"), name);
            if (Directory.Exists(target) || File.Exists(target) && HashFile(target) != hash)
                throw new IOException("An existing backup has the same name. Retry import to create a new backup.");
            hashes.Add(name, hash);
        }
        return hashes;
    }

    // The committed record is the publication decision. Each move can be
    // resumed only if its source or already-published destination still matches.
    void FinishCommit(Pending pending)
    {
        var staged = StagePath("profiles", pending.Stage!);
        var receipt = ReadReceipt();
        if (receipt != pending.Receipt)
        {
            if (receipt != pending.PriorReceipt || RestoreChanged(pending, LatestRestore(pending)))
                throw new InvalidDataException("The account or restore changed during import. Review the profile backups.");
            var source = Checked(staged, "profile.json");
            var target = Checked(profile, "profile.json");
            var move = File.Exists(source);
            if (move ? HashFile(source) != pending.ResultHash || HashFile(target) != pending.BeforeProfileHash
                     : HashFile(target) != pending.ResultHash)
                throw new InvalidDataException("The staged import or character changed. Review the profile backups.");

            var backups = FileSafety.Child(profile, "backups");
            foreach (var (name, hash) in pending.Backups!)
            {
                Directory.CreateDirectory(backups);
                var from = Checked(FileSafety.Child(staged, "backups"), name);
                var to = Checked(backups, name);
                if (File.Exists(from) && !File.Exists(to) && HashFile(from) == hash) File.Move(from, to);
                if (HashFile(to) != hash) throw new InvalidDataException("The account backup is missing or conflicts with an existing backup.");
            }
            var policy = File.ReadAllBytes(Checked(staged, "account-import.json", 64 * 1024));
            if (HashBytes(policy) != pending.PolicyHash) throw new InvalidDataException("The staged import policy changed.");
            WriteAtomic("account-import.json", policy);
            if (move)
            {
                if (HashFile(target) != pending.BeforeProfileHash || HashFile(source) != pending.ResultHash)
                    throw new InvalidDataException("The character changed before import publication.");
                File.Move(source, target, true);
            }
            WriteJson(ReceiptName, pending.Receipt);
        }
        File.Delete(Checked(profile, PendingName));
        RemoveStage(staged);
    }

    public Task ImportAsync(CancellationToken ct = default) => ImportAsync(ct, null);

    internal async Task ImportAsync(CancellationToken ct, IProgress<OperationProgress>? progress)
    {
        await SwitchToWorker();
        ct.ThrowIfCancellationRequested();
        using var operation = Lease();
        using var native = LockProfile(importing: true);
        var pendingBefore = ReadPending();
        var restore = LatestRestore(pendingBefore);
        pendingBefore = CleanStaged(pendingBefore, restore);
        if (pendingBefore is { Phase: "committed", Stage: not null } && !RestoredSince(pendingBefore, restore))
        {
            FinishCommit(pendingBefore);
            RemoveStage(StagePath("account-snapshot", pendingBefore.Stage));
            return;
        }
        using var stage = new Stage(this, true);
        var capture = await InspectAsync(ct, stage, progress) ?? throw new InvalidOperationException("Sync your complete HD2 account before importing.");
        var receiptBefore = ReadReceipt();
        var restored = restore?.Utc;
        var state = State(capture, receiptBefore, pendingBefore, restore);
        if (!state.Captured) throw new InvalidOperationException(state.Message);
        if (pendingBefore is { Phase: "committed", Stage: null } && pendingBefore.Receipt == receiptBefore)
        {
            // Receipt saved; only the journal delete was lost.
            File.Delete(Checked(profile, PendingName, 64 * 1024));
            pendingBefore = null;
        }
        if (state.Imported)
        {
            if (receiptBefore?.Account == null && receiptBefore != null) BindLegacy(receiptBefore, capture);
            return; // Never reapply a stale capture over currencies spent in Forge.
        }
        if (pendingBefore is { Phase: "committed", Stage: null } && !RestoredSince(pendingBefore, restore))
        {
            WriteJson(ReceiptName, pendingBefore.Receipt);
            File.Delete(Checked(profile, PendingName, 64 * 1024));
            return;
        }
        var key = capture.Key;
        var settings = Checked(profile, "account-import.json", 64 * 1024);
        var first = receiptBefore == null;
        var adoptingNative = first && LatestNativeImport() != null;
        // Initial import takes account values; later captures preserve earned Forge progress. No unlock-all choice.
        var categories = new Dictionary<string, object>();
        foreach (var (id, rule) in new[] {
            ("level", first && !adoptingNative ? "Vanilla" : "Higher"), ("warbondItems", "Merge"),
            ("armory", first && !adoptingNative ? "Vanilla" : "Merge"), ("packages", first && !adoptingNative ? "Vanilla" : "Higher"),
            ("currencies", first && !adoptingNative ? "Vanilla" : "Higher"), ("ship", "Vanilla"), ("onboarding", "Vanilla") })
            categories[id] = new { include = first && !adoptingNative || id is not ("ship" or "onboarding"), rule };
        var temporary = Checked(profile, "account-import.json.tmp", 64 * 1024);
        var backups = FileSafety.Child(profile, "backups");
        if (Directory.Exists(backups)) foreach (var file in Directory.EnumerateFileSystemEntries(backups)) FileSafety.RejectLink(file);
        if (Directory.Exists(temporary) || Directory.Exists(settings))
            throw new IOException("The account import policy path is blocked.");
        var policy = FileSafety.Child(stage.ProfilePath, "account-import.json");
        var choices = JsonSerializer.SerializeToUtf8Bytes(new { autoApply = false, categories }, HellForgePack.Json);
        File.WriteAllBytes(policy, choices);
        var policyHash = HashBytes(choices);
        var nextReceipt = new Receipt("one-way-v1", key, UtcNow(), capture.Account, capture.CapturedUtc);
        var pending = new Pending("started", nextReceipt, stage.BeforeHash, restored, Stage: stage.Name,
            PriorReceipt: receiptBefore, RestoreSetHash: restore?.SetHash);
        // Preserve an older interrupted import's owner until a replacement is committed.
        if (pendingBefore == null) WriteJson(PendingName, pending);
        try
        {
            ct.ThrowIfCancellationRequested();
            if (ProfileHash() != stage.BeforeHash || ProfileHash(stage.ProfilePath) != stage.BeforeHash || CaptureKey() != key)
                throw new InvalidDataException("The character or capture changed before import. Retry after sync finishes.");
            progress?.Report(new("Importing HD2 account", "Merging verified progress with your Forge character…", IsIndeterminate: true));
            await backend(["profile", "import", stage.ProfilePath, ReadProfileTemplate()], ct);
            var result = File.ReadAllBytes(Checked(stage.ProfilePath, "profile.json"));
            using var json = JsonDocument.Parse(new MemoryStream(result, writable: false));
            if (json.RootElement.ValueKind != JsonValueKind.Object || HashFile(policy) != policyHash)
                throw new InvalidDataException("HellForge returned an invalid account import.");
            var committed = pending with { Phase = "committed", ResultHash = HashBytes(result),
                Backups = StageBackups(stage.ProfilePath), PolicyHash = policyHash };
            if (CaptureKey(stage.SnapshotPath, out _) != key || CaptureKey() != key ||
                ProfileHash() != stage.BeforeHash || ReadReceipt() != receiptBefore || LatestRestore(pendingBefore) != restore)
                throw new InvalidDataException("The character or capture changed during import. Retry after sync finishes.");
            WriteJson(PendingName, committed);
            stage.KeepResult = true;
            FinishCommit(committed);
            if (pendingBefore?.Stage is { } obsolete)
            {
                RemoveStage(StagePath("profiles", obsolete));
                RemoveStage(StagePath("account-snapshot", obsolete));
            }
        }
        catch
        {
            if (!stage.KeepResult && pendingBefore == null) File.Delete(Checked(profile, PendingName));
            throw;
        }
    }

    async Task<string> RunBackendAsync(IReadOnlyList<string> args, CancellationToken ct)
    {
        var app = FileSafety.Child(root, "app");
        var folder = FileSafety.Child(app, OperatingSystem.IsLinux() ? "backend-linux" : "backend");
        var exe = FileSafety.Child(folder, OperatingSystem.IsLinux() ? "HellForge.LocalBackend" : "HellForge.LocalBackend.exe");
        var start = new ProcessStartInfo(exe) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (var arg in args) start.ArgumentList.Add(arg);
        return await RunBackendProcessAsync(start, args.Count > 1 && args[1] == "import", ct);
    }

    internal static async Task<string> RunBackendProcessAsync(ProcessStartInfo start, bool committing, CancellationToken ct,
        TimeSpan? previewTimeout = null)
    {
        ct.ThrowIfCancellationRequested();
        using var preview = CancellationTokenSource.CreateLinkedTokenSource(ct);
        if (!committing) preview.CancelAfter(previewTimeout ?? TimeSpan.FromSeconds(30));
        using var process = Process.Start(start) ?? throw new IOException("HellForge's account importer did not start.");
        using var pipes = new CancellationTokenSource(); // import cancellation must never cancel the committing backend's readers
        var incomplete = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var output = CollectBackendTextAsync(process.StandardOutput, 1024 * 1024, incomplete, pipes.Token);
        var errors = CollectBackendTextAsync(process.StandardError, 64 * 1024, incomplete, pipes.Token);
        // Once an import starts, allow its atomic commit/backup to finish even if the window is closing.
        try
        {
            var exited = process.WaitForExitAsync(committing ? CancellationToken.None : preview.Token);
            if (!committing && await Task.WhenAny(exited, incomplete.Task) == incomplete.Task)
                throw new InvalidDataException("HellForge's account review is oversized or incomplete. No account import was started.");
            await exited;
            // Exit establishes the import outcome; inherited diagnostic pipes must
            // not make a successful commit wait for another process's lifetime.
            pipes.CancelAfter(TimeSpan.FromSeconds(2));
            var text = await output; var error = await errors;
            if (process.ExitCode != 0) throw new InvalidDataException(error.Text.Trim().Length > 0 ? error.Text.Trim() : "HellForge refused the account snapshot.");
            if (!committing && (text.Incomplete || error.Incomplete))
                throw new InvalidDataException("HellForge's account review is oversized or incomplete. No account import was started.");
            // ImportAsync uses the verified process exit, not this diagnostic body.
            // Do not turn an exit0 commit into an unknown import just for noisy logs.
            return text.Text + (text.Incomplete || error.Incomplete ? "\n[Backend diagnostics truncated after successful import.]" : "");
        }
        catch (OperationCanceledException) when (!committing)
        {
            // This process performs only a read-only preview, never a capture, game session or profile commit.
            await HellForgeCommands.StopOwnedCliAsync(process);
            ct.ThrowIfCancellationRequested();
            throw new TimeoutException("HellForge's account review timed out. No account import was started. Retry or open Setup & mods to inspect HellForge.");
        }
        catch when (!committing) { await HellForgeCommands.StopOwnedCliAsync(process); throw; }
        finally
        {
            pipes.Cancel();
            await Task.WhenAll(output, errors);
        }
    }
    sealed record BackendText(string Text, bool Incomplete);
    static async Task<BackendText> CollectBackendTextAsync(TextReader reader, int limit, TaskCompletionSource incomplete, CancellationToken ct)
    {
        var text = new StringBuilder(); var buffer = new char[4096]; bool truncated = false;
        try
        {
            int count;
            while ((count = await reader.ReadAsync(buffer.AsMemory(), ct)) != 0)
            {
                var take = Math.Min(count, limit - text.Length);
                text.Append(buffer, 0, take);
                if (take != count) { truncated = true; incomplete.TrySetResult(); }
                // Continue draining excess output so a committing importer cannot
                // block on a full pipe, and never retain the discarded suffix.
            }
        }
        catch (Exception error) when (error is IOException or ObjectDisposedException || error is OperationCanceledException && ct.IsCancellationRequested)
        { truncated = true; incomplete.TrySetResult(); }
        return new(text.ToString(), truncated);
    }
}

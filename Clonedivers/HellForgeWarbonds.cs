using System.Diagnostics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Clonedivers;

internal enum WarbondStatus { Opened, Unchanged, Deferred, Failed }

internal sealed record WarbondOutcome(WarbondStatus Status, int Count = 0, string? Error = null)
{
    internal (string Owner, HellForgeAccount.VerifiedCapture Capture)? UnchangedReview { get; init; }
    internal string Message => Status switch
    {
        WarbondStatus.Opened => $"Opened {Count} owned Warbonds.",
        WarbondStatus.Unchanged => "No additional Warbonds needed opening.",
        WarbondStatus.Deferred => "Warbonds pending. Close HD2 and HellForge to retry automatically.",
        _ => "Warbond verification failed. " + Error
    };

    internal static async Task<WarbondOutcome> ReviewAsync(Func<CancellationToken, Task<int?>> open, CancellationToken ct)
    {
        try
        {
            var count = await open(ct);
            return count switch
            {
                null => new(WarbondStatus.Deferred),
                0 => new(WarbondStatus.Unchanged),
                _ => new(WarbondStatus.Opened, count.Value)
            };
        }
        catch (Exception e) when (e is HellForgeWarbonds.BusyException or TimeoutException ||
            e is IOException io && IsSharingViolation(io.InnerException as IOException ?? io))
        { return new(WarbondStatus.Deferred); }
        catch (Exception e) when (e is InvalidOperationException or IOException or UnauthorizedAccessException or
            InvalidDataException or JsonException or KeyNotFoundException or FormatException)
        { return new(WarbondStatus.Failed, Error: e.Message); }
    }

    static bool IsSharingViolation(IOException error) => OperatingSystem.IsWindows()
        ? (error.HResult & 0xffff) is 32 or 33
        : error.HResult == 11; // EAGAIN on Linux
}

/// <summary>Opens only sealed-account-owned premium Warbonds under the backend's profile lease.</summary>
public sealed class HellForgeWarbonds
{
    const uint FreeWarbond = 1929468580;
    internal static readonly string[] WindowsProcessNames = ["helldivers2", "HellForge", "HellForge.Launcher"];
    internal static readonly string[] ManagerProcessNames = ["HellForge", "HellForge.Launcher"];
    internal static Func<string, bool> AnyProcessNamed = ProcessRunningByName;
    static readonly string[] SnapshotFiles = ["snapshot.json", "real-inventory.json", "progression.json", "seal.json"];
    readonly string root, profile, snapshot;
    readonly IHellForgeCommands commands;
    readonly HellForgeAccount account;
    readonly Func<bool> processesRunning;

    public HellForgeWarbonds(string root) : this(root, new HellForgeCommands(root)) { }
    internal HellForgeWarbonds(string root, IHellForgeCommands commands,
        HellForgeAccount? account = null, Func<bool>? processesRunning = null)
    {
        this.root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)); this.commands = commands;
        for (var directory = new DirectoryInfo(this.root); directory != null; directory = directory.Parent) FileSafety.RejectLink(directory.FullName);
        profile = FileSafety.Child(FileSafety.Child(this.root, "profiles"), HellForgeAccount.Profile);
        snapshot = FileSafety.Child(FileSafety.Child(this.root, "account-snapshot"), HellForgeAccount.Profile);
        this.account = account ?? new HellForgeAccount(this.root);
        this.processesRunning = processesRunning ?? ProcessesRunning;
    }
    static bool ProcessRunningByName(string name)
    {
        var processes = Process.GetProcessesByName(name);
        try { return processes.Length != 0; }
        finally { foreach (var process in processes) process.Dispose(); }
    }
    static bool ProcessesRunning() => AnyBlockingProcess(WindowsProcessNames, BlocksLinuxProcess);
    internal static bool ManagerWindowOpen() => AnyBlockingProcess(ManagerProcessNames, BlocksLinuxManager);

    static bool AnyBlockingProcess(string[] names, Func<string, bool> blocksLinux)
    {
        if (OperatingSystem.IsLinux())
        {
            var processes = Process.GetProcesses();
            try
            {
                foreach (var process in processes)
                    try { if (process.Id != Environment.ProcessId && blocksLinux(process.ProcessName)) return true; }
                    catch (InvalidOperationException) { } // exited during enumeration
                    catch (System.ComponentModel.Win32Exception) { return true; } // an unreadable process cannot establish idle
                return false;
            }
            finally { foreach (var process in processes) process.Dispose(); }
        }
        return names.Any(AnyProcessNamed);
    }
    internal static bool IsManagerForRoot(string root, string? executable) =>
        executable != null && ManagerProcessNames.Any(name =>
            string.Equals(Path.GetFileName(executable), name + ".exe", StringComparison.OrdinalIgnoreCase)) &&
        Path.GetFullPath(executable).StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)) +
            Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    internal static async Task CloseIdleManagerAsync(string root, HellForgeStatus status, CancellationToken ct)
    {
        if (!OperatingSystem.IsWindows() || status.Running ||
            !string.Equals(status.Root, root, PlatformPaths.Comparison) || !ManagerWindowOpen()) return;
        foreach (var name in ManagerProcessNames)
        {
            var processes = Process.GetProcessesByName(name);
            try
            {
                foreach (var process in processes)
                {
                    if (process.Id == Environment.ProcessId) continue;
                    ct.ThrowIfCancellationRequested();
                    if (Game.IsRunning() || HellForgeAccount.SessionShimsActive(root) || HellForgeAccount.CaptureBlock() != null) return;
                    try
                    {
                        if (!IsManagerForRoot(root, process.MainModule?.FileName) || Game.IsRunning() || !process.CloseMainWindow()) continue;
                        await process.WaitForExitAsync(ct).WaitAsync(TimeSpan.FromSeconds(3), ct);
                    }
                    catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception or TimeoutException)
                    { /* Unreadable or unresponsive windows remain blockers. */ }
                }
            }
            finally { foreach (var process in processes) process.Dispose(); }
        }
    }

    // Linux comm may truncate the native launcher's name to 15 characters; Proton keeps the game's .exe suffix.
    static bool BlocksLinuxManager(string name) => name is "HellForge" or "HellForge.exe" ||
        name.StartsWith("HellForge.Launc", StringComparison.Ordinal);
    internal static bool BlocksLinuxProcess(string name) => name is "helldivers2" or "helldivers2.exe" || BlocksLinuxManager(name);
    internal sealed class BusyException(string message) : InvalidOperationException(message);
    async Task RequireIdleAsync(CancellationToken ct)
    {
        if (processesRunning()) throw new BusyException("Close the game and HellForge window before opening owned Warbonds.");
        var status = await commands.RunAsync(["status"], ct);
        if (!Path.TrimEndingDirectorySeparator(Path.GetFullPath(status.GetProperty("install").GetString()!)).Equals(root, PlatformPaths.Comparison))
            throw new InvalidDataException("HellForge reported a different installation during Warbond verification.");
        if (status.GetProperty("session").GetProperty("running").GetBoolean())
            throw new BusyException("HellForge must report an idle session before opening owned Warbonds.");
    }
    static byte[] Read(string path)
    {
        FileSafety.RejectLink(path);
        if (new FileInfo(path).Length > 64 * 1024 * 1024) throw new InvalidDataException("Warbond input file is oversized.");
        return File.ReadAllBytes(path);
    }
    static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    // Legacy profiles have no metadata. Preserve that distinction at commit:
    // missing or unreadable metadata after verification cannot authorize a write.
    string? WarbondTemplate()
    {
        var path = FileSafety.Child(profile, "launcher.json");
        try { _ = File.GetAttributes(path); }
        catch (FileNotFoundException) { return null; }
        if (new FileInfo(path).Length > 64 * 1024)
            throw new InvalidDataException("The Warbond profile metadata is oversized.");
        using var doc = JsonDocument.Parse(File.ReadAllText(path));
        if (doc.RootElement.ValueKind == JsonValueKind.Object &&
            doc.RootElement.TryGetProperty("template", out var template) &&
            template.ValueKind == JsonValueKind.String && template.GetString() is { } value &&
            HellForgeAccount.IsSupportedAccountTemplate(value)) return value;
        throw new InvalidDataException("Review the profile template in HellForge before opening owned Warbonds.");
    }

    static string ResolveCatalogueDataPath(string appDir)
    {
        // 0.5 uses the modern catalogue even if an older installation left its flat file behind.
        var defaultCatDir = Path.Combine(appDir, "catalogue-default");
        if (File.Exists(Path.Combine(defaultCatDir, "progression-data.json")))
            return FileSafety.Child(FileSafety.Child(appDir, "catalogue-default"), "progression-data.json");
        if (File.Exists(Path.Combine(appDir, "catalogue-pinned.json")))
            return FileSafety.Child(appDir, "catalogue-pinned.json");
        return FileSafety.Child(appDir, "progression-data.json");
    }

    public Task<int> OpenAsync(CancellationToken ct = default) => OpenAsync(ct, null);

    internal async Task<int> OpenAsync(CancellationToken ct, Action<HellForgeAccount.VerifiedCapture>? unchanged)
    {
        await RequireIdleAsync(ct);
        using var operation = account.Lease(); // excludes this launcher's imports, reviews and launches
        var template = WarbondTemplate();
        if (!HellForgeAccount.TemplateEarnsWarbonds(template)) return 0; // live-like opens owned warbonds natively via OwnershipFilter
        var path = FileSafety.Child(profile, "profile.json");
        var lockPath = FileSafety.Child(profile, "profile.lock");
        using var lease = new FileStream(lockPath, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var original = Read(path);
        var captured = SnapshotFiles.ToDictionary(name => name, name => Read(FileSafety.Child(snapshot, name)));
        using var metadata = JsonDocument.Parse(captured["snapshot.json"]);
        using var seal = JsonDocument.Parse(captured["seal.json"]);
        var inventoryHash = SHA256.HashData(captured["real-inventory.json"]);
        var progressionHash = SHA256.HashData(captured["progression.json"]);
        if (metadata.RootElement.GetProperty("progression").ValueKind != JsonValueKind.True ||
            !Convert.ToHexString(inventoryHash).Equals(seal.RootElement.GetProperty("inventorySha256").GetString(), StringComparison.OrdinalIgnoreCase) ||
            !Convert.ToHexString(progressionHash).Equals(seal.RootElement.GetProperty("progressionSha256").GetString(), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The account snapshot is incomplete or corrupt. Sync your HD2 account again.");
        // The official verifier checks the machine seal and signed-in Steam account, and validates the saved profile.
        var key = HellForgeAccount.CaptureKeyFromHashes(inventoryHash, progressionHash, SHA256.HashData(captured["seal.json"]));
        var (requireImportedCapture, verified) = await account.VerifyWarbondOwnerAsync(key, ct);
        var dataPath = ResolveCatalogueDataPath(FileSafety.Child(root, "app"));
        var dataBytes = Read(dataPath);
        using var data = JsonDocument.Parse(dataBytes);
        using var inventory = JsonDocument.Parse(captured["real-inventory.json"]);
        var updated = JsonNode.Parse(original) as JsonObject ?? throw new InvalidDataException("Invalid Forge profile.");
        var added = AddOwned(updated, inventory.RootElement, data.RootElement);
        if (added == 0)
        {
            unchanged?.Invoke(verified);
            return 0;
        }
        await RequireIdleAsync(ct);
        void RequireSameSource()
        {
            requireImportedCapture();
            if (WarbondTemplate() != template || ResolveCatalogueDataPath(FileSafety.Child(root, "app")) != dataPath)
                throw new InvalidDataException("The profile template or active catalogue changed. Retry after setup finishes.");
            if (!Read(path).AsSpan().SequenceEqual(original) || !Read(dataPath).AsSpan().SequenceEqual(dataBytes) ||
                captured.Any(file => !Read(FileSafety.Child(snapshot, file.Key)).AsSpan().SequenceEqual(file.Value)))
                throw new InvalidDataException("The profile or account snapshot changed during Warbond verification. Retry after sync finishes.");
        }
        RequireSameSource();
        ct.ThrowIfCancellationRequested();
        var backups = FileSafety.Child(profile, "backups"); Directory.CreateDirectory(backups);
        var backup = FileSafety.Child(backups, DateTime.UtcNow.ToString("yyyyMMddTHHmmssfffffffZ") + "-" + Guid.NewGuid().ToString("N") + "-warbonds.json");
        File.WriteAllBytes(backup, original);
        File.WriteAllText(backup + ".sha256", Hash(original) + "  " + Path.GetFileName(backup) + "\n");
        if (Hash(Read(backup)) != Hash(original)) throw new IOException("Warbond backup verification failed.");
        var temporary = FileSafety.Child(profile, "profile.json." + Guid.NewGuid().ToString("N") + ".tmp");
        var fallback = FileSafety.Child(profile, "profile.json.bak");
        var payload = JsonSerializer.SerializeToUtf8Bytes(updated, new JsonSerializerOptions { WriteIndented = true });
        try
        {
            using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write, FileShare.None)) { stream.Write(payload); stream.Flush(true); }
            RequireSameSource();
            File.Replace(temporary, path, fallback, ignoreMetadataErrors: true);
            if (!Read(path).AsSpan().SequenceEqual(payload) || !JsonNode.DeepEquals(JsonNode.Parse(Read(path)), updated))
                throw new IOException("Saved Warbond profile verification failed. Backup saved at " + backup);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
        return added;
    }

    static Dictionary<uint, JsonObject> Items(JsonNode? section)
    {
        if (section is not JsonObject obj || obj["items"] is not JsonArray items) throw new InvalidDataException("Inventory has no items array.");
        var result = new Dictionary<uint, JsonObject>();
        foreach (var item in items)
        {
            if (item is not JsonObject entry || entry["isDiscovered"] is not JsonValue discovery || discovery.GetValueKind() is not (JsonValueKind.True or JsonValueKind.False))
                throw new InvalidDataException("Invalid inventory entry.");
            var id = Number(entry["mixId"]); _ = Number(entry["amount"]);
            if (!result.TryAdd(id, entry)) throw new InvalidDataException("Duplicate inventory mixId.");
        }
        return result;
    }
    static uint Number(JsonNode? node) => node is JsonValue value && value.GetValueKind() == JsonValueKind.Number &&
        uint.TryParse(value.ToJsonString(), out var number) ? number : throw new InvalidDataException("Invalid inventory integer.");

    internal static int AddOwned(JsonObject profile, JsonElement inventory, JsonElement data)
    {
        if (Number(profile["schemaVersion"]) != 1) throw new InvalidDataException("Unsupported Forge profile schema.");
        var held = Items(profile["inventory"]);
        var owned = Items(JsonNode.Parse(inventory.GetRawText()));
        var passes = data.GetProperty("seasonPassDetails");
        if (passes.ValueKind != JsonValueKind.Object || !passes.EnumerateObject().Any()) throw new InvalidDataException("Missing Warbond catalogue.");
        int added = 0;
        foreach (var pass in passes.EnumerateObject().Select(p => p.Value))
        {
            if (pass.GetProperty("id32").GetUInt32() == FreeWarbond) continue;
            var tokens = pass.GetProperty("premiumTokenMixIds").EnumerateArray().Select(t => t.GetUInt32()).ToArray();
            if (tokens.Any(t => held.TryGetValue(t, out var item) && Number(item["amount"]) > 0)) continue;
            var ownedTokens = tokens.Where(t => owned.TryGetValue(t, out var item) && Number(item["amount"]) > 0).ToArray();
            if (ownedTokens.Length == 0) continue;
            var token = ownedTokens[0];
            // ProfileStore.AddItem preserves discovery on an existing zero-amount entry.
            if (held.TryGetValue(token, out var existing)) existing["amount"] = 1;
            else
            {
                var entry = new JsonObject { ["mixId"] = token, ["amount"] = 1, ["isDiscovered"] = true };
                ((JsonArray)profile["inventory"]!["items"]!).Add(entry); held.Add(token, entry);
            }
            added++;
        }
        return added;
    }
}

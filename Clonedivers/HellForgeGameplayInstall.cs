using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Clonedivers;

public sealed partial class HellForgeClient
{
    sealed record GameplayBackup(string Id, string Archive, long Bytes, string Sha256, string ContentHash);
    sealed record GameplaySnapshot(string Root, HellForgeMods Mods, List<GameplayBackup> Backups, bool HadShare = false, bool Share = true);
    sealed record GameplayIntent(string Root, string Catalog, string Backup, string SnapshotSha256, string State,
        bool OptionalDefaultsApplied = false, string[]? OptionalDefaults = null, string? PriorCatalog = null,
        GameplayChanges? Changes = null);
    sealed record PendingGameplayStamp(string Id, string Stamp);
    sealed class GameplayChanges
    {
        // The catalog and snapshot pin the intended and original content. Only readback confirms ownership.
        public string? PendingImport { get; set; }
        public Dictionary<string, string> InstalledByTx { get; init; } = [];
        public PendingGameplayStamp? PendingInstalled { get; set; }
        public Dictionary<string, bool> SwitchedByTx { get; init; } = [];
        public Dictionary<string, Dictionary<string, bool>> OptionsByTx { get; init; } = [];
        public string[]? ReorderedByTx { get; set; }
        public bool SharingByTx { get; set; }
    }
    // Bound the journal size even when the CLI reports long paths and many options.
    static string GameplayModStamp(HellForgeMod mod) =>
        Convert.ToHexString(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes(mod)));
    public string GameplayCache => Path.Combine(CacheRoot, "gameplay", HellForgeGameplayCatalog.Pinned.Id);
    const int GameplayIntentLimit = 16384;
    string GameplayIntentPath => PackIntentPath + ".gameplay.json";
    static HashSet<string> AppliedOptionalDefaults(GameplayIntent? intent)
    {
        if (intent == null) return [];
        var applied = new HashSet<string>(StringComparer.Ordinal);
        foreach (var id in intent.OptionalDefaults ?? [])
            if (!string.IsNullOrEmpty(id)) applied.Add(id);
        if (intent.OptionalDefaults == null && (intent.State == "applied" || intent.OptionalDefaultsApplied))
        {
            if (intent.Catalog == HellForgeGameplayCatalog.Pinned.Id || intent.Catalog is "build25480438-r30" or "build25480438-r29" or "build25480438-r28" or "build25480438-r27" or "build25480438-r26" or "build25480438-r25" or "build25480438-r24")
                foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional))
                    applied.Add(artifact.Id);
            else if (intent.Catalog is "build25480438-r23" or "build25480438-r22" or "build25480438-r21" or "build25480438-r20" or "build25480438-r19" or "build25480438-r18" or "build25480438-r17")
                foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional && a.Id != HellForgePreset.DoubledStratagems))
                    applied.Add(artifact.Id);
            else if (intent.Catalog is "build25480438-r16" or "build25480438-r15" or "build25480438-r14" or "build25480438-r13" or "build25480438-r12" or "build25480438-r11" or "build25480438-r10" or "build25480438-r9")
                foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional && a.Id != HellForgePreset.TitanfallWalkerHud && a.Id != HellForgePreset.DoubledStratagems))
                    applied.Add(artifact.Id);
            else if (intent.Catalog == "build25480438-r8")
                foreach (var id in new[] { HellForgePreset.CleanExit, HellForgePreset.LegoCompactLeafWriter, HellForgePreset.EmpireLegoYoda, HellForgePreset.EmpireAtstWriter, HellForgePreset.EmpireTieSwitch, HellForgePreset.EmpireCameraPullback, HellForgePreset.DedicatedMeleeSlot, HellForgePreset.ChaosInvasions })
                    applied.Add(id);
            else if (intent.Catalog is "build25480438-r7" or "build25480438-r6" or "build25480438-r5")
                foreach (var id in new[] { HellForgePreset.CleanExit, HellForgePreset.LegoCompactLeafWriter, HellForgePreset.EmpireLegoYoda, HellForgePreset.EmpireAtstWriter, HellForgePreset.EmpireTieSwitch, HellForgePreset.ChaosInvasions })
                    applied.Add(id);
            else if (intent.Catalog == "build25480438-r4")
                foreach (var id in new[] { HellForgePreset.CleanExit, HellForgePreset.LegoCompactLeafWriter, HellForgePreset.EmpireLegoYoda, HellForgePreset.ChaosInvasions })
                    applied.Add(id);
            else if (intent.Catalog == "build25480438-r3")
                applied.Add(HellForgePreset.CleanExit);
        }
        return applied;
    }
    // Only previously integrated versions belong here. Unselected private
    // iterations between catalog revisions must stay in place.
    static bool IsPreviousCandidateDefault(string id, string version) => (id, version) is
        (HellForgePreset.CleanExit, "0.3.0" or "0.3.1" or "0.3.2" or "0.3.3" or "0.3.4" or "0.3.5" or "0.3.6" or "0.3.7") or
        (HellForgePreset.EmpireTieSwitch, "0.4.3" or "0.4.4" or "0.4.5" or "0.4.6") or
        (HellForgePreset.TitanfallWalkerHud, "0.1.3" or "0.1.4" or "0.1.5" or "0.1.6" or "0.1.7" or "0.1.8" or "0.1.9" or "0.1.10" or "0.1.11") or
        (HellForgePreset.EmpireAtstWriter, "0.2.8" or "0.2.9" or "0.2.10" or "0.2.11" or "0.2.12" or "0.2.13") or
        (HellForgePreset.StarWarsLocalization, "0.2.3" or "0.2.4" or "0.2.5" or "0.2.6" or "0.2.7" or "0.2.8" or "0.2.9" or "0.2.11" or "0.2.12" or "0.2.13" or "0.2.14" or "0.2.15" or "0.2.16" or "0.2.17" or "0.2.18" or "0.2.19" or "0.2.20" or "0.2.22" or "0.2.23" or "0.2.24" or "0.2.25") or
        (HellForgePreset.DedicatedMeleeSlot, "1.5.2-clonedivers.7" or "1.5.2-clonedivers.8" or "1.5.2-clonedivers.9" or "1.5.2-clonedivers.10" or "1.5.2-clonedivers.11" or "1.5.2-clonedivers.12" or "1.5.2-clonedivers.13" or "1.5.2-clonedivers.14" or "1.5.2-clonedivers.15" or "1.5.2-clonedivers.17") or
        (HellForgePreset.EmpireCameraPullback, "0.1.8" or "0.1.9" or "0.1.10" or "0.1.11" or "0.1.12" or "0.1.13" or "0.1.14" or "0.1.15") or
        (HellForgePreset.EmpireLegoYoda, "0.2.3" or "0.2.4" or "0.2.5" or "0.2.6" or "0.2.7" or "0.2.8" or "0.3.0" or "0.3.1" or "0.3.2") or
        (HellForgePreset.LegoCompactLeafWriter, "0.2.5" or "0.2.10" or "0.2.11" or "0.2.12") or
        (HellForgePreset.DoubledStratagems, "0.1.0" or "0.1.1" or "0.1.2" or "0.1.3" or "0.1.4" or "0.1.5" or "0.2.0") or
        (HellForgePreset.ChaosInvasions, "0.5.53" or "0.5.54" or "0.5.55" or "0.5.56" or "0.5.57" or "0.5.58" or "0.5.59" or "0.5.61" or "0.5.63" or "0.5.64" or "0.5.65" or "0.5.66" or
            "0.5.74" or "0.5.75" or "0.5.76" or "0.5.77" or "0.5.78" or "0.5.79" or "0.5.80" or "0.5.81" or "0.5.82" or "0.5.83" or "0.5.84" or "0.5.85" or "0.5.86" or "0.5.87" or "0.5.88" or "0.5.89" or "0.5.90" or "0.5.91" or "0.5.92" or "0.5.93" or "0.5.99" or "0.5.100" or "0.5.101" or "0.5.102" or "0.5.103" or "0.5.104");
    static bool IsRetiredOptionalDefault(string id, string version) => IsPreviousCandidateDefault(id, version) || (id, version) is
        (HellForgePreset.CleanExit, "0.1.0" or "0.2.0" or "0.2.1") or
        (HellForgePreset.LegoCompactLeafWriter, "0.0.9" or "0.1.0" or "0.2.0" or "0.2.1" or "0.2.2" or "0.2.3" or "0.2.4") or
        (HellForgePreset.EmpireLegoYoda, "0.1.0" or "0.1.2" or "0.2.0" or "0.2.1" or "0.2.2") or
        (HellForgePreset.EmpireAtstWriter, "0.1.0" or "0.2.0" or "0.2.1" or "0.2.2" or "0.2.3" or "0.2.4" or "0.2.5" or "0.2.6" or "0.2.7") or
        (HellForgePreset.EmpireTieSwitch, "0.3.0" or "0.3.1" or "0.3.2" or "0.4.0" or "0.4.1" or "0.4.2") or
        (HellForgePreset.ChaosInvasions, "0.2.0" or "0.3.0" or "0.3.1" or "0.3.2" or "0.3.3" or "0.3.4" or "0.3.5" or "0.4.0" or "0.5.0" or "0.5.1" or "0.5.2" or "0.5.3" or "0.5.4" or "0.5.5" or "0.5.6" or "0.5.7" or "0.5.8" or "0.5.9" or "0.5.10" or "0.5.11" or "0.5.12" or "0.5.13" or "0.5.14" or "0.5.15" or "0.5.16" or "0.5.17" or "0.5.18" or "0.5.19" or "0.5.20" or "0.5.21" or "0.5.22" or "0.5.23" or "0.5.24" or "0.5.25" or "0.5.26" or "0.5.27" or "0.5.28" or "0.5.29" or "0.5.30" or "0.5.31" or "0.5.32" or "0.5.33" or "0.5.34" or "0.5.35" or "0.5.36" or "0.5.37" or "0.5.38" or "0.5.39" or "0.5.40" or "0.5.41" or "0.5.42" or "0.5.43" or "0.5.44" or "0.5.45" or "0.5.46" or "0.5.47" or "0.5.48" or "0.5.49" or "0.5.50" or "0.5.51" or "0.5.52") or
        (HellForgePreset.EmpireCameraPullback, "0.1.0" or "0.1.1" or "0.1.2" or "0.1.3" or "0.1.4" or "0.1.5" or "0.1.6" or "0.1.7") or
        (HellForgePreset.TitanfallWalkerHud, "0.1.0" or "0.1.1" or "0.1.2") or
        (HellForgePreset.StarWarsLocalization, "0.1.0" or "0.1.1" or "0.2.0" or "0.2.1" or "0.2.2") or
        (HellForgePreset.DedicatedMeleeSlot, "1.5.2" or "1.5.2-clonedivers.1" or "1.5.2-clonedivers.2" or "1.5.2-clonedivers.3" or "1.5.2-clonedivers.4" or "1.5.2-clonedivers.5" or "1.5.2-clonedivers.6");
    static bool IsRetiredSameCatalogDefault(string catalogId, string id, string version) =>
        IsPreviousCandidateDefault(id, version) ||
        (catalogId is "build25480438-r17" or "build25480438-r18" or "build25480438-r19" or "build25480438-r20" or "build25480438-r21" or "build25480438-r22" or "build25480438-r23" or "build25480438-r24" or "build25480438-r25" or "build25480438-r26" or "build25480438-r27" or "build25480438-r28" or "build25480438-r29" or "build25480438-r30" or "build25480438-r31") && (id, version) is
            (HellForgePreset.CleanExit, "0.2.1") or
            (HellForgePreset.EmpireAtstWriter, "0.2.7") or
            (HellForgePreset.LegoCompactLeafWriter, "0.2.4") or
            (HellForgePreset.EmpireTieSwitch, "0.4.0" or "0.4.1" or "0.4.2") or
            (HellForgePreset.EmpireCameraPullback, "0.1.5" or "0.1.6" or "0.1.7") or
            (HellForgePreset.TitanfallWalkerHud, "0.1.0" or "0.1.1" or "0.1.2") or
            (HellForgePreset.StarWarsLocalization, "0.2.0" or "0.2.1" or "0.2.2") or
            (HellForgePreset.DedicatedMeleeSlot, "1.5.2-clonedivers.5" or "1.5.2-clonedivers.6") or
            (HellForgePreset.ChaosInvasions, "0.5.1" or "0.5.2" or "0.5.3" or "0.5.4" or "0.5.5" or "0.5.6" or "0.5.7" or "0.5.8" or "0.5.9" or "0.5.10" or "0.5.11" or "0.5.12" or "0.5.13" or "0.5.14" or "0.5.15" or "0.5.16" or "0.5.17" or "0.5.18" or "0.5.19" or "0.5.20" or "0.5.21" or "0.5.22" or "0.5.23" or "0.5.24" or "0.5.25" or "0.5.26" or "0.5.27" or "0.5.28" or "0.5.29" or "0.5.30" or "0.5.31" or "0.5.32" or "0.5.33" or "0.5.34" or "0.5.35" or "0.5.36" or "0.5.37" or "0.5.38" or "0.5.39" or "0.5.40" or "0.5.41" or "0.5.42" or "0.5.43" or "0.5.44" or "0.5.45" or "0.5.46" or "0.5.47" or "0.5.48" or "0.5.49" or "0.5.50" or "0.5.51" or "0.5.52");
    bool GameplayDefaultsApplied
    {
        get
        {
            var applied = AppliedOptionalDefaults(ReadGameplayIntent());
            return HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional).All(a => applied.Contains(a.Id));
        }
    }

    async Task RequireGameplayIdleAsync(CancellationToken ct)
    {
        if (Game.IsRunning()) throw new InvalidOperationException("Close HD2 before installing or recovering its gameplay preset.");
        var json = await commands.RunAsync(["status"], ct);
        if (json.GetProperty("session").GetProperty("running").GetBoolean()) throw new InvalidOperationException("End the active Forge session before changing gameplay mods.");
        if (Text(json, "gameBuild") != HellForgePack.SupportedBuild || Text(json, "engine") != HellForgeRelease.Engine ||
            json.GetProperty("modSdk").GetInt32() != HellForgeRelease.Sdk || !HellForgeRelease.Supports(Text(json, "hellforge")))
            throw new InvalidDataException("The gameplay installer requires the pinned Forge, engine, SDK and game build.");
        // Importing archives is supported before a game copy exists. Launch still
        // requires the full official game/ownership/isolation/sandbox readiness.
    }

    async Task<string> GameplayHashAsync(string path, CancellationToken ct)
    {
        HellForgeGameplayCatalog.RejectLinks(path);
        var json = await commands.RunAsync(["mod-hash", "--mod", path], ct);
        var hash = Text(json, "hash");
        if (!FileSafety.IsSha256(hash)) throw new InvalidDataException("Official mod content hash was invalid.");
        return hash;
    }
    string? ResolveExistingModArchive(string? archive)
    {
        if (string.IsNullOrWhiteSpace(archive)) return null;
        var resolved = Path.IsPathRooted(archive) ? archive : Path.Combine(Root, "mods", archive);
        return File.Exists(resolved) ? resolved : null;
    }

    async Task<string> InstalledPackFolderHashAsync(string folder, CancellationToken ct)
    {
        ValidateModFolder(folder);
        if (!Directory.Exists(folder)) throw new DirectoryNotFoundException("Installed data mod folder is missing: " + folder);
        var tempDir = Path.Combine(CacheRoot, "temp");
        RejectAncestors(tempDir);
        Directory.CreateDirectory(tempDir);
        var tempZip = FileSafety.Child(tempDir, "pack-hash-" + Guid.NewGuid().ToString("N") + ".zip");
        try
        {
            await SnapshotGameplayAsync(folder, tempZip, ct, CompressionLevel.Fastest);
            return await GameplayHashAsync(tempZip, ct);
        }
        finally
        {
            try { if (File.Exists(tempZip)) File.Delete(tempZip); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
    }

    async Task<string> ExistingGameplayContentHashAsync(HellForgeMod mod, CancellationToken ct)
    {
        ValidateModFolder(mod.Folder);
        if (!mod.Id.StartsWith("pack.", StringComparison.Ordinal))
            return await GameplayHashAsync(mod.Folder, ct);
        // Recovery attests what the runner consumes, even when an older Forge
        // layout retains an original ZIP beside edited unpacked files.
        return await InstalledPackFolderHashAsync(mod.Folder, ct);
    }

    async Task<string> InstalledGameplayHashAsync(HellForgeMod mod, GameplayArtifact artifact, CancellationToken ct)
    {
        ValidateModFolder(mod.Folder);
        if (!mod.Id.StartsWith("pack.", StringComparison.Ordinal)) return await GameplayHashAsync(mod.Folder, ct);
        if (ResolveExistingModArchive(mod.Archive) is not { } archivePath)
            return await InstalledPackFolderHashAsync(mod.Folder, ct);
        ValidateModFolder(archivePath);
        await HellForgeGameplayCatalog.VerifyArchiveAsync(archivePath, artifact, ct);
        // On older Forge layouts that retain the cosmetic ZIP beside its unpacked
        // folder, attest both the ZIP and the unpacked files the runner consumes.
        using var zip = ZipFile.OpenRead(archivePath);
        var expectedFiles = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        foreach (var entry in zip.Entries.Where(e => e.Name.Length > 0))
        {
            var target = Path.GetFullPath(Path.Combine(mod.Folder, entry.FullName.Replace('/', Path.DirectorySeparatorChar)));
            if (!target.StartsWith(mod.Folder + Path.DirectorySeparatorChar, RecoveryPathComparison)) throw new InvalidDataException("Data mod entry escapes its installed folder.");
            if (!expectedFiles.Add(target)) throw new InvalidDataException("Data mod archive repeats an installed path.");
            HellForgeGameplayCatalog.RejectLinks(target);
            if (!File.Exists(target) || new FileInfo(target).Length != entry.Length) throw new InvalidDataException("Unpacked data mod content changed: " + mod.Name);
            using var expected = entry.Open(); using var actual = File.OpenRead(target);
            var expectedHash = await SHA256.HashDataAsync(expected, ct); var actualHash = await SHA256.HashDataAsync(actual, ct);
            if (!System.Security.Cryptography.CryptographicOperations.FixedTimeEquals(expectedHash, actualHash))
                throw new InvalidDataException("Unpacked data mod content changed: " + mod.Name);
        }
        // A pristine retained ZIP cannot attest extra patches in the unpacked
        // directory. Those files also affect what the game loads.
        var directories = new Queue<string>(); directories.Enqueue(mod.Folder);
        while (directories.TryDequeue(out var directory))
            foreach (var path in Directory.EnumerateFileSystemEntries(directory))
            {
                ct.ThrowIfCancellationRequested(); FileSafety.RejectLink(path);
                if (Directory.Exists(path)) { directories.Enqueue(path); continue; }
                if (!expectedFiles.Remove(Path.GetFullPath(path)))
                    throw new InvalidDataException("Unexpected unpacked data mod file: " + mod.Name);
            }
        if (expectedFiles.Count != 0) throw new InvalidDataException("Unpacked data mod inventory changed: " + mod.Name);
        return await GameplayHashAsync(archivePath, ct);
    }

    public Task<List<GameplayArtifact>> MissingGameplayAsync(CancellationToken ct = default) =>
        MissingGameplayAsync(activeMode: null, ct);

    public async Task<List<GameplayArtifact>> MissingGameplayAsync(string? activeMode, CancellationToken ct = default) =>
        await MissingGameplayAsync(await ModsAsync(ct), activeMode, ct);

    async Task<List<GameplayArtifact>> MissingGameplayAsync(HellForgeMods catalog, string? activeMode, CancellationToken ct)
    {
        if (catalog.Problems.Length != 0) throw new InvalidDataException("Resolve the mod catalog errors first: " + string.Join("; ", catalog.Problems));
        var missing = new List<GameplayArtifact>();
        var intent = ReadGameplayIntent();
        var appliedDefaults = AppliedOptionalDefaults(intent);
        var requiredForMode = string.IsNullOrEmpty(activeMode)
            ? new HashSet<string>(StringComparer.Ordinal)
            : HellForgePreset.RequiredCompanionsForMode(activeMode).ToHashSet(StringComparer.Ordinal);
        foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts)
        {
            var found = catalog.Mods.SingleOrDefault(m => m.Id == artifact.Id);
            // Required mode companions for the active Star Wars mode (e.g. AT-ST writer in Empire)
            // are always kept installed at their pinned version. Other optional defaults are offered once
            // while enabled prior-catalog or retired same-catalog defaults upgrade cleanly.
            var requiredCompanion = requiredForMode.Contains(artifact.Id);
            var upgradingEnabledPriorDefault = artifact.Optional && !requiredCompanion && intent != null &&
                found is { Enabled: true } &&
                (intent.Catalog != HellForgeGameplayCatalog.Pinned.Id
                    ? IsRetiredOptionalDefault(artifact.Id, found.Version)
                    : IsRetiredSameCatalogDefault(intent.Catalog, artifact.Id, found.Version));
            // An enabled current-version default still needs its content hash verified.
            // Recording that a default was offered is not evidence that its bytes are
            // intact. Preserve explicit opt-outs and player-kept alternate versions.
            var verifyEnabledCurrentDefault = found is { Enabled: true } &&
                found.Version == artifact.Version;
            if (artifact.Optional && !requiredCompanion && !upgradingEnabledPriorDefault &&
                !verifyEnabledCurrentDefault && (appliedDefaults.Contains(artifact.Id) || found is { Enabled: false })) continue;
            if (found == null || artifact.Version.Length > 0 && found.Version != artifact.Version || artifact.Version.Length == 0 && found.Name != artifact.Name)
            { missing.Add(artifact); continue; }
            ValidateModFolder(found.Folder);
            try { if (await InstalledGameplayHashAsync(found, artifact, ct) != artifact.ContentHash) missing.Add(artifact); }
            catch (Exception error) when (error is IOException or InvalidDataException) { missing.Add(artifact); }
        }
        return missing;
    }

    GameplayIntent? ReadGameplayIntent()
    {
        RejectAncestors(GameplayIntentPath);
        if (!File.Exists(GameplayIntentPath)) return null;
        if (new FileInfo(GameplayIntentPath).Length > GameplayIntentLimit) throw new InvalidDataException("Gameplay recovery record is oversized.");
        var value = JsonSerializer.Deserialize<GameplayIntent>(File.ReadAllText(GameplayIntentPath), HellForgePack.Json) ?? throw new InvalidDataException("Empty gameplay recovery record.");
        // Completed records from an earlier launcher's catalog stay inert; only
        // pending ones matter, and RecoverGameplayAsync handles their catalog.
        var backup = Path.GetFullPath(value.Backup);
        var backupsRoot = Path.Combine(CacheRoot, "backups");
        var backupName = Path.GetFileName(backup);
        if (!Root.Equals(value.Root, RecoveryPathComparison) || value.Catalog is not { Length: > 0 and <= 64 } || !FileSafety.IsSha256(value.SnapshotSha256) ||
            value.State is not ("pending" or "applied" or "restored" or "retired") || !backup.Equals(value.Backup, RecoveryPathComparison) ||
            !backupName.StartsWith("gameplay-", StringComparison.Ordinal))
            throw new InvalidDataException("Gameplay recovery record does not match this installation.");
        if (!string.Equals(Path.GetDirectoryName(backup), backupsRoot, RecoveryPathComparison))
        {
            var backupParent = Path.GetDirectoryName(backup);
            if (string.IsNullOrEmpty(backupParent) || !string.Equals(Path.GetFileName(backupParent), "backups", RecoveryPathComparison))
                throw new InvalidDataException("Gameplay recovery record does not match this installation.");
            var relocated = Path.Combine(backupsRoot, backupName);
            if (value.State == "pending" && !Directory.Exists(relocated))
                throw new InvalidDataException("Gameplay recovery record does not match this installation.");
            backup = relocated;
            value = value with { Backup = relocated };
        }
        RejectAncestors(backup); return value;
    }
    void WriteGameplayIntent(GameplayIntent value, string? retireTo = null)
    {
        RejectAncestors(GameplayIntentPath); RejectAncestors(GameplayIntentPath + ".tmp");
        Directory.CreateDirectory(Path.GetDirectoryName(GameplayIntentPath)!);
        using (var file = new FileStream(GameplayIntentPath + ".tmp", FileMode.Create, FileAccess.Write, FileShare.None))
        {
            JsonSerializer.Serialize(file, value, HellForgePack.Json);
            // A rewritten legacy record can grow when indented. Keep the readable
            // journal in place if this replacement would exceed the reader's limit.
            if (file.Length > GameplayIntentLimit) throw new InvalidDataException("Gameplay recovery record is oversized.");
            file.Flush(flushToDisk: true);
        }
        var tmp = GameplayIntentPath + ".tmp";
        if (retireTo == null) File.Move(tmp, GameplayIntentPath, true);
        else
        {
            try { File.Replace(tmp, GameplayIntentPath, retireTo); }
            catch (Exception ex) when (ex is UnauthorizedAccessException or IOException)
            {
                File.Copy(GameplayIntentPath, retireTo, overwrite: true);
                File.Move(tmp, GameplayIntentPath, overwrite: true);
            }
        }
    }
    public string? InterruptedGameplayProblem()
    {
        try
        {
            return ReadGameplayIntent() switch
            {
                not { State: "pending" } => null,
                { Catalog: var catalog } when catalog != HellForgeGameplayCatalog.Pinned.Id => "Gameplay setup from an earlier launcher was interrupted. Recover to keep its backup for review and continue with the current preset.",
                { Changes: null } => "Gameplay setup was interrupted before this launcher tracked individual changes. Recover to keep the backup for review and continue.",
                { Changes: { } changes } when changes.PendingImport != null || changes.InstalledByTx?.ContainsValue("") == true =>
                    "Gameplay setup was interrupted during import. Recover to check the installed files and keep any unconfirmed changes.",
                _ => "Gameplay setup was interrupted. Recover the previous gameplay preset before continuing."
            };
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException or ArgumentException or NullReferenceException)
        { return "Gameplay recovery needs review: " + error.Message; }
    }

    public Task InstallGameplayAsync(string staged, IProgress<string>? progress = null, CancellationToken ct = default, string? activeMode = null) =>
        InstallGameplayAsync(staged, progress, null, ct, activeMode);

    public async Task InstallGameplayAsync(string staged, IProgress<string>? progress, IProgress<OperationProgress>? richProgress, CancellationToken ct = default, string? activeMode = null)
    {
        using var budget = CancellationTokenSource.CreateLinkedTokenSource(ct); budget.CancelAfter(TimeSpan.FromMinutes(20)); ct = budget.Token;
        if (!Path.GetFullPath(staged).Equals(Path.GetFullPath(GameplayCache), RecoveryPathComparison)) throw new InvalidDataException("Use this installation's verified gameplay staging cache.");
        using var operation = LockPackChange(); RequireCliQuiescent(); RequireNoInterruptedPack();
        using var batch = BeginCliBatch();
        await RequireGameplayIdleAsync(ct);
        richProgress?.Report(new("Checking gameplay preset", "Inspecting installed gameplay mods…", IsIndeterminate: true, CanCancel: false));
        var before = await ModsAsync(ct);
        var share = ReadSharing();
        // HellForge checks Lua dependencies on every catalog read, including between
        // imports and during rollback. Keep the loader present while its users exist.
        var missing = (await MissingGameplayAsync(before, activeMode, ct))
            .OrderBy(a => a.Id != HellForgePreset.BingusSharedLoader).ToList();
        var requestedMode = NormalizeCompanionMode(activeMode);
        var liveMode = CurrentInstalledAppearanceMode(before);
        // Defer destination-specific companion toggles during a mode transition until the
        // appearance transaction owns their rollback snapshot; still repair companion drift
        // when gameplay setup runs for the currently active appearance mode.
        var effectiveCompanionMode = requestedMode != null && liveMode != null && liveMode != requestedMode
            ? liveMode
            : requestedMode;
        var companionDrift = effectiveCompanionMode != null && (liveMode == null || liveMode == requestedMode) &&
            HasInstalledCompanionDrift(before, effectiveCompanionMode);
        if (missing.Count == 0 && !companionDrift && GameplayDefaultsApplied && HellForgePreset.Problem(before, checkOrder: true) == null) { progress?.Report("Required gameplay preset already verified."); return; }
        for (int i = 0; i < missing.Count; i++)
        {
            var artifact = missing[i];
            richProgress?.Report(new("Verifying gameplay archives", artifact.Name, i + 1, missing.Count, CanCancel: false));
            var path = FileSafety.Child(staged, artifact.FileName);
            await HellForgeGameplayCatalog.VerifyArchiveAsync(path, artifact, ct);
            if (await GameplayHashAsync(path, ct) != artifact.ContentHash) throw new InvalidDataException("Unexpected native content in " + artifact.Name);
        }
        var builtins = new[] { "hellforge.editor", DifficultyId, "skyeshade.vanilla-plus" };
        if (builtins.Any(id => before.Mods.All(m => m.Id != id))) throw new InvalidDataException("Finish official Forge setup to obtain its bundled Editor, Difficulty and Vanilla Plus mods.");
        var backup = Path.Combine(CacheRoot, "backups", "gameplay-" + Guid.NewGuid().ToString("N"));
        RejectAncestors(backup); Directory.CreateDirectory(backup);
        var copies = new List<GameplayBackup>();
        for (int i = 0; i < missing.Count; i++)
        {
            var artifact = missing[i];
            var old = before.Mods.SingleOrDefault(m => m.Id == artifact.Id);
            if (old == null) continue;
            richProgress?.Report(new("Backing up gameplay mods", old.Name, i + 1, missing.Count, CanCancel: false));
            ValidateModFolder(old.Folder);
            var name = artifact.Sha256 + ".zip"; var path = FileSafety.Child(backup, name);
            // Snapshot installed bytes rather than a retained pristine source ZIP:
            // a failed repair must restore the state that existed before repair.
            await SnapshotGameplayAsync(old.Folder, path, ct);
            var content = await GameplayHashAsync(BackupHashSource(old, path), ct);
            if (await GameplayHashAsync(path, ct) != content) throw new InvalidDataException("Could not produce a restorable backup of " + old.Name);
            copies.Add(new(old.Id, name, new FileInfo(path).Length, await HellForgePack.HashAsync(path, ct), content));
        }
        var snapshot = new GameplaySnapshot(Root, before, copies, share.HadShare, share.Share);
        var snapshotPath = FileSafety.Child(backup, "before.json");
        using (var file = new FileStream(snapshotPath, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        { await JsonSerializer.SerializeAsync(file, snapshot, HellForgePack.Json, ct); file.Flush(flushToDisk: true); }
        var priorIntent = ReadGameplayIntent();
        var priorDefaults = AppliedOptionalDefaults(priorIntent);
        var priorCatalog = priorIntent == null || (priorIntent.PriorCatalog == "none" && priorIntent.State != "applied")
            ? "none"
            : priorIntent.State is "pending" or "retired"
                ? (priorIntent.PriorCatalog ?? priorIntent.Catalog)
                : priorIntent.Catalog;
        var changes = new GameplayChanges();
        var intent = new GameplayIntent(Root, HellForgeGameplayCatalog.Pinned.Id, backup, await HellForgePack.HashAsync(snapshotPath, ct), "pending",
            GameplayDefaultsApplied, priorDefaults.Count == 0 ? null : priorDefaults.OrderBy(id => id, StringComparer.Ordinal).ToArray(),
            priorCatalog, changes);
        await RequireGameplayIdleAsync(ct);
        await RequireUnchangedGameplayAsync(snapshot, backup, ct);
        await RequireGameplayIdleAsync(ct);
        ct.ThrowIfCancellationRequested();
        WriteGameplayIntent(intent);
        try
        {
            var imported = before;
            if (missing.Any(a => a.Id != HellForgePreset.BingusSharedLoader) &&
                missing.All(a => a.Id != HellForgePreset.BingusSharedLoader) &&
                imported.Mods.SingleOrDefault(m => m.Id == HellForgePreset.BingusSharedLoader) is { Enabled: false } priorLoader)
            {
                changes.SwitchedByTx.Add(priorLoader.Id, false);
                WriteGameplayIntent(intent);
                await RequireGameplayIdleAsync(ct);
                await commands.RunAsync(["mod-switch", "--id", priorLoader.Id, "--on", "yes"], ct);
                imported = await ModsAsync(ct);
            }
            for (int i = 0; i < missing.Count; i++)
            {
                var artifact = missing[i];
                await RequireGameplayIdleAsync(ct);
                progress?.Report($"Installing {artifact.Name} ({i + 1}/{missing.Count})…");
                richProgress?.Report(new("Installing gameplay mods", artifact.Name, i + 1, missing.Count, CanCancel: false));
                imported = await InstallGameplayArtifactAsync(artifact, staged, imported, copies.SingleOrDefault(b => b.Id == artifact.Id), intent, ct);
                if (artifact.Id == HellForgePreset.BingusSharedLoader && missing.Count > 1 &&
                    imported.Mods.SingleOrDefault(m => m.Id == artifact.Id) is { Enabled: false } importedLoader)
                {
                    var enabledStamp = GameplayModStamp(importedLoader with { Enabled = true });
                    changes.SwitchedByTx.Add(artifact.Id, importedLoader.Enabled);
                    changes.PendingInstalled = new(artifact.Id, enabledStamp);
                    WriteGameplayIntent(intent);
                    await RequireGameplayIdleAsync(ct);
                    await commands.RunAsync(["mod-switch", "--id", artifact.Id, "--on", "yes"], ct);
                    changes.InstalledByTx[artifact.Id] = enabledStamp;
                    changes.PendingInstalled = null;
                    WriteGameplayIntent(intent);
                    imported = await ModsAsync(ct);
                }
            }
            var toVerify = HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => !a.Optional || missing.Contains(a) ||
                imported.Mods.Any(m => m.Id == a.Id && m.Enabled && m.Version == a.Version)).ToList();
            for (int i = 0; i < toVerify.Count; i++)
            {
                var artifact = toVerify[i];
                richProgress?.Report(new("Verifying gameplay mods", artifact.Name, i + 1, toVerify.Count, CanCancel: false));
                var mod = imported.Mods.SingleOrDefault(m => m.Id == artifact.Id) ?? throw new InvalidDataException("Forge did not import " + artifact.Name);
                if (await InstalledGameplayHashAsync(mod, artifact, ct) != artifact.ContentHash) throw new InvalidDataException("Installed content differs for " + artifact.Name);
            }
            await ConfigureGameplayAsync(imported, intent, share, ct, richProgress, effectiveCompanionMode);
            var after = await ModsAsync(ct);
            if (changes.ReorderedByTx is { } order && !after.Mods.Select(m => m.Id).SequenceEqual(order))
                throw new InvalidDataException("The gameplay mod order changed during setup.");
            if (HellForgePreset.Problem(after with { HostingProblem = null }, checkOrder: true) is { } issue) throw new InvalidDataException(issue);
            if (effectiveCompanionMode != null && HasInstalledCompanionDrift(after, effectiveCompanionMode))
                throw new InvalidDataException(HellForgePreset.InstalledModeSwitchProblem(after, effectiveCompanionMode) ?? "Mode companion setup did not apply.");
            WriteGameplayIntent(intent with
            {
                State = "applied",
                OptionalDefaultsApplied = true,
                OptionalDefaults = HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional).Select(a => a.Id).OrderBy(id => id, StringComparer.Ordinal).ToArray(),
                PriorCatalog = null,
                Changes = null
            });
            TryWriteGameplayBackupOutcome(intent.Backup, "applied");
            progress?.Report(after.HostingProblem ?? "Required gameplay mods installed and configured.");
        }
        catch (Exception error)
        {
            if (error is HellForgeCommandOutcomeUnknownException) throw;
            try { using var recovery = new CancellationTokenSource(TimeSpan.FromMinutes(10)); await RestoreGameplayAsync(intent, recovery.Token); }
            catch (Exception restore)
            {
                var status = InterruptedGameplayProblem() == null ? "Gameplay setup stopped. " : "Gameplay setup stopped; recovery is pending. ";
                throw new IOException(status + restore.Message, new AggregateException(error, restore));
            }
            throw new IOException("Gameplay setup failed; the previous mod selection was restored. " + error.Message, error);
        }
    }

    async Task<HellForgeMods> InstallGameplayArtifactAsync(GameplayArtifact artifact, string staged, HellForgeMods before,
        GameplayBackup? backup, GameplayIntent intent, CancellationToken ct)
    {
        var changes = intent.Changes!;
        var id = artifact.Id;
        async Task BeforeImport()
        {
            if (backup != null && await ExistingGameplayContentHashAsync(before.Mods.Single(m => m.Id == id), ct) != backup.ContentHash)
                throw new InvalidOperationException("Gameplay files changed before import: " + artifact.Name);
            var live = await ModsAsync(ct);
            if (live.Problems.Length != 0 || PackState(live) != PackState(before))
                throw new InvalidOperationException("The mod selection changed before import. Review it and try again.");
            changes.PendingImport = id;
            WriteGameplayIntent(intent);
        }
        async Task<HellForgeMods> RecordImport()
        {
            // Once mod-add has run, cancellation must not erase the evidence needed for rollback.
            using var readback = new CancellationTokenSource(TimeSpan.FromSeconds(30));
            var live = await ModsAsync(readback.Token);
            var mod = live.Mods.SingleOrDefault(m => m.Id == id) ?? throw new InvalidDataException("Forge did not import " + artifact.Name);
            if (artifact.Version.Length == 0 ? mod.Name != artifact.Name : mod.Version != artifact.Version)
                throw new InvalidDataException("Forge imported an unexpected version of " + artifact.Name);
            changes.InstalledByTx.Add(id, GameplayModStamp(mod));
            changes.PendingImport = null;
            bool concurrent = live.Problems.Length != 0 || PackState(before, id) != PackState(live, id);
            // Replacing a mod may move that row to the end even before mod-order runs.
            if (!concurrent && (changes.ReorderedByTx != null || before.Mods.Any(m => m.Id == id) &&
                !before.Mods.Select(m => m.Id).SequenceEqual(live.Mods.Select(m => m.Id))))
                changes.ReorderedByTx = live.Mods.Select(m => m.Id).ToArray();
            WriteGameplayIntent(intent);
            if (concurrent) throw new InvalidOperationException("Other mods changed during import. Review the mod selection.");
            return live;
        }
        try
        {
            await ImportGameplayArchiveAsync(id, FileSafety.Child(staged, artifact.FileName), artifact.Bytes, artifact.Sha256, ct, BeforeImport);
        }
        catch (HellForgeCommandOutcomeUnknownException) when (changes.PendingImport == id)
        {
            // The CLI permits readback after losing an acknowledgement. Do not roll back over a running command.
            try { await RecordImport(); }
            catch (Exception e) when (e is IOException or InvalidDataException or InvalidOperationException or OperationCanceledException) { }
            throw;
        }
        return await RecordImport();
    }

    async Task RequireUnchangedGameplayAsync(GameplaySnapshot snapshot, string backup, CancellationToken ct)
    {
        // The launcher lock does not exclude edits from another Mods window.
        // A data pack's retained ZIP can still be pristine after the installed
        // directory changes. Check the live folder as well as the rollback copy.
        foreach (var copy in snapshot.Backups)
        {
            var archive = FileSafety.Child(backup, copy.Archive);
            var old = snapshot.Mods.Mods.Single(m => m.Id == copy.Id);
            FileSafety.RejectLink(archive);
            if (new FileInfo(archive).Length != copy.Bytes || await HellForgePack.HashAsync(archive, ct) != copy.Sha256 ||
                await ExistingGameplayContentHashAsync(old, ct) != copy.ContentHash)
                throw new InvalidOperationException("Gameplay files changed while the backup was being prepared. Nothing was imported. Review the files and try again.");
        }
        var current = await ModsAsync(ct);
        if (current.Problems.Length != 0 || current.Code != snapshot.Mods.Code ||
            PackState(current) != PackState(snapshot.Mods) ||
            ReadSharing() != (snapshot.HadShare, snapshot.Share))
            throw new InvalidOperationException("The mod selection changed while the backup was being prepared. Nothing was imported. Review the selection and try again.");
    }

    string? CurrentInstalledAppearanceMode(HellForgeMods catalog)
    {
        var active = catalog.Mods.Where(m => m.Enabled && HellForgePack.IsStarWarsOverhaulMod(m)).ToList();
        if (active.Count == 1)
            return active[0].Id == HellForgePack.PackId("empire") ? "empire" : "commandos";
        if (active.Count == 0 && (catalog.Mods.Any(HellForgePack.IsStarWarsOverhaulMod) ||
            (GameplayDefaultsApplied && !catalog.Mods.Any(m => m.Enabled && HellForgePreset.IsModeCompanion(m.Id)))))
            return "regular";
        return null;
    }

    static string? NormalizeCompanionMode(string? mode) => string.IsNullOrEmpty(mode)
        ? null
        : mode.Equals("empire", StringComparison.OrdinalIgnoreCase) ? "empire"
        : mode.Equals("regular", StringComparison.OrdinalIgnoreCase) ? "regular"
        : (mode.Equals("clonedivers", StringComparison.OrdinalIgnoreCase) || mode.Equals("commandos", StringComparison.OrdinalIgnoreCase)) ? "commandos"
        : null;

    static bool HasInstalledCompanionDrift(HellForgeMods catalog, string companionMode)
    {
        var needed = HellForgePreset.RequiredCompanionsForMode(companionMode).ToHashSet(StringComparer.Ordinal);
        return catalog.Mods.Any(m => HellForgePreset.IsModeCompanion(m.Id) && m.Enabled != needed.Contains(m.Id));
    }

    // ModCatalog.Ordered applies the requested order within each group. The CLI also
    // classifies client-only code mods as cosmetic and pins Local Stats to the top.
    static string[] EffectiveGameplayOrder(JsonElement listing, IEnumerable<string> requested)
    {
        var cosmetic = listing.GetProperty("mods").EnumerateArray()
            .Where(m => OptionalText(m, "group") is { } group ? group == "cosmetic" :
                Text(m, "id").StartsWith("pack.", StringComparison.Ordinal))
            .Select(m => Text(m, "id")).ToHashSet(StringComparer.Ordinal);
        return requested.OrderBy(cosmetic.Contains).ThenBy(id => id != "zz.local.stats").ToArray();
    }

    async Task ConfigureGameplayAsync(HellForgeMods imported, GameplayIntent intent, (bool HadShare, bool Share) share,
        CancellationToken ct, IProgress<OperationProgress>? richProgress, string? companionMode)
    {
        var changes = intent.Changes!;
        var listing = await commands.RunAsync(["mods"], ct);
        var catalog = ParseMods(listing);
        if (catalog.Problems.Length != 0 || PackState(catalog) != PackState(imported))
            throw new InvalidOperationException("The mod selection changed during gameplay verification.");
        var wanted = HellForgeGameplayCatalog.Pinned.Order.ToHashSet(StringComparer.Ordinal);
        bool hasCompanionMode = !string.IsNullOrEmpty(companionMode);
        var requiredForMode = hasCompanionMode
            ? HellForgePreset.RequiredCompanionsForMode(companionMode!).ToHashSet(StringComparer.Ordinal)
            : new HashSet<string>(StringComparer.Ordinal);
        bool WantEnabled(string id) => wanted.Contains(id) &&
            (!hasCompanionMode || !HellForgePreset.IsModeCompanion(id) || requiredForMode.Contains(id));
        var switches = catalog.Mods.Where(mod =>
            !(HellForgeGameplayCatalog.Pinned.Artifacts.Any(a => a.Id == mod.Id && a.Optional) &&
              !(hasCompanionMode && HellForgePreset.IsModeCompanion(mod.Id)) &&
              !changes.InstalledByTx.ContainsKey(mod.Id)) &&
            (wanted.Contains(mod.Id) || HellForgePreset.IsConflictingAlternative(mod)) &&
            mod.Enabled != WantEnabled(mod.Id)).ToList();
        var installedDogs = catalog.Mods.SingleOrDefault(m => m.Id == HellForgePreset.GuardDogs);
        var presentAuxOff = HellForgePreset.GuardDogsAuxiliaryOffOptions
            .Where(aux => installedDogs?.Options?.Any(o => o.Name == aux) == true)
            .ToArray();
        var dogOptions = HellForgePreset.GuardDogsRequiredOnOptions
            .Select(name => (Name: name, On: true))
            .Concat(HellForgePreset.GuardDogsRequiredOffOptions.Select(name => (Name: name, On: false)))
            .Concat(presentAuxOff.Select(name => (Name: name, On: false)))
            .ToArray();
        int totalSteps = switches.Count + 1 + dogOptions.Length + 2;
        int step = 0;
        void ReportStep(string detail) => richProgress?.Report(new("Configuring gameplay preset", detail, ++step, totalSteps, CanCancel: false));

        async Task ConfigureMod(string[] args, bool on, string? option = null)
        {
            await RequireGameplayIdleAsync(ct);
            var id = args[2];
            var index = catalog.Mods.FindIndex(m => m.Id == id);
            var mod = catalog.Mods[index];
            var live = await ModsAsync(ct);
            if (live.Problems.Length != 0 || live.Mods.SingleOrDefault(m => m.Id == id) is not { } actual ||
                GameplayModStamp(actual) != GameplayModStamp(mod))
                throw new InvalidOperationException("The mod changed during setup: " + mod.Name);
            var next = mod;
            if (args[0] == "mod-switch")
            {
                changes.SwitchedByTx.Add(id, mod.Enabled);
                next = mod with { Enabled = on };
            }
            else if (mod.Options != null)
            {
                var options = mod.Options.ToArray();
                for (int i = 0; i < options.Length; i++)
                {
                    var item = options[i];
                    if (item.On == on || option != null && item.Name != option) continue;
                    if (!changes.OptionsByTx.TryGetValue(id, out var prior))
                        changes.OptionsByTx[id] = prior = [];
                    prior.Add(item.Name, item.On);
                    options[i] = item with { On = on };
                    next = mod with { Options = options };
                }
            }
            if (next != mod)
            {
                // Until the CLI acknowledges the change, either exact state can be ours.
                if (changes.InstalledByTx.ContainsKey(id))
                    changes.PendingInstalled = new(id, GameplayModStamp(next));
                WriteGameplayIntent(intent);
            }
            await commands.RunAsync(args, ct);
            catalog.Mods[index] = next;
            if (changes.PendingInstalled is { } applied)
            {
                changes.InstalledByTx[id] = applied.Stamp;
                changes.PendingInstalled = null;
                WriteGameplayIntent(intent);
            }
        }

        foreach (var mod in switches)
        {
            var on = WantEnabled(mod.Id);
            ReportStep((on ? "Enabling " : "Disabling ") + mod.Name);
            await ConfigureMod(["mod-switch", "--id", mod.Id, "--on", on ? "yes" : "no"], on);
        }
        ReportStep("Configuring " + HellForgePreset.BingusSharedLoader);
        await ConfigureMod(["mod-pack", "--id", HellForgePreset.BingusSharedLoader, "--all", "yes"], true);
        foreach (var (option, wantDogOption) in dogOptions)
        {
            ReportStep("Configuring Guard Dogs: " + option);
            await ConfigureMod(["mod-pack", "--id", HellForgePreset.GuardDogs, "--option", option, "--on",
                wantDogOption ? "yes" : "no"], wantDogOption, option);
        }
        ReportStep("Applying gameplay load order");
        var ordered = EffectiveGameplayOrder(listing, HellForgeGameplayCatalog.Pinned.Order
            .Where(id => catalog.Mods.Any(m => m.Id == id)).Concat(catalog.Mods.Select(m => m.Id).Where(id => !wanted.Contains(id))));
        if (!catalog.Mods.Select(m => m.Id).SequenceEqual(ordered))
        {
            await RequireGameplayIdleAsync(ct);
            var live = await ModsAsync(ct);
            if (live.Problems.Length != 0 || !live.Mods.Select(m => m.Id).SequenceEqual(catalog.Mods.Select(m => m.Id)))
                throw new InvalidOperationException("The mod order changed during gameplay setup.");
            changes.ReorderedByTx = ordered;
            WriteGameplayIntent(intent);
            await commands.RunAsync(["mod-order", "--ids", string.Join(",", ordered)], ct);
        }
        ReportStep("Saving mod-sharing setting");
        await RequireGameplayIdleAsync(ct);
        // Saving options or order materializes HellForge's implicit sharing default.
        var liveShare = ReadSharing();
        if (liveShare != share && !(share == (false, true) && liveShare == (true, true)))
            throw new InvalidOperationException("The mod sharing preference changed during setup.");
        if (share != (true, false))
        {
            changes.SharingByTx = true;
            WriteGameplayIntent(intent);
            WriteSharing(true, false, ct);
        }
    }

    // Official 0.4 external-launcher file contract. Change only the sharing
    // preference; preserve every other field and use atomic replacement.
    (bool HadShare, bool Share) ReadSharing()
    {
        var path = FileSafety.Child(Path.Combine(Root, "mods"), "hellforge-mods.json"); RejectAncestors(path);
        if (!File.Exists(path)) return (false, true);
        if (new FileInfo(path).Length > 4 * 1024 * 1024) throw new InvalidDataException("Mod preferences are oversized.");
        var json = JsonNode.Parse(File.ReadAllText(path)) as JsonObject ?? throw new InvalidDataException("Invalid mod preferences.");
        return json.TryGetPropertyValue("share", out var value) ? (true, value?.GetValue<bool>() ?? throw new InvalidDataException("Invalid sharing preference.")) : (false, true);
    }
    void WriteSharing(bool present, bool value, CancellationToken ct)
    {
        var path = FileSafety.Child(Path.Combine(Root, "mods"), "hellforge-mods.json"); RejectAncestors(path);
        if (File.Exists(path) && new FileInfo(path).Length > 4 * 1024 * 1024) throw new InvalidDataException("Mod preferences are oversized.");
        var before = File.Exists(path) ? File.ReadAllText(path) : null;
        var json = before == null ? new JsonObject { ["format"] = 1 } : JsonNode.Parse(before) as JsonObject ?? throw new InvalidDataException("Invalid mod preferences.");
        if (present) json["share"] = value; else json.Remove("share");
        var temp = path + ".clonedivers-" + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var file = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            { JsonSerializer.Serialize(file, json, HellForgePack.Json); file.Flush(flushToDisk: true); }
            if ((File.Exists(path) ? File.ReadAllText(path) : null) != before) throw new IOException("Forge mod preferences changed during setup; retry after closing its Mods page.");
            ct.ThrowIfCancellationRequested(); File.Move(temp, path, true);
        }
        finally { if (File.Exists(temp)) File.Delete(temp); }
        if (ReadSharing() != (present, present ? value : true)) throw new IOException("Forge mod sharing could not be confirmed.");
    }

    async Task ImportGameplayArchiveAsync(string id, string source, long bytes, string expectedSha, CancellationToken ct,
        Func<Task> beforeImport)
    {
        // A unique author-archive filename makes the official importer create a
        // fresh unpacked cache even when repairing identical archive bytes.
        var imports = Path.Combine(GameplayCache, "imports"); RejectAncestors(imports); Directory.CreateDirectory(imports);
        var copy = FileSafety.Child(imports, Guid.NewGuid().ToString("N") + ".zip");
        // Bind the bytes handed off to the CLI to the reviewed catalog or the recovery snapshot.
        // Rehashing the source and comparing only to that value would accept a swap after preflight.
        HellForgeGameplayCatalog.RejectLinks(source);
        var copiedHash = await PackArtifactEngine.CopyAndHashAsync(source, copy, bytes, ct);
        if (!copiedHash.Equals(expectedSha, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Gameplay import copy changed during preparation.");
        using var locked = new FileStream(copy, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (locked.Length != bytes ||
            !Convert.ToHexString(await SHA256.HashDataAsync(locked, ct)).Equals(expectedSha, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Gameplay archive changed before import.");
        await RequireGameplayIdleAsync(ct);
        await beforeImport();
        if (Game.IsRunning()) throw new InvalidOperationException("Close Helldivers 2 before importing gameplay mods.");
        var result = await commands.RunAsync(["mod-add", "--file", copy], ct);
        if (result.ValueKind == JsonValueKind.Object && OptionalText(result, "id") is { } imported && imported != id)
            throw new InvalidDataException("Forge imported an unexpected gameplay mod.");
    }

    // The official hash command cannot read a cosmetic pack folder (it wants
    // hellforge-mod.json); its backup ZIP is what recovery imports, so attest that.
    internal static string BackupHashSource(HellForgeMod old, string backupZip) => old.Id.StartsWith("pack.", StringComparison.Ordinal) ? backupZip : old.Folder;
    static async Task SnapshotGameplayAsync(string folder, string archive, CancellationToken ct, CompressionLevel compression = CompressionLevel.Optimal)
    {
        using var output = new FileStream(archive, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        using var zip = new ZipArchive(output, ZipArchiveMode.Create);
        var queue = new Queue<string>(); queue.Enqueue(folder); long bytes = 0; int count = 0;
        while (queue.TryDequeue(out var directory))
            foreach (var path in Directory.EnumerateFileSystemEntries(directory).OrderBy(p => p, StringComparer.Ordinal))
            {
                ct.ThrowIfCancellationRequested(); FileSafety.RejectLink(path);
                if (Directory.Exists(path))
                {
                    if (!Directory.EnumerateFileSystemEntries(path).Any())
                        zip.CreateEntry(Path.GetRelativePath(folder, path).Replace('\\', '/') + "/");
                    else
                        queue.Enqueue(path);
                    continue;
                }
                bytes = checked(bytes + new FileInfo(path).Length);
                if (++count > 20000 || bytes > 256L * 1024 * 1024) throw new InvalidDataException("Gameplay backup exceeds the supported inventory size.");
                var entry = zip.CreateEntry(Path.GetRelativePath(folder, path).Replace('\\', '/'), compression);
                using var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                using var stream = entry.Open();
                await input.CopyToAsync(stream, ct);
            }
    }

    public async Task RecoverGameplayAsync(CancellationToken ct = default)
    {
        using var budget = CancellationTokenSource.CreateLinkedTokenSource(ct); budget.CancelAfter(TimeSpan.FromMinutes(10)); ct = budget.Token;
        using var operation = LockPackChange(); RequireCliQuiescent();
        var intent = ReadGameplayIntent() ?? throw new InvalidOperationException("No interrupted gameplay setup was found.");
        if (intent.State != "pending") return;
        if (intent.Catalog != HellForgeGameplayCatalog.Pinned.Id || intent.Changes == null)
            RetireGameplayIntent(intent, "Gameplay setup from an earlier launcher cannot be restored automatically.");
        await RestoreGameplayAsync(intent, ct);
    }

    void RetireGameplayIntent(GameplayIntent intent, string reason)
    {
        var retired = GameplayIntentPath + ".retired-" + Guid.NewGuid().ToString("N"); RejectAncestors(retired);
        // Preserve earlier one-time offers so a retry cannot reinstall removed defaults.
        // Keep the original pending record intact without claiming its snapshot was restored.
        var offered = AppliedOptionalDefaults(intent);
        if (offered.Count != 0)
            WriteGameplayIntent(intent with {
                State = "retired", Changes = null, OptionalDefaults = offered.OrderBy(id => id, StringComparer.Ordinal).ToArray()
            }, retired);
        else
            File.Move(GameplayIntentPath, retired);
        throw new InvalidOperationException(reason + " The setup backup was kept at " + intent.Backup + ". Prepare again to install the current preset.");
    }

    async Task RestoreGameplayAsync(GameplayIntent intent, CancellationToken ct)
    {
        await RequireGameplayIdleAsync(ct);
        var path = FileSafety.Child(intent.Backup, "before.json");
        if (new FileInfo(path).Length > 4 * 1024 * 1024 || await HellForgePack.HashAsync(path, ct) != intent.SnapshotSha256) throw new InvalidDataException("Gameplay recovery metadata changed.");
        var snapshot = JsonSerializer.Deserialize<GameplaySnapshot>(await File.ReadAllTextAsync(path, ct), HellForgePack.Json) ?? throw new InvalidDataException("Empty gameplay snapshot.");
        var artifacts = HellForgeGameplayCatalog.Pinned.Artifacts;
        if (!Root.Equals(snapshot.Root, RecoveryPathComparison) || snapshot.Backups.Any(b => artifacts.All(a => a.Id != b.Id)) || snapshot.Mods.Mods.Select(m => m.Id).Distinct().Count() != snapshot.Mods.Mods.Count)
            throw new InvalidDataException("Gameplay snapshot is invalid for this installation.");
        var changes = intent.Changes ?? throw new InvalidDataException("This gameplay backup has no record of which mods setup changed. Review it before recovering.");
        var originals = snapshot.Mods.Mods.ToDictionary(m => m.Id);
        var installed = changes.InstalledByTx;
        var pending = changes.PendingInstalled;
        var importing = changes.PendingImport;
        // Earlier writers used one empty stamp between dispatch and readback. Never roll it back as an owned row.
        if (importing == null && installed?.FirstOrDefault(p => p.Value == "").Key is { } legacyId)
        {
            importing = legacyId;
            installed.Remove(legacyId);
        }
        bool ValidImport(string id) => artifacts.Any(a => a.Id == id) &&
            originals.ContainsKey(id) == snapshot.Backups.Any(b => b.Id == id);
        // The old loader-first path omitted the switch record. Require both exact stamps below.
        bool legacyLoader = pending?.Id == HellForgePreset.BingusSharedLoader && installed is { Count: 1 } &&
            changes.SwitchedByTx is { Count: 0 } && changes.OptionsByTx is { Count: 0 } && !changes.SharingByTx;
        if (installed == null || changes.OptionsByTx == null || changes.SwitchedByTx == null ||
            importing != null && (!ValidImport(importing) || installed.ContainsKey(importing) || pending != null ||
                changes.SwitchedByTx.ContainsKey(importing) || changes.OptionsByTx.ContainsKey(importing)) ||
            pending != null && (string.IsNullOrEmpty(pending.Id) || !FileSafety.IsSha256(pending.Stamp) ||
                !installed.TryGetValue(pending.Id, out var prior) || !FileSafety.IsSha256(prior) ||
                !legacyLoader && !changes.SwitchedByTx.ContainsKey(pending.Id) && !changes.OptionsByTx.ContainsKey(pending.Id)) ||
            installed.Any(p => !ValidImport(p.Key) || !FileSafety.IsSha256(p.Value)) ||
            changes.OptionsByTx.Any(p => p.Key is not (HellForgePreset.GuardDogs or HellForgePreset.BingusSharedLoader) ||
                p.Value == null || !installed.ContainsKey(p.Key) && (!originals.TryGetValue(p.Key, out var mod) ||
                p.Value.Any(o => mod.Options?.Any(item => item.Name == o.Key && item.On == o.Value) != true))) ||
            changes.SwitchedByTx.Keys.Any(id => !installed.ContainsKey(id) &&
                (!originals.TryGetValue(id, out var mod) || mod.Enabled != changes.SwitchedByTx[id] ||
                !HellForgeGameplayCatalog.Pinned.Order.Contains(id) && !HellForgePreset.IsConflictingAlternative(mod))))
            throw new InvalidDataException("Invalid gameplay recovery changes.");
        var backups = snapshot.Backups.Where(b => b.Id == importing || installed.ContainsKey(b.Id)).ToList();
        foreach (var copy in backups)
        {
            FileSafety.ValidateLeaf(copy.Archive); var file = FileSafety.Child(intent.Backup, copy.Archive);
            if (new FileInfo(file).Length != copy.Bytes || await HellForgePack.HashAsync(file, ct) != copy.Sha256 || await GameplayHashAsync(file, ct) != copy.ContentHash)
                throw new InvalidDataException("Gameplay backup content changed.");
        }
        var listing = await commands.RunAsync(["mods"], ct);
        var current = ParseMods(listing);
        if (importing != null)
        {
            // Decide before undoing any confirmed import, including dependencies of the unconfirmed mod.
            var artifact = artifacts.Single(a => a.Id == importing);
            var original = originals.GetValueOrDefault(importing);
            var found = current.Mods.SingleOrDefault(m => m.Id == importing);
            string? content = null;
            if (found != null)
            {
                try { content = await ExistingGameplayContentHashAsync(found, ct); }
                catch (HellForgeCommandOutcomeUnknownException) { throw; }
                catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or JsonException)
                { RetireGameplayIntent(intent, "Recovery could not verify " + artifact.Name + " and left the mods unchanged. " + e.Message); }
            }
            bool unchanged = original == null ? found == null : found != null &&
                GameplayModStamp(found) == GameplayModStamp(original) && content == backups.Single(b => b.Id == importing).ContentHash;
            if (!unchanged)
            {
                // Pinned bytes are reusable, but cannot prove who installed them or chose the live settings.
                bool matches = found != null && content == artifact.ContentHash &&
                    (artifact.Version.Length == 0 ? found.Name == artifact.Name : found.Version == artifact.Version);
                RetireGameplayIntent(intent, matches
                    ? artifact.Name + " matches the preset. Recovery kept the unconfirmed import and its settings."
                    : "Could not confirm the interrupted import of " + artifact.Name + ". Recovery left the current mods unchanged.");
            }
        }
        if (current.Problems.Length != 0) throw new InvalidDataException("Resolve the mod catalog errors before recovering gameplay.");
        // Earlier journals saved the requested sequence before HellForge regrouped it.
        // A restarted recovery may already have removed newly imported rows on an earlier attempt.
        var effectiveOrder = changes.ReorderedByTx == null ? null : EffectiveGameplayOrder(listing, changes.ReorderedByTx);
        var presentIds = current.Mods.Select(m => m.Id).ToHashSet(StringComparer.Ordinal);
        bool restoreOrder = effectiveOrder != null &&
            current.Mods.Select(m => m.Id).SequenceEqual(effectiveOrder.Where(id => presentIds.Contains(id) || originals.ContainsKey(id)));
        foreach (var (id, stamp) in installed.OrderBy(pair => pair.Key == HellForgePreset.BingusSharedLoader))
        {
            var artifact = artifacts.Single(a => a.Id == id);
            var copy = backups.SingleOrDefault(b => b.Id == id);
            var found = current.Mods.SingleOrDefault(m => m.Id == id);
            if (found == null && copy == null) continue; // already removed on a previous recovery attempt
            if (legacyLoader && (found == null || GameplayModStamp(found with { Enabled = false }) != stamp ||
                GameplayModStamp(found with { Enabled = true }) != pending!.Stamp))
                throw new InvalidDataException("Could not confirm the interrupted Bingus loader switch.");
            if (copy != null && found != null && found.Version == originals[id].Version &&
                await ExistingGameplayContentHashAsync(found, ct) == copy.ContentHash) continue;

            async Task RequireOwnedImport()
            {
                var observed = found == null ? null : GameplayModStamp(found);
                if (found == null || observed != stamp && (pending?.Id != id || observed != pending.Stamp) ||
                    await InstalledGameplayHashAsync(found, artifact, ct) != artifact.ContentHash)
                    throw new InvalidDataException("An imported gameplay mod changed after setup: " + artifact.Name);
                if (legacyLoader)
                {
                    // A second interruption could leave the old loader in place with a different folder or name.
                    changes.SwitchedByTx.Add(id, false);
                    WriteGameplayIntent(intent);
                }
                var latest = await ModsAsync(ct);
                if (latest.Problems.Length != 0 || latest.Mods.SingleOrDefault(m => m.Id == id) is not { } live ||
                    GameplayModStamp(live) != observed)
                    throw new InvalidDataException("The imported gameplay mod changed during recovery: " + artifact.Name);
            }
            if (copy != null)
                await ImportGameplayArchiveAsync(id, FileSafety.Child(intent.Backup, copy.Archive), copy.Bytes, copy.Sha256, ct, RequireOwnedImport);
            else
            {
                await RequireGameplayIdleAsync(ct);
                await RequireOwnedImport();
                if (Game.IsRunning()) throw new InvalidOperationException("Close Helldivers 2 before removing gameplay mods.");
                await commands.RunAsync(["mod-remove", "--id", id], ct);
            }
        }

        bool RestoreSwitch(string id) => installed.ContainsKey(id) || changes.SwitchedByTx.ContainsKey(id);
        var touched = snapshot.Mods.Mods.Where(m => RestoreSwitch(m.Id) || changes.OptionsByTx.ContainsKey(m.Id)).ToList();
        IEnumerable<HellForgeOption> RestoreOptions(HellForgeMod old) => (old.Options ?? []).Where(o =>
            installed.ContainsKey(old.Id) || changes.OptionsByTx.TryGetValue(old.Id, out var prior) && prior.ContainsKey(o.Name));
        foreach (var old in touched.OrderBy(m => m.Id == HellForgePreset.BingusSharedLoader))
        {
            var found = (await ModsAsync(ct)).Mods.SingleOrDefault(m => m.Id == old.Id);
            if (found == null || found.Version != old.Version || !installed.ContainsKey(old.Id) &&
                !string.Equals(found.Folder, old.Folder, RecoveryPathComparison))
                throw new InvalidDataException("A changed gameplay mod was removed or replaced: " + old.Name);
            if (RestoreSwitch(old.Id) && found.Enabled != old.Enabled)
            {
                await RequireGameplayIdleAsync(ct);
                await commands.RunAsync(["mod-switch", "--id", old.Id, "--on", old.Enabled ? "yes" : "no"], ct);
            }
            foreach (var option in RestoreOptions(old))
                if (found.Options?.FirstOrDefault(o => o.Name == option.Name)?.On != option.On)
                { await RequireGameplayIdleAsync(ct); await commands.RunAsync(["mod-pack", "--id", old.Id, "--option", option.Name, "--on", option.On ? "yes" : "no"], ct); }
        }
        var previousOrder = snapshot.Mods.Mods.Select(m => m.Id).ToArray();
        if (restoreOrder)
        {
            await RequireGameplayIdleAsync(ct);
            var now = (await ModsAsync(ct)).Mods.Select(m => m.Id).ToArray();
            // Undo only our imports and ordering. A later edit to any other row wins.
            restoreOrder = now.ToHashSet().SetEquals(previousOrder) &&
                now.Where(id => !installed.ContainsKey(id)).SequenceEqual(effectiveOrder!.Where(id => !installed.ContainsKey(id)));
            if (restoreOrder && !now.SequenceEqual(previousOrder))
                await commands.RunAsync(["mod-order", "--ids", string.Join(",", previousOrder)], ct);
        }
        if (changes.SharingByTx)
        {
            await RequireGameplayIdleAsync(ct);
            if (ReadSharing() == (true, false)) WriteSharing(snapshot.HadShare, snapshot.Share, ct);
        }
        var verified = await ModsAsync(ct);
        if (restoreOrder && !verified.Mods.Select(m => m.Id).SequenceEqual(previousOrder) || verified.Problems.Length != 0 ||
            verified.Mods.Any(m => installed.ContainsKey(m.Id) && !originals.ContainsKey(m.Id)))
            throw new InvalidDataException("The previous gameplay mod order could not be confirmed restored.");
        foreach (var old in touched.OrderBy(m => m.Id == HellForgePreset.BingusSharedLoader))
        {
            var actual = verified.Mods.Single(m => m.Id == old.Id);
            if (RestoreSwitch(old.Id) && actual.Enabled != old.Enabled ||
                RestoreOptions(old).Any(option => actual.Options?.FirstOrDefault(o => o.Name == option.Name)?.On != option.On))
                throw new InvalidDataException("Previous gameplay options could not be confirmed restored: " + old.Name);
        }
        foreach (var copy in backups)
        {
            var actual = verified.Mods.Single(m => m.Id == copy.Id);
            if (await ExistingGameplayContentHashAsync(actual, ct) != copy.ContentHash)
                throw new InvalidDataException("Previous gameplay content could not be confirmed restored: " + actual.Name);
        }
        if (intent.PriorCatalog == "none")
            WriteGameplayIntent(intent with { State = "restored", OptionalDefaultsApplied = false, OptionalDefaults = null, Changes = null });
        else
            WriteGameplayIntent(intent with { State = "restored", Catalog = intent.PriorCatalog ?? intent.Catalog, Changes = null });
        TryWriteGameplayBackupOutcome(intent.Backup, "restored");
    }

    static void TryWriteGameplayBackupOutcome(string backupDir, string outcome)
    {
        try
        {
            if (string.IsNullOrWhiteSpace(backupDir) || !Directory.Exists(backupDir)) return;
            FileSafety.RejectLink(backupDir);
            var target = FileSafety.Child(backupDir, "outcome.json");
            var temp = FileSafety.Child(backupDir, $"outcome.json.{Guid.NewGuid():N}.tmp");
            try
            {
                using (var fs = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    JsonSerializer.Serialize(fs, new { outcome, utc = DateTimeOffset.UtcNow }, HellForgePack.Json);
                    fs.Flush(flushToDisk: true);
                }
                FileSafety.RejectLink(target);
                File.Move(temp, target, overwrite: true);
            }
            finally
            {
                try { if (File.Exists(temp)) File.Delete(temp); } catch { }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
    }
}

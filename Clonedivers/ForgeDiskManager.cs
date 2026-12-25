using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

public sealed record ForgeDiskAnalysis(
    long GameCopyBytes,
    long ActivePackBytes,
    long DownloadCacheBytes,
    long OldBackupsBytes,
    long LogsBytes,
    long TotalBytes,
    long ReclaimableBytes);

/// <summary>
/// Analyzes disk usage across a HellForge installation + sibling Clonedivers-HellForge-cache
/// and safely cleans stale partial files, completed backups, and superseded staging caches
/// without ever touching game files, active mods, profiles, or account captures.
/// </summary>
public static class ForgeDiskManager
{
    // A volume may report more logical bytes than a signed 64-bit total can represent.
    internal static long ReportBytes(Int128 bytes) => (long)Int128.Clamp(bytes, 0, long.MaxValue);

    static readonly Regex ZipHashPartial = new(@"^\.zip-hashes\.json\.[0-9a-f]{8}\.partial$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex GameplayImport = new(@"^[0-9a-f]{32}\.zip$", RegexOptions.CultureInvariant);

    public static string? GetCacheRoot(string? installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return null;
        try
        {
            return HellForgeCacheLocation.Resolve(installRoot);
        }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return null;
        }
    }

    public static ForgeDiskAnalysis Analyze(string? installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || !Path.IsPathFullyQualified(installRoot))
            return new(0, 0, 0, 0, 0, 0, 0);

        string root;
        try { root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot)); }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return new(0, 0, 0, 0, 0, 0, 0);
        }

        if (IsReparsePoint(root))
            return new(0, 0, 0, 0, 0, 0, 0);

        string? cacheRoot;
        try { cacheRoot = GetCacheRoot(installRoot); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException)
        { return new(0, 0, 0, 0, 0, 0, 0); }
        if (cacheRoot == null) return new(0, 0, 0, 0, 0, 0, 0);
        bool backupsReadable = TryGetBackupStates(cacheRoot, out var protectedBackups, out var completedBackups);
        bool txLockHeld = IsAnyTransactionLockHeld(cacheRoot);
        var appearanceDownloads = Path.Combine(cacheRoot, "appearance-downloads");
        bool canCleanPacks = !txLockHeld && !IsReparsePoint(appearanceDownloads) &&
            !IsLockHeld(Path.Combine(appearanceDownloads, "download.lock"));
        var installedSelections = GetInstalledPackIdentities(root);

        long gameCopyBytes = SumDirectoryBytes(Path.Combine(root, "game"));
        long logsBytes = SumDirectoryBytes(Path.Combine(root, "logs"));

        Int128 activePackBytes = 0, oldBackupsBytes = 0, downloadCacheBytes = 0, reclaimableBytes = 0;

        // Only the launcher's hash partials in .unpacked are disposable in mods.
        var modsRoot = Path.Combine(root, "mods");
        if (Directory.Exists(modsRoot) && !IsReparsePoint(modsRoot))
        {
            try
            {
                foreach (var entry in new DirectoryInfo(modsRoot).EnumerateFileSystemInfos())
                {
                    if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                    if (entry is DirectoryInfo subDir)
                    {
                        if (subDir.Name.Equals(".unpacked", StringComparison.OrdinalIgnoreCase))
                        {
                            foreach (var f in EnumerateSafeFiles(subDir.FullName))
                            {
                                if (f.DirectoryName == subDir.FullName && ZipHashPartial.IsMatch(f.Name))
                                {
                                    downloadCacheBytes += f.Length;
                                    if (!txLockHeld) reclaimableBytes += f.Length;
                                }
                                else
                                {
                                    activePackBytes += f.Length;
                                }
                            }
                        }
                        else
                        {
                            activePackBytes += SumDirectoryBytes(subDir.FullName);
                        }
                    }
                    else if (entry is FileInfo modFile)
                    {
                        activePackBytes += modFile.Length;
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }

        // 2. Inspect sibling Clonedivers-HellForge-cache
        if (Directory.Exists(cacheRoot) && !IsReparsePoint(cacheRoot))
        {
            // 2a. Backups
            var backupsDir = Path.Combine(cacheRoot, "backups");
            if (Directory.Exists(backupsDir) && !IsReparsePoint(backupsDir))
            {
                try
                {
                    foreach (var entry in new DirectoryInfo(backupsDir).EnumerateFileSystemInfos())
                    {
                        if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                        if (entry is DirectoryInfo bDir)
                        {
                            var sz = SumDirectoryBytes(bDir.FullName);
                            oldBackupsBytes += sz;
                            var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(bDir.FullName));
                            if (backupsReadable && canCleanPacks && !protectedBackups.Contains(norm) && IsCompletedOrDeletingBackup(bDir, completedBackups))
                                reclaimableBytes += sz;
                        }
                        else if (entry is FileInfo bFile)
                        {
                            oldBackupsBytes += bFile.Length;
                        }
                    }
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }

            // 2b. Paused downloads remain available across launcher restarts.
            if (Directory.Exists(appearanceDownloads) && !IsReparsePoint(appearanceDownloads))
            {
                foreach (var f in EnumerateSafeFiles(appearanceDownloads))
                {
                    if (f.Name.Equals("download.lock", StringComparison.OrdinalIgnoreCase)) continue;
                    downloadCacheBytes += f.Length;
                }
            }

            // 2c. Prepared export staging folders
            var exportsDir = Path.Combine(cacheRoot, "exports");
            if (Directory.Exists(exportsDir) && !IsReparsePoint(exportsDir))
            {
                var reclaimableExports = canCleanPacks ? FindReclaimableExports(exportsDir, installedSelections) : [];
                try
                {
                    foreach (var entry in new DirectoryInfo(exportsDir).EnumerateFileSystemInfos())
                    {
                        if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                        if (entry is DirectoryInfo eDir)
                        {
                            var sz = SumDirectoryBytes(eDir.FullName);
                            downloadCacheBytes += sz;
                            var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(eDir.FullName));
                            if (reclaimableExports.Contains(norm) && HellForgePack.OwnedExport(eDir) != null)
                                reclaimableBytes += sz;
                        }
                        else if (entry is FileInfo eFile)
                        {
                            downloadCacheBytes += eFile.Length;
                        }
                    }
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }

            // 2d. Gameplay archive staging cache
            var gameplayDir = Path.Combine(cacheRoot, "gameplay");
            downloadCacheBytes += SumDirectoryBytes(gameplayDir);
            if (!txLockHeld)
                foreach (var import in GameplayImports(gameplayDir)) reclaimableBytes += import.Length;

            // 2e. Installer cache and extra backup files count towards usage only.
            var installersDir = Path.Combine(cacheRoot, "installers");
            if (Directory.Exists(installersDir) && !IsReparsePoint(installersDir))
            {
                foreach (var f in EnumerateSafeFiles(installersDir))
                {
                    if (f.Name.Equals("forge-setup.lock", StringComparison.OrdinalIgnoreCase)) continue;
                    downloadCacheBytes += f.Length;
                }
            }

            try
            {
                foreach (var entry in new DirectoryInfo(cacheRoot).EnumerateFileSystemInfos())
                {
                    if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                    if (entry.Name is "backups" or "appearance-downloads" or "exports" or "gameplay" or "installers" or "transactions" or "accounts")
                        continue;
                    if (entry is DirectoryInfo extraDir && (IsBackupName(extraDir.Name) || extraDir.Name.StartsWith("deleting-", StringComparison.OrdinalIgnoreCase)))
                    {
                        var sz = SumDirectoryBytes(extraDir.FullName);
                        oldBackupsBytes += sz;
                    }
                    else if (entry is FileInfo extraFile && (IsBackupName(extraFile.Name) || IsStaleTempFileName(extraFile.Name)))
                    {
                        oldBackupsBytes += extraFile.Length;
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }

        long totalBytes = ReportBytes(gameCopyBytes + activePackBytes + downloadCacheBytes + oldBackupsBytes + logsBytes);
        return new ForgeDiskAnalysis(
            GameCopyBytes: gameCopyBytes,
            ActivePackBytes: ReportBytes(activePackBytes),
            DownloadCacheBytes: ReportBytes(downloadCacheBytes),
            OldBackupsBytes: ReportBytes(oldBackupsBytes),
            LogsBytes: logsBytes,
            TotalBytes: totalBytes,
            ReclaimableBytes: ReportBytes(reclaimableBytes));
    }

    public static Task<long> CleanSafeFilesAsync(string? installRoot, CancellationToken ct = default) =>
        Task.Run(() => CleanCore(installRoot, staleOnly: false, ct), ct);

    internal static long CleanSafeFilesSync(
        string? installRoot,
        CancellationToken ct = default,
        IEnumerable<string>? preservePaths = null,
        bool reclaimUnpreservedExports = false,
        string? callerOwnedLockPath = null) =>
        CleanCore(installRoot, staleOnly: false, ct, preservePaths, reclaimUnpreservedExports, callerOwnedLockPath);

    /// <summary>
    /// Non-blocking startup/post-install background sweep. Never throws, skips active downloads/sessions,
    /// and removes stale hash partials, import copies and completed old backups.
    /// </summary>
    public static async Task<long> AutoCleanStaleAsync(string? installRoot, CancellationToken ct = default)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return 0L;
        try
        {
            return await Task.Run(() =>
            {
                try { if (Game.IsRunning()) return 0L; } catch { return 0L; }
                return CleanCore(installRoot, staleOnly: true, ct);
            }, ct).ConfigureAwait(false);
        }
        catch
        {
            return 0L;
        }
    }

    static long CleanCore(
        string? installRoot,
        bool staleOnly,
        CancellationToken ct,
        IEnumerable<string>? preservePaths = null,
        bool reclaimUnpreservedExports = false,
        string? callerOwnedLockPath = null)
    {
        ct.ThrowIfCancellationRequested();
        if (string.IsNullOrWhiteSpace(installRoot)) return 0L;
        if (!staleOnly && Game.IsRunning())
            throw new InvalidOperationException("Close Helldivers 2 before cleaning Forge cache files.");

        var pathComp = OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
        var preservedFiles = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        var preservedDirs = new HashSet<string>(OperatingSystem.IsWindows() ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal);
        if (preservePaths != null)
        {
            foreach (var rawPath in preservePaths)
            {
                if (string.IsNullOrWhiteSpace(rawPath)) continue;
                try
                {
                    var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(rawPath));
                    preservedFiles.Add(full);
                    for (var parent = Path.GetDirectoryName(full); !string.IsNullOrEmpty(parent); parent = Path.GetDirectoryName(parent))
                        preservedDirs.Add(Path.TrimEndingDirectorySeparator(parent));
                }
                catch { }
            }
        }
        bool IsPreservedTree(string dirFull)
        {
            var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(dirFull));
            if (preservedDirs.Contains(norm) || preservedFiles.Contains(norm)) return true;
            var prefix = norm + Path.DirectorySeparatorChar;
            return preservedFiles.Any(f => f.StartsWith(prefix, pathComp));
        }

        var cacheRoot = HellForgeCacheLocation.Resolve(installRoot);
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
        FileSafety.RejectLinkedAncestors(root);
        bool backupsReadable = TryGetBackupStates(cacheRoot, out var protectedBackups, out var completedBackups);
        bool txLockHeld = IsAnyTransactionLockHeld(cacheRoot, callerOwnedLockPath);
        var installedSelections = GetInstalledPackIdentities(root);
        var staleCutoffUtc = DateTime.UtcNow.AddMinutes(-15);

        Int128 freed = 0;

        // 1. A backup or temporary-looking name in mods says nothing about ownership.
        var modsRoot = Path.Combine(root, "mods");
        if (!txLockHeld && Directory.Exists(modsRoot) && !IsReparsePoint(modsRoot))
        {
            var unpacked = Path.Combine(modsRoot, ".unpacked");
            if (Directory.Exists(unpacked) && !IsReparsePoint(unpacked))
            {
                foreach (var f in SafeGetFiles(unpacked))
                {
                    ct.ThrowIfCancellationRequested();
                    if (!ZipHashPartial.IsMatch(f.Name)) continue;
                    if (staleOnly && f.LastWriteTimeUtc >= DateTime.UtcNow.AddMinutes(-2)) continue;
                    freed += TryDeleteFile(f);
                }
            }
        }

        if (!Directory.Exists(cacheRoot) || IsReparsePoint(cacheRoot))
            return ReportBytes(freed);

        // Export can read both previous-pack backups and earlier exports. Hold its lease throughout cleanup.
        var backupsDir = Path.Combine(cacheRoot, "backups");
        var exportsDir = Path.Combine(cacheRoot, "exports");
        using var lease = !txLockHeld && (Directory.Exists(backupsDir) || Directory.Exists(exportsDir))
            ? HellForgePack.TryLockDownloads(cacheRoot) : null;
        if (lease != null && backupsReadable && Directory.Exists(backupsDir) && !IsReparsePoint(backupsDir))
        {
            try
            {
                foreach (var entry in new DirectoryInfo(backupsDir).EnumerateFileSystemInfos())
                {
                    ct.ThrowIfCancellationRequested();
                    if (entry.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                    if (entry is DirectoryInfo bDir)
                    {
                        var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(bDir.FullName));
                        if (protectedBackups.Contains(norm) || IsPreservedTree(norm)) continue;
                        if (!IsCompletedOrDeletingBackup(bDir, completedBackups, staleOnly, staleCutoffUtc)) continue;
                        freed += TryDeleteDirectorySafe(cacheRoot, bDir.FullName);
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }

        // 3. Leave partial downloads intact and reclaim only completed launcher exports.
        if (lease != null && Directory.Exists(exportsDir) && !IsReparsePoint(exportsDir))
        {
            var reclaimableExports = FindReclaimableExports(exportsDir, installedSelections, reclaimUnpreservedExports);
            foreach (var folder in reclaimableExports)
            {
                ct.ThrowIfCancellationRequested();
                if (IsPreservedTree(folder)) continue;
                if (staleOnly && Directory.GetLastWriteTimeUtc(folder) >= staleCutoffUtc) continue;
                if (HellForgePack.OwnedExport(new DirectoryInfo(folder)) == null) continue;
                freed += TryDeleteDirectorySafe(cacheRoot, folder);
            }
        }

        // 4. The importer creates GUID-named ZIP copies here. Retired catalogs have no ownership record.
        if (!txLockHeld)
        {
            foreach (var import in GameplayImports(Path.Combine(cacheRoot, "gameplay")))
            {
                ct.ThrowIfCancellationRequested();
                if (preservedFiles.Contains(import.FullName) || staleOnly && import.LastWriteTimeUtc >= staleCutoffUtc) continue;
                freed += TryDeleteFile(import);
            }
        }

        return ReportBytes(freed);
    }

    static IEnumerable<FileInfo> GameplayImports(string gameplayDir)
    {
        var catalog = Path.Combine(gameplayDir, HellForgeGameplayCatalog.Pinned.Id);
        if (IsReparsePoint(gameplayDir) || IsReparsePoint(catalog)) return [];
        return SafeGetFiles(Path.Combine(catalog, "imports")).Where(f => GameplayImport.IsMatch(f.Name));
    }

    static HashSet<string> FindReclaimableExports(
        string exportsDir,
        HashSet<string> installedSelections,
        bool reclaimUnpreservedExports = false)
    {
        var reclaimable = new HashSet<string>(PlatformPaths.Comparer);
        try
        {
            var validByMode = new List<(DirectoryInfo Dir, HellForgePack.Selection Selection, string Identity)>();
            foreach (var dir in new DirectoryInfo(exportsDir).EnumerateDirectories())
            {
                if (dir.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                // Defer full hashes until the folder is eligible for reclamation.
                if (HellForgePack.OwnedExport(dir, verifyPayloads: false) is not { } sel) continue;
                if (dir.Name.StartsWith("deleting-", StringComparison.Ordinal)) reclaimable.Add(dir.FullName);
                else validByMode.Add((dir, sel, HellForgePack.SelectionIdentity(sel)));
            }

            // Any receipted export that is already installed in mods/ (duplicate copy) or superseded by a newer export of the same mode is reclaimable.
            // Under low-space capacity preflight (reclaimUnpreservedExports=true), launcher-named staging exports not referenced by plan.Local are also reclaimable.
            foreach (var group in validByMode.GroupBy(x => x.Selection.Mode, StringComparer.OrdinalIgnoreCase))
            {
                var ordered = group.OrderByDescending(x => x.Dir.LastWriteTimeUtc).ThenBy(x => x.Dir.Name, StringComparer.Ordinal).ToList();
                for (int i = 0; i < ordered.Count; i++)
                {
                    var item = ordered[i];
                    var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(item.Dir.FullName));
                    if (installedSelections.Contains(item.Identity) || i > 0 || reclaimUnpreservedExports)
                        reclaimable.Add(norm);
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return reclaimable;
    }

    static bool TryGetBackupStates(string cacheRoot, out HashSet<string> protectedPaths, out HashSet<string> completedPaths)
    {
        protectedPaths = new HashSet<string>(PlatformPaths.Comparer);
        completedPaths = new HashSet<string>(PlatformPaths.Comparer);
        var txDir = Path.Combine(cacheRoot, "transactions");
        // Exists alone also returns false for inaccessible folders, files and dangling links.
        if (IsReparsePoint(txDir) || File.Exists(txDir)) return false;
        if (!Directory.Exists(txDir)) return true;

        try
        {
            foreach (var path in Directory.EnumerateFiles(txDir))
            {
                var fileName = Path.GetFileName(path);
                if (fileName.EndsWith(".lock", StringComparison.OrdinalIgnoreCase) || IsStaleTempFileName(fileName))
                    continue;

                try
                {
                    if (IsReparsePoint(path)) return false;
                    var len = new FileInfo(path).Length;
                    if (len <= 0 || len > 16384) return false;
                    using var doc = JsonDocument.Parse(File.ReadAllText(path));
                    if (doc.RootElement.ValueKind != JsonValueKind.Object) return false;

                    string? backup = null;
                    string? state = null;
                    foreach (var prop in doc.RootElement.EnumerateObject())
                    {
                        if (prop.Name.Equals("Backup", StringComparison.OrdinalIgnoreCase))
                        {
                            if (backup != null || prop.Value.ValueKind != JsonValueKind.String) return false;
                            backup = prop.Value.GetString();
                        }
                        else if (prop.Name.Equals("State", StringComparison.OrdinalIgnoreCase))
                        {
                            if (state != null || prop.Value.ValueKind != JsonValueKind.String) return false;
                            state = prop.Value.GetString();
                        }
                    }

                    if (string.IsNullOrWhiteSpace(backup) || !Path.IsPathFullyQualified(backup)) return false;
                    var normBackup = Path.TrimEndingDirectorySeparator(Path.GetFullPath(backup));
                    // Terminal completed records ("applied" / "restored") provide positive completion evidence;
                    // non-terminal states ("pending", "outcome-unknown", "recovery-needed", missing) — including
                    // retired older-catalog recovery records (*.gameplay.json.retired-*) — remain strictly protected.
                    if (state is "applied" or "restored")
                        completedPaths.Add(normBackup);
                    else
                    {
                        protectedPaths.Add(normBackup);
                        // An offline cache move retains absolute paths in pending records.
                        // Protect the corresponding local backup even if an outcome exists.
                        if (string.Equals(Path.GetFileName(Path.GetDirectoryName(normBackup)), "backups", PlatformPaths.Comparison))
                            protectedPaths.Add(Path.Combine(cacheRoot, "backups", Path.GetFileName(normBackup)));
                    }
                }
                catch
                {
                    // Fail-closed on backups/ if any active or retired transaction record is unreadable, oversized, or corrupt.
                    return false;
                }
            }
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }

    static bool IsAnyTransactionLockHeld(string cacheRoot, string? callerOwnedLockPath = null)
    {
        var txDir = Path.Combine(cacheRoot, "transactions");
        if (IsReparsePoint(txDir) || File.Exists(txDir)) return true;
        if (!Directory.Exists(txDir)) return false;
        string? normalizedOwned = null;
        if (!string.IsNullOrWhiteSpace(callerOwnedLockPath))
        {
            try { normalizedOwned = Path.GetFullPath(callerOwnedLockPath); } catch { }
        }
        try
        {
            foreach (var lockFile in Directory.EnumerateFiles(txDir, "*.lock"))
            {
                if (IsReparsePoint(lockFile))
                    return true;
                if (normalizedOwned != null && string.Equals(Path.GetFullPath(lockFile), normalizedOwned, PlatformPaths.Comparison))
                    continue;
                if (IsLockHeld(lockFile))
                    return true;
            }
            return false;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return true;
        }
    }

    static HashSet<string> GetInstalledPackIdentities(string installRoot)
    {
        var set = new HashSet<string>(StringComparer.Ordinal);
        var mods = Path.Combine(installRoot, "mods");
        if (!Directory.Exists(mods) || IsReparsePoint(mods)) return set;
        try
        {
            foreach (var dir in new DirectoryInfo(mods).EnumerateDirectories())
            {
                if (dir.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                try
                {
                    if (HellForgePack.ReadStorageReceipt(dir.FullName) is { } sel)
                        set.Add(HellForgePack.SelectionIdentity(sel));
                }
                catch { }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return set;
    }

    static bool IsCompletedOrDeletingBackup(DirectoryInfo dir, HashSet<string> completedBackups, bool staleOnly = false, DateTime staleCutoffUtc = default)
    {
        if (staleOnly && dir.Name.StartsWith("gameplay-", StringComparison.OrdinalIgnoreCase) && dir.LastWriteTimeUtc >= staleCutoffUtc)
            return false;
        var norm = Path.TrimEndingDirectorySeparator(Path.GetFullPath(dir.FullName));
        if (!HellForgePack.IsPackBackup(HellForgePack.StorageName(dir.Name)))
            return completedBackups.Contains(norm) && Regex.IsMatch(dir.Name, "^gameplay-[0-9a-f]{32}$");
        if (completedBackups.Contains(norm)) return true;
        var outcomePath = Path.Combine(dir.FullName, "outcome.json");
        try
        {
            if (!File.Exists(outcomePath) || IsReparsePoint(outcomePath) || new FileInfo(outcomePath).Length > 16384)
                return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(outcomePath));
            return doc.RootElement.ValueKind == JsonValueKind.Object &&
                   doc.RootElement.TryGetProperty("outcome", out var o) &&
                   o.ValueKind == JsonValueKind.String &&
                   o.GetString() is "applied" or "restored";
        }
        catch { return false; }
    }

    static bool IsBackupName(string name) =>
        name.Contains(".bak", StringComparison.OrdinalIgnoreCase) ||
        name.EndsWith("~", StringComparison.Ordinal);

    static bool IsStaleTempFileName(string name) =>
        name.EndsWith(".partial", StringComparison.OrdinalIgnoreCase) ||
        name.EndsWith(".tmp", StringComparison.OrdinalIgnoreCase);

    static bool IsLockHeld(string lockFilePath)
    {
        if (IsReparsePoint(lockFilePath)) return true;
        if (!File.Exists(lockFilePath)) return false;
        try
        {
            using var probe = new FileStream(lockFilePath, FileMode.Open, FileAccess.ReadWrite, FileShare.None);
            return false;
        }
        catch (IOException) { return true; }
        catch (UnauthorizedAccessException) { return true; }
    }

    static bool IsReparsePoint(string path)
    {
        try { return (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0; }
        catch (FileNotFoundException) { return false; }
        catch (DirectoryNotFoundException) { return false; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return true; }
    }

    static IEnumerable<FileInfo> EnumerateSafeFiles(string folder)
    {
        if (!Directory.Exists(folder) || IsReparsePoint(folder)) yield break;
        IEnumerator<FileInfo> files;
        try
        {
            files = new DirectoryInfo(folder).EnumerateFiles("*", new EnumerationOptions
            {
                RecurseSubdirectories = true,
                AttributesToSkip = FileAttributes.ReparsePoint,
                IgnoreInaccessible = true
            }).GetEnumerator();
        }
        catch { yield break; }

        using (files)
            while (true)
            {
                try { if (!files.MoveNext()) yield break; }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { yield break; }
                yield return files.Current;
            }
    }

    static IReadOnlyList<FileInfo> SafeGetFiles(string folder)
    {
        try
        {
            if (!Directory.Exists(folder) || IsReparsePoint(folder)) return [];
            return new DirectoryInfo(folder).EnumerateFiles("*", new EnumerationOptions
            {
                RecurseSubdirectories = false,
                AttributesToSkip = FileAttributes.ReparsePoint,
                IgnoreInaccessible = true
            }).ToList();
        }
        catch { return []; }
    }

    static long SumDirectoryBytes(string folder)
    {
        Int128 sum = 0;
        foreach (var file in EnumerateSafeFiles(folder))
        {
            try { sum += file.Length; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
        return ReportBytes(sum);
    }

    static long TryDeleteFile(FileInfo file)
    {
        try
        {
            FileSafety.RejectLink(file.FullName);
            var len = file.Length;
            if ((file.Attributes & FileAttributes.ReadOnly) != 0)
                file.Attributes = FileAttributes.Normal;
            file.Delete();
            return len;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            return 0L;
        }
    }

    static long TryDeleteDirectorySafe(string confiningRoot, string targetFolder)
    {
        try
        {
            var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(confiningRoot));
            var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(targetFolder));
            if (folder.Equals(root, PlatformPaths.Comparison) ||
                !folder.StartsWith(root + Path.DirectorySeparatorChar, PlatformPaths.Comparison))
                return 0L;

            FileSafety.RejectLink(folder);
            if (!Directory.Exists(folder)) return 0L;

            Int128 bytes = 0;
            var dirs = new List<string>();
            var files = new List<FileInfo>();
            var queue = new Queue<string>();
            queue.Enqueue(folder);

            while (queue.TryDequeue(out var current))
            {
                FileSafety.RejectLink(current);
                dirs.Add(current);
                foreach (var entry in Directory.EnumerateFileSystemEntries(current))
                {
                    FileSafety.RejectLink(entry);
                    if (Directory.Exists(entry)) queue.Enqueue(entry);
                    else files.Add(new FileInfo(entry));
                }
            }

            foreach (var f in files)
                bytes += TryDeleteFile(f);

            for (int i = dirs.Count - 1; i >= 0; i--)
            {
                try { Directory.Delete(dirs[i], recursive: false); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }

            return ReportBytes(bytes);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            return 0L;
        }
    }
}

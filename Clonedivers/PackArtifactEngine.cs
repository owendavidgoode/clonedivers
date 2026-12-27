using System.Buffers;
using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

/// <summary>
/// Deep streaming I/O and hash-verification engine shared by Windows, Linux, and ForgeBridge.
/// Eliminates Large Object Heap allocations via 1 MiB ArrayPool buffers, merges copy + SHA-256
/// into a single disk pass, accelerates NVMe pack scans via bounded-parallel SequentialScan I/O
/// plus a racy-clean-guarded metadata hash cache, and unifies cross-platform volume capacity checks.
/// </summary>
public static partial class PackArtifactEngine
{
    public const int BufferSize = 1 << 20; // 1 MiB pooled buffer (zero LOH churn)
    public const int DefaultParallelism = 4;
    public const string HashCacheFileName = "artifact-hashes.json";
    public const int DeltaHeaderSize = 96;
    public const byte DeltaCodecBrotli = 1;
    public const byte DeltaOpCopy = 0x01;
    public const byte DeltaOpInsert = 0x02;
    public const long MaxShardBytes = 4L * 1024 * 1024 * 1024;
    public const long MaxDeltaPatchBytes = 512L * 1024 * 1024;
    public const int MaxDeltaOperations = 4 * 1024 * 1024;
    static ReadOnlySpan<byte> DeltaMagic => "CDELTA1\0"u8;
    const int MaxCachedEntries = 8192;
    static readonly long RacyGuardTicks = TimeSpan.FromSeconds(2).Ticks;
    static readonly UTF8Encoding Utf8NoBom = new(encoderShouldEmitUTF8Identifier: false);
    static readonly JsonSerializerOptions CacheJson = new() { WriteIndented = false, PropertyNameCaseInsensitive = true };
    static readonly Regex SteamAppsCommonRegex = new(@"(?:^|[\\/])steamapps[\\/]+common(?:[\\/]|$)", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    internal static Func<string, string, bool>? HardLinkOverrideForTests { get; set; }
    internal static Func<string, string>? VolumeKeyOverrideForTests { get; set; }
    internal static Action<string>? AfterCopyHandleClosedForTests { get; set; }
    internal static Action<string>? BetweenResealHandlesForTests { get; set; }

    [DllImport("kernel32.dll", EntryPoint = "CreateHardLinkW", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool CreateHardLinkW(string lpFileName, string lpExistingFileName, IntPtr lpSecurityAttributes);

    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern Microsoft.Win32.SafeHandles.SafeFileHandle CreateFileAttributesHandle(
        string lpFileName, uint dwDesiredAccess, FileShare dwShareMode, IntPtr lpSecurityAttributes,
        FileMode dwCreationDisposition, uint dwFlagsAndAttributes, IntPtr hTemplateFile);

    [StructLayout(LayoutKind.Sequential)]
    struct ByHandleFileInformation
    {
        public uint FileAttributes;
        public uint CreationTimeLow, CreationTimeHigh;
        public uint LastAccessTimeLow, LastAccessTimeHigh;
        public uint LastWriteTimeLow, LastWriteTimeHigh;
        public uint VolumeSerialNumber;
        public uint FileSizeHigh, FileSizeLow;
        public uint NumberOfLinks;
        public uint FileIndexHigh, FileIndexLow;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Win32FileBasicInfo
    {
        public long CreationTime;
        public long LastAccessTime;
        public long LastWriteTime;
        public long ChangeTime;
        public uint FileAttributes;
        public uint Reserved;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Win32FileDispositionInfo
    {
        public byte DeleteFile;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool GetFileInformationByHandle(
        Microsoft.Win32.SafeHandles.SafeFileHandle hFile, out ByHandleFileInformation lpFileInformation);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool SetFileInformationByHandle(
        Microsoft.Win32.SafeHandles.SafeFileHandle hFile, int fileInformationClass,
        ref Win32FileBasicInfo lpFileInformation, uint dwBufferSize);

    [DllImport("kernel32.dll", EntryPoint = "SetFileInformationByHandle", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool SetFileDispositionByHandle(
        Microsoft.Win32.SafeHandles.SafeFileHandle hFile, int fileInformationClass,
        ref Win32FileDispositionInfo lpFileInformation, uint dwBufferSize);

    [DllImport("kernel32.dll", EntryPoint = "GetFinalPathNameByHandleW", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern uint GetFinalPathNameByHandleW(
        Microsoft.Win32.SafeHandles.SafeFileHandle hFile, StringBuilder lpszFilePath, uint cchFilePath, uint dwFlags);

    [DllImport("libc", EntryPoint = "link", SetLastError = true)]
    static extern int PosixLink(string oldpath, string newpath);

    static string ToWin32ExtendedPath(string path)
    {
        var full = Path.GetFullPath(path);
        if (full.StartsWith(@"\\?\", StringComparison.Ordinal) || full.StartsWith(@"\\.\", StringComparison.Ordinal))
            return full;
        return full.StartsWith(@"\\", StringComparison.Ordinal)
            ? @"\\?\UNC\" + full[2..]
            : @"\\?\" + full;
    }

    static Microsoft.Win32.SafeHandles.SafeFileHandle OpenWin32Handle(
        string fullPath, uint desiredAccess, FileShare shareMode, uint flagsAndAttributes)
    {
        var handle = CreateFileAttributesHandle(
            fullPath, desiredAccess, shareMode, IntPtr.Zero, FileMode.Open, flagsAndAttributes, IntPtr.Zero);
        if (handle.IsInvalid && fullPath.Length >= 240 &&
            !fullPath.StartsWith(@"\\?\", StringComparison.Ordinal) &&
            !fullPath.StartsWith(@"\\.\", StringComparison.Ordinal))
        {
            handle.Dispose();
            handle = CreateFileAttributesHandle(
                ToWin32ExtendedPath(fullPath), desiredAccess, shareMode, IntPtr.Zero, FileMode.Open, flagsAndAttributes, IntPtr.Zero);
        }
        return handle;
    }

    static bool IsResolvedSteamAppsCommonPathHandle(Microsoft.Win32.SafeHandles.SafeFileHandle handle)
    {
        if (!OperatingSystem.IsWindows() || handle.IsInvalid) return false;
        var sb = new StringBuilder(512);
        uint len = GetFinalPathNameByHandleW(handle, sb, (uint)sb.Capacity, 0);
        if (len >= sb.Capacity)
        {
            sb = new StringBuilder((int)len + 2);
            len = GetFinalPathNameByHandleW(handle, sb, (uint)sb.Capacity, 0);
        }
        return len > 0 && SteamAppsCommonRegex.IsMatch(sb.ToString());
    }

    public static bool IsSteamAppsCommonPath(string? path)
    {
        if (string.IsNullOrWhiteSpace(path)) return false;
        try
        {
            var full = Path.GetFullPath(path);
            return SteamAppsCommonRegex.IsMatch(full) || SteamAppsCommonRegex.IsMatch(path);
        }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return SteamAppsCommonRegex.IsMatch(path);
        }
    }

    internal static bool IsResolvedSteamAppsCommonPath(string? path)
    {
        if (IsSteamAppsCommonPath(path)) return true;
        if (string.IsNullOrWhiteSpace(path)) return false;
        try
        {
            var full = Path.GetFullPath(path);
            if (OperatingSystem.IsWindows() && (File.Exists(full) || Directory.Exists(full)))
            {
                const uint fileReadAttributes = 0x80;
                const uint fileFlagBackupSemantics = 0x02000000;
                using var handle = OpenWin32Handle(
                    full,
                    fileReadAttributes,
                    FileShare.ReadWrite | FileShare.Delete,
                    fileFlagBackupSemantics);
                if (!handle.IsInvalid && IsResolvedSteamAppsCommonPathHandle(handle))
                    return true;
            }
            else if (!OperatingSystem.IsWindows())
            {
                for (var cur = new DirectoryInfo(full); cur != null; cur = cur.Parent)
                {
                    if (cur.Exists && cur.ResolveLinkTarget(returnFinalTarget: true) is { } resolved &&
                        SteamAppsCommonRegex.IsMatch(resolved.FullName))
                        return true;
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
        }
        return false;
    }

    internal static void SealFileReadOnlyStrict(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
            throw new InvalidDataException("Cannot seal an empty file path.");
        var full = Path.GetFullPath(path);
        var dir = Path.GetDirectoryName(full) ?? throw new InvalidDataException($"Invalid managed file path: {full}");
        FileSafety.RejectLinkedAncestors(dir);
        FileSafety.RejectLink(full);
        if (IsResolvedSteamAppsCommonPath(full))
            throw new InvalidDataException($"Refusing to mark Steam original file read-only: {full}");
        if (!File.Exists(full))
            throw new FileNotFoundException("Managed pack file disappeared before read-only sealing.", full);
        var attrs = File.GetAttributes(full);
        if ((attrs & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {full}");
        if ((attrs & FileAttributes.ReadOnly) == 0)
            File.SetAttributes(full, (attrs & ~FileAttributes.Normal) | FileAttributes.ReadOnly);
        if ((File.GetAttributes(full) & FileAttributes.ReadOnly) == 0)
            throw new IOException($"Failed to seal managed pack file read-only: {full}");
    }

    /// <summary>
    /// Deletes <paramref name="path"/> ONLY when an open handle confirms it matches the inode created by this
    /// export/staging operation (never deleting when <paramref name="expectedInode"/> is <see langword="null"/>).
    /// On Windows, executes <c>FileDispositionInfo</c> directly on that identity-verified kernel handle while
    /// preserving <see cref="FileAttributes.ReadOnly"/> on surviving hardlink peers; on POSIX (which lacks an
    /// unlink-by-fd syscall), verifies open-fd <c>fstat</c> against <c>lstat</c> immediately before unlinking.
    /// </summary>
    internal static void DeleteOwnedFileByInode(string? path, Pack.FileSnapshot? expectedInode, bool requireExactSnapshot = false)
    {
        if (string.IsNullOrWhiteSpace(path) || expectedInode is not { } expected || IsSteamAppsCommonPath(path))
            return;
        try
        {
            var full = Path.GetFullPath(path);
            if (Path.GetDirectoryName(full) is { } parentDir)
                FileSafety.RejectLinkedAncestors(parentDir);
            FileSafety.RejectLink(full);

            if (OperatingSystem.IsWindows())
            {
                const uint deleteAccess = 0x00010000;
                const uint fileReadAttributes = 0x80;
                const uint fileWriteAttributes = 0x100;
                const uint fileFlagOpenReparsePoint = 0x00200000;
                using var handle = OpenWin32Handle(
                    full,
                    deleteAccess | fileReadAttributes | fileWriteAttributes,
                    FileShare.ReadWrite | FileShare.Delete,
                    fileFlagOpenReparsePoint);
                if (handle.IsInvalid) return;
                if (!GetFileInformationByHandle(handle, out var info)) return;
                if ((info.FileAttributes & (uint)FileAttributes.ReparsePoint) != 0) return;
                if (IsResolvedSteamAppsCommonPathHandle(handle)) return;
                if (ReadHandleSnapshot(full, handle) is not { } current) return;
                bool sameInode =
                    current.Volume == expected.Volume &&
                    current.IdLow == expected.IdLow &&
                    current.IdHigh == expected.IdHigh &&
                    current.Created == expected.Created;
                if (!sameInode || (requireExactSnapshot && current != expected))
                    return;

                bool wasReadOnly = (info.FileAttributes & (uint)FileAttributes.ReadOnly) != 0;
                bool restoreSharedReadOnly = wasReadOnly && info.NumberOfLinks > 1;
                if (wasReadOnly)
                {
                    uint cleared = info.FileAttributes & ~(uint)FileAttributes.ReadOnly;
                    var clearInfo = new Win32FileBasicInfo
                    {
                        FileAttributes = cleared == 0 ? (uint)FileAttributes.Normal : cleared
                    };
                    if (!SetFileInformationByHandle(handle, 0 /* FileBasicInfo */, ref clearInfo, (uint)Marshal.SizeOf<Win32FileBasicInfo>()))
                        return;
                }
                try
                {
                    var disp = new Win32FileDispositionInfo { DeleteFile = 1 };
                    SetFileDispositionByHandle(handle, 4 /* FileDispositionInfo */, ref disp, (uint)Marshal.SizeOf<Win32FileDispositionInfo>());
                }
                finally
                {
                    if (restoreSharedReadOnly)
                    {
                        var restore = new Win32FileBasicInfo
                        {
                            FileAttributes = info.FileAttributes | (uint)FileAttributes.ReadOnly
                        };
                        SetFileInformationByHandle(handle, 0 /* FileBasicInfo */, ref restore, (uint)Marshal.SizeOf<Win32FileBasicInfo>());
                    }
                }
                return;
            }

            if (!File.Exists(full) || IsResolvedSteamAppsCommonPath(full)) return;
            using var posixGuard = new FileStream(full, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            if (ReadHandleSnapshot(full, posixGuard.SafeFileHandle) is not { } posixCurrent) return;
            bool posixSameInode =
                posixCurrent.Volume == expected.Volume &&
                posixCurrent.IdLow == expected.IdLow &&
                posixCurrent.IdHigh == expected.IdHigh &&
                posixCurrent.Created == expected.Created;
            if (!posixSameInode || (requireExactSnapshot && posixCurrent != expected))
                return;
            if (ReadSnapshot(full) != posixCurrent)
                return;
            File.Delete(full);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
        }
    }

    /// <summary>
    /// Verifies <paramref name="path"/>'s exact byte length and SHA-256 digest while holding a <see cref="FileShare.Read"/>
    /// lock (blocking concurrent writers and deleters), consulting <paramref name="cache"/> only when USN/racy-clean
    /// snapshot guards match, and optionally sealing <see cref="FileAttributes.ReadOnly"/> before releasing the lock.
    /// </summary>
    internal static void VerifyFileSha256Locked(
        string path,
        long expectedBytes,
        string expectedSha256,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null,
        bool sealReadOnlyWhileLocked = false)
    {
        if (string.IsNullOrWhiteSpace(path))
            throw new InvalidDataException("Cannot verify an empty file path.");
        if (expectedBytes < 0 || !FileSafety.IsSha256(expectedSha256))
            throw new InvalidDataException("Invalid expected size or SHA-256 digest.");

        var full = Path.GetFullPath(path);
        var dir = Path.GetDirectoryName(full) ?? throw new InvalidDataException($"Invalid managed file path: {full}");
        FileSafety.RejectLinkedAncestors(dir);
        FileSafety.RejectLink(full);
        if (IsResolvedSteamAppsCommonPath(full))
            throw new InvalidDataException($"Refusing managed verification/sealing inside Steam originals: {full}");
        if (!File.Exists(full))
            throw new FileNotFoundException("Managed pack file is missing.", full);

        bool cacheHit = false;
        Pack.FileSnapshot preSealVerifiedSnap;
        Pack.FileSnapshot? verifiedHandleSnap = null;
        long verifiedMtimeTicks = 0;
        long verifiedCtimeTicks = 0;
        using (var guard = new FileStream(
            full,
            FileMode.Open,
            FileAccess.Read,
            FileShare.Read,
            BufferSize,
            FileOptions.SequentialScan))
        {
            FileSafety.RejectLink(full);
            if (guard.Length != expectedBytes ||
                ReadHandleSnapshot(full, guard.SafeFileHandle) is not { } snapBefore ||
                snapBefore.Length != expectedBytes)
            {
                throw new InvalidDataException($"Managed file size mismatch: {Path.GetFileName(full)}");
            }

            var meta = new FileInfo(full);
            meta.Refresh();
            if (!meta.Exists || (meta.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException($"Refusing a linked file or folder: {full}");
            verifiedMtimeTicks = meta.LastWriteTimeUtc.Ticks;
            verifiedCtimeTicks = meta.CreationTimeUtc.Ticks;
            long nowTicks = DateTime.UtcNow.Ticks;
            bool safeFromRacyWrite = verifiedMtimeTicks <= nowTicks - RacyGuardTicks && verifiedCtimeTicks <= nowTicks - RacyGuardTicks;

            if (cache != null &&
                safeFromRacyWrite &&
                CanReuseHash(snapBefore) &&
                cache.TryGetValue(full, out var existing) &&
                existing.Snapshot == snapBefore &&
                existing.Size == expectedBytes &&
                existing.LastWriteUtcTicks == verifiedMtimeTicks &&
                existing.CreationUtcTicks == verifiedCtimeTicks &&
                existing.VerifiedUtcTicks >= Math.Max(verifiedMtimeTicks, verifiedCtimeTicks) + RacyGuardTicks &&
                existing.VerifiedUtcTicks <= nowTicks &&
                existing.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase))
            {
                cacheHit = true;
            }
            else
            {
                string actualSha;
                if (expectedBytes == 0)
                {
                    actualSha = PackFile.EmptySha;
                }
                else
                {
                    guard.Position = 0;
                    actualSha = Convert.ToHexString(SHA256.HashData(guard)).ToLowerInvariant();
                }
                if (!actualSha.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Managed file SHA-256 mismatch: {Path.GetFileName(full)}");
                if (ReadHandleSnapshot(full, guard.SafeFileHandle) != snapBefore)
                    throw new InvalidDataException($"Managed file changed during SHA-256 verification: {Path.GetFileName(full)}");
            }

            preSealVerifiedSnap = snapBefore;
            if (sealReadOnlyWhileLocked)
            {
                SealFileReadOnlyStrict(full);
                var afterSealSnap = ReadHandleSnapshot(full, guard.SafeFileHandle);
                if (afterSealSnap is not { } postSeal || !snapBefore.MatchesInodeAndWriteTime(postSeal, expectedBytes))
                    throw new InvalidDataException($"Managed file changed during read-only sealing: {Path.GetFileName(full)}");
            }
            else
            {
                verifiedHandleSnap = snapBefore;
            }
        }

        if (sealReadOnlyWhileLocked)
        {
            BetweenResealHandlesForTests?.Invoke(full);

            // Reopen a finalized FileShare.Read handle after sealing. Whenever USN is unavailable (!CanReuseHash)
            // OR sealing (or an advisory POSIX writer modifying bytes and restoring mtime during chmod) changed ANY
            // field of preSealVerifiedSnap (including ChangeTime/ChangeNanos or USN), rehash the finalized handle,
            // verify snapshot stability afterward, and publish ONLY that verified snapshot.
            using var postSealGuard = new FileStream(
                full,
                FileMode.Open,
                FileAccess.Read,
                FileShare.Read,
                BufferSize,
                FileOptions.SequentialScan);
            FileSafety.RejectLink(full);
            var sealedMeta = new FileInfo(full);
            sealedMeta.Refresh();
            if (!sealedMeta.Exists ||
                (sealedMeta.Attributes & FileAttributes.ReparsePoint) != 0 ||
                (sealedMeta.Attributes & FileAttributes.ReadOnly) == 0 ||
                sealedMeta.Length != expectedBytes ||
                postSealGuard.Length != expectedBytes ||
                ReadHandleSnapshot(full, postSealGuard.SafeFileHandle) is not { } finalizedSealSnap ||
                !preSealVerifiedSnap.MatchesInodeAndWriteTime(finalizedSealSnap, expectedBytes))
            {
                cache?.TryRemove(full, out _);
                throw new InvalidDataException($"Managed file changed during read-only sealing: {Path.GetFileName(full)}");
            }

            if (!CanReuseHash(finalizedSealSnap) || finalizedSealSnap != preSealVerifiedSnap)
            {
                string postSealSha = expectedBytes == 0
                    ? PackFile.EmptySha
                    : Convert.ToHexString(SHA256.HashData(postSealGuard)).ToLowerInvariant();
                if (!postSealSha.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase))
                {
                    cache?.TryRemove(full, out _);
                    throw new InvalidDataException($"Managed file SHA-256 mismatch after read-only sealing: {Path.GetFileName(full)}");
                }
                if (ReadHandleSnapshot(full, postSealGuard.SafeFileHandle) != finalizedSealSnap)
                {
                    cache?.TryRemove(full, out _);
                    throw new InvalidDataException($"Managed file changed during post-seal SHA-256 verification: {Path.GetFileName(full)}");
                }
                cacheHit = false;
            }

            verifiedHandleSnap = finalizedSealSnap;
            verifiedMtimeTicks = sealedMeta.LastWriteTimeUtc.Ticks;
            verifiedCtimeTicks = sealedMeta.CreationTimeUtc.Ticks;
        }

        if (!cacheHit && verifiedHandleSnap is { } handleAnchor)
        {
            RecordVerifiedSnapshotInCache(
                full,
                expectedBytes,
                expectedSha256,
                handleAnchor,
                verifiedMtimeTicks,
                verifiedCtimeTicks,
                cache);
        }
    }

    internal const string QuarantinedBackupMarker = ".clonedivers-quarantined";

    internal static bool IsValidEmptyBackupInventory(string? backupDirPath)
    {
        if (string.IsNullOrWhiteSpace(backupDirPath)) return false;
        try
        {
            var full = Path.GetFullPath(backupDirPath);
            if (!Directory.Exists(full)) return false;
            FileSafety.RejectLinkedAncestors(full);
            FileSafety.RejectLink(full);
            if (IsResolvedSteamAppsCommonPath(full)) return false;
            var dirInfo = new DirectoryInfo(full);
            if ((dirInfo.Attributes & FileAttributes.ReparsePoint) != 0) return false;
            if (File.Exists(Path.Combine(full, QuarantinedBackupMarker))) return false;
            var prevPath = Path.Combine(full, "previous-pack");
            if (Directory.Exists(prevPath) || File.Exists(prevPath)) return false;
            var beforeJson = Path.Combine(full, "before.json");
            if (!File.Exists(beforeJson)) return false;
            FileSafety.RejectLink(beforeJson);
            using var bDoc = JsonDocument.Parse(FileSafety.ReadMetadata(beforeJson, 4 * 1024 * 1024));
            if (bDoc.RootElement.ValueKind != JsonValueKind.Object) return false;
            if (!bDoc.RootElement.TryGetProperty("files", out var filesEl) || filesEl.ValueKind != JsonValueKind.Array)
                return false;
            return filesEl.GetArrayLength() == 0;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
            if (e is InvalidDataException ide && ide.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                throw;
            return false;
        }
    }

    internal static bool TryValidateOwnedBackupFolder(
        DirectoryInfo backupDir,
        out Dictionary<string, (long Bytes, string Sha256)> recorded,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null)
    {
        recorded = new Dictionary<string, (long Bytes, string Sha256)>(PlatformPaths.Comparer);
        if (!backupDir.Exists) return false;
        FileSafety.RejectLinkedAncestors(backupDir.FullName);
        FileSafety.RejectLink(backupDir.FullName);
        if (IsResolvedSteamAppsCommonPath(backupDir.FullName))
            throw new InvalidDataException($"Refusing backup path inside Steam originals: {backupDir.FullName}");
        if ((backupDir.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {backupDir.FullName}");
        if (!HellForgePack.IsPackBackup(backupDir.Name) ||
            backupDir.Name.Contains("-regular-", StringComparison.OrdinalIgnoreCase) ||
            File.Exists(Path.Combine(backupDir.FullName, QuarantinedBackupMarker)))
        {
            return false;
        }

        var prevPath = Path.Combine(backupDir.FullName, "previous-pack");
        var beforeJson = Path.Combine(backupDir.FullName, "before.json");
        if (File.Exists(prevPath))
            FileSafety.RejectLink(prevPath);
        if (!Directory.Exists(prevPath))
            return false;
        FileSafety.RejectLink(prevPath);
        var prevDir = new DirectoryInfo(prevPath);
        if ((prevDir.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {prevPath}");

        foreach (var entry in prevDir.EnumerateFileSystemInfos())
        {
            FileSafety.RejectLink(entry.FullName);
            if ((entry.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException($"Refusing a linked file or folder: {entry.FullName}");
        }

        if (File.Exists(beforeJson))
            FileSafety.RejectLink(beforeJson);
        else
            return false;

        var manifestJson = Path.Combine(prevPath, "manifest.json");
        if (!File.Exists(manifestJson) ||
            File.Exists(Path.Combine(prevPath, "hellforge-mod.json")) ||
            File.Exists(Path.Combine(prevPath, ".clonedivers-resume")) ||
            Directory.EnumerateDirectories(prevPath).Any())
        {
            return false;
        }
        FileSafety.RejectLink(manifestJson);

        try
        {
            var manifestBytes = FileSafety.ReadMetadata(manifestJson, 4 * 1024 * 1024);
            using var mDoc = JsonDocument.Parse(manifestBytes);
            if (mDoc.RootElement.ValueKind != JsonValueKind.Object)
                return false;
            var guid = mDoc.RootElement.TryGetProperty("Guid", out var gEl) && gEl.ValueKind == JsonValueKind.String ? gEl.GetString() : null;
            if (string.IsNullOrWhiteSpace(guid) || !HellForgePack.IsOurPack("pack." + guid))
                return false;
            var actualManifestSha = Convert.ToHexString(SHA256.HashData(manifestBytes.Span)).ToLowerInvariant();

            using var bDoc = JsonDocument.Parse(FileSafety.ReadMetadata(beforeJson, 4 * 1024 * 1024));
            if (bDoc.RootElement.ValueKind != JsonValueKind.Object ||
                !bDoc.RootElement.TryGetProperty("files", out var filesEl) ||
                filesEl.ValueKind != JsonValueKind.Array)
                return false;

            foreach (var item in filesEl.EnumerateArray())
            {
                if (item.ValueKind != JsonValueKind.Object) return false;
                string? rel = (item.TryGetProperty("relative", out var r1) && r1.ValueKind == JsonValueKind.String ? r1.GetString() : null)
                           ?? (item.TryGetProperty("Relative", out var r2) && r2.ValueKind == JsonValueKind.String ? r2.GetString() : null);
                long? recBytes = item.TryGetProperty("bytes", out var b1) && b1.ValueKind == JsonValueKind.Number && b1.TryGetInt64(out var bv1) ? bv1
                               : item.TryGetProperty("Bytes", out var b2) && b2.ValueKind == JsonValueKind.Number && b2.TryGetInt64(out var bv2) ? bv2
                               : null;
                string? recSha = (item.TryGetProperty("sha256", out var s1) && s1.ValueKind == JsonValueKind.String ? s1.GetString() : null)
                              ?? (item.TryGetProperty("Sha256", out var s2) && s2.ValueKind == JsonValueKind.String ? s2.GetString() : null);
                if (string.IsNullOrWhiteSpace(rel) || recBytes is not >= 0 || string.IsNullOrWhiteSpace(recSha) || !FileSafety.IsSha256(recSha))
                    return false;
                ValidateArtifactName(rel);
                if (!recorded.TryAdd(rel, (recBytes.Value, recSha)))
                    return false;
            }

            if (!recorded.TryGetValue("manifest.json", out var manifestRec) ||
                manifestRec.Bytes != manifestBytes.Length ||
                !manifestRec.Sha256.Equals(actualManifestSha, StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }

            var diskFiles = new List<(FileInfo File, long Bytes, string Sha256)>(recorded.Count);
            foreach (var entry in prevDir.EnumerateFileSystemInfos())
            {
                if (entry is not FileInfo diskFile || (diskFile.Attributes & FileAttributes.ReparsePoint) != 0)
                    return false;
                if (!recorded.TryGetValue(diskFile.Name, out var recEntry) || diskFile.Length != recEntry.Bytes)
                    return false;
                diskFiles.Add((diskFile, recEntry.Bytes, recEntry.Sha256));
            }
            if (diskFiles.Count != recorded.Count)
                return false;

            foreach (var (diskFile, expectedBytes, expectedSha) in diskFiles)
            {
                if (string.Equals(diskFile.Name, "manifest.json", PlatformPaths.Comparison))
                    continue;
                VerifyFileSha256Locked(diskFile.FullName, expectedBytes, expectedSha, cache);
            }
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
            if (e is InvalidDataException ide && ide.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                throw;
            return false;
        }
    }

    internal static bool TryValidateOwnedReceiptedFolder(
        DirectoryInfo folder,
        bool requireLauncherExportName,
        out HellForgePack.Selection selection,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null)
    {
        selection = null!;
        if (!folder.Exists) return false;
        FileSafety.RejectLinkedAncestors(folder.FullName);
        FileSafety.RejectLink(folder.FullName);
        if (IsResolvedSteamAppsCommonPath(folder.FullName))
            throw new InvalidDataException($"Refusing export path inside Steam originals: {folder.FullName}");
        if ((folder.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {folder.FullName}");

        foreach (var entry in folder.EnumerateFileSystemInfos())
        {
            FileSafety.RejectLink(entry.FullName);
            if ((entry.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException($"Refusing a linked file or folder: {entry.FullName}");
        }

        if (File.Exists(Path.Combine(folder.FullName, "hellforge-mod.json")) ||
            File.Exists(Path.Combine(folder.FullName, ".clonedivers-resume")) ||
            Directory.EnumerateDirectories(folder.FullName).Any())
        {
            return false;
        }

        try
        {
            if (requireLauncherExportName)
            {
                if (!HellForgePack.IsLauncherExport(folder.Name) ||
                    HellForgePack.OwnedExport(folder, verifyPayloads: false) is not { } expSel)
                {
                    return false;
                }
                foreach (var payload in expSel.Files)
                    VerifyFileSha256Locked(Path.Combine(folder.FullName, payload.Name), payload.Size, payload.Sha256, cache);
                selection = expSel;
                return true;
            }

            if (HellForgePack.ReadStorageReceipt(folder.FullName) is not { } recSel ||
                !FileSafety.IsSha256(recSel.ManifestSha256) ||
                string.IsNullOrWhiteSpace(recSel.Version) ||
                string.IsNullOrWhiteSpace(recSel.Texture) ||
                string.IsNullOrWhiteSpace(recSel.GameBuild))
            {
                return false;
            }

            var expected = recSel.Files.ToDictionary(f => f.Name, PlatformPaths.Comparer);
            var verifyPayloads = new List<(string Path, long Size, string Sha256)>(expected.Count);
            bool hasManifest = false;
            bool hasReceipt = false;
            foreach (var entry in folder.EnumerateFileSystemInfos())
            {
                if (entry is not FileInfo file || (file.Attributes & FileAttributes.ReparsePoint) != 0)
                    return false;
                if (string.Equals(file.Name, HellForgePack.ReceiptName, PlatformPaths.Comparison))
                {
                    hasReceipt = true;
                    continue;
                }
                if (string.Equals(file.Name, "manifest.json", PlatformPaths.Comparison))
                {
                    using var mDoc = JsonDocument.Parse(FileSafety.ReadMetadata(file.FullName, 4 * 1024 * 1024));
                    if (mDoc.RootElement.ValueKind != JsonValueKind.Object)
                        return false;
                    var guid = mDoc.RootElement.TryGetProperty("Guid", out var gEl) && gEl.ValueKind == JsonValueKind.String ? gEl.GetString() : null;
                    if (string.IsNullOrWhiteSpace(guid) ||
                        !string.Equals("pack." + guid, HellForgePack.PackId(recSel.Mode), StringComparison.OrdinalIgnoreCase))
                        return false;
                    hasManifest = true;
                    continue;
                }
                if (!expected.Remove(file.Name, out var payload) || file.Length != payload.Size)
                    return false;
                verifyPayloads.Add((file.FullName, payload.Size, payload.Sha256));
            }
            if (!hasManifest || !hasReceipt || expected.Count != 0)
                return false;

            foreach (var (payloadPath, payloadSize, payloadSha) in verifyPayloads)
                VerifyFileSha256Locked(payloadPath, payloadSize, payloadSha, cache);

            selection = recSel;
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
            if (e is InvalidDataException ide && ide.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                throw;
            return false;
        }
    }

    internal static bool TryValidateOwnedInstalledModFolder(
        DirectoryInfo modDir,
        out HellForgePack.Selection selection,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null)
    {
        selection = null!;
        if (!modDir.Exists) return false;
        FileSafety.RejectLinkedAncestors(modDir.FullName);
        FileSafety.RejectLink(modDir.FullName);
        if (IsResolvedSteamAppsCommonPath(modDir.FullName))
            throw new InvalidDataException($"Refusing mod path inside Steam originals: {modDir.FullName}");
        if ((modDir.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {modDir.FullName}");

        foreach (var entry in modDir.EnumerateFileSystemInfos())
        {
            FileSafety.RejectLink(entry.FullName);
            if ((entry.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException($"Refusing a linked file or folder: {entry.FullName}");
        }

        if (File.Exists(Path.Combine(modDir.FullName, "hellforge-mod.json")) ||
            File.Exists(Path.Combine(modDir.FullName, ".clonedivers-resume")) ||
            Directory.EnumerateDirectories(modDir.FullName).Any())
        {
            return false;
        }

        try
        {
            if (HellForgePack.ReadStorageReceipt(modDir.FullName) is not { } modSel)
                return false;

            var manifestPath = Path.Combine(modDir.FullName, "manifest.json");
            if (!File.Exists(manifestPath)) return false;
            FileSafety.RejectLink(manifestPath);
            using var mDoc = JsonDocument.Parse(FileSafety.ReadMetadata(manifestPath, 4 * 1024 * 1024));
            if (mDoc.RootElement.ValueKind != JsonValueKind.Object)
                return false;
            var guid = mDoc.RootElement.TryGetProperty("Guid", out var gEl) && gEl.ValueKind == JsonValueKind.String ? gEl.GetString() : null;
            if (string.IsNullOrWhiteSpace(guid))
                return false;
            var packId = "pack." + guid;
            if (!HellForgePack.IsOurPack(packId) ||
                !string.Equals(HellForgePack.PackId(modSel.Mode), packId, StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }
            if (modDir.Name.StartsWith("pack.", StringComparison.OrdinalIgnoreCase) &&
                !string.Equals(modDir.Name, packId, StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }

            var expectedFiles = modSel.Files.ToDictionary(f => f.Name, PlatformPaths.Comparer);
            var verifyPayloads = new List<(string Path, long Size, string Sha256)>(expectedFiles.Count);
            bool hasManifest = false;
            bool hasReceipt = false;
            foreach (var entry in modDir.EnumerateFileSystemInfos())
            {
                if (entry is not FileInfo file || (file.Attributes & FileAttributes.ReparsePoint) != 0) return false;
                if (string.Equals(file.Name, "manifest.json", PlatformPaths.Comparison)) { hasManifest = true; continue; }
                if (string.Equals(file.Name, HellForgePack.ReceiptName, PlatformPaths.Comparison)) { hasReceipt = true; continue; }
                if (!expectedFiles.Remove(file.Name, out var payload) || file.Length != payload.Size)
                    return false;
                verifyPayloads.Add((file.FullName, payload.Size, payload.Sha256));
            }
            if (!hasManifest || !hasReceipt || expectedFiles.Count != 0)
                return false;

            foreach (var (payloadPath, payloadSize, payloadSha) in verifyPayloads)
                VerifyFileSha256Locked(payloadPath, payloadSize, payloadSha, cache);

            selection = modSel;
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
            if (e is InvalidDataException ide && ide.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                throw;
            return false;
        }
    }

    internal static bool TryValidateOwnedBackedUpModFolder(
        DirectoryInfo modDir,
        IReadOnlyDictionary<string, (long Bytes, string Sha256)> expectedFiles,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null)
    {
        if (!modDir.Exists || expectedFiles == null || expectedFiles.Count == 0) return false;
        FileSafety.RejectLinkedAncestors(modDir.FullName);
        FileSafety.RejectLink(modDir.FullName);
        if (IsResolvedSteamAppsCommonPath(modDir.FullName))
            throw new InvalidDataException($"Refusing mod path inside Steam originals: {modDir.FullName}");
        if ((modDir.Attributes & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {modDir.FullName}");

        foreach (var entry in modDir.EnumerateFileSystemInfos())
        {
            FileSafety.RejectLink(entry.FullName);
            if ((entry.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new InvalidDataException($"Refusing a linked file or folder: {entry.FullName}");
        }

        if (File.Exists(Path.Combine(modDir.FullName, "hellforge-mod.json")) ||
            File.Exists(Path.Combine(modDir.FullName, ".clonedivers-resume")) ||
            Directory.EnumerateDirectories(modDir.FullName).Any())
        {
            return false;
        }

        try
        {
            var manifestPath = Path.Combine(modDir.FullName, "manifest.json");
            if (!File.Exists(manifestPath)) return false;
            FileSafety.RejectLink(manifestPath);
            using var mDoc = JsonDocument.Parse(FileSafety.ReadMetadata(manifestPath, 4 * 1024 * 1024));
            if (mDoc.RootElement.ValueKind != JsonValueKind.Object)
                return false;
            var guid = mDoc.RootElement.TryGetProperty("Guid", out var gEl) && gEl.ValueKind == JsonValueKind.String ? gEl.GetString() : null;
            if (string.IsNullOrWhiteSpace(guid))
                return false;
            var packId = "pack." + guid;
            if (!HellForgePack.IsOurPack(packId))
                return false;
            if (modDir.Name.StartsWith("pack.", StringComparison.OrdinalIgnoreCase) &&
                !string.Equals(modDir.Name, packId, StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }

            var verifyPayloads = new List<(string Path, long Bytes, string Sha256)>(expectedFiles.Count);
            foreach (var entry in modDir.EnumerateFileSystemInfos())
            {
                if (entry is not FileInfo file || (file.Attributes & FileAttributes.ReparsePoint) != 0)
                    return false;
                ValidateArtifactName(file.Name);
                if (!expectedFiles.TryGetValue(file.Name, out var expected) ||
                    expected.Bytes < 0 ||
                    !FileSafety.IsSha256(expected.Sha256) ||
                    file.Length != expected.Bytes)
                {
                    return false;
                }
                verifyPayloads.Add((file.FullName, expected.Bytes, expected.Sha256));
            }
            if (verifyPayloads.Count != expectedFiles.Count)
                return false;

            foreach (var (payloadPath, payloadBytes, payloadSha) in verifyPayloads)
                VerifyFileSha256Locked(payloadPath, payloadBytes, payloadSha, cache);

            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
            if (e is InvalidDataException ide && ide.Message.StartsWith("Refusing a linked file or folder:", StringComparison.Ordinal))
                throw;
            return false;
        }
    }

    /// <summary>
    /// True ONLY for verified launcher-owned immutable pack blobs inside completed receipted <c>exports/*</c>,
    /// validated <c>backups/*/previous-pack</c>, or receipted <c>mods/pack.&lt;our-guid&gt;</c> — NEVER <c>steamapps\common\</c>,
    /// user-owned donor folders, third-party <c>mods/pack.*</c> folders, or unsealed <c>.clonedivers-resume</c> staging folders.
    /// </summary>
    internal static bool IsManagedImmutableBlobSource(
        string? path,
        long? expectedSize = null,
        string? expectedSha256 = null,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null)
    {
        if (string.IsNullOrWhiteSpace(path) || IsResolvedSteamAppsCommonPath(path)) return false;
        if (expectedSha256 != null && !FileSafety.IsSha256(expectedSha256)) return false;
        try
        {
            var full = Path.GetFullPath(path);
            var leaf = Path.GetFileName(full);
            if (string.IsNullOrWhiteSpace(leaf) || leaf.EndsWith(".json", StringComparison.OrdinalIgnoreCase))
                return false;
            ValidateArtifactName(leaf);

            var parentPath = Path.GetDirectoryName(full);
            if (string.IsNullOrWhiteSpace(parentPath)) return false;
            var parent = new DirectoryInfo(parentPath);
            if (!parent.Exists || (parent.Attributes & FileAttributes.ReparsePoint) != 0) return false;
            FileSafety.RejectLinkedAncestors(parent.FullName);
            FileSafety.RejectLink(full);

            var candidateInfo = new FileInfo(full);
            if (!candidateInfo.Exists || (expectedSize is { } reqSize && candidateInfo.Length != reqSize))
                return false;

            if (parent.Name.Equals("previous-pack", StringComparison.OrdinalIgnoreCase) &&
                parent.Parent is { } backupDir &&
                (backupDir.Attributes & FileAttributes.ReparsePoint) == 0 &&
                backupDir.Parent is { } backupsRoot &&
                (backupsRoot.Attributes & FileAttributes.ReparsePoint) == 0 &&
                backupsRoot.Name.Equals("backups", StringComparison.OrdinalIgnoreCase))
            {
                return TryValidateOwnedBackupFolder(backupDir, out var recorded, cache) &&
                       recorded.TryGetValue(leaf, out var targetRec) &&
                       candidateInfo.Length == targetRec.Bytes &&
                       (expectedSize == null || targetRec.Bytes == expectedSize.Value) &&
                       (expectedSha256 == null || targetRec.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase));
            }

            if (parent.Parent is { } modsRoot &&
                (modsRoot.Attributes & FileAttributes.ReparsePoint) == 0 &&
                modsRoot.Name.Equals("mods", StringComparison.OrdinalIgnoreCase))
            {
                return TryValidateOwnedInstalledModFolder(parent, out var modSel, cache) &&
                       modSel.Files.FirstOrDefault(f => string.Equals(f.Name, leaf, PlatformPaths.Comparison)) is { } modFile &&
                       candidateInfo.Length == modFile.Size &&
                       (expectedSize == null || modFile.Size == expectedSize.Value) &&
                       (expectedSha256 == null || modFile.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase));
            }

            if (parent.Parent is { } exportsRoot &&
                (exportsRoot.Attributes & FileAttributes.ReparsePoint) == 0 &&
                exportsRoot.Name.Equals("exports", StringComparison.OrdinalIgnoreCase))
            {
                return TryValidateOwnedReceiptedFolder(parent, requireLauncherExportName: true, out var expSel, cache) &&
                       expSel.Files.FirstOrDefault(f => string.Equals(f.Name, leaf, PlatformPaths.Comparison)) is { } expFile &&
                       candidateInfo.Length == expFile.Size &&
                       (expectedSize == null || expFile.Size == expectedSize.Value) &&
                       (expectedSha256 == null || expFile.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase));
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or InvalidOperationException or ArgumentException or NotSupportedException)
        {
        }
        return false;
    }

    static string ResolveVolumeKey(string path) =>
        VolumeKeyOverrideForTests != null ? VolumeKeyOverrideForTests(path) : HellForgePack.VolumeKey(path);

    internal static void TryMarkReadOnly(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || IsSteamAppsCommonPath(path)) return;
        try
        {
            var full = Path.GetFullPath(path);
            if (Path.GetDirectoryName(full) is { } parentDir)
                FileSafety.RejectLinkedAncestors(parentDir);
            FileSafety.RejectLink(full);
            if (!File.Exists(full) || IsResolvedSteamAppsCommonPath(full)) return;
            var attrs = File.GetAttributes(full);
            if ((attrs & FileAttributes.ReparsePoint) != 0) return;
            if ((attrs & FileAttributes.ReadOnly) == 0)
                File.SetAttributes(full, (attrs & ~FileAttributes.Normal) | FileAttributes.ReadOnly);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
        }
    }

    public static void ClearReadOnlyIfPresent(string? path)
    {
        if (string.IsNullOrWhiteSpace(path) || IsSteamAppsCommonPath(path)) return;
        try
        {
            FileSafety.RejectLink(path);
            if (!File.Exists(path)) return;
            var attrs = File.GetAttributes(path);
            if ((attrs & FileAttributes.ReparsePoint) != 0) return;
            if ((attrs & FileAttributes.ReadOnly) != 0)
            {
                var cleared = attrs & ~FileAttributes.ReadOnly;
                File.SetAttributes(path, cleared == 0 ? FileAttributes.Normal : cleared);
            }
            if (OperatingSystem.IsLinux())
            {
                var mode = File.GetUnixFileMode(path);
                if ((mode & UnixFileMode.UserWrite) == 0)
                    File.SetUnixFileMode(path, mode | UnixFileMode.UserWrite);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
        }
    }

    public static void DeleteFileClearingReadOnly(string? path)
    {
        if (string.IsNullOrWhiteSpace(path)) return;
        FileSafety.RejectLink(path);
        if (!File.Exists(path)) return;

        // On POSIX, unlink(2) checks parent-directory permissions, never the file's own write mode.
        // Calling chmod u+w before File.Delete would mutate shared hardlink inodes and strip read-only
        // protection from surviving managed source blobs.
        if (!OperatingSystem.IsWindows())
        {
            File.Delete(path);
            return;
        }

        // On Windows NTFS, File.Delete fails on FILE_ATTRIBUTE_READONLY, and hardlinks share attributes
        // on the underlying MFT record. Hold an attribute handle across File.Delete when NumberOfLinks > 1
        // so we restore FILE_ATTRIBUTE_READONLY on the surviving inode immediately after unlinking this name.
        var attrs = File.GetAttributes(path);
        if ((attrs & FileAttributes.ReparsePoint) != 0)
            throw new InvalidDataException($"Refusing a linked file or folder: {path}");

        if ((attrs & FileAttributes.ReadOnly) == 0)
        {
            File.Delete(path);
            return;
        }

        const uint fileReadAttributes = 0x80;
        const uint fileWriteAttributes = 0x100;
        const uint fileFlagBackupSemantics = 0x02000000;
        using var handle = OpenWin32Handle(
            Path.GetFullPath(path),
            fileReadAttributes | fileWriteAttributes,
            FileShare.ReadWrite | FileShare.Delete,
            fileFlagBackupSemantics);

        if (handle.IsInvalid)
            throw new IOException($"Unable to inspect link count before deleting read-only file '{path}' (Win32 error {Marshal.GetLastWin32Error()}).");
        if (!GetFileInformationByHandle(handle, out var info))
            throw new IOException($"Unable to query file handle metadata before deleting read-only file '{path}' (Win32 error {Marshal.GetLastWin32Error()}).");
        bool restoreSharedReadOnly = info.NumberOfLinks > 1;

        var cleared = attrs & ~FileAttributes.ReadOnly;
        File.SetAttributes(path, cleared == 0 ? FileAttributes.Normal : cleared);
        try
        {
            File.Delete(path);
        }
        finally
        {
            if (restoreSharedReadOnly)
            {
                var restore = new Win32FileBasicInfo
                {
                    FileAttributes = (uint)(attrs | FileAttributes.ReadOnly)
                };
                if (!SetFileInformationByHandle(handle, 0 /* FileBasicInfo */, ref restore, (uint)Marshal.SizeOf<Win32FileBasicInfo>()))
                    throw new IOException($"Failed to restore read-only protection on shared hardlink '{path}' (Win32 error {Marshal.GetLastWin32Error()}).");
            }
        }
    }

    public static void DeleteDirectoryPreservingHardLinks(string? folder)
    {
        if (string.IsNullOrWhiteSpace(folder) || IsSteamAppsCommonPath(folder) || !Directory.Exists(folder)) return;
        var root = Path.GetFullPath(folder);
        FileSafety.RejectLink(root);
        var dirs = new List<string> { root };
        var files = new List<string>();
        for (int i = 0; i < dirs.Count; i++)
        {
            var cur = dirs[i];
            FileSafety.RejectLink(cur);
            foreach (var entry in Directory.EnumerateFileSystemEntries(cur))
            {
                FileSafety.RejectLink(entry);
                if (Directory.Exists(entry)) dirs.Add(entry);
                else files.Add(entry);
            }
        }
        foreach (var file in files)
            DeleteFileClearingReadOnly(file);
        for (int i = dirs.Count - 1; i >= 0; i--)
            Directory.Delete(dirs[i], recursive: false);
    }

    public static void ClearReadOnlyInDirectory(string? folder)
    {
        if (string.IsNullOrWhiteSpace(folder) || IsSteamAppsCommonPath(folder) || !Directory.Exists(folder)) return;
        try
        {
            FileSafety.RejectLink(folder);
            var queue = new Queue<string>();
            queue.Enqueue(Path.GetFullPath(folder));
            while (queue.TryDequeue(out var dir))
            {
                FileSafety.RejectLink(dir);
                foreach (var entry in Directory.EnumerateFileSystemEntries(dir))
                {
                    try
                    {
                        if ((File.GetAttributes(entry) & FileAttributes.ReparsePoint) != 0) continue;
                        if (Directory.Exists(entry)) queue.Enqueue(entry);
                        else ClearReadOnlyIfPresent(entry);
                    }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
        }
    }

    internal static void MarkFilesReadOnlyInDirectory(string? folder, Func<string, bool>? includeFile = null)
    {
        if (string.IsNullOrWhiteSpace(folder) || IsSteamAppsCommonPath(folder) || !Directory.Exists(folder)) return;
        try
        {
            var root = Path.GetFullPath(folder);
            FileSafety.RejectLinkedAncestors(root);
            FileSafety.RejectLink(root);
            if (IsResolvedSteamAppsCommonPath(root)) return;
            var queue = new Queue<string>();
            queue.Enqueue(root);
            while (queue.TryDequeue(out var dir))
            {
                FileSafety.RejectLink(dir);
                foreach (var entry in Directory.EnumerateFileSystemEntries(dir))
                {
                    try
                    {
                        if ((File.GetAttributes(entry) & FileAttributes.ReparsePoint) != 0) continue;
                        if (Directory.Exists(entry)) queue.Enqueue(entry);
                        else if (includeFile == null || includeFile(entry)) TryMarkReadOnly(entry);
                    }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
        }
    }

    static bool TryCreateNativeHardLink(string existingSource, string newTarget)
    {
        if (IsSteamAppsCommonPath(existingSource) || IsSteamAppsCommonPath(newTarget))
            return false;
        if (HardLinkOverrideForTests != null)
            return HardLinkOverrideForTests(existingSource, newTarget);
        try
        {
            if (OperatingSystem.IsWindows())
            {
                if (CreateHardLinkW(newTarget, existingSource, IntPtr.Zero))
                    return true;
                var fullSource = Path.GetFullPath(existingSource);
                var fullTarget = Path.GetFullPath(newTarget);
                if (fullSource.Length >= 240 || fullTarget.Length >= 240)
                    return CreateHardLinkW(ToWin32ExtendedPath(fullTarget), ToWin32ExtendedPath(fullSource), IntPtr.Zero);
                return false;
            }
            if (OperatingSystem.IsLinux() || OperatingSystem.IsMacOS())
                return PosixLink(existingSource, newTarget) == 0;
        }
        catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or IOException or UnauthorizedAccessException)
        {
        }
        return false;
    }

    internal static Pack.FileSnapshot? ReadSnapshot(string path)
    {
        var snapshot = Pack.FileSnapshot.ForCache(path);
        SimulateSnapshot(path, ref snapshot);
        return snapshot;
    }

    internal static Pack.FileSnapshot? ReadHandleSnapshot(string path, Microsoft.Win32.SafeHandles.SafeFileHandle handle)
    {
        var snapshot = Pack.FileSnapshot.TryRead(handle);
        SimulateSnapshot(path, ref snapshot);
        return snapshot;
    }
    // Implemented only by the test assembly. The compiler removes the call otherwise.
    static partial void SimulateSnapshot(string path, ref Pack.FileSnapshot? snapshot);

    // A same-tick Windows rewrite can preserve every timestamp without a journal.
    internal static bool CanReuseHash(Pack.FileSnapshot? snapshot) =>
        snapshot != null && (!OperatingSystem.IsWindows() || snapshot.Value.Usn != 0);

    public sealed record CachedArtifactStamp(
        long Size,
        long LastWriteUtcTicks,
        long CreationUtcTicks,
        string Sha256,
        long VerifiedUtcTicks)
    {
        [System.Text.Json.Serialization.JsonInclude]
        internal Pack.FileSnapshot? Snapshot { get; init; }
    }

    sealed class ArtifactHashStoreFile
    {
        public int Format { get; set; } = 1;
        public Dictionary<string, CachedArtifactStamp> Entries { get; set; } = new(PlatformPaths.Comparer);
    }

    public static async Task<string> HashFileAsync(string path, CancellationToken ct = default, IProgress<long>? bytes = null)
    {
        FileSafety.RejectLink(path);
        await using var stream = new FileStream(
            path,
            FileMode.Open,
            FileAccess.Read,
            FileShare.Read | FileShare.Delete,
            BufferSize,
            FileOptions.Asynchronous | FileOptions.SequentialScan);

        if (stream.Length == 0)
        {
            bytes?.Report(0);
            return PackFile.EmptySha;
        }

        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        var buffer = ArrayPool<byte>.Shared.Rent(BufferSize);
        try
        {
            long done = 0;
            int read;
            while ((read = await stream.ReadAsync(buffer.AsMemory(0, BufferSize), ct).ConfigureAwait(false)) > 0)
            {
                ct.ThrowIfCancellationRequested();
                sha.AppendData(buffer, 0, read);
                done += read;
                bytes?.Report(done);
            }
            return Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant();
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
        }
    }

    /// <summary>
    /// Copies <paramref name="source"/> to a brand-new <paramref name="target"/> while computing its SHA-256
    /// inline in a single sequential pass, eliminating redundant post-copy and post-backup multi-GB re-reads.
    /// </summary>
    public static async Task<string> CopyAndHashAsync(
        string source,
        string target,
        long expectedSize,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        Action<string>? onCreated = null) =>
        (await CopyAndHashWithSnapshotAsync(source, target, expectedSize, ct, onBytes, onCreated).ConfigureAwait(false)).Sha256;

    internal static async Task<(string Sha256, Pack.FileSnapshot? HandleSnapshot)> CopyAndHashWithSnapshotAsync(
        string source,
        string target,
        long expectedSize,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        Action<string>? onCreated = null,
        Action<string, Pack.FileSnapshot?>? onCreatedWithInode = null)
    {
        FileSafety.RejectLink(source);
        await using var input = new FileStream(
            source,
            FileMode.Open,
            FileAccess.Read,
            FileShare.Read,
            BufferSize,
            FileOptions.Asynchronous | FileOptions.SequentialScan);
        if (input.Length != expectedSize)
            throw new InvalidDataException("Reusable pack content changed size; prepare again.");

        string computedSha;
        Pack.FileSnapshot? handleSnapshot;
        await using (var output = new FileStream(
            target,
            FileMode.CreateNew,
            FileAccess.Write,
            FileShare.None,
            BufferSize,
            FileOptions.Asynchronous | FileOptions.SequentialScan))
        {
            var createdInode = ReadHandleSnapshot(target, output.SafeFileHandle);
            onCreated?.Invoke(target);
            onCreatedWithInode?.Invoke(target, createdInode);

            if (expectedSize == 0)
            {
                if (OperatingSystem.IsWindows())
                    File.SetLastWriteTimeUtc(output.SafeFileHandle, DateTime.UtcNow);
                handleSnapshot = Pack.FileSnapshot.TryRead(output.SafeFileHandle);
                onBytes?.Invoke(0);
                computedSha = PackFile.EmptySha;
            }
            else
            {
                const int ProgressSliceBytes = 65536;
                using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
                var buffer = ArrayPool<byte>.Shared.Rent(BufferSize);
                try
                {
                    long total = 0;
                    int count;
                    while ((count = await input.ReadAsync(buffer.AsMemory(0, BufferSize), ct).ConfigureAwait(false)) > 0)
                    {
                        ct.ThrowIfCancellationRequested();
                        if (count > expectedSize - total)
                            throw new InvalidDataException("Pack content exceeds catalog size.");
                        sha.AppendData(buffer, 0, count);
                        if (onBytes == null || count <= ProgressSliceBytes)
                        {
                            await output.WriteAsync(buffer.AsMemory(0, count), ct).ConfigureAwait(false);
                            total += count;
                            onBytes?.Invoke(total);
                        }
                        else
                        {
                            for (int offset = 0; offset < count; offset += ProgressSliceBytes)
                            {
                                int chunk = Math.Min(ProgressSliceBytes, count - offset);
                                await output.WriteAsync(buffer.AsMemory(offset, chunk), ct).ConfigureAwait(false);
                                total += chunk;
                                onBytes.Invoke(total);
                            }
                        }
                    }
                    if (total != expectedSize)
                        throw new InvalidDataException("Pack content is shorter than its catalog size.");

                    await output.FlushAsync(ct).ConfigureAwait(false);
                    if (OperatingSystem.IsWindows())
                        File.SetLastWriteTimeUtc(output.SafeFileHandle, DateTime.UtcNow);
                    handleSnapshot = Pack.FileSnapshot.TryRead(output.SafeFileHandle);
                    computedSha = Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant();
                }
                finally
                {
                    ArrayPool<byte>.Shared.Return(buffer);
                }
            }
        }
        AfterCopyHandleClosedForTests?.Invoke(target);
        return (computedSha, handleSnapshot);
    }

    /// <summary>
    /// Verifies <paramref name="source"/> via <see cref="HashWithMetadataCacheAsync"/> (<c>FileSnapshot</c> USN/inode guard),
    /// hardlinks <paramref name="target"/> to <paramref name="source"/> when both reside on the same <see cref="HellForgePack.VolumeKey"/>
    /// outside <c>steamapps\common\</c>, marks managed immutable blobs <see cref="FileAttributes.ReadOnly"/>, and falls back
    /// automatically to <see cref="CopyAndHashAsync"/> across volumes, unsupported filesystems, or link-count limits.
    /// </summary>
    public static async Task<string> LinkOrCopyVerifiedAsync(
        string source,
        string target,
        long expectedSize,
        string? expectedSha256 = null,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        bool setReadOnly = true,
        Func<string, long?>? availableBytes = null,
        Action<string>? onCreated = null) =>
        (await LinkOrCopyVerifiedWithSnapshotAsync(source, target, expectedSize, expectedSha256, cache, ct, onBytes, setReadOnly, availableBytes, onCreated).ConfigureAwait(false)).Sha256;

    internal static async Task<(string Sha256, Pack.FileSnapshot? ExactSnapshot)> LinkOrCopyVerifiedWithSnapshotAsync(
        string source,
        string target,
        long expectedSize,
        string? expectedSha256 = null,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        bool setReadOnly = true,
        Func<string, long?>? availableBytes = null,
        Action<string>? onCreated = null,
        Action<string, Pack.FileSnapshot?>? onCreatedWithInode = null)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(source);
        ArgumentException.ThrowIfNullOrWhiteSpace(target);
        if (expectedSize < 0)
            throw new InvalidDataException("Expected size must be non-negative.");
        if (expectedSha256 != null && !FileSafety.IsSha256(expectedSha256))
            throw new InvalidDataException("Invalid expected SHA-256 digest.");
        ct.ThrowIfCancellationRequested();

        var fullSource = Path.GetFullPath(source);
        var fullTarget = Path.GetFullPath(target);
        var sourceDir = Path.GetDirectoryName(fullSource) ?? throw new InvalidDataException("Invalid source path.");
        var targetDir = Path.GetDirectoryName(fullTarget) ?? throw new InvalidDataException("Invalid target path.");

        FileSafety.RejectLinkedAncestors(sourceDir);
        FileSafety.RejectLink(fullSource);
        FileSafety.RejectLinkedAncestors(targetDir);
        FileSafety.RejectLink(fullTarget);
        Directory.CreateDirectory(targetDir);

        if (File.Exists(fullTarget) || Directory.Exists(fullTarget))
            throw new IOException($"Target file already exists: {fullTarget}");

        var srcInfo = new FileInfo(fullSource);
        if (!srcInfo.Exists || srcInfo.Length != expectedSize)
            throw new InvalidDataException("Reusable pack content changed size; prepare again.");

        if (expectedSize == 0)
        {
            if (expectedSha256 != null && !string.Equals(expectedSha256, PackFile.EmptySha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Pack file hash mismatch during staging.");
            Pack.FileSnapshot? emptySnap;
            await using (var emptyOut = new FileStream(fullTarget, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                var createdEmptyInode = ReadHandleSnapshot(fullTarget, emptyOut.SafeFileHandle);
                onCreated?.Invoke(fullTarget);
                onCreatedWithInode?.Invoke(fullTarget, createdEmptyInode);
                if (OperatingSystem.IsWindows())
                    File.SetLastWriteTimeUtc(emptyOut.SafeFileHandle, DateTime.UtcNow);
                emptySnap = Pack.FileSnapshot.TryRead(emptyOut.SafeFileHandle);
            }
            if (setReadOnly && !IsResolvedSteamAppsCommonPath(fullTarget))
            {
                TryMarkReadOnly(fullTarget);
                emptySnap = null; // attribute update changed ChangeTime/USN; require fresh read-locked check if sealed later
            }
            AfterCopyHandleClosedForTests?.Invoke(fullTarget);
            onBytes?.Invoke(0);
            return (PackFile.EmptySha, emptySnap);
        }

        bool canAttemptLink =
            !IsResolvedSteamAppsCommonPath(fullSource) &&
            !IsResolvedSteamAppsCommonPath(fullTarget) &&
            !string.Equals(fullSource, fullTarget, PlatformPaths.Comparison) &&
            string.Equals(ResolveVolumeKey(fullSource), ResolveVolumeKey(targetDir), StringComparison.Ordinal);

        bool attemptedHardLink = false;
        if (canAttemptLink)
        {
            string? linkedVerifiedSha = null;
            Pack.FileSnapshot? linkedReturnSnapshot = null;
            await using (var sourceGuard = new FileStream(
                fullSource,
                FileMode.Open,
                FileAccess.Read,
                FileShare.Read,
                BufferSize,
                FileOptions.Asynchronous | FileOptions.SequentialScan))
            {
                FileSafety.RejectLink(fullSource);
                if (sourceGuard.Length != expectedSize ||
                    ReadHandleSnapshot(fullSource, sourceGuard.SafeFileHandle) is not { } snapBefore ||
                    snapBefore.Length != expectedSize)
                {
                    throw new InvalidDataException($"File changed during verification: {srcInfo.Name}.");
                }

                var lockedMeta = new FileInfo(fullSource);
                lockedMeta.Refresh();
                long mtime = lockedMeta.LastWriteTimeUtc.Ticks;
                long ctime = lockedMeta.CreationTimeUtc.Ticks;
                long nowTicks = DateTime.UtcNow.Ticks;
                bool safeFromRacyWrite = mtime <= nowTicks - RacyGuardTicks && ctime <= nowTicks - RacyGuardTicks;

                string verifiedSha;
                if (cache != null &&
                    safeFromRacyWrite &&
                    CanReuseHash(snapBefore) &&
                    cache.TryGetValue(fullSource, out var existing) &&
                    existing.Snapshot == snapBefore &&
                    existing.Size == expectedSize &&
                    existing.LastWriteUtcTicks == mtime &&
                    existing.CreationUtcTicks == ctime &&
                    existing.VerifiedUtcTicks >= Math.Max(mtime, ctime) + RacyGuardTicks &&
                    existing.VerifiedUtcTicks <= nowTicks &&
                    FileSafety.IsSha256(existing.Sha256) &&
                    (expectedSha256 == null || existing.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase)))
                {
                    verifiedSha = existing.Sha256;
                }
                else
                {
                    sourceGuard.Position = 0;
                    var hashBytes = await SHA256.HashDataAsync(sourceGuard, ct).ConfigureAwait(false);
                    verifiedSha = Convert.ToHexString(hashBytes).ToLowerInvariant();
                    if (ReadHandleSnapshot(fullSource, sourceGuard.SafeFileHandle) != snapBefore)
                        throw new InvalidDataException($"File changed during verification: {srcInfo.Name}.");
                }

                if (expectedSha256 != null && !string.Equals(verifiedSha, expectedSha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Pack file hash mismatch during staging.");

                attemptedHardLink = true;
                if (TryCreateNativeHardLink(fullSource, fullTarget))
                {
                    var linkedInode = ReadHandleSnapshot(fullSource, sourceGuard.SafeFileHandle);
                    onCreated?.Invoke(fullTarget);
                    onCreatedWithInode?.Invoke(fullTarget, linkedInode);
                    if (setReadOnly)
                        TryMarkReadOnly(fullTarget);

                    var postLinkHandleSnap = ReadHandleSnapshot(fullSource, sourceGuard.SafeFileHandle);
                    var snapTarget = ReadSnapshot(fullTarget);
                    var targetInfo = new FileInfo(fullTarget);
                    if (postLinkHandleSnap is not { } exactPostLink ||
                        snapTarget is not { } linked ||
                        !targetInfo.Exists ||
                        targetInfo.Length != expectedSize ||
                        linked != exactPostLink ||
                        !snapBefore.MatchesInodeAndWriteTime(exactPostLink, expectedSize))
                    {
                        DeleteOwnedFileByInode(fullTarget, linkedInode ?? snapBefore);
                        throw new InvalidDataException($"File changed during verification: {srcInfo.Name}.");
                    }

                    // On Windows, FileShare.Read on sourceGuard kernel-blocks all FILE_WRITE_DATA / DELETE opens on the
                    // shared FCB across verification, CreateHardLinkW, and post-link snapshot capture. On POSIX, where
                    // FileShare.Read is advisory, rehash the locked stream after link creation and require a locked
                    // sealing rehash (linkedReturnSnapshot = null) before trusting any post-link snapshot.
                    if (!OperatingSystem.IsWindows())
                    {
                        sourceGuard.Position = 0;
                        var postLinkSha = Convert.ToHexString(await SHA256.HashDataAsync(sourceGuard, ct).ConfigureAwait(false)).ToLowerInvariant();
                        if (!string.Equals(postLinkSha, verifiedSha, StringComparison.OrdinalIgnoreCase))
                        {
                            DeleteOwnedFileByInode(fullTarget, exactPostLink);
                            throw new InvalidDataException($"File changed during verification: {srcInfo.Name}.");
                        }
                        linkedReturnSnapshot = null;
                    }
                    else
                    {
                        RecordVerifiedSnapshotInCache(fullSource, expectedSize, verifiedSha, exactPostLink, mtime, ctime, cache);
                        RecordVerifiedSnapshotInCache(fullTarget, expectedSize, verifiedSha, exactPostLink, mtime, ctime, cache);
                        linkedReturnSnapshot = exactPostLink;
                    }
                    linkedVerifiedSha = verifiedSha;
                }
                // Never delete fullTarget on failed TryCreateNativeHardLink: link creation did not succeed,
                // so any existing destination belongs to another writer and CopyAndHashWithSnapshotAsync (CreateNew) will fail safely.
            }

            if (linkedVerifiedSha != null)
            {
                AfterCopyHandleClosedForTests?.Invoke(fullTarget);
                onBytes?.Invoke(expectedSize);
                return (linkedVerifiedSha, linkedReturnSnapshot);
            }
        }

        if (attemptedHardLink)
        {
            var probeAvailable = availableBytes ?? HellForgePack.AvailableExportBytes;
            long fallbackCopyNeeded = checked(expectedSize + HellForgePack.ExportReserve);
            if (probeAvailable(targetDir) is long freeForFallback && freeForFallback < fallbackCopyNeeded)
                throw new IOException($"Not enough space for fallback pack copy of {srcInfo.Name}: {Pack.FormatBytes(fallbackCopyNeeded)} needed, {Pack.FormatBytes(Math.Max(0L, freeForFallback))} available.");
        }

        Pack.FileSnapshot? createdCopyInode = null;
        var (copiedSha, copiedHandleSnap) = await CopyAndHashWithSnapshotAsync(
            fullSource,
            fullTarget,
            expectedSize,
            ct,
            onBytes,
            onCreated,
            (createdPath, inode) =>
            {
                createdCopyInode = inode;
                onCreatedWithInode?.Invoke(createdPath, inode);
            }).ConfigureAwait(false);
        if (expectedSha256 != null && !string.Equals(copiedSha, expectedSha256, StringComparison.OrdinalIgnoreCase))
        {
            DeleteOwnedFileByInode(fullTarget, copiedHandleSnap ?? createdCopyInode);
            throw new InvalidDataException("Pack file hash mismatch during staging.");
        }
        if (setReadOnly && !IsResolvedSteamAppsCommonPath(fullTarget))
        {
            TryMarkReadOnly(fullTarget);
            copiedHandleSnap = null;
        }
        return (copiedSha, copiedHandleSnap);
    }

    public static async Task CopyExactStreamAsync(
        Stream input,
        Stream output,
        long expectedSize,
        CancellationToken ct = default,
        Action<long>? onBytes = null)
    {
        const int ProgressSliceBytes = 65536;
        var buffer = ArrayPool<byte>.Shared.Rent(BufferSize);
        try
        {
            long total = 0;
            int count;
            while ((count = await input.ReadAsync(buffer.AsMemory(0, BufferSize), ct).ConfigureAwait(false)) > 0)
            {
                ct.ThrowIfCancellationRequested();
                if (count > expectedSize - total)
                    throw new InvalidDataException("Pack content exceeds catalog size.");
                if (onBytes == null || count <= ProgressSliceBytes)
                {
                    await output.WriteAsync(buffer.AsMemory(0, count), ct).ConfigureAwait(false);
                    total += count;
                    onBytes?.Invoke(total);
                }
                else
                {
                    for (int offset = 0; offset < count; offset += ProgressSliceBytes)
                    {
                        int chunk = Math.Min(ProgressSliceBytes, count - offset);
                        await output.WriteAsync(buffer.AsMemory(offset, chunk), ct).ConfigureAwait(false);
                        total += chunk;
                        onBytes.Invoke(total);
                    }
                }
            }
            if (total != expectedSize)
                throw new InvalidDataException("Pack content is shorter than its catalog size.");
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
        }
    }

    /// <summary>
    /// Verifies all files in <paramref name="expectedFiles"/> inside <paramref name="folder"/> using
    /// bounded-parallel SequentialScan 1 MiB reads and monotonic aggregate progress reporting.
    /// </summary>
    public static async Task VerifyPackFilesAsync(
        string folder,
        IReadOnlyList<PackFile> expectedFiles,
        IProgress<(long Done, long Total)>? bytes = null,
        CancellationToken ct = default,
        int maxParallelism = DefaultParallelism,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache = null,
        Action<string, long>? payloadRead = null)
    {
        long total = 0;
        var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var file in expectedFiles)
        {
            FileSafety.ValidateFile(file, named: false);
            ValidateArtifactName(file.Name);
            if (!names.Add(file.Name) || file.Size > long.MaxValue - total)
                throw new InvalidDataException("Invalid pack inventory.");
            total += file.Size;
        }
        bytes?.Report((0, total));
        if (expectedFiles.Count == 0) return;

        // Pre-validate links and exact lengths upfront for deterministic immediate failure on missing/resized files.
        var workItems = new List<(PackFile File, string FullPath)>(expectedFiles.Count);
        foreach (var file in expectedFiles)
        {
            ct.ThrowIfCancellationRequested();
            var path = FileSafety.Child(folder, file.Name);
            var info = new FileInfo(path);
            if (!info.Exists || info.Length != file.Size)
                throw new InvalidDataException($"Pack file changed: {file.Name}. Prepare the pack again.");
            workItems.Add((file, path));
        }

        long completedBytes = 0;
        var progressGate = new object();
        long highestReported = 0;
        void ReportDelta(long delta)
        {
            if (bytes == null || delta <= 0) return;
            var current = Interlocked.Add(ref completedBytes, delta);
            lock (progressGate)
            {
                var clamped = Math.Clamp(current, 0, total);
                if (clamped >= highestReported)
                {
                    highestReported = clamped;
                    bytes.Report((clamped, total));
                }
            }
        }

        await Parallel.ForEachAsync(
            workItems,
            new ParallelOptions
            {
                MaxDegreeOfParallelism = Math.Clamp(maxParallelism, 1, 8),
                CancellationToken = ct
            },
            async (item, token) =>
            {
                if (item.File.Size == 0) return;

                long prevFileBytes = 0;
                var progress = bytes == null && payloadRead == null
                    ? null
                    : new SyncProgress<long>(done =>
                    {
                        var clamped = Math.Clamp(done, 0, item.File.Size);
                        var delta = clamped - prevFileBytes;
                        if (delta > 0)
                        {
                            prevFileBytes = clamped;
                            ReportDelta(delta);
                        }
                    });

                var actual = await HashWithMetadataCacheAsync(item.FullPath, cache, token, progress, item.File.Sha256).ConfigureAwait(false);
                if (prevFileBytes > 0) payloadRead?.Invoke(item.FullPath, prevFileBytes);
                if (!string.Equals(actual, item.File.Sha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Pack file changed: {item.File.Name}. Prepare the pack again.");

                var remainder = item.File.Size - prevFileBytes;
                if (remainder > 0) ReportDelta(remainder);
            }).ConfigureAwait(false);

        bytes?.Report((total, total));
    }

    // Metadata can be produced on another OS. Linux accepts backslashes and ADS colons in leaf names.
    internal static void ValidateArtifactName(string name)
    {
        FileSafety.ValidateLeaf(name);
        if (name.IndexOfAny(['/', '\\', ':']) >= 0)
            throw new InvalidDataException("Invalid artifact file name.");
    }

    public static ConcurrentDictionary<string, CachedArtifactStamp> LoadHashCache(string? cacheFilePath)
    {
        var map = new ConcurrentDictionary<string, CachedArtifactStamp>(PlatformPaths.Comparer);
        if (string.IsNullOrWhiteSpace(cacheFilePath)) return map;
        try
        {
            for (var dir = new DirectoryInfo(Path.GetDirectoryName(Path.GetFullPath(cacheFilePath))!); dir != null; dir = dir.Parent)
                FileSafety.RejectLink(dir.FullName);
            FileSafety.RejectLink(cacheFilePath);
            if (!File.Exists(cacheFilePath) || new FileInfo(cacheFilePath).Length > 4 * 1024 * 1024)
                return map;

            var parsed = JsonSerializer.Deserialize<ArtifactHashStoreFile>(File.ReadAllText(cacheFilePath, Encoding.UTF8), CacheJson);
            if (parsed?.Format != 1 || parsed.Entries == null) return map;
            foreach (var (k, v) in parsed.Entries)
            {
                if (!string.IsNullOrWhiteSpace(k) && v != null && v.Size >= 0 && FileSafety.IsSha256(v.Sha256))
                    map[k] = v;
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidOperationException or JsonException or InvalidDataException or ArgumentException or NotSupportedException)
        {
        }
        return map;
    }

    public static void SaveHashCache(string? cacheFilePath, ConcurrentDictionary<string, CachedArtifactStamp> entries)
    {
        if (string.IsNullOrWhiteSpace(cacheFilePath) || entries.IsEmpty) return;
        try
        {
            var full = Path.GetFullPath(cacheFilePath);
            var parentDir = Path.GetDirectoryName(full)!;
            for (var dir = new DirectoryInfo(parentDir); dir != null; dir = dir.Parent)
                FileSafety.RejectLink(dir.FullName);
            Directory.CreateDirectory(parentDir);
            FileSafety.RejectLink(full);

            var trimmed = entries
                .Where(kv => FileSafety.IsSha256(kv.Value.Sha256))
                .OrderByDescending(kv => kv.Value.VerifiedUtcTicks)
                .Take(MaxCachedEntries)
                .ToDictionary(kv => kv.Key, kv => kv.Value, PlatformPaths.Comparer);

            var temp = FileSafety.Child(parentDir, $"{HashCacheFileName}.{Guid.NewGuid():N}.tmp");
            try
            {
                var payload = Utf8NoBom.GetBytes(JsonSerializer.Serialize(new ArtifactHashStoreFile { Format = 1, Entries = trimmed }, CacheJson));
                using (var fs = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                {
                    fs.Write(payload, 0, payload.Length);
                    fs.Flush(flushToDisk: true);
                }
                FileSafety.RejectLink(full);
                File.Move(temp, full, overwrite: true);
            }
            finally
            {
                try { if (File.Exists(temp)) File.Delete(temp); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
        }
    }

    public static async Task<string> HashWithMetadataCacheAsync(
        string path,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache,
        CancellationToken ct = default, IProgress<long>? progress = null, string? expectedSha256 = null)
    {
        ct.ThrowIfCancellationRequested();
        var full = Path.GetFullPath(path);
        FileSafety.RejectLink(full);
        var info = new FileInfo(full);
        if (!info.Exists) throw new FileNotFoundException("Candidate pack file disappeared.", full);

        long size = info.Length;
        long mtime = info.LastWriteTimeUtc.Ticks;
        long ctime = info.CreationTimeUtc.Ticks;
        long nowTicks = DateTime.UtcNow.Ticks;
        bool safeFromRacyWrite = mtime <= nowTicks - RacyGuardTicks && ctime <= nowTicks - RacyGuardTicks;
        var snapshot = cache != null && safeFromRacyWrite ? ReadSnapshot(full) : null;

        if (cache != null && CanReuseHash(snapshot) && cache.TryGetValue(full, out var existing) &&
            existing.Snapshot == snapshot &&
            existing.Size == size &&
            existing.LastWriteUtcTicks == mtime &&
            existing.CreationUtcTicks == ctime &&
            existing.VerifiedUtcTicks >= Math.Max(mtime, ctime) + RacyGuardTicks && existing.VerifiedUtcTicks <= nowTicks &&
            FileSafety.IsSha256(existing.Sha256) &&
            (expectedSha256 == null || existing.Sha256.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase)))
        {
            return existing.Sha256;
        }

        var computed = await HashFileAsync(full, ct, progress).ConfigureAwait(false);
        var after = new FileInfo(full);
        if (!after.Exists || after.Length != size || after.LastWriteTimeUtc.Ticks != mtime || after.CreationTimeUtc.Ticks != ctime ||
            snapshot != null && ReadSnapshot(full) != snapshot)
            throw new InvalidDataException($"File changed during verification: {info.Name}.");
        if (cache != null && snapshot != null)
            cache[full] = new CachedArtifactStamp(size, mtime, ctime, computed, nowTicks) { Snapshot = snapshot };
        return computed;
    }

    /// <summary>
    /// Publishes a verified digest into <paramref name="cache"/> ONLY when <paramref name="path"/> still matches
    /// the exact 10-field <paramref name="verifiedHandleSnapshot"/> (including ChangeTime and NTFS USN) captured
    /// from the locked verification handle — preventing any post-close replacement or same-inode rewrite (even one
    /// with restored write time, backdated timestamps, and restored ReadOnly attribute) from inheriting the digest.
    /// If continuity fails, removes any earlier in-memory stamp for <paramref name="path"/>.
    /// </summary>
    internal static void RecordVerifiedSnapshotInCache(
        string path,
        long expectedSize,
        string verifiedSha256,
        Pack.FileSnapshot verifiedHandleSnapshot,
        long verifiedLastWriteUtcTicks,
        long verifiedCreationUtcTicks,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache,
        bool requireRacyCleanAge = true)
    {
        if (cache == null) return;
        string full;
        try
        {
            full = Path.GetFullPath(path);
        }
        catch (Exception e) when (e is ArgumentException or NotSupportedException or PathTooLongException)
        {
            return;
        }

        if (!FileSafety.IsSha256(verifiedSha256) ||
            !CanReuseHash(verifiedHandleSnapshot) ||
            verifiedHandleSnapshot.Length != expectedSize)
        {
            cache.TryRemove(full, out _);
            return;
        }
        try
        {
            FileSafety.RejectLink(full);
            long nowTicks = DateTime.UtcNow.Ticks;
            if (requireRacyCleanAge &&
                (verifiedLastWriteUtcTicks > nowTicks - RacyGuardTicks ||
                 verifiedCreationUtcTicks > nowTicks - RacyGuardTicks))
            {
                return;
            }
            if (ReadSnapshot(full) is not { } currentSnap || currentSnap != verifiedHandleSnapshot)
            {
                cache.TryRemove(full, out _);
                return;
            }
            var info = new FileInfo(full);
            if (!info.Exists ||
                info.Length != expectedSize ||
                info.LastWriteTimeUtc.Ticks != verifiedLastWriteUtcTicks ||
                info.CreationTimeUtc.Ticks != verifiedCreationUtcTicks)
            {
                cache.TryRemove(full, out _);
                return;
            }
            if (ReadSnapshot(full) is not { } confirmSnap || confirmSnap != verifiedHandleSnapshot)
            {
                cache.TryRemove(full, out _);
                return;
            }
            cache[full] = new CachedArtifactStamp(
                expectedSize,
                verifiedLastWriteUtcTicks,
                verifiedCreationUtcTicks,
                verifiedSha256.ToLowerInvariant(),
                nowTicks)
            {
                Snapshot = verifiedHandleSnapshot
            };
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
            cache.TryRemove(full, out _);
        }
    }

    /// <summary>
    /// Unified upfront volume-capacity check shared by Windows (<see cref="HellForgeClient"/>) and Linux (<see cref="LinuxForgePlayer"/>)
    /// so staging + backup + replacement reserves are verified together before writing a multi-GB export.
    /// </summary>
    public static void EnsureStagingAndInstallCapacity(
        string installRoot,
        string cacheRoot,
        HellForgePack.Plan plan,
        long existingInstalledPackBytes,
        Func<string, long?> availableBytes,
        CancellationToken ct = default)
    {
        ArgumentNullException.ThrowIfNull(plan);
        ArgumentNullException.ThrowIfNull(availableBytes);
        ct.ThrowIfCancellationRequested();

        var exportPath = Path.GetFullPath(plan.Output);
        var backupPath = Path.Combine(cacheRoot, "backups");
        var modsPath = Path.Combine(installRoot, "mods");

        var exportVol = ResolveVolumeKey(exportPath);
        var backupVol = ResolveVolumeKey(backupPath);
        var modsVol = ResolveVolumeKey(modsPath);

        var existingOutputNames = new HashSet<string>(PlatformPaths.Comparer);
        long existingInOutput = 0;
        if (Directory.Exists(plan.Output))
        {
            try
            {
                FileSafety.RejectLink(plan.Output);
                var scanQueue = new Queue<string>();
                scanQueue.Enqueue(Path.GetFullPath(plan.Output));
                while (scanQueue.TryDequeue(out var dir))
                {
                    FileSafety.RejectLink(dir);
                    foreach (var entry in Directory.EnumerateFileSystemEntries(dir))
                    {
                        FileSafety.RejectLink(entry);
                        if (Directory.Exists(entry))
                        {
                            scanQueue.Enqueue(entry);
                        }
                        else
                        {
                            existingInOutput = checked(existingInOutput + new FileInfo(entry).Length);
                            existingOutputNames.Add(Path.GetFileName(entry));
                        }
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }

        long linkableExportBytes = 0;
        var capacityHashCache = LoadHashCache(Path.Combine(cacheRoot, HashCacheFileName));
        foreach (var file in plan.Selection.Files)
        {
            if (file.Size <= 0 || existingOutputNames.Contains(file.Name)) continue;
            if (plan.Local.TryGetValue(file.Sha256, out var localSource) &&
                !string.IsNullOrWhiteSpace(localSource) &&
                IsManagedImmutableBlobSource(localSource, file.Size, file.Sha256, capacityHashCache) &&
                string.Equals(ResolveVolumeKey(localSource), exportVol, StringComparison.Ordinal))
            {
                linkableExportBytes = checked(linkableExportBytes + file.Size);
            }
        }

        long rawExportNewBytes = Directory.Exists(plan.Output)
            ? Math.Max(0L, plan.Bytes - existingInOutput)
            : plan.Bytes;
        long exportNewBytes = Math.Max(0L, rawExportNewBytes - linkableExportBytes);

        long maxMissingBytes = plan.Missing
            .Select(f => f.Size)
            .OrderByDescending(sz => sz)
            .Take(DefaultParallelism)
            .Sum();
        long exportStagingBytes = (exportNewBytes > 0 || maxMissingBytes > 0)
            ? checked(exportNewBytes + maxMissingBytes)
            : 0L;

        long replacementBytes = checked(plan.Bytes + 65536L);
        long effectiveBackupSourceBytes = (!IsSteamAppsCommonPath(modsPath) && string.Equals(modsVol, backupVol, StringComparison.Ordinal))
            ? 0L
            : existingInstalledPackBytes;
        long backupNeeded = checked(effectiveBackupSourceBytes + replacementBytes + HellForgePack.ExportReserve);
        long modsNeeded = checked(replacementBytes + HellForgePack.ExportReserve);

        var volumeNeeds = new Dictionary<string, (string ProbePath, long Required)>(StringComparer.Ordinal);
        void RequireOnVolume(string vol, string probe, long addBytes, bool additive)
        {
            if (addBytes <= 0) return;
            if (volumeNeeds.TryGetValue(vol, out var cur))
                volumeNeeds[vol] = (cur.ProbePath, additive ? checked(cur.Required + addBytes) : Math.Max(cur.Required, addBytes));
            else
                volumeNeeds[vol] = (probe, addBytes);
        }

        RequireOnVolume(backupVol, backupPath, backupNeeded, additive: false);
        RequireOnVolume(modsVol, modsPath, modsNeeded, additive: false);
        if (exportStagingBytes > 0)
        {
            bool sharesExistingReserve = volumeNeeds.ContainsKey(exportVol);
            long addExport = sharesExistingReserve ? exportStagingBytes : checked(exportStagingBytes + HellForgePack.ExportReserve);
            RequireOnVolume(exportVol, exportPath, addExport, additive: true);
        }

        bool cleanedOnce = false;
        foreach (var (_, (probe, required)) in volumeNeeds)
        {
            if (availableBytes(probe) is not long free || free >= required) continue;
            if (!cleanedOnce)
            {
                cleanedOnce = true;
                try { ForgeDiskManager.CleanSafeFilesSync(installRoot, ct, plan.Local.Values.Prepend(plan.Output), reclaimUnpreservedExports: true); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
                if (availableBytes(probe) is not long freeAfter || freeAfter >= required) continue;
                free = freeAfter;
            }
            throw new IOException(
                $"Not enough space to prepare and install this Star Wars pack: {Pack.FormatBytes(required)} needed " +
                $"({Pack.FormatBytes(exportStagingBytes)} staging + {Pack.FormatBytes(backupNeeded)} backup/install reserve), " +
                $"{Pack.FormatBytes(Math.Max(0, free))} available. Free space on this drive or choose a lighter Performance Tier, then try again.");
        }
    }

    static async Task ReadExactStreamAsync(Stream stream, Memory<byte> destination, CancellationToken ct)
    {
        int offset = 0;
        while (offset < destination.Length)
        {
            int read = await stream.ReadAsync(destination[offset..], ct).ConfigureAwait(false);
            if (read <= 0)
                throw new InvalidDataException("Unexpected end of CDELTA1 stream.");
            offset += read;
        }
    }

    static async Task ReadExactHandleAsync(Microsoft.Win32.SafeHandles.SafeFileHandle handle, long fileOffset, Memory<byte> destination, CancellationToken ct)
    {
        int offset = 0;
        while (offset < destination.Length)
        {
            int read = await RandomAccess.ReadAsync(handle, destination[offset..], fileOffset + offset, ct).ConfigureAwait(false);
            if (read <= 0)
                throw new InvalidDataException("Base pack shard truncated during CDELTA1 reconstruction.");
            offset += read;
        }
    }

    /// <summary>
    /// Reconstructs <paramref name="targetPath"/> from a verified local <paramref name="basePath"/> and a streaming
    /// Brotli-compressed <c>CDELTA1</c> binary delta patch using a bounded 1 MiB pooled buffer, atomic sibling staging,
    /// strict decompression bounds (zip-bomb immune), and byte-for-byte SHA-256 verification before promotion.
    /// </summary>
    public static async Task<string> ApplyDeltaAsync(
        string basePath,
        string deltaPath,
        string targetPath,
        long expectedTargetSize,
        string expectedTargetSha256,
        string? expectedBaseSha256 = null,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        Action<string>? onCreated = null) =>
        (await ApplyDeltaWithSnapshotAsync(basePath, deltaPath, targetPath, expectedTargetSize, expectedTargetSha256, expectedBaseSha256, ct, onBytes, onCreated).ConfigureAwait(false)).Sha256;

    internal static async Task<(string Sha256, Pack.FileSnapshot? HandleSnapshot)> ApplyDeltaWithSnapshotAsync(
        string basePath,
        string deltaPath,
        string targetPath,
        long expectedTargetSize,
        string expectedTargetSha256,
        string? expectedBaseSha256 = null,
        CancellationToken ct = default,
        Action<long>? onBytes = null,
        Action<string>? onCreated = null,
        Action<string, Pack.FileSnapshot?>? onCreatedWithInode = null)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(basePath);
        ArgumentException.ThrowIfNullOrWhiteSpace(deltaPath);
        ArgumentException.ThrowIfNullOrWhiteSpace(targetPath);
        if (expectedTargetSize < 0 || expectedTargetSize > MaxShardBytes || !FileSafety.IsSha256(expectedTargetSha256))
            throw new InvalidDataException("Invalid expected target metadata for CDELTA1 reconstruction.");
        if (expectedBaseSha256 is not null && !FileSafety.IsSha256(expectedBaseSha256))
            throw new InvalidDataException("Invalid expected base digest for CDELTA1 reconstruction.");

        var fullBase = Path.GetFullPath(basePath);
        var fullDelta = Path.GetFullPath(deltaPath);
        var fullTarget = Path.GetFullPath(targetPath);
        var targetParent = Path.GetDirectoryName(fullTarget) ?? throw new InvalidDataException("Invalid target path.");

        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(fullBase)!);
        FileSafety.RejectLink(fullBase);
        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(fullDelta)!);
        FileSafety.RejectLink(fullDelta);
        FileSafety.RejectLinkedAncestors(targetParent);
        FileSafety.RejectLink(fullTarget);
        Directory.CreateDirectory(targetParent);

        await using var baseStream = new FileStream(
            fullBase,
            FileMode.Open,
            FileAccess.Read,
            FileShare.Read,
            BufferSize,
            FileOptions.Asynchronous | FileOptions.RandomAccess);

        await using var deltaStream = new FileStream(
            fullDelta,
            FileMode.Open,
            FileAccess.Read,
            FileShare.Read,
            65536,
            FileOptions.Asynchronous | FileOptions.SequentialScan);

        long deltaLength = deltaStream.Length;
        if (deltaLength < DeltaHeaderSize || deltaLength > MaxDeltaPatchBytes)
            throw new InvalidDataException("CDELTA1 patch size is out of bounds.");

        var header = new byte[DeltaHeaderSize];
        await ReadExactStreamAsync(deltaStream, header, ct).ConfigureAwait(false);
        if (!header.AsSpan(0, 8).SequenceEqual(DeltaMagic))
            throw new InvalidDataException("Invalid CDELTA1 magic header.");
        if (header[8] != DeltaCodecBrotli)
            throw new InvalidDataException($"Unsupported CDELTA1 compression codec: {header[8]}.");
        if (header[9] != 0 || header[10] != 0 || header[11] != 0)
            throw new InvalidDataException("Unsupported non-zero CDELTA1 flags.");

        uint opCount = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(12, 4));
        long headerBaseSize = BinaryPrimitives.ReadInt64LittleEndian(header.AsSpan(16, 8));
        long headerTargetSize = BinaryPrimitives.ReadInt64LittleEndian(header.AsSpan(24, 8));
        if (headerBaseSize < 0 || headerBaseSize > MaxShardBytes || headerBaseSize != baseStream.Length)
            throw new InvalidDataException("CDELTA1 base size does not match local base shard.");
        if (headerTargetSize != expectedTargetSize)
            throw new InvalidDataException("CDELTA1 target size does not match pinned catalog size.");
        if (opCount > MaxDeltaOperations || (expectedTargetSize == 0 && opCount != 0))
            throw new InvalidDataException("CDELTA1 operation count is out of bounds.");

        var headerBaseShaHex = Convert.ToHexString(header.AsSpan(32, 32)).ToLowerInvariant();
        var headerTargetShaHex = Convert.ToHexString(header.AsSpan(64, 32)).ToLowerInvariant();
        if (expectedBaseSha256 is not null && !string.Equals(headerBaseShaHex, expectedBaseSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("CDELTA1 base SHA-256 does not match expected base digest.");
        if (!string.Equals(headerTargetShaHex, expectedTargetSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("CDELTA1 target SHA-256 does not match pinned catalog digest.");

        var buffer = ArrayPool<byte>.Shared.Rent(BufferSize);
        string? stagingPath = null;
        Pack.FileSnapshot? stagingCreatedInode = null;
        try
        {
            // Verify the held base file handle matches headerBaseShaHex before reconstructing.
            using (var baseHasher = IncrementalHash.CreateHash(HashAlgorithmName.SHA256))
            {
                long baseVerified = 0;
                while (baseVerified < headerBaseSize)
                {
                    ct.ThrowIfCancellationRequested();
                    int take = (int)Math.Min(BufferSize, headerBaseSize - baseVerified);
                    await ReadExactHandleAsync(baseStream.SafeFileHandle, baseVerified, buffer.AsMemory(0, take), ct).ConfigureAwait(false);
                    baseHasher.AppendData(buffer, 0, take);
                    baseVerified += take;
                }
                var actualBaseSha = Convert.ToHexString(baseHasher.GetHashAndReset()).ToLowerInvariant();
                if (!string.Equals(actualBaseSha, headerBaseShaHex, StringComparison.Ordinal))
                    throw new InvalidDataException("Local base shard failed SHA-256 verification before CDELTA1 apply.");
            }

            stagingPath = FileSafety.Child(targetParent, $".{Path.GetFileName(fullTarget)}.{Guid.NewGuid():N}.cdelta-tmp");
            using var targetHasher = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            string computedTargetSha;
            Pack.FileSnapshot? stagedHandleSnap;

            await using (var stagingStream = new FileStream(
                stagingPath,
                FileMode.CreateNew,
                FileAccess.Write,
                FileShare.None,
                BufferSize,
                FileOptions.Asynchronous | FileOptions.SequentialScan))
            {
                stagingCreatedInode = ReadHandleSnapshot(stagingPath, stagingStream.SafeFileHandle);
                await using var brotli = new BrotliStream(deltaStream, CompressionMode.Decompress, leaveOpen: true);
                var opHeader = new byte[13];
                long written = 0;

                try
                {
                    for (uint opIdx = 0; opIdx < opCount; opIdx++)
                    {
                        ct.ThrowIfCancellationRequested();
                        await ReadExactStreamAsync(brotli, opHeader.AsMemory(0, 1), ct).ConfigureAwait(false);
                        byte opcode = opHeader[0];

                        if (opcode == DeltaOpCopy)
                        {
                            await ReadExactStreamAsync(brotli, opHeader.AsMemory(1, 12), ct).ConfigureAwait(false);
                            long copyOffset = BinaryPrimitives.ReadInt64LittleEndian(opHeader.AsSpan(1, 8));
                            int copyLength = BinaryPrimitives.ReadInt32LittleEndian(opHeader.AsSpan(9, 4));
                            if (copyOffset < 0 || copyLength <= 0 || copyOffset > headerBaseSize - copyLength)
                                throw new InvalidDataException("CDELTA1 COPY range escapes base shard bounds.");
                            if (copyLength > expectedTargetSize - written)
                                throw new InvalidDataException("CDELTA1 COPY exceeds pinned target size.");

                            long pos = copyOffset;
                            int remaining = copyLength;
                            while (remaining > 0)
                            {
                                ct.ThrowIfCancellationRequested();
                                int chunk = Math.Min(BufferSize, remaining);
                                await ReadExactHandleAsync(baseStream.SafeFileHandle, pos, buffer.AsMemory(0, chunk), ct).ConfigureAwait(false);
                                targetHasher.AppendData(buffer, 0, chunk);
                                await stagingStream.WriteAsync(buffer.AsMemory(0, chunk), ct).ConfigureAwait(false);
                                pos += chunk;
                                remaining -= chunk;
                                written += chunk;
                                onBytes?.Invoke(written);
                            }
                        }
                        else if (opcode == DeltaOpInsert)
                        {
                            await ReadExactStreamAsync(brotli, opHeader.AsMemory(1, 4), ct).ConfigureAwait(false);
                            int insertLength = BinaryPrimitives.ReadInt32LittleEndian(opHeader.AsSpan(1, 4));
                            if (insertLength <= 0 || insertLength > expectedTargetSize - written)
                                throw new InvalidDataException("CDELTA1 INSERT exceeds pinned target size.");

                            int remaining = insertLength;
                            while (remaining > 0)
                            {
                                ct.ThrowIfCancellationRequested();
                                int chunk = Math.Min(BufferSize, remaining);
                                await ReadExactStreamAsync(brotli, buffer.AsMemory(0, chunk), ct).ConfigureAwait(false);
                                targetHasher.AppendData(buffer, 0, chunk);
                                await stagingStream.WriteAsync(buffer.AsMemory(0, chunk), ct).ConfigureAwait(false);
                                remaining -= chunk;
                                written += chunk;
                                onBytes?.Invoke(written);
                            }
                        }
                        else
                        {
                            throw new InvalidDataException($"Unknown CDELTA1 instruction opcode: 0x{opcode:X2}.");
                        }
                    }

                    if (written != expectedTargetSize)
                        throw new InvalidDataException("CDELTA1 reconstruction produced fewer bytes than pinned target size.");

                    // Reject any trailing decompressed data (zip-bomb tail guard).
                    int trailing = await brotli.ReadAsync(buffer.AsMemory(0, 1), ct).ConfigureAwait(false);
                    if (trailing != 0)
                        throw new InvalidDataException("Unexpected trailing bytes in CDELTA1 compressed stream.");
                }
                catch (InvalidOperationException brotliErr)
                {
                    throw new InvalidDataException("Corrupt Brotli compressed stream in CDELTA1 patch.", brotliErr);
                }

                computedTargetSha = expectedTargetSize == 0
                    ? PackFile.EmptySha
                    : Convert.ToHexString(targetHasher.GetHashAndReset()).ToLowerInvariant();
                if (!string.Equals(computedTargetSha, expectedTargetSha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("CDELTA1 reconstructed shard failed target SHA-256 verification.");

                await stagingStream.FlushAsync(ct).ConfigureAwait(false);
                stagingStream.Flush(flushToDisk: true);
                if (OperatingSystem.IsWindows())
                    File.SetLastWriteTimeUtc(stagingStream.SafeFileHandle, DateTime.UtcNow);
                stagedHandleSnap = Pack.FileSnapshot.TryRead(stagingStream.SafeFileHandle);
            }

            FileSafety.RejectLinkedAncestors(targetParent);
            FileSafety.RejectLink(fullTarget);
            if (new FileInfo(stagingPath).Length != expectedTargetSize)
                throw new InvalidDataException("CDELTA1 staged shard size changed before promotion.");

            File.Move(stagingPath, fullTarget, overwrite: false);
            stagingPath = null;
            onCreated?.Invoke(fullTarget);
            onCreatedWithInode?.Invoke(fullTarget, stagedHandleSnap ?? stagingCreatedInode);
            AfterCopyHandleClosedForTests?.Invoke(fullTarget);
            return (computedTargetSha, stagedHandleSnap);
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
            if (stagingPath is not null)
            {
                DeleteOwnedFileByInode(stagingPath, stagingCreatedInode);
            }
        }
    }
}

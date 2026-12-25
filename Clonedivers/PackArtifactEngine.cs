using System.Buffers;
using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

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

    internal static Pack.FileSnapshot? ReadSnapshot(string path)
    {
        var snapshot = Pack.FileSnapshot.ForCache(path);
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
        Action<long>? onBytes = null)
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

        await using var output = new FileStream(
            target,
            FileMode.CreateNew,
            FileAccess.Write,
            FileShare.None,
            BufferSize,
            FileOptions.Asynchronous | FileOptions.SequentialScan);

        if (expectedSize == 0)
        {
            onBytes?.Invoke(0);
            return PackFile.EmptySha;
        }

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

            return Convert.ToHexString(sha.GetHashAndReset()).ToLowerInvariant();
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
        }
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

    public static void RecordVerifiedFileInCache(
        string path,
        long expectedSize,
        string verifiedSha256,
        ConcurrentDictionary<string, CachedArtifactStamp>? cache)
    {
        if (cache == null || !FileSafety.IsSha256(verifiedSha256)) return;
        try
        {
            var full = Path.GetFullPath(path);
            var info = new FileInfo(full);
            if (!info.Exists || info.Length != expectedSize) return;
            long nowTicks = DateTime.UtcNow.Ticks;
            if (info.LastWriteTimeUtc.Ticks <= nowTicks - RacyGuardTicks && info.CreationTimeUtc.Ticks <= nowTicks - RacyGuardTicks)
            {
                cache[full] = new CachedArtifactStamp(expectedSize, info.LastWriteTimeUtc.Ticks, info.CreationTimeUtc.Ticks, verifiedSha256.ToLowerInvariant(), nowTicks)
                    { Snapshot = Pack.FileSnapshot.ForCache(full) };
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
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

        long existingInOutput = 0;
        if (Directory.Exists(plan.Output))
        {
            try
            {
                foreach (var f in Directory.EnumerateFiles(plan.Output, "*", SearchOption.AllDirectories))
                {
                    FileSafety.RejectLink(f);
                    existingInOutput = checked(existingInOutput + new FileInfo(f).Length);
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }

        long exportNewBytes = Directory.Exists(plan.Output)
            ? Math.Max(0L, plan.Bytes - existingInOutput)
            : plan.Bytes;

        long exportStagingBytes = exportNewBytes > 0
            ? checked(exportNewBytes + plan.Missing.Select(f => f.Size).DefaultIfEmpty().Max())
            : 0L;

        long replacementBytes = checked(plan.Bytes + 65536L);
        long backupNeeded = checked(existingInstalledPackBytes + replacementBytes + HellForgePack.ExportReserve);
        long modsNeeded = checked(replacementBytes + HellForgePack.ExportReserve);

        var exportPath = Path.GetFullPath(plan.Output);
        var backupPath = Path.Combine(cacheRoot, "backups");
        var modsPath = Path.Combine(installRoot, "mods");

        var exportVol = HellForgePack.VolumeKey(exportPath);
        var backupVol = HellForgePack.VolumeKey(backupPath);
        var modsVol = HellForgePack.VolumeKey(modsPath);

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
        Action<long>? onBytes = null)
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

            await using (var stagingStream = new FileStream(
                stagingPath,
                FileMode.CreateNew,
                FileAccess.Write,
                FileShare.None,
                BufferSize,
                FileOptions.Asynchronous | FileOptions.SequentialScan))
            {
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
            }

            FileSafety.RejectLinkedAncestors(targetParent);
            FileSafety.RejectLink(fullTarget);
            if (new FileInfo(stagingPath).Length != expectedTargetSize)
                throw new InvalidDataException("CDELTA1 staged shard size changed before promotion.");

            File.Move(stagingPath, fullTarget, overwrite: false);
            stagingPath = null;
            return computedTargetSha;
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(buffer);
            if (stagingPath is not null)
            {
                try { if (File.Exists(stagingPath)) File.Delete(stagingPath); }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            }
        }
    }

    /// <summary>
    /// Builds a verified <c>CDELTA1</c> + Brotli binary patch between <paramref name="baseBytes"/> and <paramref name="targetBytes"/>
    /// using fixed-stride + content-defined anchors with backward/forward match coalescing.
    /// </summary>
    public static byte[] BuildDeltaPatch(
        ReadOnlySpan<byte> baseBytes,
        ReadOnlySpan<byte> targetBytes,
        int blockSize = 4096,
        CompressionLevel compressionLevel = CompressionLevel.Optimal)
    {
        const int AnchorLen = 48;
        int bLen = baseBytes.Length;
        int tLen = targetBytes.Length;
        var baseSha = SHA256.HashData(baseBytes);
        var targetSha = SHA256.HashData(targetBytes);

        var ops = new List<(byte Op, int Pos, int Length)>();
        if (tLen > 0)
        {
            if (bLen < AnchorLen || tLen < AnchorLen)
            {
                ops.Add((DeltaOpInsert, 0, tLen));
            }
            else if (baseBytes.SequenceEqual(targetBytes))
            {
                ops.Add((DeltaOpCopy, 0, tLen));
            }
            else
            {
                int stride = Math.Max(256, blockSize);
                var anchors = new Dictionary<ulong, int>();
                static ulong Hash48(ReadOnlySpan<byte> s)
                {
                    // FNV-1a 64-bit over 48-byte window (exact 48-byte span verified on lookup)
                    ulong h = 14695981039346656037UL;
                    for (int i = 0; i < AnchorLen; i++)
                    {
                        h ^= s[i];
                        h *= 1099511628211UL;
                    }
                    return h;
                }
                static bool IsSyncMarker(ReadOnlySpan<byte> s, int idx) =>
                    (s[idx] == 0xA7 && (s[idx + 1] & 0xF0) == 0) ||
                    (idx + 3 < s.Length && s[idx] == 0 && s[idx + 1] == 0 && s[idx + 2] == 0 && s[idx + 3] != 0);

                for (int off = 0; off <= bLen - AnchorLen; off += stride)
                    anchors.TryAdd(Hash48(baseBytes.Slice(off, AnchorLen)), off);
                for (int off = 0; off <= bLen - AnchorLen && anchors.Count < 262144; off++)
                {
                    if (IsSyncMarker(baseBytes, off))
                        anchors.TryAdd(Hash48(baseBytes.Slice(off, AnchorLen)), off);
                }

                int emitFrom = 0;
                int tPos = 0;
                int probeStep = Math.Max(64, stride / 4);
                while (tPos <= tLen - AnchorLen)
                {
                    int probe = tPos;
                    if (!anchors.TryGetValue(Hash48(targetBytes.Slice(probe, AnchorLen)), out int bHit) ||
                        !baseBytes.Slice(bHit, AnchorLen).SequenceEqual(targetBytes.Slice(probe, AnchorLen)))
                    {
                        int nextFixed = Math.Min(tLen - AnchorLen + 1, tPos + probeStep);
                        int syncFound = -1;
                        for (int scan = tPos + 1; scan < nextFixed; scan++)
                        {
                            if (IsSyncMarker(targetBytes, scan))
                            {
                                syncFound = scan;
                                break;
                            }
                        }
                        tPos = syncFound >= 0 ? syncFound : nextFixed;
                        continue;
                    }

                    int back = 0;
                    int maxBack = Math.Min(bHit, probe - emitFrom);
                    while (back < maxBack && baseBytes[bHit - back - 1] == targetBytes[probe - back - 1])
                        back++;
                    int bStart = bHit - back;
                    int tStart = probe - back;

                    int maxFwd = Math.Min(bLen - bStart, tLen - tStart);
                    int fwd = baseBytes.Slice(bStart, maxFwd).CommonPrefixLength(targetBytes.Slice(tStart, maxFwd));
                    if (tStart > emitFrom)
                        ops.Add((DeltaOpInsert, emitFrom, tStart - emitFrom));
                    ops.Add((DeltaOpCopy, bStart, fwd));
                    emitFrom = tStart + fwd;
                    tPos = emitFrom;
                }
                if (emitFrom < tLen)
                    ops.Add((DeltaOpInsert, emitFrom, tLen - emitFrom));
            }
        }

        using var output = new MemoryStream();
        Span<byte> header = stackalloc byte[DeltaHeaderSize];
        header.Clear();
        DeltaMagic.CopyTo(header);
        header[8] = DeltaCodecBrotli;
        BinaryPrimitives.WriteUInt32LittleEndian(header.Slice(12, 4), (uint)ops.Count);
        BinaryPrimitives.WriteInt64LittleEndian(header.Slice(16, 8), bLen);
        BinaryPrimitives.WriteInt64LittleEndian(header.Slice(24, 8), tLen);
        baseSha.CopyTo(header.Slice(32, 32));
        targetSha.CopyTo(header.Slice(64, 32));
        output.Write(header);

        using (var brotli = new BrotliStream(output, compressionLevel, leaveOpen: true))
        {
            Span<byte> opBuf = stackalloc byte[13];
            foreach (var (op, pos, len) in ops)
            {
                if (op == DeltaOpCopy)
                {
                    opBuf[0] = DeltaOpCopy;
                    BinaryPrimitives.WriteInt64LittleEndian(opBuf.Slice(1, 8), pos);
                    BinaryPrimitives.WriteInt32LittleEndian(opBuf.Slice(9, 4), len);
                    brotli.Write(opBuf[..13]);
                }
                else
                {
                    opBuf[0] = DeltaOpInsert;
                    BinaryPrimitives.WriteInt32LittleEndian(opBuf.Slice(1, 4), len);
                    brotli.Write(opBuf[..5]);
                    brotli.Write(targetBytes.Slice(pos, len));
                }
            }
        }
        return output.ToArray();
    }
}

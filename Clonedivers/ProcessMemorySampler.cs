using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace Clonedivers;

public sealed record SystemMemorySnapshot(
    ulong TotalRamBytes,
    ulong AvailableRamBytes,
    ulong SwapTotalBytes,
    ulong SwapUsedBytes,
    ulong CommittedBytes,
    ulong CommitLimitBytes,
    ulong? LinuxUnattributedBytes = null)
{
    public bool AvailableRamObserved { get; init; } = TotalRamBytes > 0;
    public bool SwapObserved { get; init; } = TotalRamBytes > 0;
}

public sealed record ProcessMemorySample(
    int Pid,
    string Name,
    long WorkingSetBytes,
    long PeakWorkingSetBytes,
    long PrivateBytes,
    long PagefileOrSwapBytes,
    long? LinuxRssAnonBytes = null,
    long? LinuxRssFileBytes = null,
    long? LinuxRssShmemBytes = null,
    ulong? DrmResidentVramBytes = null,
    ulong? DrmResidentGttBytes = null,
    ulong? AmdEvictedVramBytes = null,
    int Threads = 0)
{
    public bool WorkingSetObserved { get; init; } = true;
    public bool PeakWorkingSetObserved { get; init; } = true;
    public bool PrivateObserved { get; init; } = true;
    public ulong? DrmTotalVramBytes { get; init; }
    public ulong? DrmTotalGttBytes { get; init; }
    public bool SwapObserved { get; init; } = true;
}

public sealed record SessionMemoryObservation(
    DateTimeOffset CapturedUtc,
    SystemMemorySnapshot System,
    IReadOnlyList<ProcessMemorySample> Processes);

/// <summary>
/// Lightweight, read-only system, process, and GPU/DRM memory sampler for session observation and support diagnostics (#43, #45, #46).
/// Never opens game memory for reading and never mutates OS or process state.
/// </summary>
public static class ProcessMemorySampler
{
    static readonly string[] SessionProcessPrefixes =
    [
        "helldivers2",
        "HellForge.Session",
        "HellForge.LocalBackend",
        "HellForge.Local"
    ];

    public static SystemMemorySnapshot CaptureSystem(string linuxMemInfoPath = "/proc/meminfo")
    {
        if (OperatingSystem.IsLinux())
            return ParseLinuxMemInfo(ReadHeadSafe(linuxMemInfoPath, 16384));

        if (OperatingSystem.IsWindows())
            return CaptureWindowsSystemMemory();

        return new(0, 0, 0, 0, 0, 0);
    }

    // Keep "zero" distinct from "not present". The proc fields are independent
    // measurements. In particular VmData is not a substitute for a reported zero RssAnon.
    static ulong? ProcBytes(string text, string key)
    {
        var match = Regex.Match(text, $@"^{Regex.Escape(key)}:[ \t]*([0-9]+)[ \t]*kB[ \t]*\r?$",
            RegexOptions.Multiline | RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        return match.Success && ulong.TryParse(match.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture,
            out var kib) && kib <= ulong.MaxValue / 1024UL ? kib * 1024UL : null;
    }

    public static SystemMemorySnapshot ParseLinuxMemInfo(string? memInfoText)
    {
        if (string.IsNullOrWhiteSpace(memInfoText))
            return new(0, 0, 0, 0, 0, 0);

        ulong? Read(string key) => ProcBytes(memInfoText, key);
        ulong total = Read("MemTotal") ?? 0;
        ulong? free = Read("MemFree");
        ulong? available = Read("MemAvailable");
        ulong? swap = Read("SwapTotal");
        ulong? swapFree = Read("SwapFree");
        bool knownSwap = swap.HasValue && swapFree.HasValue && swapFree <= swap;

        // Cached already includes Shmem. Use physically occupied RAM, not
        // MemAvailable, to avoid subtracting reclaimable cache twice.
        ulong? unattributed = null;
        if (total > 0 && free is ulong f && f <= total && Read("AnonPages") is ulong anon &&
            Read("Cached") is ulong cached && Read("Buffers") is ulong buffers &&
            Read("SReclaimable") is ulong reclaimable)
        {
            ulong used = total - f;
            UInt128 accounted = (UInt128)anon + cached + buffers + reclaimable;
            unattributed = used > accounted ? used - (ulong)accounted : 0UL;
        }

        bool knownAvailable = total > 0 && available.HasValue && available <= total;
        // Keep the existing free-RAM fallback for callers of the numeric property.
        // Free and available RAM have different meanings in the diagnostic series.
        return new(total, knownAvailable ? available.GetValueOrDefault() : free <= total ? free.GetValueOrDefault() : 0, swap ?? 0,
            knownSwap ? (swap - swapFree).GetValueOrDefault() : 0,
            Read("Committed_AS") ?? 0, Read("CommitLimit") ?? 0, unattributed)
        {
            AvailableRamObserved = knownAvailable,
            SwapObserved = knownSwap
        };
    }

    public static ProcessMemorySample? ParseLinuxProcProcess(int pid, string procRoot = "/proc") =>
        ReadLinuxProcess(pid, procRoot, sessionOnly: false);

    static ProcessMemorySample? ReadLinuxProcess(int pid, string procRoot, bool sessionOnly)
    {
        if (pid <= 0 || string.IsNullOrWhiteSpace(procRoot)) return null;
        var procDir = Path.Combine(procRoot, pid.ToString(CultureInfo.InvariantCulture));
        var statusText = ReadHeadSafe(Path.Combine(procDir, "status"), 16384);
        if (string.IsNullOrWhiteSpace(statusText)) return null;

        string name = "unknown";
        var nameMatch = Regex.Match(statusText, @"^Name:[ \t]*([^\r\n]+)", RegexOptions.Multiline);
        if (nameMatch.Success) name = nameMatch.Groups[1].Value.Trim();

        var cmdline = ReadCmdlineSafe(Path.Combine(procDir, "cmdline"), 4096);
        if (cmdline.Count > 0)
        {
            foreach (var token in cmdline)
            {
                var leaf = token[(token.LastIndexOfAny(['/', '\\']) + 1)..];
                if (leaf.Equals("helldivers2.exe", StringComparison.OrdinalIgnoreCase) ||
                    leaf.Equals("HellForge.Session.exe", StringComparison.OrdinalIgnoreCase) ||
                    leaf.Equals("HellForge.LocalBackend", StringComparison.OrdinalIgnoreCase) ||
                    leaf.Equals("HellForge.LocalBackend.exe", StringComparison.OrdinalIgnoreCase))
                {
                    name = leaf;
                    break;
                }
            }
        }

        // Avoid per-descriptor work for incidental processes when sampling a session.
        if (sessionOnly && !IsRelevantSessionProcessName(name)) return null;
        long? FieldBytes(string key) => ProcBytes(statusText, key) is ulong bytes && bytes <= long.MaxValue
            ? (long)bytes : null;

        var vmRss = FieldBytes("VmRSS");
        var vmHwm = FieldBytes("VmHWM");
        var rssAnon = FieldBytes("RssAnon");
        var rssFile = FieldBytes("RssFile");
        var rssShmem = FieldBytes("RssShmem");
        var vmSwap = FieldBytes("VmSwap");
        // Preserve the legacy fallback only on kernels with no anonymous RSS counter.
        long privateEstimate = rssAnon is long anon && anon <= long.MaxValue - (vmSwap ?? 0)
            ? anon + (vmSwap ?? 0)
            : FieldBytes("VmData") ?? 0;
        int threads = 0;
        var threadsMatch = Regex.Match(statusText, @"^Threads:[ \t]*([0-9]+)[ \t]*\r?$", RegexOptions.Multiline);
        if (threadsMatch.Success) _ = int.TryParse(threadsMatch.Groups[1].Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out threads);

        var drm = ReadDrm(Path.Combine(procDir, "fdinfo"));

        return new ProcessMemorySample(
            Pid: pid,
            Name: name,
            WorkingSetBytes: vmRss ?? 0,
            PeakWorkingSetBytes: vmHwm ?? vmRss ?? 0,
            PrivateBytes: privateEstimate,
            PagefileOrSwapBytes: vmSwap ?? 0,
            LinuxRssAnonBytes: rssAnon,
            LinuxRssFileBytes: rssFile,
            LinuxRssShmemBytes: rssShmem,
            DrmResidentVramBytes: drm.Vram,
            DrmResidentGttBytes: drm.Gtt,
            AmdEvictedVramBytes: drm.Evicted,
            Threads: threads)
        {
            WorkingSetObserved = vmRss.HasValue,
            PeakWorkingSetObserved = vmHwm.HasValue || vmRss.HasValue,
            PrivateObserved = rssAnon.HasValue && vmSwap.HasValue && rssAnon <= long.MaxValue - vmSwap,
            SwapObserved = vmSwap.HasValue,
            DrmTotalVramBytes = drm.TotalVram,
            DrmTotalGttBytes = drm.TotalGtt
        };
    }

    public static (ulong? ResidentVramBytes, ulong? ResidentGttBytes, ulong? AmdEvictedVramBytes) ReadLinuxDrmFdInfo(
        string fdInfoDirectory,
        Func<FileSystemInfo, string?>? resolveFdTarget = null)
    {
        var usage = ReadDrm(fdInfoDirectory, resolveFdTarget);
        return (usage.Vram, usage.Gtt, usage.Evicted);
    }

    readonly record struct DrmUsage(ulong? Vram, ulong? Gtt, ulong? Evicted, ulong? TotalVram, ulong? TotalGtt);

    static DrmUsage ReadDrm(string fdInfoDirectory, Func<FileSystemInfo, string?>? resolveFdTarget = null)
    {
        if (!Directory.Exists(fdInfoDirectory)) return default;

        var clients = new Dictionary<(string Device, ulong Client), DrmUsage>();
        try
        {
            FileSafety.RejectLinkedAncestors(fdInfoDirectory);
            IEnumerable<string> candidateFdInfos;
            var parentDir = Path.GetDirectoryName(Path.TrimEndingDirectorySeparator(fdInfoDirectory));
            var fdDir = !string.IsNullOrEmpty(parentDir) ? Path.Combine(parentDir, "fd") : "";
            if (!string.IsNullOrEmpty(fdDir) && Directory.Exists(fdDir))
            {
                FileSafety.RejectLink(fdDir);
                var targetResolver = resolveFdTarget ?? (static entry => entry.LinkTarget);
                var driFiles = new List<string>();
                foreach (var fdEntry in new DirectoryInfo(fdDir).EnumerateFileSystemInfos())
                {
                    string? target = null;
                    try { target = targetResolver(fdEntry); } catch { }
                    if (!string.IsNullOrEmpty(target) && target.Contains("/dev/dri/", StringComparison.Ordinal))
                        driFiles.Add(Path.Combine(fdInfoDirectory, fdEntry.Name));
                }
                candidateFdInfos = driFiles;
            }
            else
            {
                candidateFdInfos = Directory.EnumerateFiles(fdInfoDirectory);
            }

            foreach (var fdFile in candidateFdInfos)
            {
                var text = ReadHeadSafe(fdFile, 8192);
                if (string.IsNullOrEmpty(text)) return default;
                if (!text.Contains("drm-", StringComparison.Ordinal)) continue;
                var id = Regex.Match(text, @"^drm-client-id:[ \t]*([0-9]+)[ \t]*\r?$", RegexOptions.Multiline);
                if (!id.Success || !ulong.TryParse(id.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture,
                        out var clientId)) return default;
                var pdev = Regex.Match(text, @"^drm-pdev:[ \t]*(\S+)", RegexOptions.Multiline);
                var clientKey = (pdev.Groups[1].Value.ToLowerInvariant(), clientId);

                ulong? vram = ParseDrmSizeBytes(text, "drm-resident-vram") ?? ParseDrmSizeBytes(text, "drm-memory-vram");
                ulong? gtt = ParseDrmSizeBytes(text, "drm-resident-gtt") ?? ParseDrmSizeBytes(text, "drm-memory-gtt");
                ulong? evicted = ParseDrmSizeBytes(text, "amd-evicted-vram");
                clients.TryGetValue(clientKey, out var prior);
                clients[clientKey] = new(Greater(prior.Vram, vram), Greater(prior.Gtt, gtt),
                    Greater(prior.Evicted, evicted), Greater(prior.TotalVram, ParseDrmSizeBytes(text, "drm-total-vram")),
                    Greater(prior.TotalGtt, ParseDrmSizeBytes(text, "drm-total-gtt")));
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            return default;
        }

        if (clients.Count == 0) return default;
        return new(Total(clients.Values.Select(x => x.Vram)), Total(clients.Values.Select(x => x.Gtt)),
            Total(clients.Values.Select(x => x.Evicted)), Total(clients.Values.Select(x => x.TotalVram)),
            Total(clients.Values.Select(x => x.TotalGtt)));

        // Duplicate descriptors share a client. A distinct client without a
        // counter makes that total unknown, even if another client has a value.
        static ulong? Greater(ulong? a, ulong? b) => a is null ? b : b is null ? a : Math.Max(a.Value, b.Value);
        static ulong? Total(IEnumerable<ulong?> values)
        {
            ulong total = 0;
            foreach (var item in values)
            {
                if (!item.HasValue || item.Value > ulong.MaxValue - total) return null;
                total += item.Value;
            }
            return total;
        }
    }

    static ulong? ParseDrmSizeBytes(string text, string key)
    {
        var match = Regex.Match(text, $@"^{Regex.Escape(key)}:[ \t]*([0-9]+)[ \t]*(KiB|kB|MiB|MB|GiB|GB|B)?[ \t]*\r?$",
            RegexOptions.Multiline | RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        if (!match.Success || !ulong.TryParse(match.Groups[1].Value, NumberStyles.None, CultureInfo.InvariantCulture,
                out var raw))
            return null;
        ulong scale = match.Groups[2].Value.ToUpperInvariant() switch
        {
            "KIB" or "KB" => 1UL << 10,
            "MIB" or "MB" => 1UL << 20,
            "GIB" or "GB" => 1UL << 30,
            _ => 1
        };
        return raw <= ulong.MaxValue / scale ? raw * scale : null;
    }

    public static ProcessMemorySample? SampleProcess(Process process, string linuxProcRoot = "/proc")
    {
        ArgumentNullException.ThrowIfNull(process);
        try
        {
            if (OperatingSystem.IsLinux())
            {
                var procSample = ParseLinuxProcProcess(process.Id, linuxProcRoot);
                if (procSample != null) return procSample;
            }

            process.Refresh();
            if (process.HasExited) return null;

            long ws = process.WorkingSet64;
            long peakWs = process.PeakWorkingSet64;
            long priv = process.PrivateMemorySize64;
            long paged = process.PagedMemorySize64;
            int threads = 0;
            try { threads = process.Threads.Count; } catch { }

            if (OperatingSystem.IsWindows())
            {
                try
                {
                    var counters = new ProcessMemoryCountersEx { cb = (uint)Marshal.SizeOf<ProcessMemoryCountersEx>() };
                    if (K32GetProcessMemoryInfo(process.Handle, out counters, counters.cb))
                    {
                        ws = (long)counters.WorkingSetSize.ToUInt64();
                        peakWs = (long)counters.PeakWorkingSetSize.ToUInt64();
                        priv = (long)counters.PrivateUsage.ToUInt64();
                        paged = (long)counters.PagefileUsage.ToUInt64();
                    }
                }
                catch { }
            }

            return new ProcessMemorySample(
                Pid: process.Id,
                Name: process.ProcessName,
                WorkingSetBytes: ws,
                PeakWorkingSetBytes: peakWs,
                PrivateBytes: priv,
                PagefileOrSwapBytes: paged,
                Threads: threads);
        }
        catch (Exception e) when (e is InvalidOperationException or System.ComponentModel.Win32Exception or NotSupportedException or IOException)
        {
            return null;
        }
    }

    public static SessionMemoryObservation CaptureObservation(string linuxProcRoot = "/proc", bool includeSessionProcesses = true)
    {
        var memInfoPath = Path.Combine(linuxProcRoot, "meminfo");
        var sys = OperatingSystem.IsLinux() || File.Exists(memInfoPath)
            ? ParseLinuxMemInfo(ReadHeadSafe(memInfoPath, 16384))
            : CaptureSystem();

        var samples = new List<ProcessMemorySample>();
        try
        {
            using var self = Process.GetCurrentProcess();
            if (SampleProcess(self, linuxProcRoot) is { } selfSample)
                samples.Add(selfSample);
        }
        catch { }

        if (includeSessionProcesses)
        {
            if (OperatingSystem.IsLinux() || Directory.Exists(linuxProcRoot))
            {
                try
                {
                    FileSafety.RejectLinkedAncestors(linuxProcRoot);
                    foreach (var dir in Directory.EnumerateDirectories(linuxProcRoot))
                    {
                        if (!int.TryParse(Path.GetFileName(dir), NumberStyles.None, CultureInfo.InvariantCulture, out var pid))
                            continue;
                        if (samples.Any(s => s.Pid == pid)) continue;
                        var candidate = ReadLinuxProcess(pid, linuxProcRoot, sessionOnly: true);
                        if (candidate != null) samples.Add(candidate);
                    }
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
            }
            else
            {
                foreach (var name in new[] { "helldivers2", "HellForge.Session", "HellForge.LocalBackend" })
                {
                    Process[] found = [];
                    try { found = Process.GetProcessesByName(name); }
                    catch { }
                    foreach (var proc in found)
                    {
                        using (proc)
                        {
                            if (samples.Any(s => s.Pid == proc.Id)) continue;
                            if (SampleProcess(proc, linuxProcRoot) is { } s)
                                samples.Add(s);
                        }
                    }
                }
            }
        }

        return new SessionMemoryObservation(DateTimeOffset.UtcNow, sys, samples);
    }

    static bool IsRelevantSessionProcessName(string? name) =>
        !string.IsNullOrWhiteSpace(name) &&
        SessionProcessPrefixes.Any(p => name.StartsWith(p, StringComparison.OrdinalIgnoreCase));

    public static string FormatGiB(ulong bytes) =>
        (bytes / 1073741824d).ToString("0.00", CultureInfo.InvariantCulture) + " GiB";

    public static string FormatGiB(long bytes) =>
        (Math.Max(0L, bytes) / 1073741824d).ToString("0.00", CultureInfo.InvariantCulture) + " GiB";

    static SystemMemorySnapshot CaptureWindowsSystemMemory()
    {
        ulong totalRam = 0, availRam = 0, swapTotal = 0, swapUsed = 0, committed = 0, commitLimit = 0;
        bool observedSwap = false;
        try
        {
            var mem = new WinMemoryStatusEx { Length = (uint)Marshal.SizeOf<WinMemoryStatusEx>() };
            if (GlobalMemoryStatusEx(ref mem))
            {
                totalRam = mem.TotalPhysical;
                availRam = mem.AvailablePhysical;
                committed = mem.TotalPageFile > mem.AvailablePageFile ? mem.TotalPageFile - mem.AvailablePageFile : 0UL;
                commitLimit = mem.TotalPageFile;
            }
            ulong page = 4096UL;
            var perf = new WinPerformanceInfo { Size = (uint)Marshal.SizeOf<WinPerformanceInfo>() };
            if (K32GetPerformanceInfo(ref perf, perf.Size))
            {
                page = perf.PageSize.ToUInt64();
                committed = perf.CommitTotal.ToUInt64() * page;
                commitLimit = perf.CommitLimit.ToUInt64() * page;
            }
            // Query actual Windows paging file occupancy via K32EnumPageFilesW rather than mixing virtual commit charge with physical RAM.
            ulong pfTotalPages = 0, pfUsedPages = 0;
            bool CollectPageFile(IntPtr ctx, ref EnumPageFileInformation info, IntPtr filename)
            {
                pfTotalPages += info.TotalSize.ToUInt64();
                pfUsedPages += info.TotalInUse.ToUInt64();
                return true;
            }
            if (K32EnumPageFilesW(CollectPageFile, IntPtr.Zero))
            {
                swapTotal = pfTotalPages * page;
                swapUsed = pfUsedPages * page;
                observedSwap = true;
            }
        }
        catch { }
        return new(totalRam, availRam, swapTotal, swapUsed, committed, commitLimit) { SwapObserved = observedSwap };
    }

    static string ReadHeadSafe(string path, int maxBytes)
    {
        try
        {
            if (!File.Exists(path)) return "";
            FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(Path.GetFullPath(path))!);
            FileSafety.RejectLink(path);
            using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            // procfs can return short reads and reports length zero. Never turn a
            // counter or command argument cut at the budget into a complete one.
            var buf = new byte[maxBytes + 1];
            int read = fs.ReadAtLeast(buf, buf.Length, throwOnEndOfStream: false);
            if (read > maxBytes)
                read = buf.AsSpan(0, maxBytes).LastIndexOfAny((byte)'\n', (byte)'\0') + 1;
            return read <= 0 ? "" : Encoding.UTF8.GetString(buf, 0, read);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or InvalidDataException)
        {
            return "";
        }
    }

    static IReadOnlyList<string> ReadCmdlineSafe(string path, int maxBytes)
    {
        var raw = ReadHeadSafe(path, maxBytes);
        return string.IsNullOrEmpty(raw)
            ? []
            : raw.Split('\0', StringSplitOptions.RemoveEmptyEntries);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct WinMemoryStatusEx
    {
        public uint Length, Load;
        public ulong TotalPhysical, AvailablePhysical, TotalPageFile, AvailablePageFile, TotalVirtual, AvailableVirtual, AvailableExtendedVirtual;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct WinPerformanceInfo
    {
        public uint Size;
        public UIntPtr CommitTotal, CommitLimit, CommitPeak, PhysicalTotal, PhysicalAvailable, SystemCache, KernelTotal, KernelPaged, KernelNonpaged, PageSize;
        public uint Handles, Processes, Threads;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct ProcessMemoryCountersEx
    {
        public uint cb;
        public uint PageFaultCount;
        public UIntPtr PeakWorkingSetSize;
        public UIntPtr WorkingSetSize;
        public UIntPtr QuotaPeakPagedPoolUsage;
        public UIntPtr QuotaPagedPoolUsage;
        public UIntPtr QuotaPeakNonPagedPoolUsage;
        public UIntPtr QuotaNonPagedPoolUsage;
        public UIntPtr PagefileUsage;
        public UIntPtr PeakPagefileUsage;
        public UIntPtr PrivateUsage;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct EnumPageFileInformation
    {
        public uint cb;
        public uint Reserved;
        public UIntPtr TotalSize;
        public UIntPtr TotalInUse;
        public UIntPtr PeakUsage;
    }

    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    delegate bool EnumPageFileCallback(IntPtr context, ref EnumPageFileInformation pageFileInfo, IntPtr filename);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool GlobalMemoryStatusEx(ref WinMemoryStatusEx status);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool K32GetPerformanceInfo(ref WinPerformanceInfo info, uint size);

    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool K32EnumPageFilesW(EnumPageFileCallback callback, IntPtr context);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool K32GetProcessMemoryInfo(IntPtr process, out ProcessMemoryCountersEx ppsmemCounters, uint cb);
}

/// <summary>
/// Bounded counters from the same observations already used for the launcher summary.
/// A segment identifies uninterrupted observations of one game PID, not proof of process ownership.
/// No process names, identifiers, commands, paths or input events are included in these rows.
/// </summary>
public sealed record SessionMemoryPoint(
    DateTimeOffset CapturedUtc, ulong? AvailableRamBytes, ulong? SystemSwapUsedBytes,
    ulong? LinuxUnattributedBytes, int GamesObserved, int? Segment, long? WorkingSetBytes,
    long? AnonymousResidentBytes, long? FileResidentBytes, long? SharedResidentBytes,
    long? PagefileOrSwapBytes, ulong? DrmResidentVramBytes, ulong? DrmResidentGttBytes,
    ulong? AmdEvictedVramBytes, ulong? DrmTotalVramBytes, ulong? DrmTotalGttBytes);

public sealed record SessionMemoryHistory(int Format, int SampleCount, int Omitted, SessionMemoryPoint[] Samples);

public readonly record struct SessionMemoryPressureSummary(
    int SampleCount,
    double? PeakSystemUsedRatio,
    double? SwapDeltaGb,
    double? PeakGameWorkingSetGb,
    double? PeakSystemSwapGb);

/// <summary>
/// Bounded per-session memory high-water tracker sampled periodically during active gameplay sessions.
/// </summary>
public sealed class SessionMemoryTracker
{
    readonly object gate = new();
    const int HistoryCapacity = 512;
    readonly Queue<SessionMemoryPoint> history = new();
    long revision;
    int? priorPid;
    int segment;
    bool hasAvailable, hasSystemSwap, hasGameSwap, hasVram, hasGtt, hasEvicted;
    bool hasWorkingSet, hasPrivate;
    DateTimeOffset lastSampleUtc = DateTimeOffset.MinValue;

    public int SampleCount { get; private set; }
    public SessionMemoryObservation? StartObservation { get; private set; }
    public SessionMemoryObservation? LatestObservation { get; private set; }
    public long PeakGameWorkingSetBytes { get; private set; }
    public long PeakGamePrivateBytes { get; private set; }
    public long PeakGameSwapOrPagefileBytes { get; private set; }
    public ulong PeakGameDrmVramBytes { get; private set; }
    public ulong PeakGameDrmGttBytes { get; private set; }
    public ulong PeakGameEvictedVramBytes { get; private set; }
    public ulong MinSystemAvailableRamBytes { get; private set; }
    public ulong PeakSystemSwapUsedBytes { get; private set; }
    public ulong PeakSystemCommittedBytes { get; private set; }
    public ulong PeakLinuxUnattributedBytes { get; private set; }

    public void Reset()
    {
        lock (gate)
        {
            revision++;
            priorPid = null;
            segment = 0;
            history.Clear();
            hasAvailable = hasSystemSwap = hasGameSwap = hasVram = hasGtt = hasEvicted = false;
            hasWorkingSet = hasPrivate = false;
            lastSampleUtc = DateTimeOffset.MinValue;
            SampleCount = 0;
            StartObservation = null;
            LatestObservation = null;
            PeakGameWorkingSetBytes = 0;
            PeakGamePrivateBytes = 0;
            PeakGameSwapOrPagefileBytes = 0;
            PeakGameDrmVramBytes = 0;
            PeakGameDrmGttBytes = 0;
            PeakGameEvictedVramBytes = 0;
            MinSystemAvailableRamBytes = 0;
            PeakSystemSwapUsedBytes = 0;
            PeakSystemCommittedBytes = 0;
            PeakLinuxUnattributedBytes = 0;
        }
    }

    public bool TrySample(bool force = false, string linuxProcRoot = "/proc") =>
        TrySample(force, () => ProcessMemorySampler.CaptureObservation(linuxProcRoot, includeSessionProcesses: true));

    internal bool TrySample(bool force, Func<SessionMemoryObservation> capture)
    {
        var now = DateTimeOffset.UtcNow;
        long ticket;
        lock (gate)
        {
            if (!force && SampleCount > 0 && now - lastSampleUtc < TimeSpan.FromSeconds(15))
                return false;
            lastSampleUtc = now;
            ticket = ++revision;
        }

        // A slow system query can finish after a new launch or a later sample.
        // Discard that result instead of recording it against another session.
        var obs = capture();
        lock (gate)
        {
            if (ticket != revision) return false;
            Ingest(obs);
            return true;
        }
    }

    public SessionMemoryHistory ExportHistory()
    {
        lock (gate)
            return new(1, SampleCount, SampleCount - history.Count, history.ToArray());
    }

    static bool IsGame(ProcessMemorySample sample) =>
        string.Equals(sample.Name, "helldivers2.exe", StringComparison.OrdinalIgnoreCase) ||
        string.Equals(sample.Name, "helldivers2", StringComparison.OrdinalIgnoreCase);

    ProcessMemorySample? Remember(SessionMemoryObservation observation)
    {
        int count = 0;
        ProcessMemorySample? game = null;
        foreach (var process in observation.Processes)
        {
            if (!IsGame(process)) continue;
            game = ++count == 1 ? process : null;
        }
        if (game != null && game.Pid != priorPid) segment++;
        priorPid = game?.Pid;

        if (history.Count == HistoryCapacity) history.Dequeue();
        var sys = observation.System;
        history.Enqueue(new(observation.CapturedUtc, sys.AvailableRamObserved ? sys.AvailableRamBytes : null,
            sys.SwapObserved ? sys.SwapUsedBytes : null, sys.LinuxUnattributedBytes, count, game == null ? null : segment,
            game is { WorkingSetObserved: true } ? game.WorkingSetBytes : null, game?.LinuxRssAnonBytes,
            game?.LinuxRssFileBytes, game?.LinuxRssShmemBytes,
            game is { SwapObserved: true } ? game.PagefileOrSwapBytes : null,
            game?.DrmResidentVramBytes, game?.DrmResidentGttBytes, game?.AmdEvictedVramBytes,
            game?.DrmTotalVramBytes, game?.DrmTotalGttBytes));
        return game;
    }

    public void Ingest(SessionMemoryObservation observation)
    {
        ArgumentNullException.ThrowIfNull(observation);
        lock (gate)
        {
            revision++;
            if (SampleCount == 0) StartObservation = observation;
            if (observation.System.AvailableRamObserved)
            {
                var available = observation.System.AvailableRamBytes;
                if (!hasAvailable || available < MinSystemAvailableRamBytes) MinSystemAvailableRamBytes = available;
                hasAvailable = true;
            }
            hasSystemSwap |= observation.System.SwapObserved;
            var proc = Remember(observation);

            LatestObservation = observation;
            SampleCount++;

            if (observation.System.SwapObserved && observation.System.SwapUsedBytes > PeakSystemSwapUsedBytes)
                PeakSystemSwapUsedBytes = observation.System.SwapUsedBytes;
            if (observation.System.CommittedBytes > PeakSystemCommittedBytes)
                PeakSystemCommittedBytes = observation.System.CommittedBytes;
            if (observation.System.LinuxUnattributedBytes is ulong unattr && unattr > PeakLinuxUnattributedBytes)
                PeakLinuxUnattributedBytes = unattr;

            if (proc != null)
            {
                hasWorkingSet |= proc.WorkingSetObserved || proc.PeakWorkingSetObserved;
                hasPrivate |= proc.PrivateObserved;
                hasGameSwap |= proc.SwapObserved;
                hasVram |= proc.DrmResidentVramBytes.HasValue;
                hasGtt |= proc.DrmResidentGttBytes.HasValue;
                hasEvicted |= proc.AmdEvictedVramBytes.HasValue;
                if (proc.WorkingSetObserved && proc.WorkingSetBytes > PeakGameWorkingSetBytes)
                    PeakGameWorkingSetBytes = proc.WorkingSetBytes;
                if (proc.PeakWorkingSetObserved && proc.PeakWorkingSetBytes > PeakGameWorkingSetBytes)
                    PeakGameWorkingSetBytes = proc.PeakWorkingSetBytes;
                if (proc.PrivateObserved && proc.PrivateBytes > PeakGamePrivateBytes)
                    PeakGamePrivateBytes = proc.PrivateBytes;
                if (proc.SwapObserved && proc.PagefileOrSwapBytes > PeakGameSwapOrPagefileBytes)
                    PeakGameSwapOrPagefileBytes = proc.PagefileOrSwapBytes;
                if (proc.DrmResidentVramBytes is ulong vram && vram > PeakGameDrmVramBytes)
                    PeakGameDrmVramBytes = vram;
                if (proc.DrmResidentGttBytes is ulong gtt && gtt > PeakGameDrmGttBytes)
                    PeakGameDrmGttBytes = gtt;
                if (proc.AmdEvictedVramBytes is ulong ev && ev > PeakGameEvictedVramBytes)
                    PeakGameEvictedVramBytes = ev;
            }
        }
    }

    static string Display(ulong bytes, bool observed) => observed ? ProcessMemorySampler.FormatGiB(bytes) : "n/a";

    public string FormatSummaryLine()
    {
        lock (gate)
        {
            if (SampleCount == 0)
            {
                var snap = ProcessMemorySampler.CaptureObservation(includeSessionProcesses: false);
                var launcher = snap.Processes.FirstOrDefault();
                var launcherWs = launcher is { WorkingSetObserved: true } ? ProcessMemorySampler.FormatGiB(launcher.WorkingSetBytes) : "n/a";
                var unattrPart = snap.System.LinuxUnattributedBytes is ulong u && u >= (4UL << 30)
                    ? $" · UnattributedEst={ProcessMemorySampler.FormatGiB(u)}"
                    : "";
                return $"Idle (Sys Avail={Display(snap.System.AvailableRamBytes, snap.System.AvailableRamObserved)}/{ProcessMemorySampler.FormatGiB(snap.System.TotalRamBytes)} · SwapUsed={Display(snap.System.SwapUsedBytes, snap.System.SwapObserved)} · Launcher WS={launcherWs}{unattrPart})";
            }

            var sb = new StringBuilder();
            sb.Append($"Samples={SampleCount} · Peak HD2 WS={Display((ulong)PeakGameWorkingSetBytes, hasWorkingSet)} Priv={Display((ulong)PeakGamePrivateBytes, hasPrivate)} Swap/Page={Display((ulong)PeakGameSwapOrPagefileBytes, hasGameSwap)}");
            if (hasVram || hasGtt)
                sb.Append($" DRM-VRAM={Display(PeakGameDrmVramBytes, hasVram)} DRM-GTT={Display(PeakGameDrmGttBytes, hasGtt)}");
            if (hasEvicted)
                sb.Append($" Evicted={ProcessMemorySampler.FormatGiB(PeakGameEvictedVramBytes)}");
            sb.Append($" · Sys MinAvail={Display(MinSystemAvailableRamBytes, hasAvailable)} PeakSwap={Display(PeakSystemSwapUsedBytes, hasSystemSwap)}");
            if (PeakSystemCommittedBytes > 0)
                sb.Append($" PeakCommit={ProcessMemorySampler.FormatGiB(PeakSystemCommittedBytes)}");
            if (PeakLinuxUnattributedBytes >= (4UL << 30))
                sb.Append($" PeakUnattributedEst={ProcessMemorySampler.FormatGiB(PeakLinuxUnattributedBytes)}");
            return sb.ToString();
        }
    }

    public (object Summary, SessionMemoryHistory History) ExportReport()
    {
        lock (gate) return (ToDiagnosticObject(), ExportHistory());
    }

    public SessionMemoryPressureSummary GetPressureSummary()
    {
        lock (gate)
        {
            if (SampleCount == 0)
                return new(0, null, null, null, null);

            ulong totalRam = LatestObservation?.System.TotalRamBytes ?? StartObservation?.System.TotalRamBytes ?? 0UL;
            double? peakUsedRatio = null;
            if (hasAvailable && totalRam > 0)
            {
                ulong usedAtPeak = MinSystemAvailableRamBytes <= totalRam ? totalRam - MinSystemAvailableRamBytes : totalRam;
                peakUsedRatio = Math.Round((double)usedAtPeak / totalRam, 4);
            }

            double? swapDeltaGb = null;
            if (hasSystemSwap && StartObservation is { System.SwapObserved: true } startObs)
            {
                ulong deltaBytes = PeakSystemSwapUsedBytes > startObs.System.SwapUsedBytes
                    ? PeakSystemSwapUsedBytes - startObs.System.SwapUsedBytes
                    : 0UL;
                swapDeltaGb = Math.Round(deltaBytes / 1073741824d, 2);
            }

            double? peakWsGb = hasWorkingSet ? Math.Round(PeakGameWorkingSetBytes / 1073741824d, 2) : null;
            double? peakSysSwapGb = hasSystemSwap ? Math.Round(PeakSystemSwapUsedBytes / 1073741824d, 2) : null;
            return new(SampleCount, peakUsedRatio, swapDeltaGb, peakWsGb, peakSysSwapGb);
        }
    }

    public object ToDiagnosticObject()
    {
        lock (gate)
        {
            return new
            {
                SampleCount,
                PeakGameWorkingSetBytes,
                PeakGamePrivateBytes,
                PeakGameSwapOrPagefileBytes,
                PeakGameDrmVramBytes,
                PeakGameDrmGttBytes,
                PeakGameEvictedVramBytes,
                MinSystemAvailableRamBytes,
                PeakSystemSwapUsedBytes,
                PeakSystemCommittedBytes,
                PeakLinuxUnattributedBytes,
                Observed = new { AvailableRam = hasAvailable, SystemSwap = hasSystemSwap, GameSwap = hasGameSwap,
                    WorkingSet = hasWorkingSet, Private = hasPrivate, DrmVram = hasVram, DrmGtt = hasGtt, Evicted = hasEvicted },
                Start = StartObservation,
                Latest = LatestObservation
            };
        }
    }
}

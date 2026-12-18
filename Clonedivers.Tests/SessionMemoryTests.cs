using System.Text.Json;

namespace Clonedivers.Tests;

internal static class SessionMemoryTests
{
    internal static void Run(string root, Action<bool, string> check)
    {
        string proc = Path.Combine(root, "memory-samples");
        var pid = Path.Combine(proc, "27182");
        var fd = Path.Combine(pid, "fdinfo");
        Directory.CreateDirectory(fd);

        const string head = "MemTotal: 128 kB\nMemFree: 32 kB\n";
        var impossible = ProcessMemorySampler.ParseLinuxMemInfo("MemTotal: 128 kB\nMemFree: 129 kB\n");
        check(!impossible.AvailableRamObserved && impossible.AvailableRamBytes == 0,
            "An impossible free counter cannot inflate available RAM");
        const string suffix = "\nVmRSS: 19 kB";
        File.WriteAllText(Path.Combine(pid, "status"), "Name: test".PadRight(16384 - suffix.Length) + suffix + "invalid\n");
        check(ProcessMemorySampler.ParseLinuxProcProcess(27182, proc)?.WorkingSetBytes == 0,
            "A truncated procfs line cannot turn an invalid unit into a valid RSS counter");
        File.WriteAllText(Path.Combine(pid, "status"), "Name:\nOther: SampleVal\nThreads: 19bad\n");
        var damaged = ProcessMemorySampler.ParseLinuxProcProcess(27182, proc)!;
        check(damaged.Name == "unknown" && damaged.Threads == 0, "Process labels and thread counts stay within a complete field");
        var zero = ProcessMemorySampler.ParseLinuxMemInfo(head + "MemAvailable: 0 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n");
        check(zero.AvailableRamBytes == 0, "zero available RAM is distinct from free RAM");
        var partial = ProcessMemorySampler.ParseLinuxMemInfo(head + "SwapTotal: 16 kB\n");
        check(partial.LinuxUnattributedBytes == null, "incomplete accounting cannot estimate unattributed RAM");
        check(partial.SwapUsedBytes == 0, "missing SwapFree cannot charge the entire swap device");

        void WriteStatus(string counters) => File.WriteAllText(Path.Combine(pid, "status"), "Name:\thel l\n" + counters);
        File.WriteAllText(Path.Combine(pid, "cmdline"), "C:\\qa\\helldivers2.exe\0");
        WriteStatus("VmData: 2000 kB\nVmRSS: 0 kB\nRssAnon: 0 kB\nVmSwap: 2 kB\n");
        var empty = ProcessMemorySampler.ParseLinuxProcProcess(27182, proc)!;
        check(empty.PrivateBytes == 2048 && empty.LinuxRssAnonBytes == 0, "reported zero anonymous RSS cannot become VmData");
        check(empty.LinuxRssFileBytes == null && empty.LinuxRssShmemBytes == null, "absent RSS components stay unknown");
        WriteStatus("RssFile: 42 cats\nRssAnon: 18446744073709551615 kB\nRssShmem: 0 kB\n");
        var malformed = ProcessMemorySampler.ParseLinuxProcProcess(27182, proc)!;
        check(malformed.LinuxRssAnonBytes == null && malformed.LinuxRssFileBytes == null &&
              malformed.LinuxRssShmemBytes == 0, "unit mismatch and overflow cannot become real RSS readings");

        void WriteFd(string name, string device, string id, string data) => File.WriteAllText(Path.Combine(fd, name),
            $"drm-driver: amdgpu\ndrm-client-id: {id}\ndrm-pdev: {device}\n{data}");
        const string d1 = "0000:01:00.0", d2 = "0000:02:00.0";
        WriteFd("3", d1, "22", "drm-resident-vram: 0 KiB\ndrm-total-vram: 4 MiB\ndrm-memory-vram: 11 MiB\n");
        var one = ProcessMemorySampler.ReadLinuxDrmFdInfo(fd);
        check(one.ResidentVramBytes == 0 && one.ResidentGttBytes == null && one.AmdEvictedVramBytes == null,
            "resident zero takes precedence over legacy aliases, missing GTT and eviction stay unknown");
        WriteFd("4", d1, "22", "drm-memory-vram: 8 KiB\ndrm-resident-gtt: 90\n");
        WriteFd("5", d2, "22", "drm-resident-vram: 1 MiB\ndrm-total-vram: 2 MiB\n");
        var multiple = ProcessMemorySampler.ReadLinuxDrmFdInfo(fd);
        check(multiple.ResidentVramBytes == 1056768 && multiple.ResidentGttBytes == null,
            "client duplicates merge per device, partial totals stay unknown");
        WriteFd("5", d2, "22", "drm-resident-vram: 18446744073709551615\ndrm-resident-gtt: 45 bubbles\n");
        var extra = ProcessMemorySampler.ReadLinuxDrmFdInfo(fd);
        check(extra.ResidentVramBytes == null && extra.ResidentGttBytes == null,
            "DRM sums cannot wrap or invent byte units");

        var watch = new SessionMemoryTracker();
        var epoch = DateTimeOffset.UnixEpoch;
        SessionMemoryObservation Row(int index, SystemMemorySnapshot sys, params ProcessMemorySample[] samples) =>
            new(epoch.AddSeconds(15L * index), sys, samples);
        var busy = new SystemMemorySnapshot(256000, 1234, 0, 0, 0, 0);
        var none = ProcessMemorySampler.ParseLinuxMemInfo(null);
        var game = new ProcessMemorySample(1, "Helldivers2.EXE", 1024, 2048, 512, 0, 512, 512, 0, 0);
        watch.Ingest(Row(0, zero, game));
        watch.Ingest(Row(1, busy, game));
        check(watch.MinSystemAvailableRamBytes == 0, "a measured zero minimum survives recovery");
        check(watch.FormatSummaryLine().Contains("DRM-VRAM=0.00 GiB DRM-GTT=n/a"), "unknown GTT is distinguishable from measured zero VRAM");
        watch.Reset();
        watch.Ingest(Row(0, busy, game, game with { Pid = 2, WorkingSetBytes = 9000 }));
        check(watch.PeakGameWorkingSetBytes == 0, "two candidates cannot supply a game peak");

        // History checks
        check(zero.AvailableRamObserved && zero.SwapObserved && !partial.AvailableRamObserved && !partial.SwapObserved,
            "memory availability and swap completeness are independent");
        check(!ProcessMemorySampler.ParseLinuxMemInfo("MemTotal: 1 kB\nMemAvailable: 2 kB\n").AvailableRamObserved &&
              !ProcessMemorySampler.ParseLinuxMemInfo("SwapTotal: 1 kB\nSwapFree: 2 kB\n").SwapObserved,
            "inconsistent system counters are unavailable");
        check(!malformed.SwapObserved && !malformed.WorkingSetObserved && !malformed.PrivateObserved,
            "missing fields are tagged in individual reports");
        WriteFd("5", d2, "22", "drm-resident-vram: 1 MiB\ndrm-total-vram: 2 MiB\ndrm-total-gtt: 13 KiB\n");
        var totals = ProcessMemorySampler.ParseLinuxProcProcess(27182, proc)!;
        check(totals.DrmTotalVramBytes == 6291456 && totals.DrmResidentVramBytes == 1056768 && totals.DrmTotalGttBytes == null,
            "requested GPU allocations and resident storage remain separate");
        WriteFd("5", d2, "22", "drm-resident-vram: 18446744073709551615 KiB\n");
        check(ProcessMemorySampler.ReadLinuxDrmFdInfo(fd).ResidentVramBytes == null, "per-client scaling cannot overflow");
        WriteFd("5", d2, "unknown", "drm-resident-vram: 19 KiB\n");
        check(ProcessMemorySampler.ReadLinuxDrmFdInfo(fd).ResidentVramBytes == null, "a missing client identity invalidates aggregation");

        watch.Reset();
        var second = game with { Pid = 2 };
        watch.Ingest(Row(0, none, game with { Name = "helldivers2-reporter" }));
        watch.Ingest(Row(1, busy, game));
        watch.Ingest(Row(2, busy, game));
        watch.Ingest(Row(3, busy, second));
        watch.Ingest(Row(4, busy, second, game));
        watch.Ingest(Row(5, busy, second));
        watch.Ingest(Row(6, busy));
        watch.Ingest(Row(7, zero, second));
        watch.Ingest(Row(8, partial, totals));
        var series = watch.ExportHistory();
        var rows = series.Samples;
        check(series.Format == 1 && series.Omitted == 0 && series.SampleCount == 9 &&
              rows.Select(r => r.Segment).SequenceEqual(new int?[] { null, 1, 1, 2, null, 3, null, 4, 5 }),
            "zero, ambiguous and changed PIDs delimit segments, prefixes never identify the game");
        check(rows[4] is { GamesObserved: 2, WorkingSetBytes: null, DrmResidentVramBytes: null, AnonymousResidentBytes: null } &&
              rows[0] is { GamesObserved: 0, AvailableRamBytes: null, SystemSwapUsedBytes: null } &&
              rows[7] is { AvailableRamBytes: 0, SystemSwapUsedBytes: 0, DrmResidentVramBytes: 0 },
            "uncertain attribution and missing system counters are explicit in the timeline");
        check(rows[8] is { WorkingSetBytes: null, AnonymousResidentBytes: null, SharedResidentBytes: 0,
                           PagefileOrSwapBytes: null, DrmTotalVramBytes: 6291456, DrmTotalGttBytes: null },
            "counter availability survives export");
        string json = JsonSerializer.Serialize(series);
        check(!json.Contains("Pid") && !json.Contains("Name") && !json.Contains("helldivers", StringComparison.OrdinalIgnoreCase),
            "new history omits process identity");
        rows[0] = rows[1];
        check(watch.ExportHistory().Samples[0].Segment == null, "exporting the ring gives a stable independent array");

        watch.Reset();
        for (int n = 0; n < 540; n++) watch.Ingest(Row(n, busy, game));
        var (summary, retained) = watch.ExportReport();
        using var body = JsonDocument.Parse(JsonSerializer.Serialize(summary));
        check(retained is { Format: 1, SampleCount: 540, Omitted: 28, Samples.Length: 512 } &&
              retained.Samples[0].CapturedUtc == epoch.AddSeconds(420) &&
              retained.Samples[^1].CapturedUtc == epoch.AddSeconds(8085) &&
              body.RootElement.GetProperty("SampleCount").GetInt32() == retained.SampleCount,
            "the bounded ring retains its newest 512 samples and reports omissions in a consistent export");
        watch.Reset();
        check(watch.ExportHistory() is { SampleCount: 0, Omitted: 0, Samples.Length: 0 } &&
              watch.StartObservation == null && watch.LatestObservation == null, "reset drops old observations");
        check(!watch.TrySample(true, () => { watch.Reset(); return Row(88, busy, game); }) && watch.SampleCount == 0,
            "a query finishing after reset cannot repopulate a new session");
        check(!watch.TrySample(true, () =>
        {
            watch.TrySample(true, () => Row(2, busy, second));
            return Row(1, busy, game);
        }) && watch.ExportHistory().Samples.Single().CapturedUtc == epoch.AddSeconds(30),
            "a slow response cannot overtake a newer forced sample");
        check(!watch.TrySample(false, () => throw new Exception("unexpected query")), "throttled sampling avoids extra system reads");
        watch.Reset();
        watch.Ingest(Row(1, none, malformed));
        var line = watch.FormatSummaryLine();
        check(line.Contains("WS=n/a") && line.Contains("Priv=n/a") && line.Contains("Swap/Page=n/a") &&
              line.Contains("MinAvail=n/a") && line.Contains("PeakSwap=n/a"), "unavailable counters stay unknown in the summary");
    }
}

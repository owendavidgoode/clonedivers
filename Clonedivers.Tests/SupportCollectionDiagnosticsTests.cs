using System.Text;
using System.Text.Json;
using Clonedivers;

namespace Clonedivers.Tests;

static class SupportCollectionDiagnosticsTests
{
    internal static void Run(Action<bool, string> check)
    {
        var area = Directory.CreateTempSubdirectory("support-collection-");
        try
        {
            var session = Directory.CreateDirectory(Path.Combine(area.FullName, "logs", "sessions", "recorded"));
            var path = Path.Combine(session.FullName, "result.json");
            const string completed = "2026-12-01T00:07:06Z";
            File.WriteAllText(path, JsonSerializer.Serialize(new
            {
                exitCode = 0, completedUtc = completed,
                engineLogError = @"IO_SharingViolation_File, C:\Users\PrivateAlice\Local\clean-exit.log",
                networkCensusError = "IO_SharingViolation_File, /home/PrivateBob/session/network-census.jsonl token=private-secret"
            }));
            var triage = CrashTriage.AnalyzeLastSession(area.FullName, null);
            string Report(CrashTriageResult value) => DiscordReportFormatter.Format(new DiscordReportInput(
                "2.3.0", "Windows", "25480438", "fixture", "empire", "mixed-droids", false, false,
                "high", "lighter", new("Fixture GPU", 12, 32, "high", "fixture"), area.FullName, value));
            var text = Report(triage);
            check(text.Contains("engineLogError: IO_SharingViolation_File", StringComparison.Ordinal) &&
                  text.Contains("networkCensusError: IO_SharingViolation_File", StringComparison.Ordinal),
                "Support report preserves both recorded diagnostic collection errors");
            check(text.Contains("Diagnostic collection incomplete; exit cause not established.", StringComparison.Ordinal) &&
                  !text.Contains("No error lines recorded", StringComparison.Ordinal),
                "Support report explains incomplete collection without claiming a cause or no errors");
            check(triage.Kind == CrashKind.Clean && triage.ExitCode == 0 && !triage.ShouldUploadCrash &&
                  text.Contains("Clean (exit 0)", StringComparison.Ordinal),
                "Collection errors preserve clean exit classification and do not request crash upload");
            check(!text.Contains("PrivateAlice", StringComparison.Ordinal) && !text.Contains("PrivateBob", StringComparison.Ordinal) &&
                  !text.Contains("private-secret", StringComparison.Ordinal),
                "Collection diagnostics scrub user paths and credentials");
            check(text.Split('\n').Length <= DiscordReportFormatter.MaxLineCount && text.Length < 1900,
                "Collection diagnostics preserve bounded support report size");
            var busy = Report(triage with { RelevantLogLines = ["line1", "line2", "line3", "line4", "line5"] });
            check(busy.Contains("engineLogError:", StringComparison.Ordinal) && busy.Contains("networkCensusError:", StringComparison.Ordinal) &&
                  busy.Contains("line5", StringComparison.Ordinal) && busy.Split('\n').Length <= 14,
                "Both collection failures survive a full tail while retaining the newest log line");
            check(!Report(triage with { SessionId = "../recorded" }).Contains("engineLogError:", StringComparison.Ordinal),
                "Support diagnostics refuse a path instead of a session leaf");
            string? invalidLeafError = null;
            try { Report(triage with { SessionId = ".." }); }
            catch (Exception ex) { invalidLeafError = ex.GetType().Name; }
            check(invalidLeafError == null, "Invalid session leaf cannot break support report formatting: " + invalidLeafError);
            check(!Report(triage with { CompletedUtc = triage.CompletedUtc!.Value.AddMinutes(1) }).Contains("engineLogError:", StringComparison.Ordinal),
                "Support diagnostics do not attach a result from a different session completion");
            File.WriteAllText(path, "{partial");
            check(!Report(triage).Contains("engineLogError:", StringComparison.Ordinal),
                "Partially written result does not break the support report");
            File.WriteAllText(path, JsonSerializer.Serialize(new { exitCode = 0, completedUtc = completed, engineLogError = new { message = "not a string" }, networkCensusError = "" }));
            check(!Report(triage).Contains("collection incomplete", StringComparison.Ordinal),
                "Absent, empty or non-string error fields do not invent a collection failure");
            File.WriteAllText(path, JsonSerializer.Serialize(new { exitCode = 0, completedUtc = completed, engineLogError = "one recorded error" }), new System.Text.UTF8Encoding(true));
            check(Report(triage).Contains("engineLogError: one recorded error", StringComparison.Ordinal) &&
                  !Report(triage).Contains("networkCensusError:", StringComparison.Ordinal),
                "BOM-prefixed result preserves one failure without inventing the second");
            File.WriteAllText(path, new string(' ', 1024 * 1024 + 1));
            check(!Report(triage).Contains("collection incomplete", StringComparison.Ordinal),
                "Oversized session result is refused without breaking support formatting");
            File.WriteAllText(path, JsonSerializer.Serialize(new { exitCode = 0, completedUtc = completed }));
            check(Report(triage).Contains("No error lines recorded (clean session).", StringComparison.Ordinal),
                "Ordinary zero exit without collection failures keeps its existing report");
            File.WriteAllText(path, "{\"completedUtc\":\"" + completed + "\",\"engineLogError\":\"\\uD800\"}");
            check(!Report(triage).Contains("collection incomplete"), "Invalid UTF-16 in result metadata cannot break Discord copy");
            File.WriteAllText(path, JsonSerializer.Serialize(new { completedUtc = completed, engineLogError = "locked token=SampleVal" }),
                System.Text.Encoding.Unicode);
            var utf16 = Report(triage);
            check(utf16.Contains("engineLogError: locked") && !utf16.Contains("SampleVal"), "Discord reads and masks UTF-16 result metadata");
            File.WriteAllText(path, JsonSerializer.Serialize(new { completedUtc = completed,
                engineLogError = "locked tok\u001b[31men=SampleVal", networkCensusError = "failed --password SampleVal" }));
            var decorated = Report(triage);
            check(decorated.Contains("locked") && decorated.Contains("networkCensusError: failed") && !decorated.Contains("SampleVal"),
                "Decoded terminal sequences and command options cannot leak through Discord collection fields");
            File.WriteAllText(path, "{\"completedUtc\":\"" + completed +
                "\",\"engineLogError\":\"first --token SampleVal\",\"engineLogError\":\"last tok\\u001b(Ben=SampleVal\"}");
            using (var raw = CrashTriage.ReadSessionResult(path))
                check(raw.RootElement.EnumerateObject().Count(p => p.NameEquals("engineLogError")) == 2,
                    "Reading the session retains duplicate fields until the consumer selects the last value");
            var last = Report(triage);
            check(last.Contains("engineLogError: last") && !last.Contains("first") && !last.Contains("SampleVal"),
                "Discord cleans the effective collection error without exporting earlier duplicates");
            PipelineFuzz(check);
            LogFaults(area.FullName, check);
            MetadataFaults(area.FullName, check);
            LinkedAncestors(area.FullName, check);
        }
        finally { area.Delete(recursive: true); }
    }
    static void LinkedAncestors(string root, Action<bool, string> check)
    {
        var source = Directory.CreateDirectory(Path.Combine(root, "source", "userdata", "logs")).FullName;
        var link = Path.Combine(root, "game");
        if (OperatingSystem.IsWindows())
        {
            // Directory junctions need no symlink privilege. Both leaves are fixed fixture names.
            using var create = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(
                Path.Combine(Environment.SystemDirectory, "cmd.exe"), "/d /c mklink /J game source")
                { WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true })!;
            create.WaitForExit();
            if (create.ExitCode != 0) throw new IOException("Could not create the junction fixture.");
        }
        else Directory.CreateSymbolicLink(link, Path.Combine(root, "source"));
        try
        {
            File.WriteAllText(Path.Combine(source, "console.txt"), "crash: SampleVal");
            File.WriteAllText(Path.Combine(source, "modloader.log"), "crash: SampleVal");
            var redirected = Path.Combine(link, "userdata", "logs");
            check(CrashTriage.ReadBoundedEngineLogTail(root).Count == 0 &&
                CrashTriage.ReadBoundedModloaderTail(redirected).Count == 0,
                "A redirected grandparent cannot import unrelated game or engine logs");
            File.WriteAllText(Path.Combine(source, "history.json"), """[{"Event":"error"},{"Event":"launcher-opened"}]""");
            var history = Path.Combine(redirected, "history.json");
            check(SessionLog.Read(history).Count == 0 && SupportHistory.Read(history).Count == 0,
                "Linked history ancestors are refused before decoding");
            var original = File.ReadAllText(history);
            SupportHistory.Record("verified", "1", "full", path: history);
            SessionLog.Record(new(DateTimeOffset.UnixEpoch, "launcher-opened", new(null, null, null, null, null, null, null)), history);
            check(File.ReadAllText(history) == original, "History writes cannot replace files through a junction");
            var pid = Directory.CreateDirectory(Path.Combine(source, "42")).FullName;
            File.WriteAllText(Path.Combine(pid, "status"), "Name: game\nVmRSS: 32 kB\n");
            var fd = Directory.CreateDirectory(Path.Combine(pid, "fdinfo")).FullName;
            File.WriteAllText(Path.Combine(fd, "4"), "drm-client-id: 1\ndrm-resident-vram: 1 KiB\n");
            check(ProcessMemorySampler.ParseLinuxProcProcess(42, source)?.DrmResidentVramBytes == 1024 &&
                ProcessMemorySampler.ParseLinuxProcProcess(42, redirected) == null,
                "A linked ancestor cannot supply otherwise valid process samples");
            check(ProcessMemorySampler.ReadLinuxDrmFdInfo(Path.Combine(redirected, "42", "fdinfo")).ResidentVramBytes == null,
                "Direct fdinfo reads also reject linked ancestors");
        }
        finally { Directory.Delete(link); }
    }

    static void LogFaults(string root, Action<bool, string> check)
    {
        var run = Guid.NewGuid().ToString("N");
        root = Path.Combine(root, "encoding");
        var folder = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", run)).FullName;
        var engine = Directory.CreateDirectory(Path.Combine(folder, "engine-logs")).FullName;
        var guard = Directory.CreateDirectory(Path.Combine(root, "userdata", "environment", "Local", "Clonedivers")).FullName;
        var resultPath = Path.Combine(folder, "result.json");
        var result = JsonSerializer.Serialize(new { runId = run, gamePid = 75, exitCode = 0,
            startedUtc = "2026-01-01T00:00:00Z", completedUtc = "2026-01-01T00:01:00Z" });
        const string row = "error DXGI_ERROR_DEV\u001b[31mICE_REMOVED\u001b[0m \U0001f680 tok\u009b32men=SampleVal /home/PrivateUser/log 76561198012345678";
        foreach (var enc in new Encoding[] { new UnicodeEncoding(false, false), new UnicodeEncoding(true, false),
                     Encoding.Unicode, Encoding.BigEndianUnicode, new UTF8Encoding(true), new UTF8Encoding(false) })
        {
            var tag = $"{enc.WebName}, BOM {enc.Preamble.Length}";
            File.WriteAllText(resultPath, result, enc);
            using var doc = CrashTriage.ReadSessionResult(resultPath);
            void Write(string path, string line)
            {
                // Neither a NUL pad nor a localized header identifies byte order.
                var text = new string('\0', 512) + new string('界', 24000) + new string('a', 32000) + "\r\n" + line;
                File.WriteAllBytes(path, [.. enc.GetPreamble(), .. enc.GetBytes(text), 0]);
            }
            Write(Path.Combine(folder, "modloader.log"), row);
            Write(Path.Combine(engine, "console.txt"), row);
            Write(Path.Combine(guard, "clean-exit.log"), "2026-01-01T00:00:30Z pid=75 guard_inter\u001b[1mven\0tion=1");
            var triage = CrashTriage.AnalyzeLastSession(root, null);
            var safe = CrashTriage.ReadBoundedModloaderTail(folder).Single();
            check(triage.Kind == CrashKind.OutOfVram && triage.ExitCode == 0 && safe.Contains("DXGI_ERROR_DEVICE_REMOVED \U0001f680") &&
                CrashTriage.ReadBoundedEngineLogTail(folder).Single().Contains("DXGI_ERROR_DEVICE_REMOVED") &&
                !safe.Contains("SampleVal") && !safe.Contains("PrivateUser") && !safe.Contains("76561198012345678") &&
                ForgeExitEvidence.Read(folder, doc.RootElement).Assisted, "Odd bounded tail with neutral header and terminal escapes " + tag);
            var prefix = enc.GetBytes("error: DX12 E_OUTOFMEMORY \U0001f680");
            File.WriteAllBytes(Path.Combine(folder, "modloader.log"), [.. enc.GetPreamble(), .. prefix[..^1]]);
            check(CrashTriage.ReadBoundedModloaderTail(folder).Single().TrimEnd() == "error: DX12 E_OUTOFMEMORY",
                "A partial final scalar is deferred until the next log read " + tag);
        }
        File.WriteAllText(Path.Combine(guard, "clean-exit.log"), "2026-01-01T00:00:30Z pid=75 guard_intervention=10");
        using (var doc = JsonDocument.Parse(result))
        {
            var receipt = Path.Combine(folder, "clonedivers-process-exit.json");
            var stamp = DateTimeOffset.Parse("2026-01-01T00:00:00Z").UtcTicks;
            var saved = JsonSerializer.Serialize(new { Run = run, Pid = 75, StartedTicks = stamp, CreatedTicks = stamp, FinalCode = 5 });
            File.WriteAllText(receipt, saved, Encoding.UTF8);
            check(ForgeExitEvidence.Read(folder, doc.RootElement) is { Assisted: false, FinalCode: 5 },
                "BOM exit sidecar binds to the process and a malformed guard flag never becomes an intervention");
            File.WriteAllText(receipt, saved.PadRight(16385));
            check(ForgeExitEvidence.Read(folder, doc.RootElement) is { Unconfirmed: true, FinalCode: null },
                "Oversize sidecar cannot assert a final game exit");
        }
        var retryLog = Path.Combine(guard, "clean-exit.log");
        File.SetLastWriteTimeUtc(retryLog, new DateTime(2026, 1, 1, 0, 0, 30, DateTimeKind.Utc));
        var retryError = JsonSerializer.Serialize("IO_Sharing\u001b(BViolation_File, /Local/Clonedivers/clean-exit.log");
        using (var doc = JsonDocument.Parse(result[..^1] + ",\"engineLogError\":" + retryError + "}"))
        {
            _ = ForgeExitEvidence.Read(folder, doc.RootElement);
            check(File.Exists(Path.Combine(folder, "clonedivers-log-retry.json")),
                "Exit evidence normalizes the decoded sharing error before retrying a known log");
        }
        check(!SquadReportClient.ScrubSensitiveText("""{"to\u001bken":"SampleVal"}""").Contains("SampleVal"),
            "An isolated ESC before a key letter cannot defeat control-only classification");
        foreach (string key in new[] { "to\u001bken", "se\u001bcret", "tok\u001b\0[31men", "tok\u001b7\u001b[31men",
            "tok\u001b8\u001b(Ben", "to\u001bk\u001b[0men", "tok\u001bM\u001b[31men", "tok\u001b=\u001b[31men" })
        {
            var plain = key + "=SampleVal";
            var json = JsonSerializer.Serialize(new Dictionary<string, string> { [key] = "SampleVal" });
            foreach (var value in new[] { plain, json })
                check(!CrashTriage.SanitizeLogLine(value).Contains("SampleVal") &&
                    !SquadReportClient.ScrubSensitiveText(value).Contains("SampleVal") &&
                    !SquadReportClient.ScrubDiagnosticText(value, 512).Contains("SampleVal"),
                    "Bare ESC or padded CSI cannot conceal a credential in " + JsonSerializer.Serialize(value));
        }
        check(SquadReportClient.CleanControls("to\u001bken a\u001b7b") == "token a7b", "Bare ESC preserves identifier bytes");
        check(SquadReportClient.CleanControls("\u001b]52;c;SampleVal\nok") == "\nok",
            "Truncated OSC consumes its payload only through the end of the line");
        foreach (var sep in "=:;,'\"&?/\\ \t")
            check(SquadReportClient.CleanControls("key\u001b" + sep + "value") == "key" + sep + "value",
                $"Bare ESC preserves delimiter U+{(int)sep:X4}");
        foreach (var assignment in new[] { "access-token = SampleVal", "--access-token = SampleVal",
            "--access-token : SampleVal", "--access-token \t = SampleVal", "access-token SampleVal" })
            check(SquadReportClient.CleanControls(assignment) == assignment, "Control cleanup preserves assignment separators " + assignment);
        foreach (string argument in new[] { "--pass\u001b[31mword SampleVal", "--pass\u001b(Bword SampleVal", "--to\u001bken SampleVal",
            "access-token = SampleVal", "--access-token = SampleVal", "--access-token : SampleVal", "--access-token \t = SampleVal",
            "start -token SampleVal", "start /password SampleVal", "--tok\u001b7\u001b[31men SampleVal",
            "tok\u001b[31men\u001b=SampleVal", "to\u001bken\u001b=SampleVal", "args:--secret SampleVal",
            "cmd=--secret SampleVal", "[--secret SampleVal]", "env:--password SampleVal" })
        {
            var json = JsonSerializer.Serialize(new { message = argument });
            foreach (var value in new[] { argument, json, JsonSerializer.Serialize(argument), JsonSerializer.Serialize(json) })
            {
                var safe = SquadReportClient.ScrubSensitiveText(value);
                check(safe.Contains("[redacted-credential]") && !safe.Contains("SampleVal") &&
                    !CrashTriage.SanitizeLogLine(value).Contains("SampleVal") && !TelemetryStore.SafeText(value).Contains("SampleVal"),
                    "Clean decoded command flags before masking " + JsonSerializer.Serialize(value));
            }
        }
        foreach (var secret in new[] { "--password \"SampleVal extra\"", "--access-token SampleVal", "tok\u001b[31men=SampleVal",
                     "\u001b]52;c;SampleVal\a", "to\u009b0mken=SampleVal" })
        {
            var text = "error " + secret;
            var output = CrashTriage.SanitizeLogLine(text) + TelemetryStore.SafeText(text) +
                Diagnostics.FormatHardware(new(text, 1, null, text, [], []));
            check(!output.Contains("SampleVal") && output.Contains("error"), "Diagnostic exports strip terminal and argument secrets " + secret.Length);
        }
        check(Diagnostics.ErrorCategory("Easy Anti-\u001b[1mCheat") == "Easy Anti-Cheat reported",
            "Color sequences do not split anti-cheat categories");
        foreach (var escape in new[] { "\u001b[31m", "\u001b(B", "\u001b)0", "\u001b*B", "\u001b+A", "\u001b#8",
            "\u001b%G", "\u001b7", "\u001b8", "\u001bM", "\u001bc", "\u001bPdata\u001b\\", "\u001b^data\u001b\\",
            "\u001b_data\u001b\\", "\u001bXdata\u001b\\", "\u0090data\u009c", "\u009fdata\u009c" })
        {
            var key = "tok" + escape + "en";
            var json = JsonSerializer.Serialize(new Dictionary<string, string> { [key] = "SampleVal" });
            var plain = key + "=SampleVal";
            check(SquadReportClient.CleanControls(key) == "token" && !CrashTriage.SanitizeLogLine(plain).Contains("SampleVal") &&
                !SquadReportClient.ScrubSensitiveText(plain).Contains("SampleVal"), "Terminal decoration cannot split a plain secret key " + json);
            foreach (var output in new[] { SquadReportClient.ScrubSensitiveText(json), SquadReportClient.ScrubDiagnosticText(json, 512) })
            {
                using var parsed = JsonDocument.Parse(output);
                check(parsed.RootElement.GetProperty("token").GetString() == "[redacted-credential]",
                    "Decoded terminal decoration cannot split a JSON secret key " + json);
            }
        }
        File.Delete(Path.Combine(folder, "modloader.log"));
        File.Delete(Path.Combine(engine, "console.txt"));
        File.WriteAllText(resultPath, """{"exitCode":0}""");
        var log = Path.Combine(folder, "modloader.log");
        var console = Path.Combine(engine, "console.txt");
        foreach (string label in new[] { "GPU crash: ", "GPU crash detected: ", "DRED: page fault detected=", "GPU crash occurred: " })
        foreach (string value in new[] { "0", "false", "no", "none", "null", "n/a", "off", "disabled" })
        {
            File.WriteAllText(console, label + value);
            check(CrashTriage.AnalyzeLastSession(root, null) is { Kind: CrashKind.Clean, ShouldUploadCrash: false },
                "A standalone negative GPU status suppresses upload " + label + value);
        }
        foreach (string config in new[] { "DX12: GPU crash dumps enabled", "DX12: crash dump disabled",
            "GPU crash reporting initialized", "D3D12: GPU crash telemetry configured", "DXGI crash dump dir: logs",
            "DX12: crash dump path = logs", "DX12: crash report enabled", "DRED: page fault reporting enabled",
            "DRED breadcrumbs enabled", "DRED page fault detection active", "D3D12 page fault telemetry ready",
            "DX12: Device Removed Extended Data (DRED) enabled", "DRED: device removed reporting active",
            "DRED: page fault auto breadcrumbs ready",
            "DRED: no page fault detected", "DRED: page fault count: 0", "DRED: 0 page faults",
            "GPU: No crash detected", "DX12: no GPU crash dump found", "GPU: no crash report found",
            "DRED: zero page faults", "GPU: without a crash", "DX12: GPU crash detected: 0",
            "DRED: page fault total=0", "GPU crash dumps: 0", "DRED: page faults: none",
            "GPU crash events = 0", "GPU crash found: 0", "DRED: page fault count=00",
            "GPU: crash not detected", "DRED: page fault not detected", "GPU crash: none", "GPU crash not found",
            "DRED: page faults: false", "GPU crash = no", "GPU crash: null", "DRED: page fault: n/a",
            "GPU: crash never observed", "DRED: page fault not present", "GPU: crash was not recorded",
            "GPU: crash never occurred", "DRED: page fault not reported", "GPU crash not seen",
            "GPU: 0 crashes", "GPU 0 crash not detected", "DRED: no GPU 0 page fault detected",
            "GPU crash: not detected", "DRED: page fault: not detected", "GPU crash - not found",
            "DRED: page fault = not found", "GPU crash, never seen", "GPU crash: no", "GPU crash - none",
            "DRED: page fault: none", "GPU crash: no; telemetry active",
            "GPU crash detected: false | status=ok", "DRED: page fault detected=false, telemetry active",
            "GPU crash occurred: no)", "GPU crash: null]", "GPU crash: off}",
            "GPU crash: no.", "DRED: page fault count: 0.", "GPU crash detected: false!",
            "DRED: page fault = false", "GPU crash, n/a", "GPU crash false", "GPU crash count: not reported",
            "GPU: no out of memory errors", "GPU: out of memory errors: 0", "GPU: no out of video memory errors",
            "DX12: device removed: false", "DX12: device removed detected=false", "DXGI: device hung: no",
            "DX12: no device removed errors", "GPU: no DXGI_ERROR_DEVICE_HUNG", "GPU: no 0x8007000E",
            "DX12: device not removed", "DX12: device was not removed", "GPU: device never hung",
            "GPU: No crash or page fault detected", "DRED: no page fault or GPU crash detected",
            "GPU: neither crash nor page fault detected", "GPU: no crash or hang or page fault detected",
            "GPU: no crash, hang, or page fault detected", "GPU: no crash, hang and page fault found",
            "GPU: crash or page fault not detected", "GPU: crash, hang, or page fault never observed",
            "DRED: crash and page fault: none", "GPU: crash, hang, page fault count: 0",
            "GPU: crash, hang, or page fault detected=false", "GPU: neither crash, hang, nor page fault",
            "GPU: no crash, hang, or page fault detected, no dump available",
            "GPU: no crash, page fault count: 0", "GPU: no crash, page fault not detected",
            "GPU: no crash, DXGI_ERROR_DEVICE_HUNG: false", "DRED: no crash, hang, page fault",
            "GPU: DXGI_ERROR_DEVICE_HUNG: false, page fault count: 0",
            "GPU: crash or DRED page fault not detected", "GPU: crash, hang, or GPU page fault count: 0",
            "GPU: crash, page fault count: 0", "GPU: device removed: false, crash not detected",
            "GPU: device removed or page fault not detected", "DRED: crash or device hung not detected",
            "GPU: OOM: false, crash dump: none", "GPU: no OOM, crash dump: none",
            "GPU: OOM or page fault not detected", "GPU: OOM count: 0",
            "GPU: no crash and DRED page fault detected=false", "GPU: no crash and page fault found: 0",
            "GPU: no crash, hang, or page fault observed: no",
            "GPU crash report available", "DX12: GPU crash reporting supported", "DX12: using default adapter" })
        {
            File.WriteAllText(console, config);
            check(CrashTriage.AnalyzeLastSession(root, null) is { Kind: CrashKind.Clean, ShouldUploadCrash: false },
                "Engine crash collection settings alone are not failures " + config);
        }
        File.Delete(console);
        File.WriteAllText(log, "GPU crash: 0");
        check(CrashTriage.AnalyzeLastSession(root, null) is { Kind: CrashKind.Clean, ShouldUploadCrash: false },
            "A zero GPU crash count in the modloader is not a native crash marker");
        const string hung = "DXGI_ERROR_DEVICE_HUNG";
        foreach (char control in new[] { '\a', '\u0001', '\u0002', '\u0010', '\0' })
        foreach (int at in new[] { 1, 4, 9, 12, hung.Length - 1 })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(hung.Insert(at, control.ToString())));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(new[] { hung }) &&
                CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                $"UTF-8 device error survives control U+{(int)control:X4} at {at}");
        }
        foreach (int pad in new[] { 510, 511, 512, 513 })
        {
            File.WriteAllBytes(log, [.. new byte[pad], .. Encoding.UTF8.GetBytes("DXGI_ERROR_DEVICE_HUNG")]);
            check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                $"UTF-8 crash signature survives {pad} leading NULs");
        }
        foreach (string benign in new[] { "DX12: using default adapter", "DXGI: zoom", "D3D12: crashpad enabled",
            "DX12: prefailed", "DX12: unchanged", "DXGI_ERROR_DEVICE_HUNGARY", "DX12: unremoved", "0x887a00050",
            "DX12: 0x8007000EF", "0x887a0020A", "E_OUTOFMEMORY without graphics context" })
        {
            File.WriteAllText(log, benign);
            check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.Clean, "GPU substring stays benign " + benign);
        }
        foreach (string header in new[] { "上报错误上报", "ordinary lowercase message\0", "a\0b\0c\0d\0e\0f\0" })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(header + "\nDXGI_ERROR_DEVICE_HUNG"));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(new[] { header.Replace("\0", ""), "DXGI_ERROR_DEVICE_HUNG" }),
                "UTF-8 line boundaries survive localized text and NULs " + header.Length);
        }
        foreach (string failure in new[] { "out of video memory", "PageFaultVA", "WARNING: GPU crash detected" })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes("INFO\n" + failure + "\n\0"));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(new[] { "INFO", failure }) &&
                CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                "Trailing NUL after UTF-8 newline keeps graphics evidence " + failure);
        }
        foreach (string first in new[] { "OK\0\n", "OK\n\0", "OK\0\r\n", "OK\0\nOK\0\nOK\0\nOK\0\n" })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(first + "GPU crash detected"));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).LastOrDefault() == "GPU crash detected" &&
                CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                "NUL next to a UTF-8 line break preserves crash evidence " + JsonSerializer.Serialize(first));
        }
        foreach (int split in new[] { 1, 2 })
        {
            string header = "OK\0\n" + new string('x', 508 - split) + "界";
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(header + "\nGPU crash detected"));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).LastOrDefault() == "GPU crash detected",
                $"UTF-8 head probe ending {split} bytes into a scalar preserves crash evidence");
        }
        foreach (string prefix in new[] { "A\0B\0C\0D\0", "\0A\0B\0C\0D", "A\0B\0C\0D\0E\0F\0G\0H\0I\0J\0",
                     "\n\0A\0B\0C\0D\0", "\0\n\0A\0B\0C\0D" })
        foreach (int pad in new[] { 0, 513, 70000 })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(new string('\0', pad) + prefix + "\nGPU crash detected"));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).LastOrDefault() == "GPU crash detected" &&
                CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                $"UTF-8 crash line after interleaved NULs {JsonSerializer.Serialize(prefix)} at padding {pad}");
        }
        foreach (string prefix in new[] { "A\0B\0C\0D\0E\0", "\0A\0B\0C\0D\0E", "A\0B\0C\0D\0E\0F\0G\0H\0" })
        foreach (string line in new[] { "\nGPU OOM", "\r\nGPU OOM\r\n", "\rGPU\tOOM", "\nGPU OOM\nOK",
                     "\nGPU:OOM", "\nGPU\t\tOOM", "\nGPU OOM\0" })
        foreach (int pad in new[] { 0, 70001 })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes(new string('\0', pad) + prefix + line));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).Contains(line.Trim('\r', '\n', '\0').Split('\n')[0]) &&
                  CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                $"Short UTF-8 line {JsonSerializer.Serialize(line)} survives {JsonSerializer.Serialize(prefix)} at {pad}");
        }
        foreach (var encoding in new Encoding[] { new UnicodeEncoding(false, false), new UnicodeEncoding(true, false) })
        {
            foreach (string header in new[] { "上海张三", "上海张三上海张三", "上海张三\r", "上海张三\n上海市", "上海张三丰" })
            foreach (int pad in new[] { 0, 40000 })
            {
                string prefix = pad == 0 ? "" : new string('界', pad) + "\n";
                string sample = header + "\nGPU crash detected";
                File.WriteAllBytes(log, encoding.GetBytes(prefix + sample));
                check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(
                          sample.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries)) &&
                      CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                    $"BOM-less {encoding.WebName} keeps CJK header {JsonSerializer.Serialize(header)} and GPU evidence at {pad}");
            }
            foreach (string sample in new[] { "上海市\n上海市\nOK", "上海市\n東京都\n", "上海市", "上海市OK",
                         "上海\n上海\nOK", "上海市\n上海市\n", "東京都", "café", "Done", "上海张三\nOK",
                         "上海市\r\n上海市\r\nOK", "上海市\nGPU crash detected", "東京都\n上海市",
                         "ABCDE\nGPU OOM", "上海张三\nGPU OOM", "ABCDE\n上海市\nOK",
                         "上海张三丰\nOK", "上海张三丰\r\nOK", "上海张三丰\nX", "上海张三丰\n",
                         "上海张三丰\n上海市", "上海张三丰\n上海张三丰\nOK", "ABCDE\n上海张三丰\nOK",
                         "上海市\n上海张三丰", "ABCDE\n上海张三丰" })
            {
                File.WriteAllBytes(log, encoding.GetBytes(sample));
                check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(
                    sample.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries)),
                    $"Short BOM-less {encoding.WebName} preserves CJK text {JsonSerializer.Serialize(sample)}");
            }
            string cjk = new string('界', 18) + "上" + new string('故', 18) + "上";
            const string failure = "DXGI_ERROR_DEVICE_HUNG";
            foreach (int pad in new[] { 0, 40000 })
            {
                string prefix = pad == 0 ? "" : new string('界', pad) + "\n";
                File.WriteAllBytes(log, [.. encoding.GetBytes(prefix + cjk + "\n" + failure), 0]);
                check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(new[] { cjk, failure }) &&
                    CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                    $"CJK-dominated {encoding.WebName} retains only real line breaks at padding {pad}");
            }
            string localized = "显卡初始化成功，应用程序已启动。";
            File.WriteAllBytes(log, encoding.GetBytes(cjk + "\n" + localized));
            check(CrashTriage.ReadBoundedModloaderEvidence(folder).SequenceEqual(new[] { cjk, localized }),
                "CJK-only log recognizes its aligned newline " + encoding.WebName);
            var text = new string('\u00e9', 40) + "\nDX\u001b[31mGI_ERROR_DEVICE_HUNG";
            File.WriteAllBytes(log, encoding.GetBytes(text));
            check(CrashTriage.ReadBoundedModloaderTail(folder).First() == text[..40] &&
                CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                "BOM-less Latin-1 UTF-16 retains text and GPU diagnosis " + encoding.WebName);
        }
        foreach (string evidence in new[] { "DXGI_ERROR_DEVICE_HUNG", "DXGI_ERROR_DEVICE_REMOVED", "0x887A0005", "OOM",
                     "device removed", "out of video memory", "PageFaultVA", "E_OUTOFMEMORY", "GPU crash detected" })
        foreach (string absent in new[] { "page fault count: 0", "crash not detected", "hang or page fault: none",
                     "crash dump: none", "crash report=false" })
        {
            string line = $"GPU: {evidence}, {absent}";
            File.WriteAllText(log, line);
            check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                "Independent GPU evidence survives a trailing negative status " + line);
        }
        foreach (string join in new[] { " and ", ", and ", " or ", ", " })
        foreach (string status in new[] { "detected=true", "found : yes", "observed=1", "reported: true", "count: 2" })
        {
            string line = $"GPU: no crash{join}DRED page fault {status}";
            File.WriteAllText(log, line);
            check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
                "Explicit affirmative GPU status survives a preceding negative " + line);
        }
        foreach (string fault in new[] { "GPU: no out of memory errors; DXGI_ERROR_DEVICE_HUNG", "GPU: out of memory",
            "GPU crash detected, page fault not detected", "GPU crash detected, no dump",
            "GPU: no crash, page fault count: 1", "GPU: no crash, DXGI_ERROR_DEVICE_HUNG",
            "GPU: no crash, GPU DXGI_ERROR_DEVICE_HUNG", "GPU: no crash, device removed",
            "DRED: no crash, PageFaultVA", "GPU: no crash, out of video memory",
            "GPU: no crash, page fault detected", "GPU: no crash, page fault total=2",
            "GPU: no crash, hang, or page fault count: 3", "GPU: no crash, DXGI_ERROR_DEVICE_RESET",
            "GPU: no crash, 0x887A0005", "DRED: no page fault, GPU crash dump written to logs",
            "GPU: no crash, hang, or page fault detected, DXGI_ERROR_DEVICE_REMOVED",
            "GPU: no crash, hang, or page fault detected; DXGI_ERROR_DEVICE_HUNG",
            "DRED: crash or page fault not detected; GPU crash dump written",
            "GPU: crash, hang, or page fault detected", "GPU: crash and page fault count: 1",
            "GPU: no crash or page fault detected; GPU crash detected", "DX12: device not removed; DXGI_ERROR_DEVICE_HUNG",
            "GPU: no crash detected, page fault detected", "DX12: device removed", "GPU: crash or page fault detected",
            "DX12: device removed: false; GPU crash detected", "DX12: device removed: true",
            "DX12: page fault", "D3D12 OOM", "DXGI: device removed", "DX12: fa\u001b(Bult",
            "DX\u001b\0[31mGI_ERROR_DEVICE_HUNG", "D3D12CreateDevice failed: E_OUTOFMEMORY",
            "ID3D12Device::CreateCommittedResource failed with 0x8007000E",
            "E_OUTOFMEMORY calling ID3D12Device::CreateHeap", "IDXGISwapChain::Present failed",
            "DXGI_E_OUTOFMEMORY", "ID3D12Device HRESULT_0x8007000E", "0x887A0007", "0x887A0020",
            "GPU crash detected", "DX12: GPU crash detected", "DRED: page fault", "DXGI_ERROR_DEVICE_REMOVED",
            "DX12: GPU crash dump written to logs", "GPU crash dump saved", "GPU crash dump created",
            "GPU crash dump captured", "GPU crash dump generated", "DRED page fault reporting enabled; PageFaultVA: 0x1234",
            "DXGI_ERROR_DEVICE_RESET", "out of video memory", "GPU: 0x8007000E",
            "DX12: device removed", "DX12: Device Removed Extended Data enabled; DXGI_ERROR_DEVICE_REMOVED",
            "DRED: page fault count: 1", "DRED: page fault detected", "DRED: 2 page faults",
            "GPU 0 crash detected", "Adapter 0 page fault detected", "Device 0 hung", "GPU #0 crash detected",
            "DRED: no page fault detected; DXGI_ERROR_DEVICE_HUNG", "GPU crash not detected; GPU 0 crash detected",
            "DRED: page fault: false; DX12: GPU crash dump written to logs",
            "GPU crash: not detected; DXGI_ERROR_DEVICE_HUNG", "DRED: page fault - not found; GPU 0 crash detected",
            "GPU crash detected, no dump available", "DRED: page fault detected, no breadcrumbs available",
            "GPU crash: null pointer dereference", "GPU crash: no free VRAM descriptors",
            "GPU crash detected: false alarm ruled out", "GPU crash: disabled driver caused a reset",
            "GPU crash: 0 free bytes", "DRED: page fault detected=false; DXGI_ERROR_DEVICE_HUNG",
            "GPU crash: 0.5 GB free", "DRED: page fault at 0.25s", "GPU crash detected: 0.25s after startup",
            "GPU crash occurred; no dump", "GPU crash detected: no dump available",
            "GPU crash found, not recorded", "DRED: page fault observed, none saved",
            "GPU crash triggered, no telemetry", "GPU crash dump captured, no report",
            "GPU crash dump written, no file available", "GPU crash dump saved, no trace",
            "DRED: page fault count: 0; DXGI_ERROR_DEVICE_HUNG", "GPU: no crash detected; GPU crash detected",
            "DRED: no page fault detected\nDX12: GPU crash dump written to logs",
            "DX12: GPU crash dumps enabled; DXGI_ERROR_DEVICE_HUNG", "DX12: GPU crash reporting initialized; GPU crash detected" })
        {
            File.WriteAllText(log, fault);
            check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram, "Standalone GPU failure " + fault);
        }
        File.WriteAllText(log, "0x8007000E");
        check(CrashTriage.AnalyzeLastSession(root, null) is { Kind: CrashKind.UnexpectedCrash, SuggestStepDown: false },
            "An unattributed memory HRESULT contradicts a zero exit without assigning GPU blame");
        File.WriteAllBytes(Path.Combine(folder, "modloader.log"),
            [.. new byte[384], .. Encoding.BigEndianUnicode.GetBytes("DX12 E_OUTOFMEMORY")]);
        check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram,
            "NUL-padded short UTF-16BE logs preserve DX12 memory failures");
        File.Delete(Path.Combine(folder, "modloader.log"));
        File.WriteAllText(resultPath, JsonSerializer.Serialize(new { exitCode = 0, error = "out of vi\0deo mem\u001b[0mory" }));
        check(CrashTriage.AnalyzeLastSession(root, null).Kind == CrashKind.OutOfVram, "Decoded JSON error text receives log normalization");
        foreach (var broken in new[] { "{", "[]", "{\"exitCode\":NaN}", "{\"exitCode\":1e999}", "{\"exitCode\":\"\\ud800\"}" })
        {
            File.WriteAllText(resultPath, broken);
            check(CrashTriage.AnalyzeLastSession(root, null).ExitCode == null, "Malformed session result cannot invent a successful exit " + broken);
        }
    }

    static void MetadataFaults(string root, Action<bool, string> check)
    {
        var path = Path.Combine(root, "history.json");
        File.WriteAllText(path, """[{"Event":"launcher-opened","Seconds":1e999}]""", Encoding.UTF8);
        check(SessionLog.Read(path).Single().Seconds == null, "Nonfinite session duration omitted from BOM history");
        foreach (var encoding in new[] { Encoding.Unicode, new UnicodeEncoding(true, false) })
        {
            File.WriteAllText(path, """[{"Event":"launcher-opened"},{"Event":"verified"}]""", encoding);
            check(SessionLog.Read(path).Single().Event == "launcher-opened" && SupportHistory.Read(path).Single().Event == "verified",
                "Shared bounded history decoding retains valid records in " + encoding.WebName);
        }
        File.WriteAllText(path, """[{"Event":"error","ErrorCategory":"token=SampleVal"}]""", Encoding.UTF8);
        check(!Diagnostics.FormatHistory(SupportHistory.Read(path)).Contains("SampleVal"), "BOM history retains only safe error categories");
        File.WriteAllText(path, File.ReadAllText(path).PadRight(128 * 1024 + 1));
        check(SupportHistory.Read(path).Count == 0, "Oversize but parseable operation history rejected");
        var queue = Path.Combine(root, "queue");
        var chunk = new TelemetryStore.Chunk(1, new('a', 32), new('b', 32), new('c', 32), "Fixture",
            [new("resource", DateTimeOffset.UnixEpoch, new() { ["cpu"] = double.NaN, ["gpu"] = float.PositiveInfinity })]);
        var file = TelemetryStore.Save(chunk, queue);
        var json = File.ReadAllText(file);
        check(json.Contains("\"cpu\":null") && json.Contains("\"gpu\":null"), "Invalid live samples do not discard the telemetry batch");
        var other = new TelemetrySettings { Enabled = true, Endpoint = "https://collector.invalid/",
            DeviceId = new string('d', 32), Token = new string('e', 64) };
        foreach (var malformed in new[] { json.Replace("\"cpu\":null", "\"cpu\":1e999"), json.PadRight(TelemetryStore.MaxChunkBytes + 1) })
        {
            File.WriteAllText(file, malformed);
            check(TelemetryStore.Upload(other, default, queue).GetAwaiter().GetResult() == 0 &&
                !File.Exists(file) && File.Exists(Path.ChangeExtension(file, "invalid")), "Invalid local telemetry quarantined before network use " + malformed.Length);
        }
    }

    static void PipelineFuzz(Action<bool, string> check)
    {
        var rng = new Random(23002);
        var strict = new System.Text.UTF8Encoding(false, true);
        var timer = System.Diagnostics.Stopwatch.StartNew();
        string[] samples = [@"C:\Users\SampleUser\logs", "/home/SampleUser/logs", @"\\host\Users\SampleUser\log",
            "token=SampleVal", "tok\0en=SampleVal", "tok\u0001en=SampleVal", "Bearer SampleVal", "76561198012345678", "12345678901234567"];
        for (int i = 0; i < 128; i++)
        {
            string payload = samples[i % samples.Length] + " \n```\r\n" + new string('x', rng.Next(0, 384)) + "\U0001F680";
            var triage = new CrashTriageResult(CrashKind.UnexpectedCrash, 1, payload, null, false, null, true,
                ["error: " + payload, "error: " + payload, "error: " + payload, "error: " + new string('x', 132) + "\U0001F680"]);
            var report = DiscordReportFormatter.Format(new DiscordReportInput(payload, payload, payload, payload,
                "clonedivers", "mixed-droids", true, true, "auto", payload, new(payload, i % 2 == 0 ? double.MaxValue : 12, i % 2 == 0 ? double.MaxValue : 32, "high", ""), payload, triage));
            var lines = report.Split('\n');
            var hardware = Diagnostics.FormatHardware(new(payload, 4, null, payload, [payload], [new(payload, 0, false)]));
            var crash = SquadReportClient.SanitizeCrashReport(new(payload, payload, 1, payload, payload,
                payload, payload, payload, payload, LogTail: "error: " + payload));
            var all = report + hardware + JsonSerializer.Serialize(crash);
            check(report.Length < 1900 && lines.Length == 14 && lines[8] == "```text" && lines[^1] == "```" &&
                report.Split("```").Length == 3 && strict.GetByteCount(report) > 0 &&
                !all.Contains("Sample") && !all.Contains("76561198012345678") && !all.Contains("12345678901234567"),
                $"Discord fields, fences, Unicode and hardware privacy {i}");
        }
        check(timer.ElapsedMilliseconds < 1500, $"Wave 23 pipeline fuzz 128 cases in {timer.Elapsed.TotalMilliseconds:F2} ms");
    }
}

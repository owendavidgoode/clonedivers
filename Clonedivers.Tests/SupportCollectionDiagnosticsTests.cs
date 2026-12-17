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
            PipelineFuzz(check);
        }
        finally { area.Delete(recursive: true); }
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

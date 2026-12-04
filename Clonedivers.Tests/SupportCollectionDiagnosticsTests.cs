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
        }
        finally { area.Delete(recursive: true); }
    }
}

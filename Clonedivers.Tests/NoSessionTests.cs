using System.Net;
using Clonedivers;

namespace Clonedivers.Tests;

static class NoSessionTests
{
    internal static async Task Run(Action<bool, string> check)
    {
        var missing = CrashTriage.AnalyzeLastSession(null, null);
        check(missing.Kind == CrashKind.NoSession && missing.ExitCode is null && missing.SessionId is null,
            "No history has explicit NoSession classification and unknown exit");
        // Reproduce the prior consumer ambiguity with the exact old result shape.
        var legacyMissing = missing with { Kind = CrashKind.Clean };
        var legacyText = DiscordReportFormatter.Format(new DiscordReportInput(
            "2.3.0", "Windows", "25480438", null, "empire", "mixed-droids", false, false,
            "high", "lighter", null, null, legacyMissing));
        check(legacyText.Contains("clean session", StringComparison.OrdinalIgnoreCase),
            "Counterexample reproduced: old Clean/null no-history result implies clean session in consumers");
        foreach (var triage in new CrashTriageResult?[] { null, missing })
        {
            var text = DiscordReportFormatter.Format(new DiscordReportInput(
                "2.3.0", "Windows", "25480438", null, "empire", "mixed-droids", false, false,
                "high", "lighter", null, null, triage));
            check(text.Contains("No session record is available yet.", StringComparison.Ordinal) &&
                  !text.Contains("clean", StringComparison.OrdinalIgnoreCase) &&
                  !text.Contains("exit 0", StringComparison.OrdinalIgnoreCase),
                $"Support report does not invent success for {(triage is null ? "null" : "NoSession")} history");
        }

        var handler = new CapturingHandler();
        using var http = new HttpClient(handler);
        var client = new SquadReportClient(http, "https://fixture.invalid");
        var session = new SquadSessionReport("fixture", "2.3.0", 0);
        await client.ReportSessionCompletedAsync(session, legacyMissing);
        check(handler.Paths.SequenceEqual(new[] { "/session" }),
            "Counterexample reproduced: old Clean/null no-history result reaches completion dispatch");
        handler.Paths.Clear();
        check(!SquadReportClient.ShouldReportSessionCompletion(missing),
            "Shared Windows/Linux completion-dispatch gate rejects absent history before report creation");
        await client.ReportSessionCompletedAsync(session, missing);
        check(handler.Paths.Count == 0, "NoSession completion dispatch sends neither session nor crash HTTP request");
        await client.ReportSessionCompletedAsync(session, missing with { ShouldUploadCrash = true });
        check(handler.Paths.Count == 0, "NoSession remains suppressed even with an inconsistent upload flag");

        var clean = missing with { Kind = CrashKind.Clean, ExitCode = 0, SessionId = "recorded-clean", Summary = "Last session exited cleanly." };
        await client.ReportSessionCompletedAsync(session, clean);
        check(handler.Paths.SequenceEqual(new[] { "/session" }), "Recorded clean exit still dispatches one completion report");
        var crash = clean with { Kind = CrashKind.UnexpectedCrash, ExitCode = -1073741819, ShouldUploadCrash = true };
        await client.ReportSessionCompletedAsync(session with { ExitCode = -1073741819 }, crash);
        check(handler.Paths.SequenceEqual(new[] { "/session", "/session", "/crash" }),
            "Recorded unexpected crash retains session and crash dispatch");
        handler.Paths.Clear();
        await client.ReportSessionCompletedAsync(session, crash, () => false);
        check(handler.Paths.Count == 0, "opting out before queued work starts sends no session or crash request");
        await client.ReportSessionCompletedAsync(session, crash, () => handler.Paths.Count == 0);
        check(handler.Paths.SequenceEqual(new[] { "/session" }), "opting out during a session upload suppresses the subsequent crash request");
        handler.Paths.Clear();
        var absentCrash = SquadReportClient.BuildCrashReportFromSession(session, missing);
        check(!await client.SendCrashAsync(absentCrash) && handler.Paths.Count == 0,
            "Direct crash upload rejects NoSession without an optional triage guard");
        handler.Paths.Clear();
        check(!await client.SendCrashAsync(absentCrash with { CrashClass = "nosession" }) && handler.Paths.Count == 0,
            "Direct crash upload rejects case-insensitive NoSession classification");
    }

    sealed class CapturingHandler : HttpMessageHandler
    {
        internal List<string> Paths { get; } = [];
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            Paths.Add(request.RequestUri!.AbsolutePath);
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent("{}") });
        }
    }
}

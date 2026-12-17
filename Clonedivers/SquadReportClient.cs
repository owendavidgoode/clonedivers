using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace Clonedivers;

public sealed record SquadSessionReport(
    [property: JsonPropertyName("player")] string Player,
    [property: JsonPropertyName("launcherVersion")] string LauncherVersion,
    [property: JsonPropertyName("exitCode")] int ExitCode,
    [property: JsonPropertyName("hostLabel")] string? HostLabel = null,
    [property: JsonPropertyName("matchHash")] string? MatchHash = null,
    [property: JsonPropertyName("mode")] string? Mode = null,
    [property: JsonPropertyName("perfTier")] string? PerfTier = null,
    [property: JsonPropertyName("gpu")] string? Gpu = null,
    [property: JsonPropertyName("ramGb")] double? RamGb = null,
    [property: JsonPropertyName("durationSec")] double? DurationSec = null,
    [property: JsonPropertyName("avgFps")] double? AvgFps = null,
    [property: JsonPropertyName("low1Fps")] double? Low1Fps = null,
    [property: JsonPropertyName("statusSummary")] string? StatusSummary = null);

public sealed record SquadCrashReport(
    [property: JsonPropertyName("player")] string Player,
    [property: JsonPropertyName("launcherVersion")] string LauncherVersion,
    [property: JsonPropertyName("exitCode")] int ExitCode,
    [property: JsonPropertyName("crashClass")] string CrashClass,
    [property: JsonPropertyName("summary")] string Summary,
    [property: JsonPropertyName("matchHash")] string? MatchHash = null,
    [property: JsonPropertyName("mode")] string? Mode = null,
    [property: JsonPropertyName("perfTier")] string? PerfTier = null,
    [property: JsonPropertyName("gpu")] string? Gpu = null,
    [property: JsonPropertyName("ramGb")] double? RamGb = null,
    [property: JsonPropertyName("logTail")] string? LogTail = null);

/// <summary>
/// Fire-and-forget async squad session &amp; crash uploader to https://clonedivers-telemetry.goodecraft.com/{session,crash}.
/// Aligned with the Milestone 1 Worker contract (#36): 32 KiB max JSON, 5-second timeout, never throws,
/// never uploads HarmlessQuit crashes, and strips all Steam tokens, credentials, user paths, and capture references.
/// </summary>
public sealed class SquadReportClient
{
    public const string DefaultBaseUrl = "https://clonedivers-telemetry.goodecraft.com";
    public const int MaxPayloadBytes = 32 * 1024;
    public static readonly TimeSpan DefaultTimeout = TimeSpan.FromSeconds(5);

    static readonly HttpClient SharedHttp = new(new HttpClientHandler { AllowAutoRedirect = false })
    {
        Timeout = Timeout.InfiniteTimeSpan
    };

    static readonly JsonSerializerOptions JsonOptions = new()
    {
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull
    };

    readonly HttpClient http;
    readonly string baseUrl;
    readonly TimeSpan timeout;

    public SquadReportClient(HttpClient? http = null, string? baseUrl = null, TimeSpan? timeout = null)
    {
        this.http = http ?? SharedHttp;
        this.baseUrl = NormalizeBaseUrl(baseUrl ?? DefaultBaseUrl);
        this.timeout = timeout ?? DefaultTimeout;
    }

    public static bool ShouldUploadCrash(CrashTriageResult? triage) =>
        triage != null &&
        triage.ShouldUploadCrash &&
        triage.Kind is not (CrashKind.Clean or CrashKind.NoSession or CrashKind.AssistedStop or CrashKind.UnconfirmedExit or CrashKind.HarmlessQuit or CrashKind.ModMismatch or CrashKind.MissingLinuxNetwork);

    public static bool ShouldReportSessionCompletion(CrashTriageResult? triage) =>
        triage?.Kind != CrashKind.NoSession && triage?.ResultLocked != true;

    /// <summary>Fire-and-forget post-session upload: sends /session, and sends /crash ONLY on real unexpected crashes (never HarmlessQuit).</summary>
    public void ReportSessionCompletedFireAndForget(
        SquadSessionReport session,
        CrashTriageResult? triage = null)
    {
        if (!ShouldReportSessionCompletion(triage)) return;
        _ = Task.Run(() => ReportSessionCompletedAsync(session, triage));
    }

    internal async Task ReportSessionCompletedAsync(SquadSessionReport session, CrashTriageResult? triage)
    {
        if (!ShouldReportSessionCompletion(triage)) return;
        try
        {
            await SendSessionAsync(session).ConfigureAwait(false);
            if (ShouldUploadCrash(triage))
            {
                var crash = BuildCrashReportFromSession(session, triage!);
                await SendCrashAsync(crash, triage).ConfigureAwait(false);
            }
        }
        catch
        {
            // Fire-and-forget: never propagate telemetry errors.
        }
    }

    public async Task<bool> SendSessionAsync(SquadSessionReport report, CancellationToken ct = default)
    {
        if (report == null) return false;
        var sanitized = SanitizeSessionReport(report);
        return await PostJsonSafeAsync("/session", sanitized, ct).ConfigureAwait(false);
    }

    public async Task<bool> SendCrashAsync(SquadCrashReport report, CrashTriageResult? triageGuard = null, CancellationToken ct = default)
    {
        if (report == null) return false;
        if (triageGuard != null && !ShouldUploadCrash(triageGuard))
            return false;
        if (string.Equals(report.CrashClass, nameof(CrashKind.HarmlessQuit), StringComparison.OrdinalIgnoreCase) ||
            string.Equals(report.CrashClass, nameof(CrashKind.Clean), StringComparison.OrdinalIgnoreCase) ||
            string.Equals(report.CrashClass, nameof(CrashKind.AssistedStop), StringComparison.OrdinalIgnoreCase) ||
            string.Equals(report.CrashClass, nameof(CrashKind.UnconfirmedExit), StringComparison.OrdinalIgnoreCase) ||
            string.Equals(report.CrashClass, nameof(CrashKind.NoSession), StringComparison.OrdinalIgnoreCase))
            return false;

        var sanitized = SanitizeCrashReport(report);
        return await PostJsonSafeAsync("/crash", sanitized, ct).ConfigureAwait(false);
    }

    public static SquadCrashReport BuildCrashReportFromSession(SquadSessionReport session, CrashTriageResult triage) =>
        new(
            Player: session.Player,
            LauncherVersion: session.LauncherVersion,
            ExitCode: triage.ExitCode ?? (session.ExitCode == 0 ? 1 : session.ExitCode),
            CrashClass: triage.Kind.ToString(),
            Summary: triage.Summary,
            MatchHash: session.MatchHash,
            Mode: session.Mode,
            PerfTier: session.PerfTier,
            Gpu: session.Gpu,
            RamGb: session.RamGb,
            LogTail: triage.RelevantLogLines.Count == 0 ? null : string.Join("\n", triage.RelevantLogLines.TakeLast(8)));

    async Task<bool> PostJsonSafeAsync<T>(string relativePath, T payload, CancellationToken ct)
    {
        if (string.IsNullOrEmpty(baseUrl)) return false;
        try
        {
            using var budget = CancellationTokenSource.CreateLinkedTokenSource(ct);
            budget.CancelAfter(timeout);

            var json = JsonSerializer.Serialize(payload, JsonOptions);
            if (Encoding.UTF8.GetByteCount(json) > MaxPayloadBytes)
                return false;

            using var request = new HttpRequestMessage(HttpMethod.Post, baseUrl + relativePath);
            request.Headers.UserAgent.Add(new ProductInfoHeaderValue("Clonedivers", SanitizeToken(AppInfo.Version, 32)));
            request.Content = new StringContent(json, Encoding.UTF8, "application/json");

            using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, budget.Token).ConfigureAwait(false);
            return response.IsSuccessStatusCode;
        }
        catch
        {
            return false;
        }
    }

    public static SquadSessionReport SanitizeSessionReport(SquadSessionReport r) =>
        r with
        {
            Player = NormalizePlayer(r.Player),
            LauncherVersion = SanitizeToken(r.LauncherVersion, 32),
            HostLabel = string.IsNullOrWhiteSpace(r.HostLabel) ? null : ScrubSensitiveText(r.HostLabel, 40),
            MatchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? null : SanitizeToken(r.MatchHash, 24),
            Mode = string.IsNullOrWhiteSpace(r.Mode) ? null : SanitizeToken(r.Mode, 24),
            PerfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? null : SanitizeToken(r.PerfTier, 24),
            Gpu = string.IsNullOrWhiteSpace(r.Gpu) ? null : ScrubSensitiveText(r.Gpu, 120),
            RamGb = CleanFinite(r.RamGb),
            DurationSec = CleanFinite(r.DurationSec),
            AvgFps = CleanFinite(r.AvgFps),
            Low1Fps = CleanFinite(r.Low1Fps),
            StatusSummary = string.IsNullOrWhiteSpace(r.StatusSummary) ? null : ScrubSensitiveText(r.StatusSummary, 240)
        };

    public static SquadCrashReport SanitizeCrashReport(SquadCrashReport r) =>
        r with
        {
            Player = NormalizePlayer(r.Player),
            LauncherVersion = SanitizeToken(r.LauncherVersion, 32),
            CrashClass = SanitizeToken(r.CrashClass, 32),
            Summary = ScrubSensitiveText(string.IsNullOrWhiteSpace(r.Summary) ? "Unexpected game exit." : r.Summary, 240),
            MatchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? null : SanitizeToken(r.MatchHash, 24),
            Mode = string.IsNullOrWhiteSpace(r.Mode) ? null : SanitizeToken(r.Mode, 24),
            PerfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? null : SanitizeToken(r.PerfTier, 24),
            Gpu = string.IsNullOrWhiteSpace(r.Gpu) ? null : ScrubSensitiveText(r.Gpu, 120),
            RamGb = CleanFinite(r.RamGb),
            LogTail = SanitizeMultilineLogTail(r.LogTail)
        };

    static string NormalizePlayer(string? player)
    {
        var scrubbed = ScrubSensitiveText(player, 40).Trim();
        return string.IsNullOrWhiteSpace(scrubbed) ? "Anonymous" : scrubbed;
    }

    static string? SanitizeMultilineLogTail(string? logTail)
    {
        if (string.IsNullOrWhiteSpace(logTail)) return null;
        var cleanedLines = logTail
            .Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .TakeLast(8)
            .Select(l => ScrubSensitiveText(l, 220))
            .Where(l => l.Length > 0)
            .ToList();
        if (cleanedLines.Count == 0) return null;
        var joined = string.Join("\n", cleanedLines);
        return joined.Length <= 2000 ? joined : joined[..2000];
    }

    const string SecretKeys = "steamLoginSecure|sessionid|token|ticket|password|secret|api[_-]?key|authorization";
    static readonly Regex ExactSecretKeyRegex = new($"^(?:{SecretKeys})$", RegexOptions.IgnoreCase | RegexOptions.Compiled);
    const string DelimitedArg = """(?<=[\s=])(?<aq>(?i:\\u0022)|\\"|")(?:(?!\k<aq>)(?:\\.|.))*(?:\k<aq>|$)""";
    const string EscapedJsonPropPattern = $"""(?i)(?<kq>(?i:\\u0022)|\\"|")(?<k>{SecretKeys})\k<kq>\s*:\s*(?<vq>(?i:\\u0022)|\\"|")(?:(?!\k<vq>)(?:\\.|.))*(?<ve>\k<vq>|$)""";
    const string UnquotedAuthHeaderPattern = $"""(?i)\bauthorization\s*[:=]\s*(?:{DelimitedArg}|(?:Bearer|Basic|Digest|Negotiate|Token)\b(?:{DelimitedArg}|[^\r\n;"\\]|\\(?!(?i:u0022)|"))*)""";
    const string UnquotedCredentialPattern = $"""(?i)\b(?:{SecretKeys})\s*[:=]\s*(?:{DelimitedArg}|(?:Bearer|Basic|Digest|Negotiate|Token)\s+(?:{DelimitedArg}|[^\s"\\]+)|[^\s"\\]+)""";
    const string DigestSchemePattern = $"""(?i)\bDigest\s+(?=[A-Za-z0-9_-]+\s*=)(?:[A-Za-z0-9_-]+\s*=\s*(?:{DelimitedArg}|[^,\s;"\\]+)(?:\s*,\s*)?)+""";
    const string AuthSchemeTokenPattern = $"""(?i)\b(Bearer|Basic|Negotiate)\s+(?:{DelimitedArg}|[A-Za-z0-9._~+/=-]+)""";

    internal static string ScrubCredentials(string text) => ScrubCredentialsCore(text, 0);

    static string ScrubCredentialsCore(string text, int depth)
    {
        if (string.IsNullOrEmpty(text)) return text;
        if (depth < 4 && TryScrubEmbeddedJson(text, depth, out var structured))
            return structured;
        return ScrubPlainCredentials(text);
    }

    static bool TryScrubEmbeddedJson(string text, int depth, out string result)
    {
        result = text;
        var trimmed = text.Trim();
        if ((trimmed.StartsWith('{') && trimmed.EndsWith('}')) || (trimmed.StartsWith('[') && trimmed.EndsWith(']')))
        {
            try
            {
                var node = JsonNode.Parse(trimmed);
                if (node != null)
                {
                    ScrubJsonNode(node, depth);
                    result = node.ToJsonString();
                    return true;
                }
            }
            catch (JsonException) { }
        }
        return false;
    }

    static void ScrubJsonNode(JsonNode node, int depth)
    {
        if (node is JsonObject obj)
        {
            foreach (var key in obj.Select(kv => kv.Key).ToArray())
            {
                var child = obj[key];
                if (child == null) continue;
                if (ExactSecretKeyRegex.IsMatch(key))
                {
                    if (child is JsonObject or JsonArray) ScrubJsonNode(child, depth + 1);
                    else obj[key] = "[redacted-credential]";
                }
                else if (child is JsonValue jv && jv.TryGetValue<string>(out var s))
                {
                    obj[key] = ScrubCredentialsCore(s, depth + 1);
                }
                else
                {
                    ScrubJsonNode(child, depth + 1);
                }
            }
        }
        else if (node is JsonArray arr)
        {
            for (int i = 0; i < arr.Count; i++)
            {
                var item = arr[i];
                if (item is JsonValue jv && jv.TryGetValue<string>(out var s))
                    arr[i] = ScrubCredentialsCore(s, depth + 1);
                else if (item != null)
                    ScrubJsonNode(item, depth + 1);
            }
        }
    }

    static string ScrubPlainCredentials(string text)
    {
        text = Regex.Replace(text, EscapedJsonPropPattern, m =>
            $"{m.Groups["kq"].Value}{m.Groups["k"].Value}{m.Groups["kq"].Value}:{m.Groups["vq"].Value}[redacted-credential]{m.Groups["ve"].Value}");
        text = Regex.Replace(text, UnquotedAuthHeaderPattern, "[redacted-credential]");
        text = Regex.Replace(text, UnquotedCredentialPattern, "[redacted-credential]");
        text = Regex.Replace(text, DigestSchemePattern, "Digest [redacted]");
        text = Regex.Replace(text, AuthSchemeTokenPattern, "$1 [redacted]");
        return Regex.Replace(text, @"\b[0-9a-fA-F]{40,}\b", "<hex-redacted>");
    }

    /// <summary>Strips Steam IDs, Bearer/auth tokens, hex secrets, Discord @everyone/@here mentions, URL queries, account capture files, and OS user home paths.</summary>
    public static string ScrubSensitiveText(string? value, int maxLength = 240)
    {
        if (string.IsNullOrWhiteSpace(value)) return "";
        var s = Regex.Replace(value, @"[\r\n\t\p{C}]+", " ").Trim();
        s = ScrubCredentials(s);
        s = Regex.Replace(s, @"\b7656119\d{10}\b", "<steam-id>");
        s = Regex.Replace(s, @"(?i)([A-Z]:[\\/]+Users[\\/]+)[^\\/\s""']+", "$1<user>");
        s = Regex.Replace(s, @"(?i)(/(?:home|Users)/)[^/\s""']+", "$1<user>");
        s = Regex.Replace(s, @"https?://[^\s?""\\]+\?[^\s""\\]+", "<url-redacted>");
        s = Regex.Replace(s, @"(?i)@(?:everyone|here)\b", "at-mention");
        s = Regex.Replace(s, @"(?i)(?:real-inventory\.json|progression\.json|seal\.json|account-snapshot)", "[account-redacted]");
        return s.Length <= maxLength ? s : s[..maxLength];
    }

    static string SanitizeToken(string? value, int maxLength)
    {
        if (string.IsNullOrWhiteSpace(value)) return "unknown";
        var clean = Regex.Replace(value.Trim(), @"[^A-Za-z0-9._+-]", "");
        return string.IsNullOrEmpty(clean) ? "unknown" : clean[..Math.Min(clean.Length, maxLength)];
    }

    static double? CleanFinite(double? number) =>
        number is { } n && double.IsFinite(n) && n >= 0d ? Math.Round(n, 2) : null;

    static string NormalizeBaseUrl(string url)
    {
        if (!Uri.TryCreate(url.Trim().TrimEnd('/'), UriKind.Absolute, out var uri) ||
            uri.Scheme != "https" ||
            !string.IsNullOrEmpty(uri.UserInfo) ||
            !string.IsNullOrEmpty(uri.Query) ||
            !string.IsNullOrEmpty(uri.Fragment))
        {
            return "";
        }
        return uri.ToString().TrimEnd('/');
    }
}

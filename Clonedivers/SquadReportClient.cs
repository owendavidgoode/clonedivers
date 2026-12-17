using System.Net.Http.Headers;
using System.Text;
using System.Text.Encodings.Web;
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

    static readonly TimeSpan RegexTimeout = TimeSpan.FromMilliseconds(250);
    static readonly JsonSerializerOptions RelaxedJsonOptions = new()
    {
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping
    };

    const string SecretKeys = "steamLoginSecure|sessionid|token|ticket|password|secret|api[_-]?key|authorization";
    const string DoubleQuoted = @"""(?:\\[\s\S]|[^""\\])*(?:""|$)";
    const string EscapedQuoted = """\\"(?:\\\\\\\\|\\\\\\"|\\\\\\(?![\\"])|\\\\(?![\\"])|\\(?![\\"])|[^"\\])*(?:\\"|$)""";
    const string UnicodeQuoted = """(?i:\\u0022(?:\\(?!u0022)|[^\\])*(?:\\u0022|$))""";
    const string QuotedAtom = $"(?:{DoubleQuoted}|{EscapedQuoted}|{UnicodeQuoted})";

    static readonly Regex ControlCharsRegex = new(@"[\r\n\t\p{C}]+", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex JsonSecretKeyRegex = new(
        $"(?:{SecretKeys})$",
        RegexOptions.IgnoreCase | RegexOptions.Compiled | RegexOptions.RightToLeft,
        RegexTimeout);
    static readonly Regex ExactSteamIdRegex = new(@"^7656119\d{10}$", RegexOptions.Compiled, RegexTimeout);

    static readonly Regex EscapedJsonPropRegex = new(
        $"""(?i)(?<kq>\\u0022|\\"|")(?<k>[A-Za-z0-9_.-]*(?:{SecretKeys}))\k<kq>\s*:\s*(?:(?<vq1>")(?:\\[\s\S]|[^"\\])*(?<ve1>"|$)|(?<vq2>\\")(?:\\\\\\\\|\\\\\\"|\\\\\\(?![\\"])|\\\\(?![\\"])|\\(?![\\"])|[^"\\])*(?<ve2>\\"|$)|(?<vq3>\\u0022)(?:\\(?!u0022)|[^\\])*(?<ve3>\\u0022|$)|(?<prim>true|false|null|-?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)\b)""",
        RegexOptions.Compiled,
        RegexTimeout);

    static readonly Regex UnquotedAuthHeaderRegex = new(
        $"""(?i)\b[A-Za-z0-9_.-]*authorization\s*[:=]\s*(?:{QuotedAtom}|(?:Bearer|Basic|Digest|Negotiate|Token)\b(?:[\s=](?="|\\"|(?i:\\u0022)){QuotedAtom}|(?![\s=](?="|\\"|(?i:\\u0022)))[^\r\n;"\\]|\\(?!(?i:u0022)|"))*)""",
        RegexOptions.Compiled,
        RegexTimeout);

    static readonly Regex UnquotedCredentialRegex = new(
        $$"""(?i)\b[A-Za-z0-9_.-]*(?:{{SecretKeys}})\s*[:=]\s*(?:{{QuotedAtom}}|(?:Bearer|Basic|Digest|Negotiate|Token)\s+(?:{{QuotedAtom}}|[^\s"\\,;}\]]+)|[^\s"\\,;}\]]+)""",
        RegexOptions.Compiled,
        RegexTimeout);

    static readonly string DigestParamPattern = $"""[A-Za-z0-9_-]+\s*=(?:\s+{QuotedAtom}|{QuotedAtom}|[^,\r\n\s;"\\]+)""";
    static readonly Regex DigestSchemeRegex = new(
        $"""(?i)\bDigest\s+(?=[A-Za-z0-9_-]+\s*=){DigestParamPattern}(?:\s*,\s*{DigestParamPattern})*""",
        RegexOptions.Compiled,
        RegexTimeout);

    static readonly Regex AuthSchemeTokenRegex = new(
        $"""(?i)\b(Bearer|Basic|Negotiate)\s+(?:{QuotedAtom}|[A-Za-z0-9._~+/=-]+)""",
        RegexOptions.Compiled,
        RegexTimeout);

    static readonly Regex HexSecretRegex = new(@"\b[0-9a-fA-F]{40,}\b", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex SteamIdRegex = new(@"\b7656119\d{10}\b", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex WindowsUserPathRegex = new(@"(?i)([A-Z]:[\\/]+Users[\\/]+)[^\\/\s""']+", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex PosixUserPathRegex = new(@"(?i)(/(?:home|Users)/)[^/\s""']+", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex UrlQueryRegex = new("""https?://[^\s?"'\\]+\?(?:(?!(?:\\"|(?i:\\u0022)|["'\s]))[^\r\n])*""", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex DiscordMentionRegex = new(@"(?i)@(?:everyone|here)\b", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex AccountFileRegex = new(@"(?i)(?:real-inventory\.json|progression\.json|seal\.json|account-snapshot)", RegexOptions.Compiled, RegexTimeout);

    internal static string ScrubCredentials(string text) =>
        ScrubStructuredOrPlain(text, fullSensitive: false, depth: 0, out _);

    static string ScrubStructuredOrPlain(string text, bool fullSensitive, int depth, out bool wasTopLevelJson)
    {
        wasTopLevelJson = false;
        if (string.IsNullOrEmpty(text)) return text;
        if (depth < 4 && TryScrubJsonSpans(text, fullSensitive, depth, out wasTopLevelJson, out var structured))
            return structured;
        return ScrubPlainSegment(text, fullSensitive);
    }

    static bool TryScrubJsonSpans(string text, bool fullSensitive, int depth, out bool wasTopLevelJson, out string result)
    {
        wasTopLevelJson = false;
        result = text;
        var trimmed = text.Trim();
        if ((trimmed.StartsWith('{') && trimmed.EndsWith('}')) || (trimmed.StartsWith('[') && trimmed.EndsWith(']')))
        {
            if (TryParseAndScrubJson(trimmed, fullSensitive, depth, out var fullJson))
            {
                wasTopLevelJson = true;
                result = fullJson;
                return true;
            }
        }

        StringBuilder? sb = null;
        int lastEnd = 0;
        int attempts = 0;
        for (int i = 0; i < text.Length && attempts < 8; i++)
        {
            char open = text[i];
            if (open is not ('{' or '[')) continue;
            int closeIdx = FindBalancedJsonEnd(text, i);
            if (closeIdx < 0) continue;
            attempts++;
            var candidate = text.Substring(i, closeIdx - i + 1);
            if (TryParseAndScrubJson(candidate, fullSensitive, depth, out var scrubbedJson))
            {
                sb ??= new StringBuilder(text.Length);
                if (i > lastEnd)
                    sb.Append(ScrubPlainSegment(text.Substring(lastEnd, i - lastEnd), fullSensitive));
                sb.Append(scrubbedJson);
                lastEnd = closeIdx + 1;
                i = closeIdx;
            }
        }

        if (sb == null) return false;
        if (lastEnd < text.Length)
            sb.Append(ScrubPlainSegment(text[lastEnd..], fullSensitive));
        result = sb.ToString();
        return true;
    }

    static int FindBalancedJsonEnd(string text, int start)
    {
        Span<char> stack = stackalloc char[16];
        int sp = 0;
        stack[sp++] = text[start] == '{' ? '}' : ']';
        bool inString = false;
        for (int j = start + 1; j < text.Length; j++)
        {
            char c = text[j];
            if (inString)
            {
                if (c == '\\') j++;
                else if (c == '"') inString = false;
                continue;
            }
            if (c == '"') inString = true;
            else if (c is '{' or '[')
            {
                if (sp >= stack.Length) return -1;
                stack[sp++] = c == '{' ? '}' : ']';
            }
            else if (c is '}' or ']')
            {
                if (sp == 0 || stack[--sp] != c) return -1;
                if (sp == 0) return j;
            }
        }
        return -1;
    }

    static bool TryParseAndScrubJson(string json, bool fullSensitive, int depth, out string scrubbed)
    {
        scrubbed = json;
        try
        {
            var node = JsonNode.Parse(json);
            if (node == null) return false;
            ScrubJsonNode(node, fullSensitive, depth);
            scrubbed = node.ToJsonString(RelaxedJsonOptions);
            return true;
        }
        catch (JsonException)
        {
            return false;
        }
    }

    static void ScrubJsonNode(JsonNode node, bool fullSensitive, int depth)
    {
        if (node is JsonObject obj)
        {
            foreach (var key in obj.Select(kv => kv.Key).ToArray())
            {
                var child = obj[key];
                if (child == null) continue;
                if (JsonSecretKeyRegex.IsMatch(key))
                {
                    obj[key] = "[redacted-credential]";
                }
                else if (child is JsonValue jv)
                {
                    if (jv.TryGetValue<string>(out var s))
                        obj[key] = ScrubStructuredOrPlain(s, fullSensitive, depth + 1, out _);
                    else if (fullSensitive && ExactSteamIdRegex.IsMatch(jv.ToJsonString()))
                        obj[key] = "<steam-id>";
                }
                else
                {
                    ScrubJsonNode(child, fullSensitive, depth + 1);
                }
            }
        }
        else if (node is JsonArray arr)
        {
            for (int i = 0; i < arr.Count; i++)
            {
                var item = arr[i];
                if (item is JsonValue jv)
                {
                    if (jv.TryGetValue<string>(out var s))
                        arr[i] = ScrubStructuredOrPlain(s, fullSensitive, depth + 1, out _);
                    else if (fullSensitive && ExactSteamIdRegex.IsMatch(jv.ToJsonString()))
                        arr[i] = "<steam-id>";
                }
                else if (item != null)
                {
                    ScrubJsonNode(item, fullSensitive, depth + 1);
                }
            }
        }
    }

    static string ScrubPlainSegment(string text, bool fullSensitive)
    {
        var s = ScrubPlainCredentials(text);
        return fullSensitive ? ApplyNonCredentialScrubs(s) : s;
    }

    static string ScrubPlainCredentials(string text)
    {
        text = EscapedJsonPropRegex.Replace(text, static m =>
        {
            var kq = m.Groups["kq"].Value;
            var k = m.Groups["k"].Value;
            if (m.Groups["prim"].Success)
                return $"{kq}{k}{kq}:{kq}[redacted-credential]{kq}";
            var vq = m.Groups["vq1"].Success ? m.Groups["vq1"].Value : m.Groups["vq2"].Success ? m.Groups["vq2"].Value : m.Groups["vq3"].Value;
            var ve = m.Groups["vq1"].Success ? m.Groups["ve1"].Value : m.Groups["vq2"].Success ? m.Groups["ve2"].Value : m.Groups["ve3"].Value;
            return $"{kq}{k}{kq}:{vq}[redacted-credential]{ve}";
        });
        text = UnquotedAuthHeaderRegex.Replace(text, "[redacted-credential]");
        text = UnquotedCredentialRegex.Replace(text, "[redacted-credential]");
        text = DigestSchemeRegex.Replace(text, "Digest [redacted]");
        text = AuthSchemeTokenRegex.Replace(text, "$1 [redacted]");
        return HexSecretRegex.Replace(text, "<hex-redacted>");
    }

    static string ApplyNonCredentialScrubs(string s)
    {
        s = SteamIdRegex.Replace(s, "<steam-id>");
        s = WindowsUserPathRegex.Replace(s, "$1<user>");
        s = PosixUserPathRegex.Replace(s, "$1<user>");
        s = UrlQueryRegex.Replace(s, "<url-redacted>");
        s = DiscordMentionRegex.Replace(s, "at-mention");
        return AccountFileRegex.Replace(s, "[account-redacted]");
    }

    /// <summary>Strips Steam IDs, Bearer/auth tokens, hex secrets, Discord @everyone/@here mentions, URL queries, account capture files, and OS user home paths.</summary>
    public static string ScrubSensitiveText(string? value, int maxLength = 240)
    {
        if (string.IsNullOrWhiteSpace(value) || maxLength <= 0) return "";
        var normalized = ControlCharsRegex.Replace(value, " ").Trim();
        var s = ScrubStructuredOrPlain(normalized, fullSensitive: true, depth: 0, out bool wasTopLevelJson);
        if (s.Length <= maxLength) return s;
        if (wasTopLevelJson)
        {
            if (s.StartsWith('[')) return maxLength >= 2 ? "[]" : s[..maxLength];
            return maxLength >= 18 ? "{\"truncated\":true}" : (maxLength >= 2 ? "{}" : s[..maxLength]);
        }
        return s[..maxLength];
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

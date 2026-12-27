using System.Globalization;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;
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
    [property: JsonPropertyName("statusSummary")] string? StatusSummary = null,
    [property: JsonPropertyName("directorMode")] string? DirectorMode = null,
    [property: JsonPropertyName("missionsStarted")] int? MissionsStarted = null,
    [property: JsonPropertyName("missionsCompleted")] int? MissionsCompleted = null,
    [property: JsonPropertyName("squadSize")] int? SquadSize = null,
    [property: JsonPropertyName("flightRecorderTag")] string? FlightRecorderTag = null);

public sealed record SquadSessionOperationMetrics(
    int? MissionsStarted,
    int? MissionsCompleted,
    int? SquadSize,
    double? ObservedSeconds,
    string? FlightRecorderTag,
    double? AvgFps = null,
    double? Low1Fps = null);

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
    [property: JsonPropertyName("logTail")] string? LogTail = null)
{
    [JsonIgnore]
    internal string? PreselectedLogTail { get; init; }
}

public sealed record SquadLauncherEventReport(
    [property: JsonPropertyName("player")] string Player,
    [property: JsonPropertyName("launcherVersion")] string LauncherVersion,
    [property: JsonPropertyName("platform")] string Platform,
    [property: JsonPropertyName("operation")] string Operation,
    [property: JsonPropertyName("outcome")] string Outcome,
    [property: JsonPropertyName("errorClass")] string? ErrorClass = null,
    [property: JsonPropertyName("summary")] string? Summary = null,
    [property: JsonPropertyName("mode")] string? Mode = null,
    [property: JsonPropertyName("perfTier")] string? PerfTier = null,
    [property: JsonPropertyName("matchHash")] string? MatchHash = null,
    [property: JsonPropertyName("gpu")] string? Gpu = null,
    [property: JsonPropertyName("ramGb")] double? RamGb = null,
    [property: JsonPropertyName("durationSec")] double? DurationSec = null);

public sealed record SquadPresenceReport(
    [property: JsonPropertyName("player")] string Player,
    [property: JsonPropertyName("launcherVersion")] string LauncherVersion,
    [property: JsonPropertyName("platform")] string Platform,
    [property: JsonPropertyName("mode")] string? Mode = null,
    [property: JsonPropertyName("perfTier")] string? PerfTier = null,
    [property: JsonPropertyName("matchHash")] string? MatchHash = null,
    [property: JsonPropertyName("optionalMask")] string? OptionalMask = null,
    [property: JsonPropertyName("directorMode")] string? DirectorMode = null,
    [property: JsonPropertyName("status")] string Status = "lobby",
    [property: JsonPropertyName("presenceId")] string? PresenceId = null,
    [property: JsonPropertyName("theaterPreset")] string? TheaterPreset = null,
    [property: JsonPropertyName("enemyMask")] string? EnemyMask = null);

public sealed record SquadLobbyMember(
    [property: JsonPropertyName("player")] string Player,
    [property: JsonPropertyName("mode")] string Mode,
    [property: JsonPropertyName("match_hash")] string MatchHash,
    [property: JsonPropertyName("optional_mask")] string OptionalMask,
    [property: JsonPropertyName("director_mode")] string DirectorMode,
    [property: JsonPropertyName("launcher_version")] string LauncherVersion,
    [property: JsonPropertyName("status")] string Status,
    [property: JsonPropertyName("updated_utc")] string UpdatedUtc,
    [property: JsonPropertyName("presence_id")] string PresenceId = "",
    [property: JsonPropertyName("theater_preset")] string TheaterPreset = "",
    [property: JsonPropertyName("enemy_mask")] string EnemyMask = "");

internal sealed class LauncherUiExceptionGuard
{
    const int MaxPerSession = 5;
    readonly object gate = new();
    int count;
    string? lastSignature;

    public bool TryPrepare(Exception? exception, bool sharingEnabled, out string errorClass, out string summary)
    {
        errorClass = "";
        summary = "";
        if (!sharingEnabled || exception == null) return false;
        errorClass = SquadReportClient.ClassifyLauncherError(exception);
        var raw = string.IsNullOrWhiteSpace(exception.Message) ? exception.GetType().Name : exception.Message;
        summary = SquadReportClient.ScrubUploadText(raw, 240);
        var sig = errorClass + "|" + summary;
        lock (gate)
        {
            if (count >= MaxPerSession || string.Equals(sig, lastSignature, StringComparison.Ordinal))
                return false;
            lastSignature = sig;
            count++;
            return true;
        }
    }
}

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
    const string OmittedQueryMarker = "[query omitted]";

    static readonly HttpClient SharedHttp = new(new HttpClientHandler { AllowAutoRedirect = false })
    {
        Timeout = Timeout.InfiniteTimeSpan
    };

    static readonly JsonSerializerOptions JsonOptions = new()
    {
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull
    };

    internal static bool SuppressDefaultUploadsForTests { get; set; }

    readonly HttpClient http;
    readonly bool usesDefaultHttp;
    readonly string baseUrl;
    readonly TimeSpan timeout;

    public SquadReportClient(HttpClient? http = null, string? baseUrl = null, TimeSpan? timeout = null)
    {
        this.usesDefaultHttp = http == null;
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
        CrashTriageResult? triage = null,
        Func<bool>? sharingEnabled = null)
    {
        if (!ShouldReportSessionCompletion(triage)) return;
        _ = Task.Run(() => ReportSessionCompletedAsync(session, triage, sharingEnabled));
    }

    internal async Task ReportSessionCompletedAsync(SquadSessionReport session, CrashTriageResult? triage, Func<bool>? sharingEnabled = null)
    {
        if (!ShouldReportSessionCompletion(triage)) return;
        try
        {
            if (sharingEnabled?.Invoke() == false) return;
            await SendSessionAsync(session, sharingEnabled: sharingEnabled).ConfigureAwait(false);
            if (ShouldUploadCrash(triage) && sharingEnabled?.Invoke() != false)
            {
                var crash = BuildCrashReportFromSession(session, triage!);
                await SendCrashAsync(crash, triage, sharingEnabled: sharingEnabled).ConfigureAwait(false);
            }
        }
        catch
        {
            // Fire-and-forget: never propagate telemetry errors.
        }
    }

    public async Task<bool> SendSessionAsync(SquadSessionReport report, CancellationToken ct = default, Func<bool>? sharingEnabled = null)
    {
        if (report == null) return false;
        var sanitized = SanitizeSessionReport(report);
        return await PostJsonSafeAsync("/session", sanitized, ct, sharingEnabled).ConfigureAwait(false);
    }

    public async Task<bool> SendCrashAsync(SquadCrashReport report, CrashTriageResult? triageGuard = null, CancellationToken ct = default, Func<bool>? sharingEnabled = null)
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
        return await PostJsonSafeAsync("/crash", sanitized, ct, sharingEnabled).ConfigureAwait(false);
    }

    static readonly HashSet<string> ValidLauncherOperations = new(StringComparer.OrdinalIgnoreCase)
    {
        "setup_install", "setup_account", "setup_pack", "pack_apply", "mode_switch",
        "account_sync", "verify_repair", "self_update", "forge_upgrade", "launch",
        "bridge_connect", "cache_clean", "ui_exception"
    };

    static readonly HashSet<string> ValidLauncherOutcomes = new(StringComparer.OrdinalIgnoreCase)
    {
        "ok", "recovered", "failed", "blocked"
    };

    public static bool IsValidLauncherEvent(SquadLauncherEventReport? report) =>
        report != null &&
        (string.Equals(report.Platform?.Trim(), "windows", StringComparison.OrdinalIgnoreCase) ||
         string.Equals(report.Platform?.Trim(), "linux", StringComparison.OrdinalIgnoreCase)) &&
        !string.IsNullOrWhiteSpace(report.Operation) && ValidLauncherOperations.Contains(report.Operation.Trim()) &&
        !string.IsNullOrWhiteSpace(report.Outcome) && ValidLauncherOutcomes.Contains(report.Outcome.Trim());

    static readonly HashSet<string> ValidLauncherErrorClasses = new(StringComparer.OrdinalIgnoreCase)
    {
        "SetupSpace", "DiskSpace", "Network", "Timeout", "AccessDenied", "IntegrityMismatch",
        "SteamNotReady", "ModProblems", "CaptureBlock", "VerifyUnhealthy", "AccountImportIncomplete",
        "UnknownError", "LauncherError", "IOException", "InvalidDataException", "InvalidOperationException",
        "ArgumentException", "NotSupportedException", "JsonException", "DirectoryNotFoundException",
        "FileNotFoundException", "EndOfStreamException", "Win32Exception"
    };

    public void ReportLauncherEventFireAndForget(SquadLauncherEventReport report, Func<bool>? sharingEnabled = null)
    {
        if (!IsValidLauncherEvent(report) || (usesDefaultHttp && SuppressDefaultUploadsForTests)) return;
        if (sharingEnabled?.Invoke() == false) return;
        _ = Task.Run(async () =>
        {
            try
            {
                if (sharingEnabled?.Invoke() == false) return;
                await SendLauncherEventAsync(report, sharingEnabled: sharingEnabled).ConfigureAwait(false);
            }
            catch
            {
                // Fire-and-forget: never propagate telemetry errors.
            }
        });
    }

    public async Task<bool> SendLauncherEventAsync(SquadLauncherEventReport report, CancellationToken ct = default, Func<bool>? sharingEnabled = null)
    {
        if (!IsValidLauncherEvent(report)) return false;
        var sanitized = SanitizeLauncherEventReport(report);
        return await PostJsonSafeAsync("/launcher", sanitized, ct, sharingEnabled).ConfigureAwait(false);
    }

    static readonly Regex SafeMatchHashTokenRegex = new(@"^[a-z0-9]{1,16}-[0-9a-f]{4}$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex SafeOptionalMaskTokenRegex = new(@"^[0-9a-f]{1,8}$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex SafePerfTierTokenRegex = new(@"^[a-zA-Z0-9 _.-]{1,32}$", RegexOptions.CultureInvariant);
    static readonly Regex SafePresenceIdTokenRegex = new(@"^[0-9a-f]{16,32}$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    static readonly Regex SafeFlightRecorderTagRegex = new(@"^trig=[A-Za-z0-9_+.,:=()-]{1,64}$", RegexOptions.CultureInvariant);

    public static string? SanitizeFlightRecorderTag(string? raw)
    {
        if (string.IsNullOrWhiteSpace(raw)) return null;
        var trimmed = raw.Trim();
        const string marker = "flight_recorder:";
        int idx = trimmed.IndexOf(marker, StringComparison.OrdinalIgnoreCase);
        if (idx >= 0) trimmed = trimmed[(idx + marker.Length)..].Trim();
        int space = trimmed.IndexOfAny([' ', '\t', '\r', '\n']);
        if (space > 0) trimmed = trimmed[..space];
        if (!SafeFlightRecorderTagRegex.IsMatch(trimmed)) return null;
        if (SupportIdRegex.IsMatch(trimmed) || HexSecretRegex.IsMatch(trimmed) || UploadIpv4.IsMatch(trimmed))
            return null;
        return trimmed;
    }

    public static SquadSessionOperationMetrics ExtractSessionOperationMetrics(
        string? installRoot,
        CrashTriageResult? triage)
    {
        string? flightTag = null;
        if (triage?.RelevantLogLines is { Count: > 0 } lines)
        {
            foreach (var line in lines)
            {
                if (line != null && line.Contains("flight_recorder:", StringComparison.OrdinalIgnoreCase))
                {
                    flightTag = SanitizeFlightRecorderTag(line);
                    if (flightTag != null) break;
                }
            }
        }

        int? started = null;
        int? completed = null;
        int? squadSize = null;
        double? observedSec = null;
        double? avgFps = null;
        double? low1Fps = null;

        if (!string.IsNullOrWhiteSpace(installRoot) &&
            triage is not (null or { Kind: CrashKind.NoSession }) &&
            triage.SessionId is { Length: > 0 } sessionId &&
            sessionId.IndexOfAny(['/', '\\', ':']) < 0)
        {
            try
            {
                FileSafety.ValidateLeaf(sessionId);
                var root = Path.GetFullPath(installRoot);
                var path = Path.Combine(root, "logs", "sessions", sessionId, "result.json");
                if (File.Exists(path))
                {
                    using var doc = CrashTriage.ReadSessionResult(path, FileShare.ReadWrite | FileShare.Delete);
                    var record = doc.RootElement;
                    bool stampMatches = true;
                    if (triage.CompletedUtc is { } expectedUtc)
                    {
                        stampMatches = record.ValueKind == JsonValueKind.Object &&
                                       record.TryGetProperty("completedUtc", out var stamp) &&
                                       stamp.ValueKind == JsonValueKind.String &&
                                       DateTimeOffset.TryParse(stamp.GetString(), out var recordedUtc) &&
                                       recordedUtc == expectedUtc;
                    }
                    if (stampMatches && record.ValueKind == JsonValueKind.Object)
                    {
                        if (record.TryGetProperty("observedSeconds", out var obsEl) &&
                            obsEl.ValueKind == JsonValueKind.Number &&
                            obsEl.TryGetDouble(out var obsVal) &&
                            double.IsFinite(obsVal) && obsVal >= 0d)
                        {
                            observedSec = Math.Round(obsVal, 2);
                        }
                        foreach (var sqKey in new[] { "squadSize", "maxPlayers", "playerCount" })
                        {
                            if (record.TryGetProperty(sqKey, out var sqEl) &&
                                sqEl.ValueKind == JsonValueKind.Number &&
                                sqEl.TryGetInt32(out var sqVal) &&
                                sqVal is >= 1 and <= 4)
                            {
                                squadSize = sqVal;
                                break;
                            }
                        }
                        foreach (var avgKey in new[] { "avgFps", "avg_fps" })
                        {
                            if (record.TryGetProperty(avgKey, out var avgEl) &&
                                avgEl.ValueKind == JsonValueKind.Number &&
                                avgEl.TryGetDouble(out var avgVal) &&
                                double.IsFinite(avgVal) && avgVal is > 0d and <= 2000d)
                            {
                                avgFps = Math.Round(avgVal, 1);
                                break;
                            }
                        }
                        foreach (var lowKey in new[] { "low1Fps", "low1_fps", "onePercentLowFps" })
                        {
                            if (record.TryGetProperty(lowKey, out var lowEl) &&
                                lowEl.ValueKind == JsonValueKind.Number &&
                                lowEl.TryGetDouble(out var lowVal) &&
                                double.IsFinite(lowVal) && lowVal is >= 0d and <= 2000d)
                            {
                                low1Fps = Math.Round(lowVal, 1);
                                break;
                            }
                        }
                        if (record.TryGetProperty("backendRequests", out var reqsEl) && reqsEl.ValueKind == JsonValueKind.Array)
                        {
                            int sCount = 0, eCount = 0, inspected = 0;
                            foreach (var item in reqsEl.EnumerateArray())
                            {
                                if (++inspected > 4096) break;
                                if (item.ValueKind != JsonValueKind.Object ||
                                    !item.TryGetProperty("path", out var pEl) ||
                                    pEl.ValueKind != JsonValueKind.String)
                                    continue;
                                var reqPath = pEl.GetString() ?? "";
                                if (string.Equals(reqPath, "/Operation/Mission/Start", StringComparison.OrdinalIgnoreCase))
                                    sCount++;
                                else if (string.Equals(reqPath, "/Operation/Mission/end", StringComparison.OrdinalIgnoreCase))
                                    eCount++;
                            }
                            started = Math.Clamp(sCount, 0, 99);
                            completed = Math.Clamp(eCount, 0, 99);
                        }
                    }
                }
            }
            catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException or InvalidOperationException or JsonException or ArgumentException or NotSupportedException)
            {
                // Operation metrics are strictly best-effort and never fail triage.
            }
        }

        return new SquadSessionOperationMetrics(started, completed, squadSize, observedSec, flightTag, avgFps, low1Fps);
    }

    public static bool IsValidPresenceId(string? presenceId) =>
        !string.IsNullOrWhiteSpace(presenceId) && SafePresenceIdTokenRegex.IsMatch(presenceId.Trim());

    public static string GeneratePresenceId() =>
        Convert.ToHexString(System.Security.Cryptography.RandomNumberGenerator.GetBytes(8)).ToLowerInvariant();

    public static string NormalizePresenceMode(string? mode) =>
        (mode ?? "").Trim().ToLowerInvariant() switch
        {
            "clonedivers" or "clones" or "clone" => "clonedivers",
            "commandos" or "commando" or "delta" => "commandos",
            "empire" or "empiredivers" => "empire",
            "regular" or "vanilla" or "helldivers" => "regular",
            _ => ""
        };

    public static string NormalizeDirectorMode(string? directorMode) =>
        (directorMode ?? "").Trim().ToLowerInvariant() switch
        {
            HostMutatorConfig.CampaignArcDirectorMode => HostMutatorConfig.CampaignArcDirectorMode,
            HostMutatorConfig.AdaptiveFrontlineDirectorMode => HostMutatorConfig.AdaptiveFrontlineDirectorMode,
            HostMutatorConfig.BehindEnemyLinesDirectorMode => HostMutatorConfig.BehindEnemyLinesDirectorMode,
            _ => HostMutatorConfig.DefaultDirectorMode
        };

    public static string NormalizePresenceTheaterPreset(string? theaterPreset) =>
        (theaterPreset ?? "").Trim().ToLowerInvariant() switch
        {
            "standard" => "standard",
            "clone-wars" or "galactic-civil-war" => "clone-wars",
            "level12-ultrakill" => "level12-ultrakill",
            _ => ""
        };

    public static string NormalizePresenceEnemyMask(string? enemyMask)
    {
        if (string.IsNullOrWhiteSpace(enemyMask)) return "";
        var trimmed = enemyMask.Trim().ToLowerInvariant();
        if (trimmed.StartsWith("0x", StringComparison.Ordinal)) trimmed = trimmed[2..];
        return trimmed.Length == 1 && SquadFingerprint.TryDecodeEnemyMask(trimmed, out _, out _) ? trimmed : "";
    }

    public static SquadPresenceReport SanitizePresenceReport(SquadPresenceReport r)
    {
        var rawPlayer = string.IsNullOrWhiteSpace(r.Player) ? "" : r.Player;
        var safePlayer = rawPlayer.IndexOfAny(['/', '\\']) >= 0 ? "Anonymous" : NormalizePlayer(rawPlayer);
        safePlayer = Regex.Replace(safePlayer, @"\s+", " ").Trim();
        if (string.IsNullOrWhiteSpace(safePlayer) || safePlayer.Contains('<') || safePlayer.Contains('>'))
            safePlayer = "Anonymous";

        var matchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? "" : r.MatchHash.Trim().ToLowerInvariant();
        if (matchHash.Length > 0 && !SafeMatchHashTokenRegex.IsMatch(matchHash))
            matchHash = "";

        var optMask = string.IsNullOrWhiteSpace(r.OptionalMask) ? "" : r.OptionalMask.Trim().ToLowerInvariant();
        if (optMask.StartsWith("0x", StringComparison.Ordinal)) optMask = optMask[2..];
        if (optMask.Length > 0 && !SafeOptionalMaskTokenRegex.IsMatch(optMask))
            optMask = "";

        var perfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? "" : SanitizeToken(r.PerfTier, 32);
        if (perfTier.Length > 0 && (!SafePerfTierTokenRegex.IsMatch(perfTier) || perfTier.Contains('<')))
            perfTier = "";

        var status = string.Equals(r.Status?.Trim(), "playing", StringComparison.OrdinalIgnoreCase) ? "playing" : "lobby";
        var platform = string.Equals(r.Platform?.Trim(), "linux", StringComparison.OrdinalIgnoreCase) ? "linux" : "windows";
        var presenceId = IsValidPresenceId(r.PresenceId) ? r.PresenceId!.Trim().ToLowerInvariant() : null;
        if (presenceId == null && string.Equals(safePlayer, "Anonymous", StringComparison.OrdinalIgnoreCase))
            presenceId = GeneratePresenceId();

        var theaterPreset = NormalizePresenceTheaterPreset(r.TheaterPreset);
        var enemyMask = NormalizePresenceEnemyMask(r.EnemyMask);

        return new SquadPresenceReport(
            Player: safePlayer,
            LauncherVersion: SanitizeToken(string.IsNullOrWhiteSpace(r.LauncherVersion) ? AppInfo.Version : r.LauncherVersion, 32),
            Platform: platform,
            Mode: NormalizePresenceMode(r.Mode),
            PerfTier: perfTier,
            MatchHash: matchHash,
            OptionalMask: optMask,
            DirectorMode: NormalizeDirectorMode(r.DirectorMode),
            Status: status,
            PresenceId: presenceId,
            TheaterPreset: theaterPreset.Length > 0 ? theaterPreset : null,
            EnemyMask: enemyMask.Length > 0 ? enemyMask : null);
    }

    public void ReportPresenceFireAndForget(SquadPresenceReport report, Func<bool>? sharingEnabled = null)
    {
        if (report == null || (usesDefaultHttp && SuppressDefaultUploadsForTests)) return;
        if (sharingEnabled?.Invoke() == false) return;
        _ = Task.Run(async () =>
        {
            try
            {
                if (sharingEnabled?.Invoke() == false) return;
                await SendPresenceAsync(report, sharingEnabled: sharingEnabled).ConfigureAwait(false);
            }
            catch
            {
                // Fire-and-forget: never propagate telemetry errors.
            }
        });
    }

    public async Task<bool> SendPresenceAsync(SquadPresenceReport report, CancellationToken ct = default, Func<bool>? sharingEnabled = null)
    {
        if (report == null) return false;
        var sanitized = SanitizePresenceReport(report);
        return await PostJsonSafeAsync("/presence", sanitized, ct, sharingEnabled).ConfigureAwait(false);
    }

    public async Task<IReadOnlyList<SquadLobbyMember>> FetchSquadLobbyAsync(CancellationToken ct = default, Func<bool>? sharingEnabled = null)
    {
        if (string.IsNullOrEmpty(baseUrl) || (usesDefaultHttp && SuppressDefaultUploadsForTests)) return [];
        if (sharingEnabled?.Invoke() == false) return [];
        try
        {
            using var budget = CancellationTokenSource.CreateLinkedTokenSource(ct);
            budget.CancelAfter(timeout);

            using var request = new HttpRequestMessage(HttpMethod.Get, baseUrl + "/squad/lobby");
            request.Headers.UserAgent.Add(new ProductInfoHeaderValue("Clonedivers", SanitizeToken(AppInfo.Version, 32)));

            using var response = await http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, budget.Token).ConfigureAwait(false);
            if (!response.IsSuccessStatusCode) return [];

            if (response.Content.Headers.ContentLength is > MaxPayloadBytes)
                return [];

            await using var stream = await response.Content.ReadAsStreamAsync(budget.Token).ConfigureAwait(false);
            using var ms = new MemoryStream();
            var buf = new byte[4096];
            int total = 0;
            while (true)
            {
                int read = await stream.ReadAsync(buf, budget.Token).ConfigureAwait(false);
                if (read <= 0) break;
                total += read;
                if (total > MaxPayloadBytes) return [];
                ms.Write(buf, 0, read);
            }

            if (sharingEnabled?.Invoke() == false) return [];

            using var doc = JsonDocument.Parse(ms.ToArray());
            if (doc.RootElement.ValueKind != JsonValueKind.Object ||
                !doc.RootElement.TryGetProperty("squad", out var squadEl) ||
                squadEl.ValueKind != JsonValueKind.Array)
                return [];

            var members = new List<SquadLobbyMember>();
            foreach (var item in squadEl.EnumerateArray())
            {
                if (item.ValueKind != JsonValueKind.Object) continue;
                static string Prop(JsonElement el, string name) =>
                    el.TryGetProperty(name, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() ?? "" : "";

                var rawPlayer = Prop(item, "player");
                if (string.IsNullOrWhiteSpace(rawPlayer) || rawPlayer.IndexOfAny(['/', '\\']) >= 0) continue;
                var player = Regex.Replace(NormalizePlayer(rawPlayer), @"\s+", " ").Trim();
                if (string.IsNullOrWhiteSpace(player) || player.Contains('<') || player.Contains('>')) continue;

                var matchHash = Prop(item, "match_hash").Trim().ToLowerInvariant();
                if (matchHash.Length > 0 && !SafeMatchHashTokenRegex.IsMatch(matchHash)) matchHash = "";

                var optMask = Prop(item, "optional_mask").Trim().ToLowerInvariant();
                if (optMask.StartsWith("0x", StringComparison.Ordinal)) optMask = optMask[2..];
                if (optMask.Length > 0 && !SafeOptionalMaskTokenRegex.IsMatch(optMask)) optMask = "";

                var status = string.Equals(Prop(item, "status").Trim(), "playing", StringComparison.OrdinalIgnoreCase) ? "playing" : "lobby";
                var ver = SanitizeToken(Prop(item, "launcher_version"), 32);
                var updated = SanitizeToken(Prop(item, "updated_utc"), 40);
                var rawPresenceId = Prop(item, "presence_id").Trim().ToLowerInvariant();
                var presenceId = SafePresenceIdTokenRegex.IsMatch(rawPresenceId) ||
                                 (rawPresenceId.StartsWith("label:", StringComparison.Ordinal) && rawPresenceId.Length <= 48 && rawPresenceId.IndexOfAny(['/', '\\', '<', '>']) < 0)
                    ? rawPresenceId
                    : "";

                var theaterPreset = NormalizePresenceTheaterPreset(Prop(item, "theater_preset"));
                var enemyMask = NormalizePresenceEnemyMask(Prop(item, "enemy_mask"));

                members.Add(new SquadLobbyMember(
                    Player: player,
                    Mode: NormalizePresenceMode(Prop(item, "mode")),
                    MatchHash: matchHash,
                    OptionalMask: optMask,
                    DirectorMode: NormalizeDirectorMode(Prop(item, "director_mode")),
                    LauncherVersion: ver,
                    Status: status,
                    UpdatedUtc: updated,
                    PresenceId: presenceId,
                    TheaterPreset: theaterPreset,
                    EnemyMask: enemyMask));
                if (members.Count >= 32) break;
            }
            return members;
        }
        catch
        {
            return [];
        }
    }

    public static string ClassifyLauncherError(Exception? ex)
    {
        if (ex == null) return "UnknownError";
        var typeName = ex.GetType().Name;
        if (typeName == "SetupSpaceException") return "SetupSpace";
        if (ex is HttpRequestException || typeName.Contains("Socket", StringComparison.Ordinal)) return "Network";
        if (ex is TimeoutException) return "Timeout";
        if (ex is UnauthorizedAccessException || typeName == "SecurityException") return "AccessDenied";
        var msg = ex.Message ?? "";
        if (msg.Contains("SHA-256", StringComparison.OrdinalIgnoreCase) ||
            msg.Contains("hash", StringComparison.OrdinalIgnoreCase) ||
            msg.Contains("integrity", StringComparison.OrdinalIgnoreCase))
            return "IntegrityMismatch";
        if (msg.Contains("disk space", StringComparison.OrdinalIgnoreCase) ||
            msg.Contains("not enough space", StringComparison.OrdinalIgnoreCase) ||
            msg.Contains("free space", StringComparison.OrdinalIgnoreCase))
            return "DiskSpace";
        return ValidLauncherErrorClasses.Contains(typeName) ? typeName : "LauncherError";
    }

    public static SquadCrashReport BuildCrashReportFromSession(SquadSessionReport session, CrashTriageResult triage)
    {
        var preselected = triage.RelevantLogLines as CrashTriage.PreselectedLogLines;
        var lines = preselected?.TailFallback == true ? [] : CrashTriage.SelectDiagnosticLines(
            ScrubMultilineLines(triage.RelevantLogLines), 8, preserveAllNonFrames: preselected != null, allowFallback: false);
        var logTail = lines.Count == 0 ? null : string.Join("\n", lines);
        return new(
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
            LogTail: logTail)
        {
            PreselectedLogTail = logTail
        };
    }

    async Task<bool> PostJsonSafeAsync<T>(string relativePath, T payload, CancellationToken ct, Func<bool>? sharingEnabled = null)
    {
        if (string.IsNullOrEmpty(baseUrl) || (usesDefaultHttp && SuppressDefaultUploadsForTests)) return false;
        try
        {
            using var budget = CancellationTokenSource.CreateLinkedTokenSource(ct);
            budget.CancelAfter(timeout);

            var json = JsonSerializer.Serialize(payload, JsonOptions);
            if (Encoding.UTF8.GetByteCount(json) > MaxPayloadBytes)
                return false;
            if (sharingEnabled?.Invoke() == false)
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
            HostLabel = string.IsNullOrWhiteSpace(r.HostLabel) ? null : ScrubUploadText(r.HostLabel, 40),
            MatchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? null : SanitizeToken(r.MatchHash, 24),
            Mode = string.IsNullOrWhiteSpace(r.Mode) ? null : SanitizeToken(r.Mode, 24),
            PerfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? null : SanitizeToken(r.PerfTier, 24),
            Gpu = string.IsNullOrWhiteSpace(r.Gpu) ? null : ScrubUploadText(r.Gpu, 120),
            RamGb = CleanFinite(r.RamGb),
            DurationSec = CleanFinite(r.DurationSec),
            AvgFps = CleanFinite(r.AvgFps),
            Low1Fps = CleanFinite(r.Low1Fps),
            StatusSummary = string.IsNullOrWhiteSpace(r.StatusSummary) ? null : ScrubUploadText(r.StatusSummary, 240),
            DirectorMode = string.IsNullOrWhiteSpace(r.DirectorMode) ? null : NormalizeDirectorMode(r.DirectorMode),
            MissionsStarted = r.MissionsStarted is { } ms && ms >= 0 ? Math.Min(ms, 99) : null,
            MissionsCompleted = r.MissionsCompleted is { } mc && mc >= 0 ? Math.Min(mc, 99) : null,
            SquadSize = r.SquadSize is >= 1 and <= 4 ? r.SquadSize : null,
            FlightRecorderTag = SanitizeFlightRecorderTag(r.FlightRecorderTag)
        };

    public static SquadCrashReport SanitizeCrashReport(SquadCrashReport r)
    {
        bool preselected = r.LogTail != null && string.Equals(r.LogTail, r.PreselectedLogTail, StringComparison.Ordinal);
        var logTail = SanitizeMultilineLogTail(r.LogTail, preselected);
        return r with
        {
            Player = NormalizePlayer(r.Player),
            LauncherVersion = SanitizeToken(r.LauncherVersion, 32),
            CrashClass = SanitizeToken(r.CrashClass, 32),
            Summary = ScrubUploadText(string.IsNullOrWhiteSpace(r.Summary) ? "Unexpected game exit." : r.Summary, 240),
            MatchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? null : SanitizeToken(r.MatchHash, 24),
            Mode = string.IsNullOrWhiteSpace(r.Mode) ? null : SanitizeToken(r.Mode, 24),
            PerfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? null : SanitizeToken(r.PerfTier, 24),
            Gpu = string.IsNullOrWhiteSpace(r.Gpu) ? null : ScrubUploadText(r.Gpu, 120),
            RamGb = CleanFinite(r.RamGb),
            LogTail = logTail,
            PreselectedLogTail = logTail
        };
    }

    public static SquadLauncherEventReport SanitizeLauncherEventReport(SquadLauncherEventReport r) =>
        r with
        {
            Player = NormalizePlayer(r.Player),
            LauncherVersion = SanitizeToken(r.LauncherVersion, 32),
            Platform = string.Equals(r.Platform?.Trim(), "linux", StringComparison.OrdinalIgnoreCase) ? "linux" : "windows",
            Operation = r.Operation.Trim().ToLowerInvariant(),
            Outcome = r.Outcome.Trim().ToLowerInvariant(),
            ErrorClass = string.IsNullOrWhiteSpace(r.ErrorClass) ? null : (ValidLauncherErrorClasses.Contains(r.ErrorClass.Trim()) ? r.ErrorClass.Trim() : "LauncherError"),
            Summary = string.IsNullOrWhiteSpace(r.Summary) ? null : ScrubUploadText(r.Summary, 240),
            Mode = string.IsNullOrWhiteSpace(r.Mode) ? null : SanitizeToken(r.Mode, 24),
            PerfTier = string.IsNullOrWhiteSpace(r.PerfTier) ? null : SanitizeToken(r.PerfTier, 24),
            MatchHash = string.IsNullOrWhiteSpace(r.MatchHash) ? null : SanitizeToken(r.MatchHash, 24),
            Gpu = string.IsNullOrWhiteSpace(r.Gpu) ? null : ScrubUploadText(r.Gpu, 120),
            RamGb = CleanFinite(r.RamGb),
            DurationSec = CleanFinite(r.DurationSec)
        };

    static string NormalizePlayer(string? player)
    {
        var scrubbed = string.IsNullOrWhiteSpace(player) ? "" : ScrubUploadText(player, 40).Trim();
        return string.IsNullOrWhiteSpace(scrubbed) ? "Anonymous" : scrubbed;
    }

    internal static IReadOnlyList<string> ScrubMultilineLines(IReadOnlyList<string>? lines)
    {
        if (lines == null || lines.Count == 0) return [];
        var normalized = NormalizeControlChars(string.Join("\n", lines));
        if (normalized.Length == 0) return [];
        return ScrubStructuredOrPlain(normalized, default, depth: 0)
            .Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
    }

    static string? SanitizeMultilineLogTail(string? logTail, bool preserveAllNonFrames = false)
    {
        if (string.IsNullOrWhiteSpace(logTail)) return null;
        var normalized = NormalizeControlChars(logTail);
        if (normalized.Length == 0) return null;
        var multilineScrubbed = ScrubStructuredOrPlain(normalized, new(FullSensitive: true), depth: 0);
        var allLines = multilineScrubbed
            .Split('\n', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        var cleanedLines = CrashTriage.SelectDiagnosticLines(allLines, 8, preserveAllNonFrames, allowFallback: false)
            .Select(l => ScrubUploadText(l, 220))
            .Where(l => l.Length > 0)
            .ToList();
        return cleanedLines.Count == 0 ? null : string.Join("\n", cleanedLines);
    }

    static readonly TimeSpan RegexTimeout = TimeSpan.FromMilliseconds(250);

    const string Octet = @"(?:25[0-5]|2[0-4][0-9]|[01]?[0-9]?[0-9])";
    static readonly Regex UploadIpv4 = new($@"(?<![0-9]\.?){Octet}(?:\.{Octet}){{3}}(?![0-9]|\.[0-9])", RegexOptions.None, RegexTimeout);
    static readonly Regex UploadIpv6 = new(@"(?i)(?:\b[0-9a-f]{1,4}:[0-9a-f]{0,4}:|::)[0-9a-f:.]*(?:%[\w.-]+)?", RegexOptions.NonBacktracking);
    static readonly Regex UploadUrl = new(@"(?i)(?:\b[a-z][a-z0-9+.-]+:(?:\\*/){2}|(^|[\s""'(=])//(?:[a-z0-9_.-]+\.[a-z]{2,}\b|(?:[a-z0-9_.-]+|\[[0-9a-f:.]+\])(?::[0-9]{1,5}\b|(?::[0-9]{1,5})?/)))[^\s""']*", RegexOptions.NonBacktracking);
    static readonly Regex UploadUncHost = new(@"(?<![\w:\\/])\\{2,}[^\\/\s""]+", RegexOptions.None, RegexTimeout);
    static readonly Regex UploadProfile = new(@"(?i)([\\/](?:Users|home)[\\/]+|(?:^|[^\w./-])/(?:run/)?media/)[^\\/""'\r\n]+(?:'[a-z0-9_][^\\/""'\r\n]*)*", RegexOptions.NonBacktracking);
    static readonly Regex? UploadMachineName = string.IsNullOrWhiteSpace(Environment.MachineName) ? null :
        new($@"(?<![\w<-]){Regex.Escape(Environment.MachineName)}(?![\w>-])", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant, RegexTimeout);

    // Mask complete identifiers before clipping. Keep this off the shared token path
    // where a four-part launcher version can look just like an IPv4 address.
    internal static string ScrubUploadText(string value, int limit)
    {
        static bool JoinsSymbol(char c) => char.IsLetterOrDigit(c) || c is '_' or ':';

        var text = ScrubDiagnosticText(value, int.MaxValue);
        try
        {
            text = UploadProfile.Replace(text, "$1<user>");
            text = UploadUrl.Replace(text, "$1<url-redacted>");
            text = SupportEmailRegex.Replace(text, "<email>");
            text = UploadIpv6.Replace(text, m =>
            {
                // A scope operator can itself parse as IPv6. Keep labels such as "error:2001:db8::1" eligible.
                int end = m.Index + m.Length;
                if (m.Index > 0 && m.ValueSpan[0] == ':' && JoinsSymbol(text[m.Index - 1]) ||
                    end < text.Length && JoinsSymbol(text[end])) return m.Value;
                return System.Net.IPAddress.TryParse(m.ValueSpan.TrimEnd('.'), out _) ? "<ip>" : m.Value;
            });
            text = UploadIpv4.Replace(text, "<ip>");
            text = UploadUncHost.Replace(text, "<host>");
            if (UploadMachineName != null) text = UploadMachineName.Replace(text, "<host>");
            text = SupportIdRegex.Replace(text, "<steam-id>");
            return text.Length <= limit ? text : ScrubDiagnosticText(text, limit);
        }
        catch (RegexMatchTimeoutException) { return "[redacted]"; }
    }

    static readonly string[] SecretKeySuffixes =
    [
        "steamLoginSecure", "sessionid", "token", "ticket", "password", "passwd", "secret",
        "apikey", "api_key", "api-key", "api.key",
        "privatekey", "private_key", "private-key", "private.key",
        "authorization", "invitation"
    ];

    static readonly Regex ExactSteamIdRegex = new(@"^7656119\d{10}$", RegexOptions.Compiled, RegexTimeout);
    // Control removal can join IDs and emails to adjacent text. Use character-class boundaries.
    internal static readonly Regex SupportIdRegex = new(@"(?<![0-9])[0-9]{17}(?![0-9])", RegexOptions.Compiled, RegexTimeout);
    // Earlier passes can replace part of an address before the email mask runs.
    const string MaskedEmailPart = @"<(?:hex-redacted|steam-id)>";
    static readonly Regex SupportEmailRegex = new($@"(?:[A-Z0-9._%+-]|{MaskedEmailPart})+@(?:[A-Z0-9.-]|{MaskedEmailPart})+\.(?:[A-Z]{{2,}}|{MaskedEmailPart})",
        RegexOptions.IgnoreCase | RegexOptions.Compiled | RegexOptions.NonBacktracking);
    static readonly Regex ExactLongDigitsRegex = new(@"^-?[0-9]{40,}$", RegexOptions.Compiled, RegexTimeout);

    static readonly Regex HexSecretRegex = new(@"[0-9a-fA-F]{40,}", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex SteamIdRegex = new(@"(?<![0-9])7656119[0-9]{10}(?![0-9])", RegexOptions.Compiled, RegexTimeout);
    // Start at the drive letter so doubled JSON separators cannot turn a drive
    // into a UNC host. Include the host for UNC paths, even when named "home".
    static readonly Regex ProfileRootRegex = new(
        @"(?i)(?:[a-z]:|[\\/]{2,}[^\\/\s""':]+(?:[\\/]+[a-z]\$)?|/(?:mnt/)?[a-z])?[\\/]+(?:Users|home)[\\/]+",
        RegexOptions.NonBacktracking);
    static readonly Regex DiscordMentionRegex = new(@"(?i)@(?:everyone|here)\b", RegexOptions.Compiled, RegexTimeout);
    static readonly Regex AccountFileRegex = new(@"(?i)(?:real-inventory\.json|progression\.json|seal\.json|account-snapshot)", RegexOptions.Compiled, RegexTimeout);

    // Ignore marks only for key comparison. They can be meaningful in log values.
    internal static bool IsSecretJsonKey(string key)
    {
        if (!key.AsSpan().ContainsAnyExceptInRange(' ', '~')) return IsSecretKeyName(key);
        return IsDecoratedSecretKey(key);
    }

    static bool IsDecoratedSecretKey(ReadOnlySpan<char> key)
    {
        Span<char> buffer = key.Length <= 256 ? stackalloc char[key.Length] : new char[key.Length];
        int length = CompactKey(key, buffer, keepTerminal: true);
        int end = StripTerminalEscapes(buffer[..length], keyOnly: true);
        // A stray ESC before a letter can also look like a two-byte command.
        // Keep the control-only interpretation if it identifies a secret.
        if (IsSecretKeyName(buffer[..end])) return true;
        if (end == length) return false;
        length = CompactKey(key, buffer, keepTerminal: false);
        return IsSecretKeyName(buffer[..length]);
    }

    // Include default-ignorable Hangul fillers and reserved code points outside
    // the mark categories. These are insignificant only when comparing keys.
    static bool IsKeyMark(Rune rune) =>
        Rune.GetUnicodeCategory(rune) is UnicodeCategory.NonSpacingMark or UnicodeCategory.SpacingCombiningMark or
            UnicodeCategory.EnclosingMark ||
        rune.Value is 0x115F or 0x1160 or 0x3164 or 0xFFA0 or 0x2065 or
            (>= 0xFFF0 and <= 0xFFF8) or (>= 0xE0000 and <= 0xE0FFF);

    static int CompactKey(ReadOnlySpan<char> name, Span<char> buffer, bool keepTerminal)
    {
        int length = 0;
        foreach (var rune in name.EnumerateRunes())
        {
            if (IsKeyMark(rune) || (!(keepTerminal && IsTerminalControl(rune.Value)) &&
                Rune.GetUnicodeCategory(rune) is UnicodeCategory.Control or UnicodeCategory.Format)) continue;
            length += rune.EncodeToUtf16(buffer[length..]);
        }
        return length;
    }

    internal static bool IsSecretKeyName(ReadOnlySpan<char> key)
    {
        foreach (var suffix in SecretKeySuffixes)
        {
            if (key.EndsWith(suffix, StringComparison.OrdinalIgnoreCase))
                return true;
        }
        return false;
    }

    static bool TryMatchQuoteToken(string text, int index, out int tokenLen, bool allowSingleQuote = false)
    {
        if (index < text.Length)
        {
            char c = text[index];
            if (c == '"' || (allowSingleQuote && c == '\'')) { tokenLen = 1; return true; }
            if (c == '\\' && index + 1 < text.Length)
            {
                if (text[index + 1] == '"') { tokenLen = 2; return true; }
                if (index + 6 <= text.Length && text.AsSpan(index, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase))
                {
                    tokenLen = 6;
                    return true;
                }
            }
        }
        tokenLen = 0;
        return false;
    }

    static int ScanPastQuotedLiteral(string text, int quoteStart, int quoteLen, out bool closed, bool stopAtDoubleQuote = false, bool allowFoldedContinuation = false)
    {
        char quoteChar = text[quoteStart];
        int j = quoteStart + quoteLen;
        while (true)
        {
            int end = ScanLineToClosingQuote(text, j, quoteChar, quoteLen, stopAtDoubleQuote, out closed);
            if (closed || !allowFoldedContinuation || end >= text.Length || text[end] is not ('\r' or '\n') ||
                !CanContinueFoldedQuotedLiteral(text, end, quoteChar, quoteLen, stopAtDoubleQuote, out j))
            {
                return end;
            }
        }
    }

    static int ScanLineToClosingQuote(string text, int j, char quoteChar, int quoteLen, bool stopAtDoubleQuote, out bool closed)
    {
        closed = false;
        if (quoteLen == 1)
        {
            while (j < text.Length)
            {
                char c = text[j];
                if (c is '\r' or '\n' || (stopAtDoubleQuote && c == '"')) return j;
                if (c == '\\')
                {
                    if (j + 1 >= text.Length) return text.Length;
                    if (text[j + 1] is '\r' or '\n') return j + 1;
                    j += 2;
                    continue;
                }
                if (c == quoteChar) { closed = true; return j + 1; }
                j++;
            }
            return text.Length;
        }
        if (quoteLen == 2)
        {
            while (j < text.Length)
            {
                char c = text[j];
                if (c is '"' or '\r' or '\n') return j;
                if (c == '\\')
                {
                    int r = 1;
                    while (j + r < text.Length && text[j + r] == '\\') r++;
                    if (j + r < text.Length && text[j + r] == '"')
                    {
                        if (r % 4 == 1) { closed = true; return j + r + 1; }
                        j += r + 1;
                        continue;
                    }
                    j += r;
                    continue;
                }
                j++;
            }
            return text.Length;
        }
        while (j < text.Length)
        {
            char c = text[j];
            if (c is '"' or '\r' or '\n') return j;
            if (c == '\\')
            {
                int r = 1;
                while (j + r < text.Length && text[j + r] == '\\') r++;
                if ((r & 1) == 1 && j + r + 5 <= text.Length &&
                    text.AsSpan(j + r - 1, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase))
                {
                    closed = true;
                    return j + r + 5;
                }
                if (j + r < text.Length && text[j + r] == '"')
                {
                    if ((r & 1) == 0) return j + r;
                    j += r + 1;
                    continue;
                }
                j += r;
                continue;
            }
            j++;
        }
        return text.Length;
    }

    static bool IsFieldSeparator(char c) => IsHorizontalWhitespace(c) || c is ',' or ';';

    static int FindPrecedingField(string text, int lineContentStart, int quotePos, bool requireSeparator = true)
    {
        int p = quotePos - 1;
        while (p >= lineContentStart && IsHorizontalWhitespace(text[p])) p--;
        if (p <= lineContentStart || text[p] is not ('=' or ':')) return -1;
        p--;
        while (p >= lineContentStart && IsHorizontalWhitespace(text[p])) p--;
        int idEnd = p;
        while (p >= lineContentStart && (char.IsAsciiLetterOrDigit(text[p]) || text[p] is '_' or '-' or '.' or '[' or ']')) p--;
        return p < idEnd && (!requireSeparator || (p >= lineContentStart && IsFieldSeparator(text[p]))) ? p + 1 : -1;
    }

    static bool CanContinueFoldedQuotedLiteral(string text, int nlPos, char quoteChar, int quoteLen, bool stopAtDoubleQuote, out int nextPos)
    {
        nextPos = nlPos;
        if (!TrySkipFoldedNewlineToContent(text, nlPos, out int content) ||
            TryMatchQuotedKeyAssignment(text, content, out _) ||
            StartsUnquotedSecretAssignment(text, content))
        {
            return false;
        }

        // Quotes inside adjacent containers belong to their keys and values, not the outer literal.
        int scanFrom = content;
        Dictionary<int, int>?[]? memos = null;
        while (scanFrom < text.Length && text[scanFrom] is '{' or '[' &&
               TryGetClosedContainerEnd(text, scanFrom, ref memos, out int containerEnd, inUrl: false))
        {
            scanFrom = containerEnd;
            while (scanFrom < text.Length && IsHorizontalWhitespace(text[scanFrom])) scanFrom++;
        }
        int firstCloseEnd = ScanLineToClosingQuote(text, scanFrom, quoteChar, quoteLen, stopAtDoubleQuote, out bool firstClosed);
        if (!firstClosed)
        {
            if (StartsNextAssignment(text, content, atFoldedLineStart: true))
                return false;
            nextPos = scanFrom;
            return true;
        }
        if (firstCloseEnd < text.Length &&
            !IsHorizontalWhitespace(text[firstCloseEnd]) &&
            !IsImmediateClosingBoundary(text, firstCloseEnd, allowClosingRawQuote: quoteChar != '"', allowClosingBsQuote: quoteLen == 6) &&
            text[firstCloseEnd] != '.')
        {
            return false;
        }

        int p = firstCloseEnd;
        bool lastPairClosed = true;
        while (p < text.Length && text[p] is not ('\r' or '\n'))
        {
            char c = text[p];
            if ((quoteLen > 1 || stopAtDoubleQuote) && c == '"') break;
            if (quoteLen == 1)
            {
                if (c == '\\')
                {
                    p += p + 1 < text.Length && text[p + 1] is not ('\r' or '\n') ? 2 : 1;
                    continue;
                }
                if (c == quoteChar)
                {
                    int pairEnd = ScanLineToClosingQuote(text, p + 1, quoteChar, 1, stopAtDoubleQuote, out lastPairClosed);
                    if (!lastPairClosed) break;
                    p = pairEnd;
                    continue;
                }
                p++;
                continue;
            }
            if (c == '\\')
            {
                int r = 1;
                while (p + r < text.Length && text[p + r] == '\\') r++;
                if (quoteLen == 2 && p + r < text.Length && text[p + r] == '"' && r % 4 == 1)
                {
                    int pairEnd = ScanLineToClosingQuote(text, p + r + 1, quoteChar, 2, stopAtDoubleQuote, out lastPairClosed);
                    if (!lastPairClosed) break;
                    p = pairEnd;
                    continue;
                }
                if (quoteLen == 6 && (r & 1) == 1 && p + r + 5 <= text.Length &&
                    text.AsSpan(p + r - 1, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase))
                {
                    int pairEnd = ScanLineToClosingQuote(text, p + r + 5, quoteChar, 6, stopAtDoubleQuote, out lastPairClosed);
                    if (!lastPairClosed) break;
                    p = pairEnd;
                    continue;
                }
                p += r + (p + r < text.Length && text[p + r] == '"' ? 1 : 0);
                continue;
            }
            p++;
        }

        if (lastPairClosed ||
            (firstCloseEnd - quoteLen > content &&
             FindPrecedingField(text, content, firstCloseEnd - quoteLen) < 0))
        {
            nextPos = scanFrom;
            return true;
        }
        return false;
    }

    static int ClampToLineEnd(string text, int start, int limit)
    {
        if (start >= limit) return limit;
        int rel = text.AsSpan(start, limit - start).IndexOfAny('\r', '\n');
        return rel < 0 ? limit : start + rel;
    }

    readonly record struct JsonSpan(int Start, int End, char Kind, string? DecodedString = null);

    readonly record struct ScrubPolicy(bool FullSensitive, string? SupportHome = null,
        bool Diagnostic = false, bool MaskPaths = true);

    internal static string ScrubCredentials(string text, bool decodedString = false, string? supportHome = null,
        bool wrappedScalar = false) =>
        ScrubStructuredOrPlain(text, new(FullSensitive: false, supportHome), depth: decodedString ? 1 : 0,
            wrappedScalar: wrappedScalar);

    // Apply the limit only to parsed JSON. A decoded path can itself contain brackets.
    const int MaxJsonStringDepth = 16;

    static string ScrubStructuredOrPlain(string text, ScrubPolicy policy, int depth, List<JsonSpan>? jsonSpans = null,
        bool wrappedScalar = false)
    {
        if (string.IsNullOrEmpty(text)) return text;

        bool preserveLineBreaks = depth == 0 && jsonSpans == null;
        var trimmed = text.Trim();
        if ((trimmed.StartsWith('{') && trimmed.EndsWith('}')) || (trimmed.StartsWith('[') && trimmed.EndsWith(']')))
        {
            var trimmedUtf8 = Encoding.UTF8.GetBytes(trimmed);
            if (TryScrubLeadingJson(trimmedUtf8, policy, depth, out int consumed, out var fullJson, preserveLineBreaks) &&
                consumed == trimmedUtf8.Length)
            {
                jsonSpans?.Add(new JsonSpan(0, fullJson.Length, fullJson[0]));
                return fullJson;
            }
        }

        if (trimmed.Length >= 2 && trimmed[0] == '"' && trimmed[^1] == '"')
        {
            var trimmedUtf8 = Encoding.UTF8.GetBytes(trimmed);
            if (TryScrubJsonStringScalar(trimmedUtf8, policy, depth, out var strJson, out var decodedInner))
            {
                jsonSpans?.Add(new JsonSpan(0, strJson.Length, '"', decodedInner));
                return strJson;
            }
        }

        // A standalone JSON string may wrap a numeric document. Ordinary
        // string fields and property names already have quotes from their writer.
        if ((depth == 0 || wrappedScalar) && trimmed.Length > 0 &&
            (trimmed[0] is '-' or (>= '0' and <= '9') || trimmed is "true" or "false" or "null") &&
            TryScrubJsonPrimitiveScalar(trimmed, wrappedScalar && policy.FullSensitive ? policy with { Diagnostic = true } : policy,
                out var primJson, out var primSpan))
        {
            if (depth > MaxJsonStringDepth) return "null";
            jsonSpans?.Add(primSpan);
            return primJson;
        }

        if (text.IndexOfAny(['{', '[']) < 0)
            return ScrubPlainGap(text, policy);

        return ScrubMixedText(text, policy, depth, jsonSpans);
    }

    static bool TryScrubJsonStringScalar(ReadOnlySpan<byte> utf8, ScrubPolicy policy, int depth, out string scrubbedJson, out string decodedInner)
    {
        scrubbedJson = "";
        decodedInner = "";
        var reader = new Utf8JsonReader(utf8);
        try
        {
            if (!reader.Read() || reader.TokenType != JsonTokenType.String || (int)reader.BytesConsumed != utf8.Length)
                return false;
            if (depth > MaxJsonStringDepth)
            {
                // Preserve this verified string wrapper without decoding its payload.
                decodedInner = "null";
                scrubbedJson = "\"null\"";
                return true;
            }
            decodedInner = ScrubStructuredOrPlain(CleanControls(reader.GetString()!), policy, depth + 1, wrappedScalar: true);
            var sb = new StringBuilder(decodedInner.Length + 8);
            AppendJsonString(sb, decodedInner);
            scrubbedJson = sb.ToString();
            return true;
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or DecoderFallbackException)
        {
            return false;
        }
    }

    // Apply the same ID policy as the subsequent text pass, before emitting a
    // bare number that could otherwise be replaced with an unquoted marker.
    internal static string? JsonNumberMarker(string number, bool fullSensitive, bool diagnostic = false)
    {
        if (fullSensitive && !diagnostic ? ExactSteamIdRegex.IsMatch(number) : SupportIdRegex.IsMatch(number))
            return fullSensitive || diagnostic ? "<steam-id>" : "[Steam ID]";
        return ExactLongDigitsRegex.IsMatch(number) ? "<hex-redacted>" : null;
    }

    static bool TryScrubJsonPrimitiveScalar(string trimmed, ScrubPolicy policy, out string scrubbedJson, out JsonSpan span)
    {
        scrubbedJson = "";
        span = default;
        if (trimmed is "true" or "false" or "null")
        {
            scrubbedJson = trimmed;
            span = new JsonSpan(0, trimmed.Length, 'L');
            return true;
        }
        var utf8 = Encoding.UTF8.GetBytes(trimmed);
        var reader = new Utf8JsonReader(utf8);
        try
        {
            if (!reader.Read() || reader.TokenType != JsonTokenType.Number || (int)reader.BytesConsumed != utf8.Length)
                return false;
            if (JsonNumberMarker(trimmed, policy.FullSensitive, policy.Diagnostic) is string marker)
            {
                scrubbedJson = "\"" + marker + "\"";
                span = new JsonSpan(0, scrubbedJson.Length, '"', marker);
            }
            else
            {
                scrubbedJson = trimmed;
                span = new JsonSpan(0, trimmed.Length, '0');
            }
            return true;
        }
        catch (JsonException)
        {
            return false;
        }
    }

    static void AppendJsonString(StringBuilder sb, string value) =>
        sb.Append('"').Append(JsonEncodedText.Encode(value, JavaScriptEncoder.UnsafeRelaxedJsonEscaping).ToString()).Append('"');

    static bool HasValidJsonOpening(ReadOnlySpan<byte> utf8)
    {
        if (utf8.IsEmpty) return false;
        int k = 0;
        for (int depth = 0; depth < 4 && k < utf8.Length; depth++)
        {
            byte open = utf8[k++];
            while (k < utf8.Length && utf8[k] is (byte)' ' or (byte)'\t' or (byte)'\r' or (byte)'\n') k++;
            if (k >= utf8.Length) return false;
            byte next = utf8[k];
            if (open == (byte)'{')
                return next is (byte)'"' or (byte)'}';
            if (next is (byte)']' or (byte)'"' or (byte)'-' or (>= (byte)'0' and <= (byte)'9'))
                return true;
            if (next == (byte)'t')
                return k + 4 <= utf8.Length && utf8.Slice(k, 4).SequenceEqual("true"u8);
            if (next == (byte)'f')
                return k + 5 <= utf8.Length && utf8.Slice(k, 5).SequenceEqual("false"u8);
            if (next == (byte)'n')
                return k + 4 <= utf8.Length && utf8.Slice(k, 4).SequenceEqual("null"u8);
            if (next is not ((byte)'{' or (byte)'['))
                return false;
        }
        return true;
    }

    const int MaxShortNumberDigits = 14;

    static bool TryScrubLeadingJson(ReadOnlySpan<byte> utf8, ScrubPolicy policy, int depth, out int consumedBytes, out string scrubbed, bool preserveLineBreaks)
    {
        scrubbed = "";
        consumedBytes = 1;
        if (!HasValidJsonOpening(utf8)) return false;
        var reader = new Utf8JsonReader(utf8, new JsonReaderOptions { MaxDepth = Math.Max(64, utf8.Length) });
        try
        {
            if (!reader.Read() || reader.TokenType is not (JsonTokenType.StartObject or JsonTokenType.StartArray))
            {
                consumedBytes = Math.Max(1, (int)reader.BytesConsumed);
                return false;
            }
            if (depth > MaxJsonStringDepth)
            {
                reader.Skip();
                consumedBytes = (int)reader.BytesConsumed;
                scrubbed = "null";
                return true;
            }

            var sb = new StringBuilder(Math.Min(utf8.Length, 256));
            var hasItem = new List<bool>(16);
            int secretDepth = -1;
            bool afterPropName = false;
            int prevTokenEnd = 0;

            void BeforeValue(bool hadNewline)
            {
                if (!afterPropName && hasItem.Count > 0)
                {
                    if (hasItem[^1]) sb.Append(',');
                    hasItem[^1] = true;
                }
                if (hadNewline) sb.Append('\n');
                afterPropName = false;
            }

            while (true)
            {
                int tokenStart = (int)reader.TokenStartIndex;
                bool hadNewline = preserveLineBreaks && hasItem.Count > 0 && tokenStart > prevTokenEnd &&
                    utf8.Slice(prevTokenEnd, tokenStart - prevTokenEnd).IndexOf((byte)'\n') >= 0;

                switch (reader.TokenType)
                {
                    // Preserve the shape of a secret subtree, masking every non-null leaf.
                    case JsonTokenType.String or JsonTokenType.Number or JsonTokenType.True or JsonTokenType.False when secretDepth >= 0:
                        BeforeValue(hadNewline);
                        AppendJsonString(sb, "[redacted-credential]");
                        break;
                    case JsonTokenType.StartObject or JsonTokenType.StartArray:
                        BeforeValue(hadNewline);
                        sb.Append(reader.TokenType == JsonTokenType.StartObject ? '{' : '[');
                        hasItem.Add(false);
                        break;
                    case JsonTokenType.EndObject or JsonTokenType.EndArray:
                        if (hadNewline) sb.Append('\n');
                        hasItem.RemoveAt(hasItem.Count - 1);
                        sb.Append(reader.TokenType == JsonTokenType.EndObject ? '}' : ']');
                        if (hasItem.Count == 0)
                        {
                            consumedBytes = (int)reader.BytesConsumed;
                            scrubbed = sb.ToString();
                            return true;
                        }
                        break;
                    case JsonTokenType.PropertyName:
                        var propName = reader.GetString()!;
                        if (secretDepth < 0 && IsSecretJsonKey(propName)) secretDepth = hasItem.Count;
                        if (hasItem[^1]) sb.Append(',');
                        if (hadNewline) sb.Append('\n');
                        hasItem[^1] = true;
                        AppendJsonString(sb, ScrubStructuredOrPlain(CleanControls(propName), policy, depth + 1));
                        sb.Append(':');
                        afterPropName = true;
                        break;
                    case JsonTokenType.String:
                        BeforeValue(hadNewline);
                        AppendJsonString(sb, ScrubStructuredOrPlain(CleanControls(reader.GetString()!), policy, depth + 1));
                        break;
                    case JsonTokenType.Number:
                        BeforeValue(hadNewline);
                        var rawNum = Encoding.UTF8.GetString(reader.ValueSpan);
                        if (JsonNumberMarker(rawNum, policy.FullSensitive, policy.Diagnostic) is string marker)
                            AppendJsonString(sb, marker);
                        else
                            sb.Append(rawNum);
                        break;
                    case JsonTokenType.True:
                        BeforeValue(hadNewline);
                        sb.Append("true");
                        break;
                    case JsonTokenType.False:
                        BeforeValue(hadNewline);
                        sb.Append("false");
                        break;
                    case JsonTokenType.Null:
                        BeforeValue(hadNewline);
                        sb.Append("null");
                        break;
                }
                if (!afterPropName && hasItem.Count == secretDepth) secretDepth = -1;
                prevTokenEnd = (int)reader.BytesConsumed;
                if (!reader.Read())
                {
                    consumedBytes = utf8.Length;
                    return false;
                }
            }
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or DecoderFallbackException)
        {
            consumedBytes = Math.Max(1, (int)reader.BytesConsumed);
            return false;
        }
    }

    static bool TryFindAssignmentSeparator(ReadOnlySpan<char> text, int pos, out int sep, out int afterSubscripts)
    {
        while (pos < text.Length && text[pos] == '[')
        {
            int close = pos + 1;
            while (close < text.Length && text[close] != ']' && text[close] != '[' &&
                   !char.IsWhiteSpace(text[close]) && text[close] is not ('"' or '\'' or '='))
            {
                close++;
            }
            if (close >= text.Length || text[close] != ']') break;
            pos = close + 1;
        }
        afterSubscripts = pos;
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        sep = pos;
        return pos < text.Length && text[pos] is ':' or '=';
    }

    struct ContainerScanState
    {
        public int NoSingleQuoteUntil0;
        public int NoSingleQuoteUntil1;
        public Dictionary<int, int>?[]? StepMemo;
        public Dictionary<int, bool>?[]? SiblingTails;
        public Dictionary<(int Pos, int Len, int Wrapper), bool>? JsonTails;
        public Dictionary<int, int>?[]? JoinedContainers;
        public JsonContinuation? FollowingJson;
    }

    struct ContainerFrame(int state, int pos, int visitedStart)
    {
        public readonly int State = state;
        public int Pos = pos;
        public readonly int VisitedStart = visitedStart;
    }

    // Only recognize flags in decoded text. Rewriting the serialized form can
    // mistake a JSON escape between the key and '=' for a command argument.
    static readonly Regex CommandOption = new(@"\A(?:--?|/)[a-zA-Z0-9_](?:[a-zA-Z0-9_.]|-(?!-))*[ \t]+(?![\s=:]|\z)",
        RegexOptions.Compiled | RegexOptions.CultureInvariant);

    static bool IsOptionBoundary(ReadOnlySpan<char> before)
    {
        // A combining mark on the preceding word cannot introduce a flag.
        while (!before.IsEmpty && !char.IsAscii(before[^1]))
        {
            Rune.DecodeLastFromUtf16(before, out var rune, out int width);
            if (!IsKeyMark(rune)) return !Rune.IsLetterOrDigit(rune);
            before = before[..^width];
        }
        return before.IsEmpty || (!char.IsAsciiLetterOrDigit(before[^1]) && before[^1] is not ('_' or '-' or '.' or '/' or '\\'));
    }

    static bool TryMatchPlainSecretAssignment(string text, int start, ref ContainerScanState scanState, out int keyEnd, out int valEnd, bool stopAtRawQuote = false, bool stopAtBsQuote = false, bool stopAtU0022Quote = false, bool afterAuthScheme = false, bool singleQuoted = false)
    {
        keyEnd = start + 1;
        while (keyEnd < text.Length && (char.IsAsciiLetterOrDigit(text[keyEnd]) || text[keyEnd] is '_' or '-' or '.'))
            keyEnd++;
        valEnd = keyEnd;
        var keySpan = text.AsSpan(start, keyEnd - start);
        if (!IsSecretKeyName(keySpan)) return false;
        // Reject padding before an authorization value scan can consume the rest of the line.
        if (afterAuthScheme && IsAuthPadding(text, keyEnd, stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote, singleQuoted))
            return false;
        int valStart;
        if (TryFindAssignmentSeparator(text, keyEnd, out int sep, out _))
            valStart = SkipFoldedWhitespace(text, sep + 1);
        else
        {
            // The key scanner includes '-' but leaves a Windows '/' prefix outside.
            int flag = start > 0 && text[start - 1] == '/' ? start - 1 : start;
            if (!IsOptionBoundary(text.AsSpan(0, flag))) return false;
            if (!CommandOption.IsMatch(text.AsSpan(flag))) return false;
            valStart = sep; // first non-whitespace character after the option
        }
        if (singleQuoted && valStart < text.Length && text[valStart] == '\'') return false;
        valEnd = ScanPastPlainSecretValue(text, keySpan, valStart, ref scanState, keyQuoteLen: 0, stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote, singleQuoted);
        return valEnd > valStart;
    }

    static bool IsOpeningOuterQuotePosition(string text, int quoteStart) =>
        quoteStart == 0 ||
        char.IsWhiteSpace(text[quoteStart - 1]) ||
        text[quoteStart - 1] is ':' or '=' or ',' or ';' or '{' or '[' or '(';

    static bool IsImmediateClosingBoundary(string text, int pos, bool allowClosingRawQuote, bool allowClosingBsQuote = false) =>
        pos >= text.Length ||
        text[pos] is '\r' or '\n' or ',' or ';' or '}' or ']' or ')' or ':' ||
        (allowClosingRawQuote && text[pos] == '"') ||
        (allowClosingBsQuote && pos + 1 < text.Length && text[pos] == '\\' && text[pos + 1] == '"');

    static bool IsBareAuthScheme(ReadOnlySpan<char> word) =>
        word.Equals("Bearer", StringComparison.OrdinalIgnoreCase) ||
        word.Equals("Basic", StringComparison.OrdinalIgnoreCase) ||
        word.Equals("Negotiate", StringComparison.OrdinalIgnoreCase) ||
        word.Equals("ApiKey", StringComparison.OrdinalIgnoreCase);

    // Only these exact names can be diagnostics when the key plus '=' is valid Base64.
    static bool IsKnownPaddedFieldName(ReadOnlySpan<char> name) => name is
        "msg" or "err" or "url" or "uri" or "env" or "app" or "pid" or "tid" or "uid" or "tag" or "log" or "src" or "dst" or "cmd" or
        "message" or "details" or "context" or "service" or "summary" or "version" or "request" or "outcome" or
        "handler" or "backend" or "process" or "channel" or "command" or "warning" or "problem" or "failure";

    static bool IsQuotedAssignmentGap(string text, int start, int close)
    {
        // Double padding cannot end a field prefix. For single padding, extend
        // the whole identifier backwards so Z/token= isn't read as token= and
        // api_key= isn't shortened to the Base64-shaped suffix key=.
        int field = FindPrecedingField(text, start, close, requireSeparator: false);
        if (field < 0) return false;
        while (field > start && (char.IsAsciiLetterOrDigit(text[field - 1]) || text[field - 1] is '+' or '/')) field--;
        var token = text.AsSpan(field, close - field).TrimEnd();
        return token[^1] != '=' || !System.Buffers.Text.Base64.IsValid(token) ||
               StartsUnquotedSecretAssignment(text, field) || IsKnownPaddedFieldName(token[..^1]);
    }

    static bool TrySkipAnd(string text, ref int pos)
    {
        if (!text.AsSpan(pos).StartsWith("and", StringComparison.OrdinalIgnoreCase) ||
            (pos + 3 < text.Length && !IsHorizontalWhitespace(text[pos + 3]))) return false;
        pos += 3;
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        return true;
    }

    static bool IsProseQuote(string text, int pos, int start, bool wrapperSingle)
    {
        if (text[pos] != '\'') return TryMatchQuoteToken(text, pos, out _);
        if (!wrapperSingle) return false;
        if (pos > start && pos + 1 < text.Length &&
            char.IsAsciiLetterOrDigit(text[pos - 1]) && char.IsAsciiLetterOrDigit(text[pos + 1]))
            return false;

        // A possessive like "Clients' sockets" needs a following word. A field
        // or joined JSON object after the apostrophe instead closes the message.
        if (pos < start + 2 || !char.IsAsciiLetter(text[pos - 2]) || text[pos - 1] is not ('s' or 'S') ||
            pos + 2 >= text.Length || !IsHorizontalWhitespace(text[pos + 1])) return true;
        int word = pos + 2;
        while (word < text.Length && IsHorizontalWhitespace(text[word])) word++;
        if (word == text.Length || !char.IsAsciiLetter(text[word])) return true;
        // A field prefix is enough here, even when a spaced value such as
        // "status= 401" would be ambiguous to the full assignment parser.
        int wordEnd = word + 1;
        while (wordEnd < text.Length && (char.IsAsciiLetterOrDigit(text[wordEnd]) || text[wordEnd] is '_' or '-' or '.')) wordEnd++;
        if (TryFindAssignmentSeparator(text, wordEnd, out _, out _)) return true;
        return TrySkipAnd(text, ref word) && (word == text.Length || text[word] is '{' or '[');
    }

    static bool StartsDiagnosticField(string text, int pos, out int next)
    {
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        next = pos;
        return pos < text.Length && text[pos] is not ('\r' or '\n') && StartsNextAssignment(text, pos);
    }

    static int ScanDiagnosticProse(string text, int start, bool wrapperSingle, ref ContainerScanState scanState)
    {
        Stack<char>? closers = null;
        int pos = start;
        for (; pos < text.Length && text[pos] is not ('\r' or '\n'); pos++)
        {
            char c = text[pos];
            // A message quote still closes the wrapper inside a diagnostic note.
            if (IsProseQuote(text, pos, start, wrapperSingle)) break;
            // The original line can contain another JSON span after the first
            // split. Quotes inside a balanced object belong to that object.
            if (c is '[' or '{' && TryGetClosedContainerEnd(text, pos, ref scanState.JoinedContainers, out int containerEnd, inUrl: false))
            {
                pos = containerEnd - 1;
                continue;
            }
            if (c is '(' or '[' or '{')
                (closers ??= new()).Push(c == '(' ? ')' : c == '[' ? ']' : '}');
            else if (c is ')' or ']' or '}')
            {
                if (closers is not { Count: > 0 } || closers.Pop() != c) break;
            }
            else if (closers is not { Count: > 0 } && IsFieldSeparator(c))
            {
                if (c == ';') break;
                if (StartsDiagnosticField(text, pos + 1, out int next)) break;
                pos = next - 1;
            }
        }
        return pos;
    }

    static int SkipFieldSeparator(string text, int pos, out char separator)
    {
        separator = '\0';
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        if (pos < text.Length && text[pos] is ',' or ';')
        {
            separator = text[pos++];
            while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        }
        return pos;
    }

    // Keep the original line available to the wrapper scanner while JSON is
    // scrubbed separately. Each quote mode advances its own cursor across gaps.
    sealed class JsonContinuation(string source)
    {
        public int Start;
        public int End;
        readonly int[] nextQuote = new int[4];
        ContainerScanState sourceState;

        public bool IsValidJsonValue(int len, int wrapperQuoteLen) =>
            IsValidJsonTail(source, Start, len, wrapperQuoteLen, ref sourceState, atValue: true);

        public bool IsValidTail(int mode, int quoteLen, bool single, bool inColonProse)
        {
            int pos = Math.Max(nextQuote[mode], End);
            while (pos < source.Length && source[pos] is not ('\r' or '\n'))
            {
                if (!TryMatchQuoteToken(source, pos, out int len, allowSingleQuote: true))
                {
                    pos++;
                    continue;
                }
                if (len == quoteLen && (source[pos] == '\'') == single &&
                    (!single || IsProseQuote(source, pos, End, true))) break;
                pos += len;
            }
            nextQuote[mode] = pos;
            return pos == source.Length || source[pos] is '\r' or '\n' ||
                   IsSiblingFieldEnd(source, End, quoteLen, single, ref sourceState, inColonProse);
        }
    }

    static readonly Regex JsonScalarToken = new(
        @"\A(?:true|false|null|-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?)\z",
        RegexOptions.NonBacktracking, RegexTimeout);

    enum JsonTail { AfterString, AfterValue, AfterContainer, Key, Colon, Value, EmptyContainer }

    static bool IsValidJsonTail(string text, int pos, int len, int wrapperQuoteLen, ref ContainerScanState scanState, bool atValue = false)
    {
        if (scanState.JsonTails?.TryGetValue((pos, len, wrapperQuoteLen), out bool cached) == true) return cached;
        var visited = new List<(int Pos, int Len)>();
        // A split value starts at its opener, which the scanner records itself.
        if (!atValue) visited.Add((pos, len));
        bool valid = ScanJsonTail(text, atValue ? pos : pos + len, len, wrapperQuoteLen,
            atValue ? JsonTail.Value : JsonTail.AfterString, ref scanState, visited, out int cacheBefore);
        if (pos < cacheBefore)
        {
            // Entries are in source order. Only share failures that are independent
            // of the container stack at the point where a later scan would begin.
            var tails = scanState.JsonTails ??= new(visited.Count);
            foreach (var entry in visited)
            {
                if (entry.Pos >= cacheBefore) break;
                tails[(entry.Pos, entry.Len, wrapperQuoteLen)] = valid;
            }
        }
        return valid;
    }

    static bool HasOddWrapperQuotes(ReadOnlySpan<char> content, int wrapperQuoteLen)
    {
        bool odd = false;
        int start;
        while ((start = content.IndexOf('\\')) >= 0)
        {
            int end = start + 1;
            while (end < content.Length && content[end] == '\\') end++;
            int count = end - start;
            content = content[end..];
            if (wrapperQuoteLen == 2
                ? count % 4 == 1 && !content.IsEmpty && content[0] == '"'
                : (count & 1) != 0 && content.StartsWith("u0022", StringComparison.OrdinalIgnoreCase))
                odd = !odd;
        }
        return odd;
    }

    // The opening containers may precede this log fragment. Match containers
    // opened in the tail and validate every remaining token on this line.
    static bool ScanJsonTail(string text, int pos, int len, int wrapperQuoteLen, JsonTail state,
        ref ContainerScanState scanState, List<(int Pos, int Len)> visited, out int cacheBefore)
    {
        Stack<(char Closer, int OpenPos)>? closers = null;
        // Every scan starting before the innermost active opener will encounter
        // the same stack-dependent failure. A later start can have a different stack.
        cacheBefore = int.MaxValue;
        while (pos < text.Length && text[pos] is not ('\r' or '\n'))
        {
            char c = text[pos];
            if (IsHorizontalWhitespace(c)) { pos++; continue; }
            bool inContainer = closers is { Count: > 0 };
            bool complete = state is JsonTail.AfterString or JsonTail.AfterValue or JsonTail.AfterContainer;
            if (c is '}' or ']')
            {
                if (!complete && state != JsonTail.EmptyContainer) return false;
                if (inContainer)
                {
                    if (closers!.Peek().Closer != c) return false;
                    closers.Pop();
                    cacheBefore = closers.Count > 0 ? closers.Peek().OpenPos : int.MaxValue;
                }
                state = JsonTail.AfterContainer;
                pos++;
                continue;
            }
            if (len == 2 && !inContainer && state == JsonTail.AfterContainer && c == '"')
            {
                // The escaped container ended inside a raw JSON string.
                len = 1;
                state = JsonTail.AfterString;
                pos++;
                continue;
            }
            if (c == ':')
            {
                if (state != JsonTail.Colon && (inContainer || state != JsonTail.AfterString)) return false;
                state = JsonTail.Value;
                pos++;
                continue;
            }
            if (c == ',')
            {
                if (!complete) return false;
                state = inContainer && closers!.Peek().Closer == '}' ? JsonTail.Key : JsonTail.Value;
                pos++;
                continue;
            }
            if (complete || state == JsonTail.Colon) return false;
            bool key = state == JsonTail.Key || (state == JsonTail.EmptyContainer && closers!.Peek().Closer == '}');
            if (TryMatchQuoteToken(text, pos, out int nextLen))
            {
                if (nextLen != len) return false;
                int end = ScanPastQuotedLiteral(text, pos, len, out bool closed);
                if (!closed) return false;
                // A stray message close cannot hide inside a putative JSON sibling.
                int close = end - len;
                if (HasOddWrapperQuotes(text.AsSpan(pos + len, close - pos - len), wrapperQuoteLen)) return false;
                if (!inContainer && scanState.JsonTails?.TryGetValue((close, len, wrapperQuoteLen), out bool hit) == true)
                    return hit;
                visited.Add((close, len));
                state = key ? JsonTail.Colon : JsonTail.AfterString;
                pos = end;
                continue;
            }
            if (key) return false;
            if (c is '{' or '[')
            {
                if (!inContainer && scanState.JsonTails?.TryGetValue((pos, len, wrapperQuoteLen), out bool hit) == true)
                    return hit;
                visited.Add((pos, len));
                (closers ??= new()).Push((c == '{' ? '}' : ']', pos));
                cacheBefore = pos;
                state = JsonTail.EmptyContainer;
                pos++;
                continue;
            }
            int start = pos;
            while (pos < text.Length && (char.IsAsciiLetterOrDigit(text[pos]) || text[pos] is '-' or '+' or '.')) pos++;
            if (!JsonScalarToken.IsMatch(text.AsSpan(start, pos - start))) return false;
            state = JsonTail.AfterValue;
        }
        if (closers is { Count: > 0 }) return false;
        // A gap ending in a comma or colon can continue at a JSON value
        // already separated for redaction. Validate it and the rest of its line.
        if (pos == text.Length && scanState.FollowingJson is { } followingJson)
            return state == JsonTail.Value && followingJson.IsValidJsonValue(len, wrapperQuoteLen);
        return state is JsonTail.AfterString or JsonTail.AfterValue or JsonTail.AfterContainer;
    }

    static bool IsSiblingFieldEnd(string text, int end, int wrapperQuoteLen, bool wrapperSingle,
        ref ContainerScanState scanState, bool inColonProse = false)
    {
        // A JSON span can interrupt a clause mid-sentence or just before a field.
        if (inColonProse && !StartsDiagnosticField(text, end, out _))
            end = ScanDiagnosticProse(text, end, wrapperSingle, ref scanState);

        // A valid first sibling can still be followed by wrapper prose. Cache the
        // result at each field start so later quotes don't rescan the same line.
        List<int>? visited = null;
        // An enclosing JSON quote can end a tail only at a deeper escape level.
        int mode = wrapperSingle ? 0 : wrapperQuoteLen == 1 ? 1 : wrapperQuoteLen == 2 ? 2 : 3;
        var tails = scanState.SiblingTails?[mode];
        bool valid = false;
        int nextQuote = -1;
        while (true)
        {
            if (end + 1 < text.Length && text[end] == ':' && IsHorizontalWhitespace(text[end + 1])) end++;
            // Validate the boundary after any outer containers. A same-level
            // quote immediately after a closer is still part of the message.
            int pos;
            char separator;
            while (true)
            {
                pos = SkipFieldSeparator(text, end, out separator);
                if (separator == ';') inColonProse = false;
                if (pos == text.Length || text[pos] is not (')' or ']' or '}')) break;
                end = pos + 1;
            }
            if (pos < text.Length && text[pos] is ',' or ';') break;
            int boundary = pos;
            if (pos < text.Length && text[pos] is '.' or '!' or '?')
            {
                pos++;
                if (pos < text.Length && !char.IsWhiteSpace(text[pos])) break;
                while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
                // Plain prose can finish the line. If another quote remains it
                // must belong to a balanced sibling, not to the message wrapper.
                nextQuote = Math.Max(nextQuote, pos);
                while (nextQuote < text.Length && text[nextQuote] is not ('\r' or '\n') &&
                       !IsProseQuote(text, nextQuote, pos, wrapperSingle)) nextQuote++;
                boundary = nextQuote;
            }
            // A quoted key immediately after "crash: " starts a field, even
            // when its quotes are less escaped than the message wrapper.
            if (wrapperQuoteLen > 1 && TryMatchQuoteToken(text, boundary, out int outerLen) && outerLen < wrapperQuoteLen &&
                !(boundary == pos && pos > end && TryMatchQuotedKeyAssignment(text, pos, out _)))
            {
                // Validate the whole tail after a mixed-quote field, even
                // when its value begins with plausible JSON separators.
                if (FindPrecedingField(text, 0, boundary, requireSeparator: false) >= 0)
                {
                    int valueEnd = ScanPastQuotedLiteral(text, boundary, outerLen, out bool closed);
                    if (closed)
                    {
                        end = valueEnd;
                        continue;
                    }
                }
                // A sibling message can have a different quote style. Follow
                // its next field so a later wrapper close still invalidates it.
                else if (boundary + outerLen < text.Length && IsHorizontalWhitespace(text[boundary + outerLen]) &&
                         StartsDiagnosticField(text, boundary + outerLen, out _))
                {
                    end = boundary + outerLen;
                    continue;
                }
                if (IsValidJsonTail(text, boundary, outerLen, wrapperQuoteLen, ref scanState))
                {
                    valid = true;
                    break;
                }
            }
            if (IsImmediateClosingBoundary(text, boundary, allowClosingRawQuote: false))
            {
                valid = boundary < text.Length || scanState.FollowingJson is not { } json ||
                        json.IsValidTail(mode, wrapperQuoteLen, wrapperSingle, inColonProse);
                break;
            }
            if (pos == end) break;
            bool joined = TrySkipAnd(text, ref pos);
            if (joined && pos == text.Length)
            {
                end = pos;
                continue;
            }
            // A field inside a colon clause may be followed by more prose.
            // Use negative keys for that context, separate from ordinary fields.
            int memoKey = inColonProse ? ~pos : pos;
            if (tails?.TryGetValue(memoKey, out valid) == true) break;
            if (joined && text[pos] is '{' or '[')
            {
                (visited ??= new()).Add(memoKey);
                if (!TryGetClosedContainerEnd(text, pos, ref scanState.JoinedContainers, out end, inUrl: false)) break;
                continue;
            }
            int value;
            bool prose;
            if (TryMatchQuotedKeyAssignment(text, pos, out int sep) ||
                TryReadUnquotedAssignmentSeparator(text, pos, out sep))
            {
                if (text.AsSpan(pos, sep - pos).IndexOfAny('\r', '\n') >= 0) break;
                (visited ??= new()).Add(memoKey);
                value = sep + 1;
                while (value < text.Length && IsHorizontalWhitespace(text[value])) value++;
                prose = text[sep] == ':' && value > sep + 1;
                inColonProse |= prose;
                if (prose && StartsDiagnosticField(text, value, out _))
                {
                    end = sep + 1;
                    continue;
                }
                if (TryMatchQuoteToken(text, value, out int valQuoteLen, allowSingleQuote: true))
                {
                    end = ScanPastQuotedLiteral(text, value, valQuoteLen, out bool closed);
                    if (!closed) break;
                    continue;
                }
            }
            else
            {
                if (!inColonProse) break;
                value = pos;
                prose = true;
            }
            if (prose)
                end = ScanDiagnosticProse(text, value, wrapperSingle, ref scanState);
            else
            {
                end = value;
                while (end < text.Length && text[end] is not ('\r' or '\n' or '}' or ']' or ')') &&
                       !IsFieldSeparator(text[end]) && !TryMatchQuoteToken(text, end, out _, allowSingleQuote: true)) end++;
            }
            if (end == value) break;
        }
        if (visited != null)
        {
            scanState.SiblingTails ??= new Dictionary<int, bool>?[4];
            tails = scanState.SiblingTails[mode] ??= new(visited.Count);
            foreach (int start in visited) tails[start] = valid;
        }
        return valid;
    }

    static bool HasDiagnosticScalars(string text, int pos, int limit)
    {
        while (pos < limit)
        {
            if (!TryReadUnquotedAssignmentSeparator(text, pos, out int sep) || sep >= limit ||
                StartsUnquotedSecretAssignment(text, pos)) return false;
            int start = sep + 1;
            while (start < limit && IsHorizontalWhitespace(text[start])) start++;
            int end = start;
            while (end < limit && !IsFieldSeparator(text[end])) end++;
            var scalar = text.AsSpan(start, end - start);
            if (scalar.IsEmpty || (scalar.ContainsAnyExceptInRange('0', '9') &&
                !(text.AsSpan(pos, sep - pos).TrimEnd().Equals("status", StringComparison.OrdinalIgnoreCase) &&
                  scalar.Equals("offline", StringComparison.OrdinalIgnoreCase)))) return false;
            pos = SkipFieldSeparator(text, end, out _);
        }
        return pos == limit;
    }

    static bool TryFindQuotedFieldValue(string text, int start, int quote, ref int quoteLen, out int key, out int value)
    {
        value = quote;
        key = FindPrecedingField(text, start, quote);
        if (key >= 0) return true;
        // A separator alone doesn't make a stray quote a field. For a quoted
        // key, validate the end of its value rather than the end of its name.
        if (quote != start && !IsFieldSeparator(text[quote - 1])) return false;
        if (!TryMatchQuotedKeyAssignment(text, quote, out int sep)) return false;
        key = quote;
        value = sep + 1;
        while (value < text.Length && IsHorizontalWhitespace(text[value])) value++;
        return TryMatchQuoteToken(text, value, out quoteLen, allowSingleQuote: true);
    }

    static bool OpensSiblingQuotedAssignment(string text, int candidate, int next, int innerClosePos, int wrapperQuoteLen, ref ContainerScanState scanState)
    {
        if (!TryMatchQuotedKeyAssignment(text, next, out int sepPos) &&
            !TryReadUnquotedAssignmentSeparator(text, next, out sepPos)) return false;

        int value = sepPos + 1;
        while (value < text.Length && IsHorizontalWhitespace(text[value])) value++;
        int laterKey = -1;
        int quote = innerClosePos;
        int quoteLen = wrapperQuoteLen;
        if (value != innerClosePos && !TryFindQuotedFieldValue(text, next, innerClosePos, ref quoteLen, out laterKey, out quote))
            return false;

        int end = ScanPastQuotedLiteral(text, quote, quoteLen, out bool closed);
        int key = FindPrecedingField(text, 0, candidate, requireSeparator: false);
        bool secretPrefix = key >= 0 && StartsUnquotedSecretAssignment(text, key);
        // A truncated diagnostic can still follow a complete padded credential.
        if (!closed) return !secretPrefix && laterKey > value;
        if (!IsSiblingFieldEnd(text, end, wrapperQuoteLen, text[candidate] == '\'', ref scanState)) return false;
        if (!secretPrefix) return true;

        if (text[quote + quoteLen] is ',' or ';') return false;
        // Lowercase text alone is not evidence that a padded token is a key.
        int field = laterKey < 0 ? next : laterKey;
        var fieldToken = text.AsSpan(field, innerClosePos - field).TrimEnd();
        if (!fieldToken.IsEmpty && fieldToken[^1] == '=' && System.Buffers.Text.Base64.IsValid(fieldToken))
        {
            int before = field;
            while (before > next && IsHorizontalWhitespace(text[before - 1])) before--;
            char first = text[quote + quoteLen];
            if (text[before - 1] == ',' || char.IsWhiteSpace(first) ||
                (char.IsPunctuation(first) && quote + quoteLen + 1 < end - quoteLen &&
                 IsHorizontalWhitespace(text[quote + quoteLen + 1])) ||
                !IsKnownPaddedFieldName(fieldToken[..^1])) return false;
            if (field == next)
            {
                // A direct lowercase sibling like url= also needs evidence that
                // the previous token was already the value of an auth scheme.
                int schemeEnd = key;
                while (schemeEnd > 0 && IsHorizontalWhitespace(text[schemeEnd - 1])) schemeEnd--;
                int start = schemeEnd;
                while (start > 0 && (char.IsAsciiLetterOrDigit(text[start - 1]) || text[start - 1] == '_')) start--;
                if (schemeEnd == key || text[candidate - 1] != '=' || char.IsPunctuation(first) ||
                    !IsBareAuthScheme(text.AsSpan(start, schemeEnd - start))) return false;
            }
        }
        if (field == next) return end > quote + 2 * quoteLen;
        return HasDiagnosticScalars(text, next, field);
    }

    static bool IsClosingOuterQuoteBoundary(string text, int afterCloseQuote, int quoteLen, ref ContainerScanState scanState, bool allowClosingRawQuote = false, bool allowClosingBsQuote = false)
    {
        if (IsImmediateClosingBoundary(text, afterCloseQuote, allowClosingRawQuote, allowClosingBsQuote))
            return true;
        if (text[afterCloseQuote] is '.' or '!' or '?' &&
            (afterCloseQuote + 1 == text.Length || char.IsWhiteSpace(text[afterCloseQuote + 1])))
            return true;
        if (!IsHorizontalWhitespace(text[afterCloseQuote]))
            return false;
        int next = afterCloseQuote;
        while (next < text.Length && IsHorizontalWhitespace(text[next])) next++;
        if (IsImmediateClosingBoundary(text, next, allowClosingRawQuote, allowClosingBsQuote))
            return true;
        int closeQuotePos = afterCloseQuote - quoteLen;
        if (closeQuotePos > 0 && (text[closeQuotePos - 1] is '=' or ':' || IsHorizontalWhitespace(text[closeQuotePos - 1])))
        {
            int innerEnd = ScanPastQuotedLiteral(text, closeQuotePos, quoteLen, out bool innerClosed);
            if (innerClosed && !OpensSiblingQuotedAssignment(text, closeQuotePos, next, innerEnd - quoteLen, quoteLen, ref scanState))
                return false;
        }
        return true;
    }

    static string ScrubPlainSecretAssignments(string text, JsonContinuation? followingJson)
    {
        StringBuilder? sb = null;
        int lastEnd = 0;
        var scanState = new ContainerScanState { FollowingJson = followingJson };
        int rawQuoteCloseIdx = -1;
        int singleQuoteCloseIdx = -1;
        int rawUnclosedFrom = int.MaxValue;
        int bsQuoteCloseIdx = -1;
        int bsUnclosedFrom = int.MaxValue;
        int u0022QuoteCloseIdx = -1;
        int u0022UnclosedFrom = int.MaxValue;

        void ResetQuoteCache()
        {
            rawQuoteCloseIdx = singleQuoteCloseIdx = bsQuoteCloseIdx = u0022QuoteCloseIdx = -1;
            rawUnclosedFrom = bsUnclosedFrom = u0022UnclosedFrom = int.MaxValue;
        }

        for (int i = 0; i < text.Length; i++)
        {
            char c = text[i];
            if (c is '\r' or '\n')
            {
                ResetQuoteCache();
                continue;
            }
            if (rawQuoteCloseIdx >= 0 && i >= rawQuoteCloseIdx)
            {
                bool atClose = i == rawQuoteCloseIdx;
                rawQuoteCloseIdx = -1;
                bsQuoteCloseIdx = -1;
                u0022QuoteCloseIdx = -1;
                if (atClose) continue;
            }
            if (bsQuoteCloseIdx >= 0 && i >= bsQuoteCloseIdx)
            {
                bool atClose = i == bsQuoteCloseIdx;
                bsQuoteCloseIdx = -1;
                if (atClose) { i++; continue; }
            }
            if (u0022QuoteCloseIdx >= 0 && i >= u0022QuoteCloseIdx)
            {
                bool atClose = i == u0022QuoteCloseIdx;
                u0022QuoteCloseIdx = -1;
                if (atClose) { i += 5; continue; }
            }
            if (c == '\'' && i > singleQuoteCloseIdx && IsOpeningOuterQuotePosition(text, i))
            {
                int qEnd = ScanPastQuotedLiteral(text, i, 1, out bool qClosed);
                if (qClosed && IsClosingOuterQuoteBoundary(text, qEnd, 1, ref scanState, allowClosingRawQuote: true))
                    singleQuoteCloseIdx = qEnd - 1;
                continue;
            }
            if (c == '"' && rawQuoteCloseIdx < 0)
            {
                if (IsOpeningOuterQuotePosition(text, i) && i < rawUnclosedFrom)
                {
                    int qEnd = ScanPastQuotedLiteral(text, i, 1, out bool qClosed);
                    if (!qClosed)
                        rawUnclosedFrom = i;
                    else if (IsClosingOuterQuoteBoundary(text, qEnd, 1, ref scanState))
                        rawQuoteCloseIdx = qEnd - 1;
                }
                continue;
            }
            if (c == '\\')
            {
                int r = 1;
                while (i + r < text.Length && text[i + r] == '\\') r++;
                if (i + r < text.Length && text[i + r] == '"')
                {
                    int quoteIdx = i + r;
                    if ((r & 1) == 0)
                    {
                        if (quoteIdx == rawQuoteCloseIdx)
                        {
                            rawQuoteCloseIdx = -1;
                            bsQuoteCloseIdx = -1;
                            u0022QuoteCloseIdx = -1;
                        }
                    }
                    else if (r % 4 == 1)
                    {
                        int escStart = quoteIdx - 1;
                        if (escStart == bsQuoteCloseIdx)
                        {
                            bsQuoteCloseIdx = -1;
                        }
                        else if (bsQuoteCloseIdx < 0 && IsOpeningOuterQuotePosition(text, i) && escStart < bsUnclosedFrom)
                        {
                            int eqEnd = ScanPastQuotedLiteral(text, escStart, 2, out bool eqClosed);
                            if (!eqClosed)
                                bsUnclosedFrom = escStart;
                            else if (IsClosingOuterQuoteBoundary(text, eqEnd, 2, ref scanState, allowClosingRawQuote: true))
                                bsQuoteCloseIdx = eqEnd - 2;
                        }
                    }
                    i = quoteIdx;
                    continue;
                }
                if ((r & 1) == 1 && i + r + 5 <= text.Length &&
                    text.AsSpan(i + r - 1, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase))
                {
                    int uStart = i + r - 1;
                    if (uStart == u0022QuoteCloseIdx)
                    {
                        u0022QuoteCloseIdx = -1;
                    }
                    else if (u0022QuoteCloseIdx < 0 && IsOpeningOuterQuotePosition(text, i) && uStart < u0022UnclosedFrom)
                    {
                        int uqEnd = ScanPastQuotedLiteral(text, uStart, 6, out bool uqClosed);
                        if (!uqClosed)
                            u0022UnclosedFrom = uStart;
                        else if (IsClosingOuterQuoteBoundary(text, uqEnd, 6, ref scanState, allowClosingRawQuote: true, allowClosingBsQuote: true))
                            u0022QuoteCloseIdx = uqEnd - 6;
                    }
                    i = uStart + 5;
                    continue;
                }
                i += r - 1;
                continue;
            }
            if (!(char.IsAsciiLetterOrDigit(c) || c is '_' or '-' or '.')) continue;
            int start = i;
            string replacement = "[redacted-credential]";
            if (!TryMatchPlainSecretAssignment(text, i, ref scanState, out int keyEnd, out int end,
                    rawQuoteCloseIdx > i, bsQuoteCloseIdx > i, u0022QuoteCloseIdx > i, singleQuoted: singleQuoteCloseIdx > i) &&
                !TryMatchBareAuthScheme(text, i, keyEnd, ref scanState, out start, out replacement, out end,
                    rawQuoteCloseIdx > i, bsQuoteCloseIdx > i, u0022QuoteCloseIdx > i, singleQuoteCloseIdx > i))
            {
                i = keyEnd - 1;
                continue;
            }

            sb ??= new StringBuilder(text.Length);
            if (start > lastEnd) sb.Append(text, lastEnd, start - lastEnd);
            sb.Append(replacement);
            if (text.AsSpan(i, end - i).IndexOfAny('\r', '\n') >= 0)
                ResetQuoteCache();
            lastEnd = end;
            i = end - 1;
        }
        if (sb == null) return text;
        if (lastEnd < text.Length) sb.Append(text, lastEnd, text.Length - lastEnd);
        return sb.ToString();
    }

    static bool IsAuthPadding(string text, int pos, bool outerRawQuote, bool outerBsQuote, bool outerU0022Quote, bool singleQuoted)
    {
        if (pos >= text.Length || text[pos] != '=') return false;
        pos++;
        bool doubled = pos < text.Length && text[pos] == '=';
        if (doubled) pos++;
        if (pos >= text.Length || text[pos] is ',' or ';' or ')' or ']' or '}') return true;
        if (singleQuoted && text[pos] == '\'') return true;
        if (doubled) return char.IsWhiteSpace(text[pos]) ||
            (TryMatchQuoteToken(text, pos, out int len, allowSingleQuote: true) &&
             (IsImmediateClosingBoundary(text, pos + len, len > 1, len == 6) || IsHorizontalWhitespace(text[pos + len])));
        // Bound the lookahead to a short field prefix. On ambiguity redact the spaced value.
        if (!IsHorizontalWhitespace(text[pos])) return false;
        int limit = pos + Math.Min(128, text.Length - pos);
        while (pos < limit && IsHorizontalWhitespace(text[pos])) pos++;
        int start = pos;
        while (pos < limit && (char.IsAsciiLetterOrDigit(text[pos]) || text[pos] is '_' or '-' or '.')) pos++;
        if (pos == start) return false;
        while (pos < limit && IsHorizontalWhitespace(text[pos])) pos++;
        if (pos + 1 >= limit) return false;
        // "status=401" and "crash: ..." start fields. "abc:value" and "YWI=" can be secret values.
        if (text[pos] == ':') return char.IsWhiteSpace(text[pos + 1]);
        if (text[pos] != '=') return false;
        pos++;
        // A closing wrapper after YWI= is not the start of a sibling field's quoted value.
        if (TryMatchQuoteToken(text, pos, out _, allowSingleQuote: true))
            return !(singleQuoted && text[pos] == '\'') &&
                   TryMatchInnerQuoteToken(text, pos, outerRawQuote, outerBsQuote, outerU0022Quote, out _);
        return text[pos] is not ('=' or ',' or ';' or ')' or ']' or '}') && !char.IsWhiteSpace(text[pos]);
    }

    static bool TryMatchBareAuthScheme(string text, int tokenStart, int keyEnd, ref ContainerScanState scanState, out int schemeStart, out string replacement, out int bareEnd, bool stopAtRawQuote = false, bool stopAtBsQuote = false, bool stopAtU0022Quote = false, bool singleQuoted = false)
    {
        schemeStart = tokenStart;
        replacement = "";
        bareEnd = keyEnd;
        int wordStart = keyEnd;
        while (wordStart > tokenStart && (char.IsAsciiLetterOrDigit(text[wordStart - 1]) || text[wordStart - 1] == '_'))
            wordStart--;
        if (wordStart == keyEnd || (wordStart > 0 && (char.IsAsciiLetterOrDigit(text[wordStart - 1]) || text[wordStart - 1] == '_')))
            return false;
        var word = text.AsSpan(wordStart, keyEnd - wordStart);
        if (word.Equals("Digest", StringComparison.OrdinalIgnoreCase))
        {
            int afterWs = SkipFoldedWhitespace(text, keyEnd, allowEqualsAssignment: true);
            if (afterWs <= keyEnd) return false;
            bareEnd = ScanPastDigestAuthParams(text, afterWs, stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote, stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote);
            if (bareEnd <= afterWs) return false;
            schemeStart = wordStart;
            replacement = "Digest [redacted]";
            return true;
        }
        if (!IsBareAuthScheme(word)) return false;
        int tokStart = SkipFoldedWhitespace(text, keyEnd);
        if (TrySkipFoldedNewlineToContent(text, tokStart, out int folded) && StartsUnquotedSecretAssignment(text, folded))
            tokStart = folded;
        if (tokStart == keyEnd)
        {
            while (tokStart + 6 <= text.Length &&
                   (text.AsSpan(tokStart, 6).Equals("\\u0020", StringComparison.OrdinalIgnoreCase) ||
                    text.AsSpan(tokStart, 6).Equals("\\u0009", StringComparison.OrdinalIgnoreCase)))
            {
                tokStart += 6;
            }
        }
        if (tokStart <= keyEnd || tokStart >= text.Length) return false;
        if (TryMatchInnerQuoteToken(text, tokStart, stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote, out int qLen))
        {
            bareEnd = ScanPastQuotedLiteral(text, tokStart, qLen, out _, stopAtDoubleQuote: stopAtRawQuote && text[tokStart] == '\'', allowFoldedContinuation: true);
        }
        else
        {
            if (TryMatchPlainSecretAssignment(text, tokStart, ref scanState, out _, out int assignmentEnd,
                    stopAtRawQuote, stopAtBsQuote, stopAtU0022Quote, afterAuthScheme: true, singleQuoted))
            {
                schemeStart = tokStart;
                replacement = "[redacted-credential]";
                bareEnd = assignmentEnd;
                return true;
            }
            bareEnd = tokStart;
            while (bareEnd < text.Length)
            {
                char ch = text[bareEnd];
                if (char.IsAsciiLetterOrDigit(ch) || ch is '.' or '_' or '~' or '+' or '/' or '=' or '-')
                {
                    bareEnd++;
                    continue;
                }
                if (ch == '\\' && bareEnd + 6 <= text.Length &&
                    text.AsSpan(bareEnd, 4).Equals("\\u00", StringComparison.OrdinalIgnoreCase) &&
                    char.IsAsciiHexDigit(text[bareEnd + 4]) && char.IsAsciiHexDigit(text[bareEnd + 5]))
                {
                    var hex2 = text.AsSpan(bareEnd + 4, 2);
                    if (!hex2.Equals("22", StringComparison.OrdinalIgnoreCase) &&
                        !hex2.Equals("20", StringComparison.OrdinalIgnoreCase) &&
                        !hex2.Equals("09", StringComparison.OrdinalIgnoreCase) &&
                        !hex2.Equals("0a", StringComparison.OrdinalIgnoreCase) &&
                        !hex2.Equals("0d", StringComparison.OrdinalIgnoreCase))
                    {
                        bareEnd += 6;
                        continue;
                    }
                }
                break;
            }
        }
        if (bareEnd <= tokStart) return false;
        schemeStart = wordStart;
        replacement = $"{word} [redacted]";
        return true;
    }

    static bool TryReadDecodedKeyName(string text, int keyStart, int qLen, out int keyEnd, out string decodedKey)
    {
        decodedKey = "";
        var openQuote = text.AsSpan(keyStart - qLen, qLen);
        int pos = keyStart;
        StringBuilder? decoded = null;
        while (pos < text.Length)
        {
            if (TryMatchQuoteToken(text, pos, out int closeQLen, allowSingleQuote: true) &&
                closeQLen == qLen &&
                text.AsSpan(pos, closeQLen).Equals(openQuote, StringComparison.OrdinalIgnoreCase))
            {
                keyEnd = pos;
                if (pos == keyStart) return false;
                decodedKey = decoded?.ToString() ?? text.Substring(keyStart, pos - keyStart);
                return decodedKey.Length > 0;
            }
            char c = text[pos];
            if (char.IsAsciiLetterOrDigit(c) || c is '_' or '-' or '.')
            {
                decoded?.Append(c);
                pos++;
                continue;
            }
            if (c == '\\')
            {
                int uOff = (pos + 6 <= text.Length && text[pos + 1] is 'u' or 'U') ? 2
                         : (pos + 7 <= text.Length && text[pos + 1] == '\\' && text[pos + 2] is 'u' or 'U') ? 3
                         : 0;
                if (uOff > 0 &&
                    ushort.TryParse(text.AsSpan(pos + uOff, 4), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out ushort code) &&
                    (char.IsAsciiLetterOrDigit((char)code) || (char)code is '_' or '-' or '.'))
                {
                    decoded ??= new StringBuilder(text.Substring(keyStart, pos - keyStart));
                    decoded.Append((char)code);
                    pos += uOff + 4;
                    continue;
                }
            }
            keyEnd = pos;
            return false;
        }
        keyEnd = pos;
        return false;
    }

    static string ScrubEscapedJsonProps(string text)
    {
        StringBuilder? sb = null;
        int lastEnd = 0;
        var scanState = new ContainerScanState();
        for (int i = 0; i < text.Length; i++)
        {
            if (!TryMatchQuoteToken(text, i, out int qLen, allowSingleQuote: true)) continue;
            int keyStart = i + qLen;
            if (!TryReadDecodedKeyName(text, keyStart, qLen, out int keyEnd, out var decodedKey))
            {
                i = keyEnd - 1;
                continue;
            }

            int sep = keyEnd + qLen;
            while (sep < text.Length && char.IsWhiteSpace(text[sep])) sep++;
            if (sep >= text.Length || text[sep] is not (':' or '='))
            {
                i = keyEnd + qLen - 1;
                continue;
            }

            if (!IsSecretKeyName(decodedKey))
            {
                i = sep;
                continue;
            }

            char sepChar = text[sep];
            if (!TryFindQuotedValueStart(text, sep + 1, out int valStart))
            {
                if (valStart >= text.Length) break;
                i = sep;
                continue;
            }

            var qStr = text.Substring(i, qLen);
            var keyStr = text.Substring(keyStart, keyEnd - keyStart);
            int valEnd;
            string replacement;

            if (TryMatchQuoteToken(text, valStart, out int vqLen, allowSingleQuote: true))
            {
                valEnd = ScanPastQuotedLiteral(text, valStart, vqLen, out bool closed, allowFoldedContinuation: true);
                var vqOpen = text.Substring(valStart, vqLen);
                var vqClose = closed ? text.Substring(valEnd - vqLen, vqLen) : "";
                replacement = $"{qStr}{keyStr}{qStr}{sepChar}{vqOpen}[redacted-credential]{vqClose}";
            }
            else
            {
                valEnd = ScanPastPlainSecretValue(text, decodedKey, valStart, ref scanState, keyQuoteLen: qLen);
                if (valEnd <= valStart)
                {
                    i = sep;
                    continue;
                }
                replacement = $"{qStr}{keyStr}{qStr}{sepChar}{qStr}[redacted-credential]{qStr}";
            }

            sb ??= new StringBuilder(text.Length);
            if (i > lastEnd) sb.Append(text, lastEnd, i - lastEnd);
            sb.Append(replacement);
            lastEnd = valEnd;
            i = valEnd - 1;
        }

        if (sb == null) return text;
        if (lastEnd < text.Length) sb.Append(text, lastEnd, text.Length - lastEnd);
        return sb.ToString();
    }

    static int ScanUnclosedContainerFallback(string text, int start, int limit)
    {
        int lineEnd = ClampToLineEnd(text, start, limit);
        while (lineEnd < limit &&
               TrySkipFoldedNewlineToContent(text, lineEnd, out int content) &&
               content < limit &&
               !StartsNextAssignment(text, content, atFoldedLineStart: true))
        {
            lineEnd = ClampToLineEnd(text, content, limit);
        }
        return lineEnd;
    }

    static int CountPrecedingBackslashes(string text, int index)
    {
        int count = 0;
        for (int k = index - 1; k >= 0 && text[k] == '\\'; k--)
            count++;
        return count;
    }

    static void RecordContainerMemo(ref ContainerScanState scanState, int state, List<int> visitedPool, int visitedStart, int encodedOutcome)
    {
        int count = visitedPool.Count - visitedStart;
        if (count <= 0) return;
        scanState.StepMemo ??= new Dictionary<int, int>?[4];
        var dict = scanState.StepMemo[state] ??= new Dictionary<int, int>(count);
        for (int k = visitedStart; k < visitedPool.Count; k++)
            dict[visitedPool[k]] = encodedOutcome;
        visitedPool.RemoveRange(visitedStart, count);
    }

    static int ScanPastEscapedContainer(string text, int start, int keyQuoteLen, ref ContainerScanState scanState)
    {
        if (start + 1 >= text.Length)
            return ScanUnclosedContainerFallback(text, start, text.Length);

        int qMode = keyQuoteLen > 1 ? 1 : 0;
        int rootState = (qMode << 1) | (text[start] == '{' ? 1 : 0);
        var rootDict = scanState.StepMemo?[rootState];
        if (rootDict != null && rootDict.TryGetValue(start + 1, out int rootCached))
            return rootCached >= 0 ? rootCached : ScanUnclosedContainerFallback(text, start, -1 - rootCached);

        var visitedPool = new List<int>(64) { start + 1 };
        var frames = new List<ContainerFrame>(16) { new(rootState, start + 1, 0) };
        int childOutcome = 0;
        bool hasChildOutcome = false;

        while (frames.Count > 0)
        {
            int topIdx = frames.Count - 1;
            var frame = frames[topIdx];

            if (hasChildOutcome)
            {
                hasChildOutcome = false;
                if (childOutcome < 0)
                {
                    RecordContainerMemo(ref scanState, frame.State, visitedPool, frame.VisitedStart, childOutcome);
                    frames.RemoveAt(topIdx);
                    hasChildOutcome = true;
                    continue;
                }
                frame.Pos = childOutcome;
            }

            int j = frame.Pos;
            var stateDict = scanState.StepMemo?[frame.State];
            if (stateDict != null && stateDict.TryGetValue(j, out int cached))
            {
                RecordContainerMemo(ref scanState, frame.State, visitedPool, frame.VisitedStart, cached);
                frames.RemoveAt(topIdx);
                childOutcome = cached;
                hasChildOutcome = true;
                continue;
            }

            if (j >= text.Length || (qMode == 1 && text[j] == '"'))
            {
                int dead = -1 - Math.Min(j, text.Length);
                RecordContainerMemo(ref scanState, frame.State, visitedPool, frame.VisitedStart, dead);
                frames.RemoveAt(topIdx);
                childOutcome = dead;
                hasChildOutcome = true;
                continue;
            }

            if (visitedPool.Count == frame.VisitedStart || visitedPool[^1] != j)
                visitedPool.Add(j);

            if (TryMatchQuoteToken(text, j, out int qLen))
            {
                frame.Pos = ScanPastQuotedLiteral(text, j, qLen, out _, allowFoldedContinuation: true);
                frames[topIdx] = frame;
                continue;
            }

            ref int noSqUntil = ref (qMode == 1 ? ref scanState.NoSingleQuoteUntil1 : ref scanState.NoSingleQuoteUntil0);
            if (text[j] == '\'' && !char.IsAsciiLetterOrDigit(text[j - 1]) &&
                (CountPrecedingBackslashes(text, j) & 1) == 0 && j >= noSqUntil)
            {
                int sqEnd = ScanPastQuotedLiteral(text, j, 1, out bool sqClosed, stopAtDoubleQuote: qMode == 1, allowFoldedContinuation: true);
                if (sqClosed)
                {
                    frame.Pos = sqEnd;
                    frames[topIdx] = frame;
                    continue;
                }
                noSqUntil = sqEnd;
            }

            char c = text[j];
            if (c is '{' or '[')
            {
                int innerState = (qMode << 1) | (c == '{' ? 1 : 0);
                int innerStart = j + 1;
                int poolIdx = visitedPool.Count;
                visitedPool.Add(innerStart);
                frames.Add(new ContainerFrame(innerState, innerStart, poolIdx));
                continue;
            }

            char expectedCloser = (frame.State & 1) != 0 ? '}' : ']';
            if (c == expectedCloser)
            {
                int closedEnd = j + 1;
                RecordContainerMemo(ref scanState, frame.State, visitedPool, frame.VisitedStart, closedEnd);
                frames.RemoveAt(topIdx);
                childOutcome = closedEnd;
                hasChildOutcome = true;
                continue;
            }

            frame.Pos = j + 1;
            frames[topIdx] = frame;
        }

        return childOutcome >= 0
            ? childOutcome
            : ScanUnclosedContainerFallback(text, start, -1 - childOutcome);
    }

    static bool TryMatchHttpScheme(string text, int index, out int schemeLen, out bool singleQuoted)
    {
        singleQuoted = index > 0 && text[index - 1] == '\'';
        if (index + 8 <= text.Length && text.AsSpan(index, 8).Equals("https://", StringComparison.OrdinalIgnoreCase))
        {
            schemeLen = 8;
            return true;
        }
        if (index + 7 <= text.Length && text.AsSpan(index, 7).Equals("http://", StringComparison.OrdinalIgnoreCase))
        {
            schemeLen = 7;
            return true;
        }
        if (index + 10 <= text.Length && text.AsSpan(index, 10).Equals("https:\\/\\/", StringComparison.OrdinalIgnoreCase))
        {
            schemeLen = 10;
            return true;
        }
        if (index + 9 <= text.Length && text.AsSpan(index, 9).Equals("http:\\/\\/", StringComparison.OrdinalIgnoreCase))
        {
            schemeLen = 9;
            return true;
        }
        schemeLen = 0;
        return false;
    }

    static bool IsClosingUrlSingleQuote(string text, int index) =>
        IsUrlTerminalAfterPunctuation(text, index + 1, allowClosingParen: true, stopAtSingleQuote: false) ||
        text[index + 1] is ',' or ';' or ')' or ':';

    static bool StartsNextUrl(string text, int pos)
    {
        // Preserve the conjunction between two URLs even if the first query was truncated.
        if (text.AsSpan(pos).StartsWith("and ", StringComparison.OrdinalIgnoreCase))
        {
            pos += 4;
            while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        }
        return TryMatchHttpScheme(text, pos, out _, out _);
    }

    static bool StartsQueryBoundary(string text, int pos, bool inObject, bool allowBareKey = false)
    {
        if (StartsNextUrl(text, pos)) return true;
        if (allowBareKey) return false;
        if (TryMatchQuoteToken(text, pos, out _, allowSingleQuote: true))
            return !inObject && StartsColonAssignment(text, pos);
        // A compact member or URN (name:value) is still part of the query.
        return TryReadUnquotedAssignmentSeparator(text, pos, out int sep) && text[sep] == ':' &&
               (sep + 1 == text.Length || char.IsWhiteSpace(text[sep + 1]));
    }

    static bool OpensEmbeddedQueryElement(string text, int start, int quote)
    {
        // Only inspect the candidate literal. A URL in prose is data unless its own
        // query has an open container expecting a quoted element at this position.
        int last = quote - 1;
        while (last >= start && IsHorizontalWhitespace(text[last])) last--;
        if (last < start || text[last] is not ('[' or '{' or ',' or ':' or '=')) return false;
        bool inUrl = false, inQuery = false;
        int depth = 0;
        for (int i = start; i <= last; i++)
        {
            if (IsHorizontalWhitespace(text[i]) && depth == 0)
            {
                inUrl = TryMatchHttpScheme(text, i + 1, out _, out _);
                inQuery = false;
            }
            else if (inUrl && !inQuery)
                inQuery = text[i] == '?' || (text[i] == '\\' && text.AsSpan(i).StartsWith("\\u003f", StringComparison.OrdinalIgnoreCase));
            else if (inQuery && text[i] is '[' or '{') depth++;
            else if (depth > 0 && text[i] is ']' or '}') depth--;
        }
        return depth > 0;
    }

    static int ScanQueryQuote(string text, int start, int quoteLen, bool outerRawDoubleQuoted, out bool closed)
    {
        int limit = ScanPastQuotedLiteral(text, start, quoteLen, out closed,
            stopAtDoubleQuote: text[start] == '\'' && outerRawDoubleQuoted);
        // A proper element terminator keeps label-like text inside a quoted value private.
        // Otherwise the apparent closing quote may actually open a value in the next URL.
        int pos = start + quoteLen;
        bool atBoundary = closed && (limit == text.Length || IsUrlTokenStopAt(text, limit, stopAtSingleQuote: true) ||
            text[limit] is ',' or ';' or ':' or '.' or '!' or '?' or ')' or '&' or '#');
        if (atBoundary)
        {
            int before = limit - quoteLen - 1;
            if (before < pos || (!IsHorizontalWhitespace(text[before]) && text[before] is not ('=' or '[' or '{' or '(' or ',' or ':')))
                return limit;
            // In msg="" both quotes belong to the diagnostic field. A padded value alone
            // (e.g. tok="YWI=") has no such pair.
            int field = text.AsSpan(limit).StartsWith(text.AsSpan(start, quoteLen), StringComparison.OrdinalIgnoreCase)
                ? FindPrecedingField(text, pos, limit - quoteLen) : -1;
            if (field >= 0)
            {
                limit = field;
                atBoundary = false;
            }
            else if (limit < text.Length && text[limit] is '.' or '!' or '?' &&
                !IsUrlTerminalAfterPunctuation(text, limit, allowClosingParen: true, stopAtSingleQuote: true))
                atBoundary = false;
        }
        int diagnostic = -1;
        while (pos < limit)
        {
            if (!closed && text[pos] is '<' or '>' or '|' or '`' or '^') return pos;
            if (!IsHorizontalWhitespace(text[pos]))
            {
                pos++;
                continue;
            }
            int gap = pos;
            while (pos < limit && IsHorizontalWhitespace(text[pos])) pos++;
            if (pos == limit || StartsNextUrl(text, pos))
            {
                closed = false;
                return diagnostic >= 0 ? diagnostic : gap;
            }
            if (diagnostic < 0 && StartsColonAssignment(text, pos))
            {
                if (!atBoundary)
                {
                    closed = false;
                    return gap;
                }
                diagnostic = gap;
            }
        }
        return limit;
    }

    static int ScanPastUrlToken(string text, int urlStart, int schemeLen, bool stopAtSingleQuote, ref Dictionary<int, int>?[]? bracketMemos)
    {
        int minEnd = urlStart + schemeLen;
        int end = minEnd;
        bool inAuthority = true;
        bool inQuery = false;
        char paramContainerOpen = '\0';
        bool outerUnicodeDoubleQuoted = urlStart >= 6 && text.AsSpan(urlStart - 6, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase);
        bool outerEscapedDoubleQuoted = urlStart >= 2 && text[urlStart - 2] == '\\' && text[urlStart - 1] == '"';
        bool outerRawDoubleQuoted = urlStart > 0 && text[urlStart - 1] == '"' && !outerEscapedDoubleQuoted;
        int openParens = 0;
        int excessClosingParens = 0;
        int openBrackets = 0;
        int openBraces = 0;
        char prevContainerNonWs = '\0';
        while (end < text.Length)
        {
            char c = text[end];
            bool inContainer = openBrackets + openBraces > 0;
            bool atQuotedValueStart = inQuery && end > minEnd &&
                (inContainer ? prevContainerNonWs is '[' or '{' or ',' or ';' or '=' or ':' : text[end - 1] == '=');
            if (atQuotedValueStart &&
                TryMatchInnerQuoteToken(text, end, outerRawDoubleQuoted || outerEscapedDoubleQuoted || outerUnicodeDoubleQuoted,
                    outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, out int quoteLen))
            {
                bool possibleOuterClose = c == '\'' && stopAtSingleQuote && IsClosingUrlSingleQuote(text, end);
                if (!inContainer && possibleOuterClose) break;
                int quoteEnd = ScanQueryQuote(text, end, quoteLen, outerRawDoubleQuoted, out bool closed);
                if (!closed && possibleOuterClose) break;
                end = quoteEnd;
                if (!closed) break;
                if (!inContainer && IsUrlTerminalAfterPunctuation(text, end, openParens == 0, stopAtSingleQuote: true))
                    break;
                prevContainerNonWs = c == '\'' ? '\'' : '"';
                continue;
            }
            if (inQuery && inContainer && IsHorizontalWhitespace(c))
            {
                int nextNonWs = end + 1;
                while (nextNonWs < text.Length && IsHorizontalWhitespace(text[nextNonWs])) nextNonWs++;
                if (nextNonWs < text.Length && text[nextNonWs] is not ('\r' or '\n') &&
                    (prevContainerNonWs is '[' or '{' or ',' or ':' || text[nextNonWs] is ',' or ':') &&
                    !StartsQueryBoundary(text, nextNonWs, openBraces > 0))
                {
                    end = nextNonWs;
                    continue;
                }
            }
            if (char.IsWhiteSpace(c) || c is '"' or '<' or '>' or '|' or '`' or '^' ||
                (c == '\'' && (stopAtSingleQuote || (inQuery && !inContainer && text[end - 1] is ']' or '}')) &&
                 IsClosingUrlSingleQuote(text, end)))
            {
                break;
            }
            if (c is '/' or '?' or '#')
            {
                inAuthority = false;
                if (c == '?')
                {
                    inQuery = true;
                    paramContainerOpen = '\0';
                }
            }
            else if (openBrackets + openBraces == 0 && c is '&' or ';' or '=')
            {
                paramContainerOpen = '\0';
            }
            if (c == '\\')
            {
                if (IsUrlBackslashStop(text, end)) break;
                if (text[end + 1] == '/') inAuthority = false;
                else if (end + 6 <= text.Length && text.AsSpan(end, 6).Equals("\\u003f", StringComparison.OrdinalIgnoreCase))
                {
                    inAuthority = false;
                    inQuery = true;
                    paramContainerOpen = '\0';
                }
            }
            else if (!inAuthority && openBrackets == 0 && openBraces == 0 && c is ',' or ';' && StartsUrlAdjacentAssignment(text, end + 1, inQuery, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos))
            {
                break;
            }
            else if (c == '(')
            {
                openParens++;
            }
            else if (c == ')')
            {
                if (openParens > 0) openParens--;
                else excessClosingParens++;
            }
            else if (c == '[' && inQuery && openBrackets + openBraces == 0 &&
                     text.AsSpan(end).StartsWith(OmittedQueryMarker, StringComparison.Ordinal))
            {
                end += OmittedQueryMarker.Length;
                continue;
            }
            else if (c is '[' or '{' && inQuery && openBrackets + openBraces == 0 && end > minEnd && text[end - 1] is ',' or ';')
            {
                if (TryConsumeQueryListContainers(text, urlStart, end, openParens, paramContainerOpen, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int listEnd))
                {
                    paramContainerOpen = text[listEnd - 1] == ']' ? '[' : '{';
                    end = listEnd;
                    continue;
                }
                if (text[end - 1] == ',' &&
                    !TryGetClosedUrlContainerEnd(text, end, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out _))
                {
                    if (c == '[') openBrackets++;
                    else openBraces++;
                    prevContainerNonWs = c;
                    end++;
                    continue;
                }
                break;
            }
            else if (c == '[')
            {
                bool ipv6Host = inAuthority && (end == minEnd || text[end - 1] == '@');
                bool paramSubscript = !inAuthority && end > minEnd && (openBrackets + openBraces > 0 || char.IsAsciiLetterOrDigit(text[end - 1]) || text[end - 1] is '_' or '-' or '.' or ']' or '=');
                if (!ipv6Host && !paramSubscript) break;
                if (paramSubscript && openBrackets + openBraces == 0 &&
                    TryGetClosedUrlContainerEnd(text, end, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int bracketCloseEnd))
                {
                    if (inQuery && text[end - 1] == '=') paramContainerOpen = '[';
                    end = bracketCloseEnd;
                    continue;
                }
                openBrackets++;
                prevContainerNonWs = '[';
            }
            else if (c == ']')
            {
                if (openBrackets == 0) break;
                openBrackets--;
                prevContainerNonWs = ']';
            }
            else if (c == '{')
            {
                bool pathTemplate = !inAuthority && !inQuery && openBrackets + openBraces == 0 && end > minEnd && text[end - 1] == '/';
                bool queryObject = inQuery && end > minEnd && (openBrackets + openBraces > 0 || text[end - 1] is '=' or '?' or '&');
                if (!pathTemplate && !queryObject) break;
                if (openBrackets + openBraces == 0 &&
                    TryGetClosedUrlContainerEnd(text, end, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int braceCloseEnd))
                {
                    if (inQuery) paramContainerOpen = '{';
                    end = braceCloseEnd;
                    continue;
                }
                if (!inQuery) break;
                openBraces++;
                prevContainerNonWs = '{';
            }
            else if (c == '}')
            {
                if (openBraces == 0) break;
                openBraces--;
                prevContainerNonWs = '}';
            }
            else if (openBrackets + openBraces > 0)
            {
                prevContainerNonWs = c;
            }
            end++;
        }
        while (end > minEnd && text[end - 1] is ',' or ';' or '.')
            end--;
        if (urlStart > 0 && text[urlStart - 1] == '(' && excessClosingParens > 0 && end > minEnd && text[end - 1] == ')')
            end--;
        return end;
    }

    static int ScanPastDigestAuthParams(string text, int pos, bool outerRawQuote, bool outerBsQuote, bool outerU0022Quote, bool breakOnRawQuote, bool breakOnBsQuote, bool breakOnU0022Quote)
    {
        int lastParamEnd = pos;
        while (pos < text.Length)
        {
            pos = SkipFoldedWhitespace(text, pos, allowEqualsAssignment: true);
            int nameStart = pos;
            while (pos < text.Length && (char.IsAsciiLetterOrDigit(text[pos]) || text[pos] is '_' or '-' or '.' or '*')) pos++;
            if (pos == nameStart) break;
            while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
            if (pos >= text.Length || text[pos] != '=') break;
            pos = SkipFoldedWhitespace(text, pos + 1);
            if (pos >= text.Length) break;
            if (TryMatchInnerQuoteToken(text, pos, outerRawQuote, outerBsQuote, outerU0022Quote, out int pqLen))
            {
                pos = ScanPastQuotedLiteral(text, pos, pqLen, out _, stopAtDoubleQuote: outerRawQuote && text[pos] == '\'', allowFoldedContinuation: true);
            }
            else
            {
                int valStart = pos;
                while (pos < text.Length)
                {
                    char c = text[pos];
                    if (char.IsWhiteSpace(c) || c is ',' or ';' or '}' or ']' || (breakOnRawQuote && c == '"')) break;
                    if (c == '\\')
                    {
                        if (!TryAdvancePlainBackslashes(text, ref pos, breakOnRawQuote, breakOnBsQuote, breakOnU0022Quote)) break;
                        continue;
                    }
                    pos++;
                }
                if (pos == valStart) break;
            }
            lastParamEnd = pos;
            pos = SkipFoldedWhitespace(text, pos);
            if (pos >= text.Length || text[pos] != ',') break;
            pos++;
        }
        return lastParamEnd;
    }

    static bool TryMatchQuotedKeyAssignment(string text, int pos, out int sepPos)
    {
        sepPos = pos;
        if (!TryMatchQuoteToken(text, pos, out int qLen, allowSingleQuote: true) ||
            !TryReadDecodedKeyName(text, pos + qLen, qLen, out int qKeyEnd, out _))
        {
            return false;
        }
        int qSep = qKeyEnd + qLen;
        while (qSep < text.Length && char.IsWhiteSpace(text[qSep])) qSep++;
        if (qSep >= text.Length || text[qSep] is not (':' or '=')) return false;
        sepPos = qSep;
        return true;
    }

    static bool IsQuotedAssignmentBoundary(string text, int end, int quoteLen) =>
        IsImmediateClosingBoundary(text, end, quoteLen > 1, quoteLen == 6) ||
        IsHorizontalWhitespace(text[end]) || text[end] == '.' ||
        (text[end] is '!' or '?' && (end + 1 == text.Length || char.IsWhiteSpace(text[end + 1])));

    static bool TryReadUnquotedAssignmentSeparator(string text, int pos, out int sepPos, bool atFoldedLineStart = false)
    {
        sepPos = pos;
        int idStart = pos;
        while (pos < text.Length && (char.IsAsciiLetterOrDigit(text[pos]) || text[pos] is '_' or '-' or '.')) pos++;
        if (pos == idStart) return false;
        var keySpan = text.AsSpan(idStart, pos - idStart);
        if (!TryFindAssignmentSeparator(text, pos, out pos, out int afterSubscripts)) return false;
        if (text[pos] == '=' && pos == afterSubscripts && !IsSecretKeyName(keySpan))
        {
            if (pos + 1 < text.Length && text[pos + 1] == '=')
            {
                int pad2 = pos + 2;
                if (pad2 >= text.Length || char.IsWhiteSpace(text[pad2]) || text[pad2] is ',' or ';' or '"' or '\'' or '}' or ']' ||
                    (text[pad2] == '\\' && TryMatchQuoteToken(text, pad2, out _)))
                    return false;
            }
            else
            {
                int valStart = pos + 1;
                while (valStart < text.Length && IsHorizontalWhitespace(text[valStart])) valStart++;
                if (valStart >= text.Length || text[valStart] is '\r' or '\n' or ',' or ';' or '}' or ']')
                    return false;
                if (TryMatchQuoteToken(text, valStart, out int vqLen, allowSingleQuote: true))
                {
                    int vqEnd = ScanPastQuotedLiteral(text, valStart, vqLen, out bool vqClosed);
                    if (!vqClosed || !IsQuotedAssignmentBoundary(text, vqEnd, vqLen))
                        return false;
                    if (IsInterQuoteDelimiterGap(text, valStart + vqLen, vqEnd - vqLen))
                    {
                        if (atFoldedLineStart)
                            return false;
                        if (valStart == pos + 1)
                        {
                            int secondEnd = ScanPastQuotedLiteral(text, vqEnd - vqLen, vqLen, out bool secondClosed);
                            if (secondClosed && IsQuotedAssignmentBoundary(text, secondEnd, vqLen))
                            {
                                _ = ScanPastQuotedLiteral(text, secondEnd - vqLen, vqLen, out bool thirdClosed);
                                if (!thirdClosed)
                                    return false;
                            }
                        }
                    }
                }
                else if (valStart > pos + 1)
                {
                    return false;
                }
            }
        }
        sepPos = pos;
        return true;
    }

    static bool StartsColonAssignment(string text, int pos)
    {
        if (TryMatchQuotedKeyAssignment(text, pos, out int qSepPos))
            return text[qSepPos] == ':';
        return TryReadUnquotedAssignmentSeparator(text, pos, out int sepPos) && text[sepPos] == ':';
    }

    static bool IsInterQuoteDelimiterGap(string text, int innerStart, int innerEnd) =>
        innerStart < innerEnd &&
        text.AsSpan(innerStart, innerEnd - innerStart).Trim() is "," or ";" or ":";

    static bool IsUrlBackslashStop(string text, int pos)
    {
        if (pos + 1 >= text.Length || text[pos + 1] is '"' or 'n' or 'r' or 't' or ' ')
            return true;
        if (pos + 6 > text.Length)
            return false;
        var uSeq = text.AsSpan(pos, 6);
        return uSeq.Equals("\\u0022", StringComparison.OrdinalIgnoreCase) ||
               uSeq.Equals("\\u0020", StringComparison.OrdinalIgnoreCase) ||
               uSeq.Equals("\\u0009", StringComparison.OrdinalIgnoreCase) ||
               uSeq.Equals("\\u000a", StringComparison.OrdinalIgnoreCase) ||
               uSeq.Equals("\\u000d", StringComparison.OrdinalIgnoreCase);
    }

    static bool IsUrlTokenStopAt(string text, int pos, bool stopAtSingleQuote)
    {
        char c = text[pos];
        return char.IsWhiteSpace(c) ||
               c is '"' or '<' or '>' or '|' or '`' or '^' or ']' or '}' ||
               (stopAtSingleQuote && c == '\'' && IsClosingUrlSingleQuote(text, pos)) ||
               (c == '\\' && IsUrlBackslashStop(text, pos));
    }

    static bool IsUrlTerminalAfterPunctuation(string text, int pos, bool allowClosingParen, bool stopAtSingleQuote)
    {
        while (pos < text.Length && text[pos] is ',' or ';' or '.' or ':' or '!' or '?')
            pos++;
        if (pos < text.Length && text[pos] == ')' && allowClosingParen)
        {
            pos++;
            while (pos < text.Length && text[pos] is ',' or ';' or '.' or ':' or '!' or '?')
                pos++;
        }
        return pos >= text.Length || IsUrlTokenStopAt(text, pos, stopAtSingleQuote);
    }

    static bool TryConsumeQueryListContainers(string text, int urlStart, int end, int openParens, char paramContainerOpen, bool stopAtSingleQuote, bool outerRawDoubleQuoted, bool outerEscapedDoubleQuoted, bool outerUnicodeDoubleQuoted, ref Dictionary<int, int>?[]? bracketMemos, out int listEnd)
    {
        listEnd = end;
        if (!TryGetClosedUrlContainerEnd(text, end, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int firstCloseEnd))
            return false;
        if (paramContainerOpen == text[end] && text[end - 1] == ',')
        {
            listEnd = firstCloseEnd;
            return true;
        }
        int probe = firstCloseEnd;
        bool chainedComma = false;
        while (probe + 1 < text.Length && text[probe] == ',' && text[probe + 1] is '[' or '{')
        {
            if (!TryGetClosedUrlContainerEnd(text, probe + 1, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int nextCloseEnd))
            {
                if (text[end - 1] == ',')
                {
                    listEnd = probe;
                    return true;
                }
                return false;
            }
            chainedComma = true;
            probe = nextCloseEnd;
        }
        if (chainedComma && text[end - 1] == ',')
        {
            listEnd = probe;
            return true;
        }
        int semiProbe = probe;
        while (semiProbe + 1 < text.Length && text[semiProbe] is ',' or ';' && text[semiProbe + 1] is '[' or '{')
        {
            if (!TryGetClosedUrlContainerEnd(text, semiProbe + 1, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out int nextSemiEnd))
                return false;
            semiProbe = nextSemiEnd;
        }
        bool wrapped = openParens == 0 && urlStart > 0 && text[urlStart - 1] == '(';
        if (IsUrlTerminalAfterPunctuation(text, semiProbe, wrapped, stopAtSingleQuote) ||
            (text[semiProbe] is ',' or ';' && StartsUrlAdjacentAssignment(text, semiProbe + 1, inQuery: true, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos)))
        {
            return false;
        }
        listEnd = semiProbe;
        return true;
    }

    static void RecordUrlBracketFailure(ref Dictionary<int, int>? dict, List<int> openStack)
    {
        dict ??= new Dictionary<int, int>(openStack.Count);
        foreach (int openPos in openStack)
            dict[openPos] = -1;
    }

    static bool TryGetClosedUrlContainerEnd(string text, int pos, bool stopAtSingleQuote, bool outerRawDoubleQuoted, bool outerEscapedDoubleQuoted, bool outerUnicodeDoubleQuoted, ref Dictionary<int, int>?[]? bracketMemos, out int closeEnd) =>
        TryGetClosedContainerEnd(text, pos, ref bracketMemos, out closeEnd, inUrl: true,
            stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted);

    static bool TryGetClosedContainerEnd(string text, int pos, ref Dictionary<int, int>?[]? bracketMemos, out int closeEnd,
        bool inUrl, bool stopAtSingleQuote = false, bool outerRawDoubleQuoted = false, bool outerEscapedDoubleQuoted = false, bool outerUnicodeDoubleQuoted = false)
    {
        closeEnd = pos;
        if (pos >= text.Length || text[pos] is not ('[' or '{')) return false;
        int qMode = outerUnicodeDoubleQuoted ? 3 : (outerEscapedDoubleQuoted ? 2 : (outerRawDoubleQuoted ? 1 : 0));
        int bMode = (stopAtSingleQuote ? 4 : 0) + qMode;
        var dict = bracketMemos?[bMode];
        if (dict != null && dict.TryGetValue(pos, out int cached))
        {
            closeEnd = cached;
            return cached > 0;
        }

        var openStack = new List<int>(8) { pos };
        char prevNonSpace = text[pos];
        ReadOnlySpan<char> elementQuote = default;
        for (int j = pos + 1; j < text.Length; j++)
        {
            char c = text[j];
            if (IsHorizontalWhitespace(c))
            {
                while (j + 1 < text.Length && IsHorizontalWhitespace(text[j + 1])) j++;
                bool inObject = text[openStack[^1]] == '{';
                if (inUrl && j + 1 < text.Length &&
                    StartsQueryBoundary(text, j + 1, inObject, allowBareKey: inObject && prevNonSpace is '{' or ','))
                    break;
                continue;
            }
            if (c is '[' or '{')
            {
                if (dict != null && dict.TryGetValue(j, out int innerCached))
                {
                    if (innerCached < 0)
                    {
                        RecordUrlBracketFailure(ref bracketMemos![bMode], openStack);
                        return false;
                    }
                    j = innerCached - 1;
                    prevNonSpace = c == '[' ? ']' : '}';
                    continue;
                }
                openStack.Add(j);
                prevNonSpace = c;
                continue;
            }
            if (c is ']' or '}')
            {
                char expectedCloser = text[openStack[^1]] == '[' ? ']' : '}';
                if (c != expectedCloser)
                    break;
                // A matching quote followed by more container data can make this bracket
                // part of the next URL's string. A terminal message quote is outside the URL.
                if (inUrl && prevNonSpace is '"' or '\'' && !elementQuote.IsEmpty &&
                    text.AsSpan(j + 1).StartsWith(elementQuote))
                {
                    int after = j + 1 + elementQuote.Length;
                    if (after < text.Length && (text[after] is ']' or '}' ||
                        (!IsFieldSeparator(text[after]) && !IsUrlTerminalAfterPunctuation(text, after, true, true))))
                        break;
                }
                int popped = openStack[^1];
                openStack.RemoveAt(openStack.Count - 1);
                bracketMemos ??= new Dictionary<int, int>?[8];
                dict = bracketMemos[bMode] ??= new Dictionary<int, int>(8);
                dict[popped] = j + 1;
                if (openStack.Count == 0)
                {
                    closeEnd = j + 1;
                    return true;
                }
                prevNonSpace = c;
                continue;
            }
            bool atElementStart = prevNonSpace is '[' or '{' or ',' or ';' or '=' or ':';
            if (atElementStart && !(c == '\'' && stopAtSingleQuote && IsClosingUrlSingleQuote(text, j)) &&
                TryMatchInnerQuoteToken(text, j, outerRawDoubleQuoted || outerEscapedDoubleQuoted || outerUnicodeDoubleQuoted,
                    outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, out int quoteLen))
            {
                // Within a balanced container a quoted element owns all of its text,
                // including literal URLs. ScanPastUrlToken recovers boundaries if this parse fails.
                int quoteEnd = ScanPastQuotedLiteral(text, j, quoteLen, out bool closed,
                    stopAtDoubleQuote: c == '\'' && outerRawDoubleQuoted);
                if (!closed || (inUrl && OpensEmbeddedQueryElement(text, j + quoteLen, quoteEnd - quoteLen))) break;
                elementQuote = text.AsSpan(j, quoteLen);
                while (quoteEnd < text.Length && IsHorizontalWhitespace(text[quoteEnd])) quoteEnd++;
                if (quoteEnd >= text.Length || text[quoteEnd] is not (',' or ';' or ':' or '=' or ']' or '}')) break;
                j = quoteEnd - 1;
                prevNonSpace = c == '\'' ? '\'' : '"';
                continue;
            }
            if (char.IsWhiteSpace(c) || c is '"' or '\\' or '<' or '>' ||
                (stopAtSingleQuote && c == '\'' && IsClosingUrlSingleQuote(text, j)))
            {
                break;
            }
            prevNonSpace = c;
        }
        bracketMemos ??= new Dictionary<int, int>?[8];
        RecordUrlBracketFailure(ref bracketMemos[bMode], openStack);
        return false;
    }

    static bool StartsUrlAdjacentAssignment(string text, int pos, bool inQuery, bool stopAtSingleQuote, bool outerRawDoubleQuoted, bool outerEscapedDoubleQuoted, bool outerUnicodeDoubleQuoted, ref Dictionary<int, int>?[]? bracketMemos)
    {
        if (pos >= text.Length) return false;
        int sepPos;
        if (TryMatchQuotedKeyAssignment(text, pos, out int qSepPos))
        {
            if (!inQuery || text[pos] != '\'' || text[qSepPos] != '=' || char.IsWhiteSpace(text[qSepPos - 1]))
                return true;
            sepPos = qSepPos;
        }
        else if (!TryReadUnquotedAssignmentSeparator(text, pos, out sepPos))
        {
            return false;
        }
        int valPos = sepPos + 1;
        while (valPos < text.Length && char.IsWhiteSpace(text[valPos])) valPos++;
        if (text[sepPos] == ':' && (!inQuery || valPos > sepPos + 1))
            return true;
        if (valPos >= text.Length) return false;
        if (text[valPos] is '{' or '[')
        {
            return !(inQuery && text[sepPos] == '=' && sepPos + 1 == valPos &&
                     TryGetClosedUrlContainerEnd(text, valPos, stopAtSingleQuote, outerRawDoubleQuoted, outerEscapedDoubleQuoted, outerUnicodeDoubleQuoted, ref bracketMemos, out _));
        }
        if (!TryMatchQuoteToken(text, valPos, out int qLen, allowSingleQuote: true))
            return false;
        bool canConsumeInQuery = inQuery && text[sepPos] == '=' && sepPos + 1 == valPos &&
            ((qLen == 1 && (text[valPos] == '\'' || (!outerRawDoubleQuoted && !outerEscapedDoubleQuoted && !outerUnicodeDoubleQuoted))) ||
             (qLen == 2 && !outerEscapedDoubleQuoted) ||
             (qLen == 6 && !outerUnicodeDoubleQuoted));
        return !canConsumeInQuery;
    }

    static bool StartsNextAssignment(string text, int pos, bool atFoldedLineStart = false)
    {
        while (pos < text.Length && char.IsWhiteSpace(text[pos])) pos++;
        if (pos >= text.Length) return false;
        return TryMatchQuotedKeyAssignment(text, pos, out _) ||
               TryReadUnquotedAssignmentSeparator(text, pos, out _, atFoldedLineStart);
    }

    static bool IsHorizontalWhitespace(char c) => c is not ('\r' or '\n') && char.IsWhiteSpace(c);

    static bool StartsSectionBanner(string text, int pos) =>
        pos + 4 <= text.Length && text.AsSpan(pos, 4).Equals("--- ", StringComparison.Ordinal);

    internal static bool IsDiagnosticFrameLine(string text, int pos = 0)
    {
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        if (pos + 2 >= text.Length || text[pos] is not ('a' or '-' or 'F' or '#'))
            return false;
        int lineEnd = text.AsSpan(pos).IndexOfAny('\r', '\n');
        var line = lineEnd < 0 ? text.AsSpan(pos) : text.AsSpan(pos, lineEnd);
        if (line.StartsWith("at ", StringComparison.Ordinal))
            return line[3..].IndexOfAny(['.', '(', '/', '\\', ':']) >= 0;
        if (line.StartsWith("--- End of ", StringComparison.Ordinal) || line.StartsWith("File \"", StringComparison.Ordinal))
            return true;
        if (line.Length >= 3 && line[0] == '#' && char.IsAsciiDigit(line[1]))
        {
            int d = 2;
            while (d < line.Length && char.IsAsciiDigit(line[d])) d++;
            return d < line.Length && IsHorizontalWhitespace(line[d]);
        }
        return false;
    }

    static bool TrySkipFoldedNewlineToContent(string text, int scan, out int content)
    {
        content = -1;
        while (scan < text.Length && text[scan] is '\r' or '\n')
        {
            int nl = scan + (text[scan] == '\r' && scan + 1 < text.Length && text[scan + 1] == '\n' ? 2 : 1);
            if (nl >= text.Length || !IsHorizontalWhitespace(text[nl]))
                return false;
            int cStart = nl;
            while (cStart < text.Length && IsHorizontalWhitespace(text[cStart])) cStart++;
            if (cStart < text.Length && text[cStart] is '\r' or '\n')
            {
                scan = cStart;
                continue;
            }
            content = cStart;
            return content < text.Length && !IsDiagnosticFrameLine(text, content) && !StartsSectionBanner(text, content);
        }
        return false;
    }

    static int SkipFoldedWhitespace(string text, int pos, bool allowEqualsAssignment = false)
    {
        while (pos < text.Length && IsHorizontalWhitespace(text[pos])) pos++;
        if (TrySkipFoldedNewlineToContent(text, pos, out int content))
        {
            bool blocked = allowEqualsAssignment
                ? StartsColonAssignment(text, content)
                : StartsNextAssignment(text, content, atFoldedLineStart: true);
            if (!blocked)
                pos = content;
        }
        return pos;
    }

    static bool StartsUnquotedSecretAssignment(string text, int pos)
    {
        int idEnd = pos;
        while (idEnd < text.Length && (char.IsAsciiLetterOrDigit(text[idEnd]) || text[idEnd] is '_' or '-' or '.')) idEnd++;
        if (idEnd == pos || !IsSecretKeyName(text.AsSpan(pos, idEnd - pos)))
            return false;
        return TryFindAssignmentSeparator(text, idEnd, out _, out _);
    }

    static bool TryFindQuotedValueStart(string text, int pos, out int valStart)
    {
        int inline = pos;
        while (inline < text.Length && IsHorizontalWhitespace(text[inline])) inline++;
        if (inline < text.Length && text[inline] is not ('\r' or '\n'))
        {
            valStart = inline;
            return text[inline] is not (',' or ';' or '}' or ']') &&
                   !TryMatchQuotedKeyAssignment(text, inline, out _) &&
                   !StartsUnquotedSecretAssignment(text, inline);
        }
        int raw = inline;
        while (raw < text.Length && char.IsWhiteSpace(text[raw])) raw++;
        valStart = raw;
        return raw < text.Length &&
               text[raw] is not (',' or ';' or '}' or ']') &&
               !IsDiagnosticFrameLine(text, raw) &&
               !StartsSectionBanner(text, raw) &&
               !StartsNextAssignment(text, raw, atFoldedLineStart: true);
    }

    static bool TryAdvancePlainBackslashes(string text, ref int pos, bool breakOnRawQuote, bool breakOnBsQuote, bool breakOnU0022Quote)
    {
        int r = 1;
        while (pos + r < text.Length && text[pos + r] == '\\') r++;
        if (pos + r < text.Length && text[pos + r] == '"')
        {
            if ((r & 1) == 0 && breakOnRawQuote) { pos += r; return false; }
            if (r % 4 == 1 && breakOnBsQuote) { pos += r - 1; return false; }
            pos += r + 1;
            return true;
        }
        if (breakOnU0022Quote && (r & 1) == 1 && pos + r + 5 <= text.Length &&
            text.AsSpan(pos + r - 1, 6).Equals("\\u0022", StringComparison.OrdinalIgnoreCase))
        {
            pos += r - 1;
            return false;
        }
        pos += r;
        return true;
    }

    static bool TryMatchInnerQuoteToken(string text, int index, bool outerRawQuote, bool outerBsQuote, bool outerU0022Quote, out int tokenLen)
    {
        if (!TryMatchQuoteToken(text, index, out tokenLen, allowSingleQuote: true))
            return false;
        if ((tokenLen == 1 && text[index] == '"' && outerRawQuote) ||
            (tokenLen == 2 && outerBsQuote) ||
            (tokenLen == 6 && outerU0022Quote))
        {
            tokenLen = 0;
            return false;
        }
        return true;
    }

    static int ScanPastPlainSecretValue(string text, ReadOnlySpan<char> key, int valStart, ref ContainerScanState scanState, int keyQuoteLen, bool stopAtRawQuote = false, bool outerBsQuote = false, bool outerU0022Quote = false, bool singleQuoted = false)
    {
        if (valStart >= text.Length) return text.Length;
        bool outerRawQuote = keyQuoteLen > 1 || stopAtRawQuote;
        bool breakOnRawQuote = keyQuoteLen > 0 || stopAtRawQuote;
        bool breakOnBsQuote = keyQuoteLen > 0 || outerBsQuote;
        bool breakOnU0022Quote = keyQuoteLen > 0 || outerU0022Quote;
        if (TryMatchInnerQuoteToken(text, valStart, outerRawQuote, outerBsQuote, outerU0022Quote, out int vqLen))
        {
            bool stopAtDouble = outerRawQuote && text[valStart] == '\'';
            int end = ScanPastQuotedLiteral(text, valStart, vqLen, out bool closed, stopAtDouble, allowFoldedContinuation: true);
            // If wrapper prose follows a nested field, its opening quote was not
            // the end of the secret. Include that field's value in the replacement.
            int nestedLen = vqLen;
            if (closed && keyQuoteLen == 0 &&
                TryFindQuotedFieldValue(text, valStart + vqLen, end - vqLen, ref nestedLen, out _, out int nestedQuote))
            {
                int nestedEnd = ScanPastQuotedLiteral(text, nestedQuote, nestedLen, out bool nestedClosed, stopAtDouble);
                if (nestedClosed && nestedEnd < text.Length &&
                    !IsSiblingFieldEnd(text, nestedEnd, vqLen, text[valStart] == '\'', ref scanState) &&
                    !TryMatchQuotedKeyAssignment(text, nestedEnd - nestedLen, out _) &&
                    !IsQuotedAssignmentGap(text, nestedQuote + nestedLen, nestedEnd - nestedLen))
                    return nestedEnd;
            }
            return end;
        }

        int p = valStart;
        bool matchedKnownScheme = false;
        foreach (var scheme in AuthSchemePrefixes)
        {
            if (valStart + scheme.Length < text.Length &&
                text.AsSpan(valStart, scheme.Length).Equals(scheme, StringComparison.OrdinalIgnoreCase) &&
                char.IsWhiteSpace(text[valStart + scheme.Length]))
            {
                matchedKnownScheme = true;
                bool isDigest = scheme.Equals("Digest", StringComparison.OrdinalIgnoreCase);
                int afterScheme = SkipFoldedWhitespace(text, valStart + scheme.Length, allowEqualsAssignment: isDigest);
                if (isDigest)
                {
                    int digestEnd = ScanPastDigestAuthParams(text, afterScheme, outerRawQuote, outerBsQuote, outerU0022Quote, breakOnRawQuote, breakOnBsQuote, breakOnU0022Quote);
                    if (digestEnd > afterScheme) return digestEnd;
                }
                if (TryMatchInnerQuoteToken(text, afterScheme, outerRawQuote, outerBsQuote, outerU0022Quote, out int sqLen))
                    return ScanPastQuotedLiteral(text, afterScheme, sqLen, out _, stopAtDoubleQuote: outerRawQuote && text[afterScheme] == '\'', allowFoldedContinuation: true);
                p = afterScheme;
                break;
            }
        }

        if (key.EndsWith("authorization", StringComparison.OrdinalIgnoreCase))
        {
            int k = p;
            int tokensSeen = matchedKnownScheme ? 1 : 0;
            bool firstTokenIsScheme = matchedKnownScheme || (valStart < text.Length && char.IsAsciiLetter(text[valStart]));
            bool inToken = false;
            char prevNonWs = '\0';
            while (k < text.Length)
            {
                if (k > valStart &&
                    (char.IsWhiteSpace(text[k - 1]) || text[k - 1] == '=') &&
                    TryMatchInnerQuoteToken(text, k, outerRawQuote, outerBsQuote, outerU0022Quote, out int q2))
                {
                    if (!inToken)
                    {
                        tokensSeen++;
                        inToken = true;
                        if (tokensSeen == 1) firstTokenIsScheme = false;
                    }
                    k = ScanPastQuotedLiteral(text, k, q2, out _, stopAtDoubleQuote: outerRawQuote && text[k] == '\'', allowFoldedContinuation: true);
                    prevNonWs = text[k - 1];
                    continue;
                }
                char c = text[k];
                if (c is '{' or '[')
                {
                    if (!inToken)
                    {
                        tokensSeen++;
                        inToken = true;
                        if (tokensSeen == 1) firstTokenIsScheme = false;
                    }
                    k = ScanPastEscapedContainer(text, k, keyQuoteLen, ref scanState);
                    prevNonWs = text[k - 1];
                    continue;
                }
                if (c is '\r' or '\n')
                {
                    inToken = false;
                    bool canFold = tokensSeen == 0 ||
                                   (tokensSeen == 1 && firstTokenIsScheme) ||
                                   (!matchedKnownScheme && firstTokenIsScheme && prevNonWs == ',');
                    if (canFold)
                    {
                        int folded = SkipFoldedWhitespace(text, k, allowEqualsAssignment: true);
                        if (folded > k)
                        {
                            k = folded;
                            continue;
                        }
                    }
                    break;
                }
                if (c is ';' or '}' or ']' || (breakOnRawQuote && c == '"')) break;
                if (c == ',')
                {
                    int next = SkipFoldedWhitespace(text, k + 1, allowEqualsAssignment: true);
                    if (next < text.Length && StartsColonAssignment(text, next)) break;
                }
                if (c == '\\')
                {
                    if (!TryAdvancePlainBackslashes(text, ref k, breakOnRawQuote, breakOnBsQuote, breakOnU0022Quote)) break;
                    if (!inToken) { tokensSeen++; inToken = true; }
                    if (tokensSeen == 1) firstTokenIsScheme = false;
                    prevNonWs = text[k - 1];
                    continue;
                }
                if (IsHorizontalWhitespace(c))
                {
                    inToken = false;
                }
                else
                {
                    if (!inToken) { tokensSeen++; inToken = true; }
                    if (tokensSeen == 1 && !(char.IsAsciiLetterOrDigit(c) || c is '-' or '_'))
                        firstTokenIsScheme = false;
                    prevNonWs = c;
                }
                k++;
            }
            while (k > valStart && char.IsWhiteSpace(text[k - 1])) k--;
            return k;
        }
        while (p < text.Length)
        {
            char c = text[p];
            if (c is '{' or '[')
            {
                p = ScanPastEscapedContainer(text, p, keyQuoteLen, ref scanState);
                continue;
            }
            if (p > valStart && text[p - 1] == '=' &&
                TryMatchInnerQuoteToken(text, p, outerRawQuote, outerBsQuote, outerU0022Quote, out int eqQ))
            {
                if (singleQuoted && c == '\'') break;
                p = ScanPastQuotedLiteral(text, p, eqQ, out _, stopAtDoubleQuote: outerRawQuote && text[p] == '\'', allowFoldedContinuation: true);
                continue;
            }
            if (char.IsWhiteSpace(c) || (breakOnRawQuote && c == '"') || (keyQuoteLen > 0 && c is ',' or ';' or '}' or ']')) break;
            if (keyQuoteLen == 0 && c is ',' or ';' && StartsNextAssignment(text, p + 1)) break;
            if (c == '\\')
            {
                if (!TryAdvancePlainBackslashes(text, ref p, breakOnRawQuote, breakOnBsQuote, breakOnU0022Quote)) break;
                continue;
            }
            p++;
        }
        while (p > valStart && char.IsWhiteSpace(text[p - 1])) p--;
        return p;
    }

    static char RootSeparator(ReadOnlySpan<char> path)
    {
        if (path.Length >= 3 && char.IsAsciiLetter(path[0]) && path[1] == ':') path = path[2..];
        return !path.IsEmpty && path[0] is '/' or '\\' ? path[0] : '\0';
    }

    // At the decoding limit keep a literal file index only within a path.
    // A space before the index also needs a path continuation (file [1] copy.log).
    static bool TryFileIndexEnd(string text, int start, ref int cursor, ref int tokenStart, out int end)
    {
        if (!TryPathLabelEnd(text, start, out end)) return false;
        var label = text.AsSpan(start + 1, end - start - 2);
        if (!label.IsEmpty && (text[start] != '[' || !IsShortIndex(label))) return false;

        int before = start;
        while (before > 0 && text[before - 1] == ' ') before--;
        // A space is provisional until a matching separator confirms a
        // multiword directory. Keep scanning forward across adjacent indices.
        int wordStart = tokenStart;
        while (cursor < before)
        {
            char c = text[cursor++];
            if (c == ' ') wordStart = cursor;
            else if (c is '"' or '\'' or ',' or '=' or ';')
            {
                // An assignment can introduce a path (arg=/tmp/...) or be
                // part of a rooted component (/tmp/build=123/...).
                bool rooted = RootSeparator(text.AsSpan(tokenStart, cursor - tokenStart)) != '\0';
                bool startsNewRoot = c is '=' or ';' && RootSeparator(text.AsSpan(cursor)) != '\0';
                bool closesQuote = c is '"' or '\'' && tokenStart > 0 && text[tokenStart - 1] == c &&
                    !char.IsLetterOrDigit(text[cursor]);
                if (!rooted || startsNewRoot || closesQuote || cursor == before)
                    tokenStart = wordStart = cursor;
                // Keep file;v2[1] attached, but separate run.log;info [1].
                else if ((c == '=' && wordStart > tokenStart) || (c == ';' && before < start))
                    wordStart = cursor;
            }
            else if (char.IsWhiteSpace(c) || c == '|')
                tokenStart = wordStart = cursor;
            else if (c == ':') tokenStart = wordStart;
            else if (c is '/' or '\\' && wordStart > tokenStart)
            {
                if (RootSeparator(text.AsSpan(wordStart, cursor - wordStart)) != '\0' ||
                    RootSeparator(text.AsSpan(tokenStart, cursor - tokenStart)) != c)
                    tokenStart = wordStart;
                wordStart = tokenStart;
            }
        }
        tokenStart = wordStart;
        if (tokenStart >= before) return false;
        char separator = RootSeparator(text.AsSpan(tokenStart, before - tokenStart));
        if (separator == '\0') return false;
        if (before == start) return true;
        int suffix = end;
        while (suffix < text.Length && text[suffix] == ' ') suffix++;
        while (suffix < text.Length && (char.IsLetterOrDigit(text[suffix]) || text[suffix] is '-' or '_')) suffix++;
        return suffix < text.Length && (text[suffix] == separator ||
            (text[suffix] == '.' && suffix + 1 < text.Length && char.IsLetterOrDigit(text[suffix + 1])));
    }

    static string ScrubMixedText(string text, ScrubPolicy policy, int depth, List<JsonSpan>? jsonSpans)
    {
        // Keep bracketed parts of paths in the plain gap. Replacing them here
        // would also rewrite still-encoded strings inside embedded JSON.
        string home = policy.SupportHome ?? "";
        int homeStart = home.AsSpan().IndexOfAny('[', '{') >= 0 ? text.IndexOf(home, StringComparison.Ordinal) : -1;
        var profiles = ProfileRootRegex.EnumerateMatches(text);
        int pathCursor = 0, pathTokenStart = 0;
        bool moreProfiles = (policy.FullSensitive || policy.Diagnostic || policy.SupportHome != null) &&
            (text.Contains("users", StringComparison.OrdinalIgnoreCase) || text.Contains("home", StringComparison.OrdinalIgnoreCase)) &&
            profiles.MoveNext();
        JsonContinuation? continuation = null;
        byte[]? utf8 = null;
        int prevCharIdx = 0;
        int bytePos = 0;
        StringBuilder? sb = null;
        int lastEnd = 0;
        var scanState = new ContainerScanState();
        Dictionary<int, int>?[]? urlBracketMemos = null;

        for (int i = 0; i < text.Length; i++)
        {
            if (TryMatchQuoteToken(text, i, out int qLen, allowSingleQuote: true))
            {
                if (TryReadDecodedKeyName(text, i + qLen, qLen, out int qKeyEnd, out var qKey) && IsSecretKeyName(qKey))
                {
                    int sep = qKeyEnd + qLen;
                    while (sep < text.Length && char.IsWhiteSpace(text[sep])) sep++;
                    if (sep < text.Length && text[sep] is ':' or '=')
                    {
                        if (TryFindQuotedValueStart(text, sep + 1, out int valStart))
                        {
                            int valEnd = ScanPastPlainSecretValue(text, qKey, valStart, ref scanState, keyQuoteLen: qLen);
                            if (valEnd > valStart)
                            {
                                i = valEnd - 1;
                                continue;
                            }
                        }
                        i = sep;
                        continue;
                    }
                }
                if (text[i] != '\'')
                    i = ScanPastQuotedLiteral(text, i, qLen, out _, allowFoldedContinuation: true) - 1;
                continue;
            }

            if (text[i] is 'h' or 'H' && TryMatchHttpScheme(text, i, out int urlSchemeLen, out bool singleQuotedUrl))
            {
                i = ScanPastUrlToken(text, i, urlSchemeLen, singleQuotedUrl, ref urlBracketMemos) - 1;
                continue;
            }

            if (char.IsAsciiLetterOrDigit(text[i]) || text[i] is '_' or '-' or '.')
            {
                if (TryMatchPlainSecretAssignment(text, i, ref scanState, out int keyEnd, out int valEnd) ||
                    TryMatchBareAuthScheme(text, i, keyEnd, ref scanState, out _, out _, out valEnd))
                    i = valEnd - 1;
                // A subscript in status[0]= 401 belongs to the field. Splitting
                // [0] out as JSON hides the assignment from the quote scanner.
                else if (keyEnd < text.Length && text[keyEnd] == '[' &&
                         TryFindAssignmentSeparator(text, keyEnd, out _, out int afterSubscripts))
                    i = afterSubscripts - 1;
                else
                    i = keyEnd - 1;
                continue;
            }

            if (text[i] is not ('{' or '[')) continue;

            while (homeStart >= 0 && homeStart + home.Length <= i)
                homeStart = text.IndexOf(home, homeStart + home.Length, StringComparison.Ordinal);
            if (homeStart >= 0 && homeStart <= i)
            {
                i = homeStart + home.Length - 1;
                continue;
            }
            int profileEnd = i;
            while (moreProfiles && profiles.Current.Index < i)
            {
                var root = profiles.Current;
                if (root.Index >= lastEnd)
                {
                    profileEnd = ProfileEnd(text, root.Index, root.Index + root.Length);
                    // Start at the child separator, even for multiword profiles.
                    // A terminal profile cannot supply a prefix for later JSON.
                    pathCursor = pathTokenStart = profileEnd;
                }
                moreProfiles = profiles.MoveNext();
            }
            if (profileEnd > i)
            {
                i = profileEnd - 1;
                continue;
            }

            if (depth > MaxJsonStringDepth && TryFileIndexEnd(text, i, ref pathCursor, ref pathTokenStart, out int fileEnd))
            {
                i = fileEnd - 1;
                continue;
            }

            utf8 ??= Encoding.UTF8.GetBytes(text);
            if (i > prevCharIdx)
            {
                bytePos += Encoding.UTF8.GetByteCount(text.AsSpan(prevCharIdx, i - prevCharIdx));
                prevCharIdx = i;
            }

            if (TryScrubLeadingJson(utf8.AsSpan(bytePos), policy, depth, out int consumedBytes, out var scrubbedSpan, preserveLineBreaks: depth == 0 && jsonSpans == null))
            {
                int spanChars = Encoding.UTF8.GetCharCount(utf8, bytePos, consumedBytes);
                sb ??= new StringBuilder(text.Length);
                if (i > lastEnd)
                {
                    continuation ??= new JsonContinuation(text);
                    continuation.Start = i;
                    continuation.End = i + spanChars;
                    sb.Append(ScrubPlainGap(text.Substring(lastEnd, i - lastEnd), policy, continuation));
                }
                int spanStart = sb.Length;
                sb.Append(scrubbedSpan);
                jsonSpans?.Add(new JsonSpan(spanStart, sb.Length, scrubbedSpan[0]));
                lastEnd = i + spanChars;
                bytePos += consumedBytes;
                prevCharIdx = lastEnd;
                i = lastEnd - 1;
            }
            else
            {
                int advChars = Math.Max(1, Encoding.UTF8.GetCharCount(utf8, bytePos, Math.Min(consumedBytes, utf8.Length - bytePos)));
                i += advChars - 1;
            }
        }

        if (sb == null) return ScrubPlainGap(text, policy);
        if (lastEnd < text.Length)
            sb.Append(ScrubPlainGap(text[lastEnd..], policy));
        return sb.ToString();
    }

    static string ScrubPlainGap(string text, ScrubPolicy policy, JsonContinuation? followingJson = null)
    {
        text = RedactUrlQueries(text, keepOriginAndPath: !policy.FullSensitive);
        var s = ScrubPlainCredentials(text, followingJson);
        if (policy.FullSensitive) s = ApplyNonCredentialScrubs(s);
        else if (policy.Diagnostic && policy.MaskPaths) s = ScrubUserPaths(s, "<user>");
        if (policy.Diagnostic) return SupportIdRegex.Replace(s, "<steam-id>");
        // Mask paths, emails and IDs before encoding. JSON escapes must never be matched as text.
        if (policy.SupportHome is not { } home) return s;
        if (home.Length > 0) s = s.Replace(home, "$HOME", StringComparison.Ordinal);
        s = ScrubUserPaths(s, "[user]");
        if (s.Contains('@')) s = SupportEmailRegex.Replace(s, "[email]");
        return SupportIdRegex.Replace(s, "[Steam ID]");
    }

    static readonly string[] AuthSchemePrefixes = ["Bearer", "Basic", "Digest", "Negotiate", "Token", "ApiKey"];

    static string ScrubUrlUserInfo(string text)
    {
        StringBuilder? sb = null;
        int lastEnd = 0;
        int pos = 0;
        while (pos < text.Length)
        {
            int idx = text.IndexOf("http", pos, StringComparison.OrdinalIgnoreCase);
            if (idx < 0) break;
            if (!TryMatchHttpScheme(text, idx, out int schemeLen, out bool singleQuotedUrl))
            {
                pos = idx + 4;
                continue;
            }
            int authStart = idx + schemeLen;
            int j = authStart;
            int atIdx = -1;
            while (j < text.Length)
            {
                char c = text[j];
                if (char.IsWhiteSpace(c) || c is '/' or '?' or '#' or '"' or '\\' or '{' or '}' or '<' or '>' or '|' or '`' or '^' ||
                    (singleQuotedUrl && c == '\'' && IsClosingUrlSingleQuote(text, j)))
                {
                    break;
                }
                if (c == '@') atIdx = j;
                j++;
            }
            if (atIdx > authStart && atIdx + 1 < j)
            {
                sb ??= new StringBuilder(text.Length);
                if (authStart > lastEnd) sb.Append(text, lastEnd, authStart - lastEnd);
                sb.Append("[redacted-credential]@");
                lastEnd = atIdx + 1;
            }
            pos = j;
        }
        if (sb == null) return text;
        if (lastEnd < text.Length) sb.Append(text, lastEnd, text.Length - lastEnd);
        return sb.ToString();
    }

    static string ScrubPlainCredentials(string text, JsonContinuation? followingJson)
    {
        try
        {
            if (text.Contains('@'))
                text = ScrubUrlUserInfo(text);
            text = ScrubEscapedJsonProps(text);
            text = ScrubPlainSecretAssignments(text, followingJson);
            return HexSecretRegex.Replace(text, "<hex-redacted>");
        }
        catch (RegexMatchTimeoutException)
        {
            return "[redacted-credential]";
        }
    }

    static string RedactUrlQueries(string text, bool keepOriginAndPath)
    {
        StringBuilder? sb = null;
        int lastEnd = 0;
        int pos = 0;
        Dictionary<int, int>?[]? bracketMemos = null;
        while (pos < text.Length)
        {
            int idx = text.IndexOf("http", pos, StringComparison.OrdinalIgnoreCase);
            if (idx < 0) break;
            if (!TryMatchHttpScheme(text, idx, out int schemeLen, out bool singleQuotedUrl))
            {
                pos = idx + 4;
                continue;
            }
            int end = ScanPastUrlToken(text, idx, schemeLen, singleQuotedUrl, ref bracketMemos);
            int qMark = text.IndexOf('?', idx + schemeLen, end - (idx + schemeLen));
            int u3f = text.AsSpan(idx + schemeLen, end - (idx + schemeLen)).IndexOf("\\u003f", StringComparison.OrdinalIgnoreCase);
            if (u3f >= 0)
            {
                int u3fPos = idx + schemeLen + u3f;
                if (qMark < 0 || u3fPos < qMark) qMark = u3fPos;
            }
            if (qMark <= idx + schemeLen)
            {
                pos = end;
                continue;
            }
            sb ??= new StringBuilder(text.Length);
            if (keepOriginAndPath)
            {
                sb.Append(text, lastEnd, qMark - lastEnd).Append('?').Append(OmittedQueryMarker);
            }
            else
            {
                if (idx > lastEnd) sb.Append(text, lastEnd, idx - lastEnd);
                sb.Append("<url-redacted>");
            }
            lastEnd = end;
            pos = end;
        }
        if (sb == null) return text;
        if (lastEnd < text.Length) sb.Append(text, lastEnd, text.Length - lastEnd);
        return sb.ToString();
    }

    static bool IsTerminalControl(int value) => value is '\x1B' or '\x07' or '\u0090' or '\u0098' or (>= '\u009B' and <= '\u009F');

    // Truncated OSC titles/clipboard data are private through end of line.
    // Other control strings need a terminator: ESC P may start Password.
    static readonly Regex TerminalString = new(
        @"(?:\x1B\]|\u009D)[^\r\n\x07\x1B\u009C]*(?:\x07|\x1B\\|\u009C)?|" +
        @"(?:\x1B[PX^_]|\u0090|\u0098|\u009E|\u009F)[^\r\n\x07\x1B\u009C]*(?:\x07|\x1B\\|\u009C)|" +
        @"[\x07\u0090\u0098\u009C-\u009F]", RegexOptions.NonBacktracking);
    static readonly Regex TerminalEscape = new(
        @"(?:\x1B\[|\u009B)[0-?]*[ -/]*[@-~]|\u009B|" +
        // A leading quote, comma, ampersand or slash may be a real field
        // delimiter. Resolve those ambiguous designations with the key below.
        @"\x1B[!#$%()*+][\x21-\x2C/]*[0-~]",
        RegexOptions.NonBacktracking);

    // An intermediate can also be a real key character or field delimiter.
    // Include the entire possible designation in the keep/drop decision.
    static int EscapeEnd(ReadOnlySpan<char> text, int escape)
    {
        int i = escape + 1;
        // ResolveSplitKeys decides whether this designation joins a key.
        if (IsDesignation(text, escape))
            return i + 2;
        while (i < text.Length && text[i] is >= '!' and <= '/') i++;
        return i < text.Length && text[i] is >= '0' and <= '~' ? i + 1 : escape + 1;
    }

    // starts[n] is the latest start of a matching n-character prefix. Merge
    // keep/drop paths after each ESC. Space depends only on the fixed key
    // list, and the number of combinations never enters the running time.
    static int FindEscapedSuffix(ReadOnlySpan<char> token, string key, ref int end)
    {
        Span<int> starts = stackalloc int[key.Length + 1];
        starts.Fill(-1);
        return AdvanceEscapedSuffix(token, key, starts, 0, ref end);
    }

    static int AdvanceEscapedSuffix(ReadOnlySpan<char> token, string key, Span<int> starts, int i, ref int end)
    {
        Span<int> skipped = stackalloc int[starts.Length];
        while (i < end)
        {
            bool optional = token[i] == '\x1B';
            int next;
            if (optional)
            {
                next = EscapeEnd(token[..end], i);
                i++;
                // Preserve the separator if the key is already complete.
                if (i < end && token[i] is '=' or ':' or '>' or ' ' or '"' or '\'' && starts[^1] >= 0)
                {
                    end = i;
                    break;
                }
                starts.CopyTo(skipped);
            }
            else
            {
                int offset = token[i..end].IndexOf('\x1B');
                next = offset < 0 ? end : i + offset;
                // A long literal run (e.g. a hex ID) replaces all prior prefixes.
                i = Math.Max(i, next - key.Length);
            }
            for (; i < next; i++)
            {
                starts[0] = i;
                char current = char.ToLowerInvariant(token[i]);
                for (int n = key.Length; n > 0; n--)
                    starts[n] = starts[n - 1] >= 0 && current == char.ToLowerInvariant(key[n - 1]) ? starts[n - 1] : -1;
            }
            if (optional)
                for (int n = 1; n < starts.Length; n++) starts[n] = Math.Max(starts[n], skipped[n]);
        }
        return starts[^1];
    }

    static bool IsShortKeyFinal(char c) => char.IsAsciiLetterOrDigit(c) || c == '_';

    static int SkipOptionEscapes(ReadOnlySpan<char> text, int offset)
    {
        while (offset < text.Length)
        {
            if (text[offset] != '\x1B')
            {
                if (char.IsAscii(text[offset])) break;
                Rune.DecodeFromUtf16(text[offset..], out var rune, out int width);
                if (!IsKeyMark(rune)) break;
                offset += width;
                continue;
            }
            if (IsDesignation(text, offset)) { offset += 3; continue; }
            offset++;
            if (offset < text.Length && IsShortKeyFinal(text[offset]))
                offset++;
        }
        return offset;
    }

    static int ResolveEscapedToken(Span<char> token, int flag, char following)
    {
        int end = token.Length, start = -1;
        string? match = null;
        foreach (var key in SecretKeySuffixes)
        {
            int found = FindEscapedSuffix(token, key, ref end);
            if (found < 0) continue;
            start = found;
            match = key;
        }

        int used = 0, prefix = 0, from = 0;
        // A literal short-command final before '--' would hide the option
        // even though the token still ends in a recognized secret suffix.
        char separator = end < token.Length ? token[end] : following;
        if (flag >= 0 && flag < start && separator is '=' or ':' or ' ' or '\t')
        {
            int width = token[flag..].StartsWith("--") ? 2 : 1;
            token.Slice(flag, width).CopyTo(token);
            used = width;
            from = SkipOptionEscapes(token[..start], flag + width);
        }
        for (int i = from; i < end; i++)
        {
            if (i == start) prefix = used;
            if (token[i] != '\x1B') token[used++] = token[i];
        }
        if (match != null && !IsSecretKeyName(token[..used]))
        {
            match.AsSpan().CopyTo(token[prefix..]);
            used = prefix + match.Length;
        }
        for (int i = end; i < token.Length; i++)
            if (token[i] != '\x1B') token[used++] = token[i];
        return used;
    }

    static int RemoveTerminalSequences(Span<char> text, Regex pattern)
    {
        int start = 0, used = 0;
        foreach (var match in pattern.EnumerateMatches(text))
        {
            text[start..match.Index].CopyTo(text[used..]);
            used += match.Index - start;
            start = match.Index + match.Length;
        }
        text[start..].CopyTo(text[used..]);
        return used + text.Length - start;
    }

    static bool IsTokenChar(char c) => char.IsAsciiLetterOrDigit(c) || c is '_' or '-' or '.';

    static int StripTerminalEscapes(Span<char> text, bool hasMarks = false, bool keyOnly = false)
    {
        // Preserve BEL/ST long enough to terminate strings, then remove any
        // stray controls before they can split CSI sequences or key tokens.
        bool terminal = text.ContainsAny("\x1B\x07\u0090\u0098\u009B\u009C\u009D\u009E\u009F");
        if (terminal)
        {
            text = text[..RemoveTerminalSequences(text, TerminalString)];
            text = text[..RemoveTerminalSequences(text, TerminalEscape)];
        }
        if (terminal && text.IndexOf("\x1B ") >= 0)
            text = text[..NormalizeKeySpans(text, split: true, keyOnly)];
        if (hasMarks) text = text[..NormalizeKeySpans(text, split: false)];
        if (!terminal || !text.Contains('\x1B')) return text.Length;
        int start = 0, used = 0;
        int offset;
        while ((offset = text[start..].IndexOf('\x1B')) >= 0)
        {
            int first = start + offset, end = first;
            while (first > start && IsTokenChar(text[first - 1])) first--;
            if (first > start && text[first - 1] == '/') first--;
            text[start..first].CopyTo(text[used..]);
            used += first - start;
            int flag = SkipOptionEscapes(text, first);
            if (flag >= text.Length || text[flag] is not ('-' or '/') || !IsOptionBoundary(text[..used]))
                flag = -1;
            if (flag > end && text[flag] == '/') end = flag + 1;
            while (end < text.Length && (IsTokenChar(text[end]) || text[end] == '\x1B'))
                end = text[end] == '\x1B' ? EscapeEnd(text, end) : end + 1;
            int length = ResolveEscapedToken(text[first..end], flag - first, end < text.Length ? text[end] : '\0');
            text.Slice(first, length).CopyTo(text[used..]);
            used += length;
            start = end;
        }
        text[start..].CopyTo(text[used..]);
        return used + text.Length - start;
    }

    static readonly int SuffixStateSize = SecretKeySuffixes.Sum(key => key.Length + 1);
    static readonly HashSet<string> CredentialQualifiers = new(StringComparer.OrdinalIgnoreCase)
    {
        "access", "refresh", "client", "api", "auth", "private", "secret", "bearer", "session", "webhook",
        "oauth", "id", "app", "bot", "user", "service", "account", "signing", "master", "admin", "encryption",
        "csrf", "sync", "reset", "deploy", "upload", "invite", "verify", "registry", "steam", "discord", "github"
    };

    static bool IsDesignation(ReadOnlySpan<char> text, int i) =>
        i >= 0 && i + 2 < text.Length && text[i] == '\x1B' && text[i + 1] == ' ' && text[i + 2] is >= '0' and <= '~';

    // Match the same mixed run as SkipOptionEscapes, working backwards
    // from a confirmed suffix. Never cross a literal space or a delimiter.
    static int BeforeOptionEscapes(ReadOnlySpan<char> prefix)
    {
        int end = prefix.Length;
        while (end > 0)
        {
            if (IsDesignation(prefix, end - 3)) end -= 3;
            else if (end >= 2 && prefix[end - 2] == '\x1B' && IsShortKeyFinal(prefix[end - 1])) end -= 2;
            else if (prefix[end - 1] == '\x1B') end--;
            else if (!char.IsAscii(prefix[end - 1]))
            {
                Rune.DecodeLastFromUtf16(prefix[..end], out var rune, out int width);
                if (!IsKeyMark(rune)) break;
                end -= width;
            }
            else break;
        }
        return end;
    }

    static int QualifierStart(ReadOnlySpan<char> prefix, Span<char> name)
    {
        // Read only the component adjoining the separator. Ignore the same
        // decorations as in the suffix, without enumerating escape combinations.
        int start = prefix.Length, used = name.Length;
        // A version belongs to the qualifier (OAuth2), never to a separate
        // filename after ESC SP. Otherwise retain ambiguous short commands
        // for the matcher: the final letter in "clien ESC t" may be literal.
        int version = BeforeOptionEscapes(prefix);
        if (version > 0 && char.IsAsciiDigit(prefix[version - 1]))
        {
            start = version;
            while (start > 0 && char.IsAsciiDigit(prefix[start - 1])) start--;
        }
        while (start > 0)
        {
            if (IsDesignation(prefix, start - 3)) { start -= 3; continue; }
            Rune.DecodeLastFromUtf16(prefix[..start], out var rune, out int width);
            if (rune.Value == '\x1B' || (rune.IsAscii && char.IsAsciiLetterOrDigit((char)rune.Value)))
                name[--used] = (char)rune.Value;
            else if (!IsKeyMark(rune)) break;
            start -= width;
        }
        name = name[used..];
        if (!name.Contains('\x1B')) return CredentialQualifiers.Contains(name.ToString()) ? start : -1;
        // Resolve short commands independently at each site, just as for
        // the credential suffix. Require the entire component to match.
        foreach (string qualifier in CredentialQualifiers)
        {
            int end = name.Length;
            int found = FindEscapedSuffix(name, qualifier, ref end);
            if (found >= 0 && end == name.Length && SkipOptionEscapes(name[..found], 0) == found)
                return start;
        }
        return -1;
    }

    // Work backwards from the actual suffix. Never bridge arbitrary text
    // (e.g. "23." in "--file ESC 123.ticket") to reach a later match.
    static int SplitKeyStart(ReadOnlySpan<char> prefix, bool option, Span<char> scratch)
    {
        // Consume only contiguous recognized components (e.g. oauth2-client).
        // Reuse the suffix buffer rather than allocating each shrinking prefix.
        while (!prefix.IsEmpty)
        {
            int right = BeforeOptionEscapes(prefix);
            if (right == 0) return option ? 0 : prefix.Length; // '/' lies outside the token.
            bool separator = prefix[right - 1] is '-' or '_' or '.';
            // ESC _ can also be a bare ESC before a literal key separator.
            if (!separator && prefix[right..].IndexOf("\x1B_") < 0) break;
            int start = QualifierStart(prefix[..(separator ? right - 1 : right)], scratch);
            if (start < 0) return separator ? right : prefix.Length;
            prefix = prefix[..start];
        }
        return prefix.Length;
    }

    // Delay joining incomplete fragments until they form a credential. Each
    // complete prefix ends its own scan, even if another key follows the space.
    static int ResolveSplitKeys(Span<char> word, bool assignment, int optionStart, bool hasArgument, bool marked)
    {
        bool option = optionStart >= 0;
        Span<char> buffer = word.Length <= 256 ? stackalloc char[word.Length] : new char[word.Length];
        Span<int> states = stackalloc int[SuffixStateSize];
        states.Fill(-1);
        int used = 0, pending = 0, raw = 0;
        int savedBoundary = -1, savedMatch = -1;
        while (true)
        {
            int gap = word[raw..].IndexOf("\x1B ");
            int boundary = gap < 0 ? word.Length : raw + gap;
            // Keep fragment starts aligned with the source even if removing
            // marks shortens a fragment. Only pending joins replay ESC SP.
            int from = raw == pending ? raw : raw - 2;
            int end = raw + CompactKey(word[raw..boundary], buffer[raw..], keepTerminal: true);
            int offset = 0, match = -1;
            foreach (string key in SecretKeySuffixes)
            {
                int limit = end;
                var starts = states.Slice(offset, key.Length + 1);
                int found = AdvanceEscapedSuffix(buffer[..end], key, starts, from, ref limit);
                if (found >= 0 && (match < 0 || found < match)) match = found;
                offset += starts.Length;
            }

            int tail = match >= 0 ? SkipOptionEscapes(word, boundary) : boundary;
            // A qualifier can itself be a credential ("--secret ESC B-token").
            // The qualifier may itself span designations. Check the whole
            // pending component before treating the next fragment as a value.
            if (match >= 0 && option && tail < word.Length && word[tail] is '-' or '_' or '.' &&
                QualifierStart(word[pending..boundary], buffer) >= 0)
            {
                savedBoundary = boundary;
                savedMatch = match;
                states.Fill(-1);
                match = -1;
            }

            if (match >= 0 || gap < 0)
            {
                // Drop trailing designations only when an assignment, JSON
                // property boundary or separate CLI argument follows them.
                bool last = gap < 0 || (tail == word.Length && (assignment || (option && hasArgument)));
                // If the compound option did not materialize, the text after
                // the last complete key is its argument. Replay it separately.
                if (savedBoundary >= 0 && last && (match < 0 || !(assignment || hasArgument)))
                {
                    boundary = savedBoundary;
                    match = savedMatch;
                    last = false;
                }
                savedBoundary = -1;
                bool key = match >= 0 && (last ? assignment || (option && hasArgument) : option);
                if (key && marked)
                {
                    // The matcher uses compacted offsets. Restore the source offset
                    // within the matching fragment before inspecting its separator.
                    int gapAt = word[pending..match].LastIndexOf("\x1B ");
                    for (int i = gapAt < 0 ? pending : pending + gapAt + 2; i < match;)
                    {
                        Rune.DecodeFromUtf16(word[i..], out var rune, out int width);
                        if (IsKeyMark(rune)) match += width;
                        i += width;
                    }
                }
                int joinFrom = key ? pending + SplitKeyStart(word[pending..match], option, buffer) : boundary;
                // Only discard decoration before a confirmed leading flag. A
                // designation after an ordinary option still separates its argument.
                int first = key && option ? optionStart : pending;
                for (int j = first; j < boundary; j++)
                {
                    if (IsDesignation(word[..boundary], j))
                    {
                        if (j >= joinFrom) j += 2;
                        // A second long option must start at its own boundary.
                        else if (key && option && j + 5 <= match && word[(j + 3)..].StartsWith("--"))
                        {
                            word[used++] = ' ';
                            j += 2;
                        }
                        continue;
                    }
                    word[used++] = word[j];
                }
                if (last) return used;
                word[used++] = ' ';
                pending = boundary + 2;
                option = false;
                states.Fill(-1);
            }
            else word.Slice(boundary, 2).CopyTo(buffer[boundary..]);
            raw = boundary + 2;
        }
    }

    // Resolve spaces before folding marks so that the next key after a
    // retained separator gets its own option boundary and escape scan.
    static int NormalizeKeySpans(Span<char> text, bool split, bool keyOnly = false)
    {
        int used = 0, copied = 0, start = 0;
        bool marked = false, escape = false;
        for (int i = 0; i <= text.Length;)
        {
            // Flush a final candidate that may contain its argument separator.
            Rune rune = default;
            int width = 1;
            if (i < text.Length) Rune.DecodeFromUtf16(text[i..], out rune, out width);
            if (!rune.IsAscii && IsKeyMark(rune))
                marked = true;
            else if (IsTerminalControl(rune.Value))
            {
                escape = true;
                // Include an entire ISO designation, even when it contains
                // punctuation which would otherwise terminate an identifier.
                if (text[i] == '\x1B' && i + 1 < text.Length && text[i + 1] is >= ' ' and <= '/')
                    width = EscapeEnd(text, i) - i;
            }
            else if (split && escape && i < text.Length && text[i] == '/' &&
                     SkipOptionEscapes(text[..i], start) == i && IsOptionBoundary(text[..start]))
            {
                // Keep a Windows option prefix with its leading escapes.
                i++;
                continue;
            }
            else if (i == text.Length || (!IsTokenChar(text[i]) && !(escape && text[i] is '[' or ';')))
            {
                if (split ? escape && text[start..i].IndexOf("\x1B ") >= 0 : marked && i < text.Length)
                {
                    int prefix = start > 0 && text[start - 1] == '/' ? start - 1 : start;
                    int flag = SkipOptionEscapes(text[..i], prefix);
                    bool option = flag < i && text[flag] is '-' or '/' && IsOptionBoundary(text[..prefix]);
                    int after = i < text.Length && text[i] is '"' or '\'' ? i + 1 : i;
                    bool assignment = TryFindAssignmentSeparator(text, after, out int sep, out _) ||
                        (keyOnly && i == text.Length);
                    bool hasArgument = i < text.Length && IsHorizontalWhitespace(text[i]) &&
                        sep < text.Length && !char.IsWhiteSpace(text[sep]);
                    if (split || ((assignment || (option && hasArgument)) && IsDecoratedSecretKey(text[start..i])))
                    {
                        text[copied..start].CopyTo(text[used..]);
                        used += start - copied;
                        if (split)
                        {
                            int optionStart = option ? Math.Max(0, flag - start) : -1;
                            int length = ResolveSplitKeys(text[start..i], assignment, optionStart, hasArgument, marked);
                            text.Slice(start, length).CopyTo(text[used..]);
                            used += length;
                        }
                        else
                        {
                            int length = CompactKey(text[start..i], text[used..], keepTerminal: true);
                            // Folding a mark between ESC and '[' can complete a CSI.
                            used += RemoveTerminalSequences(text.Slice(used, length), TerminalEscape);
                        }
                        copied = i;
                    }
                }
                start = i + width;
                marked = escape = false;
            }
            i += width;
        }
        text[copied..].CopyTo(text[used..]);
        return used + text.Length - copied;
    }

    // Compact in place so log polling can reuse its pooled character buffer.
    internal static int CleanControls(Span<char> text, bool normalizeLines = false)
    {
        int used = 0;
        bool hasMarks = false, terminalPrefix = false;
        for (int i = 0; i < text.Length;)
        {
            Rune.DecodeFromUtf16(text[i..], out var rune, out int consumed);
            i += consumed;
            if (normalizeLines && rune.Value is '\r' or '\t')
            {
                if (rune.Value == '\r' && i < text.Length && text[i] == '\n') i++;
                rune = new Rune(rune.Value == '\t' ? ' ' : '\n');
            }
            else if (rune.Value is '\v' or '\f' or '\u0085' or (>= '\u001C' and <= '\u001F'))
                rune = new Rune(' ');

            // Keep credentials and hex strings intact across non-separator controls.
            if (rune.Value is not ('\r' or '\n' or '\t') && !IsTerminalControl(rune.Value) &&
                Rune.GetUnicodeCategory(rune) is UnicodeCategory.Control or UnicodeCategory.Format)
                continue;
            // Selectors can change the appearance of ordinary text, but are
            // never part of a terminal introducer, parameter or terminator.
            if (terminalPrefix && rune.Value is 0x034F or (>= 0x180B and <= 0x180F) or
                (>= 0xFE00 and <= 0xFE0F) or (>= 0xE0000 and <= 0xE0FFF)) continue;
            terminalPrefix = rune.Value is '\x1B' or '\u009B' ||
                (terminalPrefix && rune.Value is '[' or (>= ' ' and <= '?'));
            if (!rune.IsAscii && IsKeyMark(rune)) hasMarks = true;
            used += rune.EncodeToUtf16(text[used..]);
        }
        return StripTerminalEscapes(text[..used], hasMarks);
    }

    internal static string CleanControls(string value, bool normalizeLines = false)
    {
        if (!value.AsSpan().ContainsAnyExceptInRange(' ', '~')) return value;
        var buffer = value.ToCharArray();
        int length = CleanControls(buffer.AsSpan(), normalizeLines);
        return new string(buffer, 0, length);
    }

    static string NormalizeControlChars(string value) => CleanControls(value, normalizeLines: true).Trim();

    static string FlattenNewlines(string s, List<JsonSpan> jsonSpans)
    {
        if (!s.Contains('\n')) return s;
        var sb = new StringBuilder(s.Length);
        int spanIdx = 0;
        for (int i = 0; i < s.Length; i++)
        {
            while (spanIdx < jsonSpans.Count && jsonSpans[spanIdx].Start == i)
            {
                var sp = jsonSpans[spanIdx];
                int delta = sb.Length - sp.Start;
                jsonSpans[spanIdx] = sp with { Start = sp.Start + delta, End = sp.End + delta };
                spanIdx++;
            }
            if (s[i] == '\n')
            {
                while (i + 1 < s.Length && s[i + 1] == '\n') i++;
                if (sb.Length > 0) sb.Append(' ');
            }
            else
            {
                sb.Append(s[i]);
            }
        }
        while (sb.Length > 0 && sb[^1] == ' ') sb.Length--;
        return sb.ToString();
    }

    internal static string ScrubUserPaths(string s, string marker)
    {
        if (!s.Contains("users", StringComparison.OrdinalIgnoreCase) && !s.Contains("home", StringComparison.OrdinalIgnoreCase))
            return s;

        StringBuilder? output = null;
        int copied = 0;
        foreach (var root in ProfileRootRegex.EnumerateMatches(s))
        {
            int start = root.Index + root.Length;
            int end = ProfileEnd(s, root.Index, start);
            if (end == start) continue;
            (output ??= new StringBuilder(s.Length)).Append(s, copied, start - copied).Append(marker);
            copied = end;
        }
        return output?.Append(s, copied, s.Length - copied).ToString() ?? s;
    }

    // A flat path label can include spaces, but cannot cross a path
    // separator, quoted JSON member or nested container.
    static bool TryPathLabelEnd(string text, int start, out int end)
    {
        end = start + 1;
        while (end < text.Length && text[end] is not ('/' or '\\' or '"' or ':' or
            '[' or ']' or '{' or '}' or '\r' or '\n')) end++;
        if (end == text.Length || text[end] != (text[start] == '[' ? ']' : '}')) return false;
        end++;
        return true;
    }

    static int ProfileWordEnd(string text, int start, bool lookingForChild = false)
    {
        int end = start;
        while (end < text.Length)
        {
            char c = text[end];
            if (c is '[' or '{')
            {
                if (!TryPathLabelEnd(text, end, out int afterLabel)) break;
                end = afterLabel;
                continue;
            }
            if (char.IsWhiteSpace(c) || c is '/' or '\\' or '"' or ':' or '=' or '|') break;
            // Once a terminal boundary is saved, punctuation can still belong
            // to a directory name. Quotes, fields and line breaks still stop us.
            if (!lookingForChild && c is ';' or ',' or ')' or ']' or '}') break;
            if (c == '\'')
            {
                // A single or doubled apostrophe joins letters in a name. Leave
                // a closing quote or a terminal possessive outside the mask.
                int next = end + 1;
                if (next < text.Length && text[next] == '\'') next++;
                if (end == start || !char.IsLetter(text[end - 1]) || next == text.Length || !char.IsLetter(text[next])) break;
                if (text[next] is 's' or 'S' && (next + 1 == text.Length || !char.IsLetterOrDigit(text[next + 1]))) break;
                end = next;
            }
            end++;
        }
        return end;
    }

    static readonly HashSet<string> DiagnosticLabels = new(StringComparer.OrdinalIgnoreCase)
    {
        "status", "reason", "detail", "details", "error", "err", "code", "message", "msg", "cause",
        "result", "exit", "exitcode", "state", "phase", "step", "mode", "retry", "attempt", "timeout",
        "duration", "elapsed", "count", "bytes", "size", "hash", "sha256", "pid", "tid", "line", "errno",
        "hresult", "http", "url", "host", "port", "source", "target", "action", "event", "type", "kind",
        "level", "category", "context", "info", "note", "warning", "warn", "fatal", "exception", "crash"
    };

    static readonly HashSet<string> ProfileProtocolTokens = new(StringComparer.Ordinal)
    {
        "HTTP", "HTTPS", "TLS", "SSL", "QUIC", "SPDY", "GRPC", "RTSP", "SIP", "SSH", "FTP", "SMTP",
        "IMAP", "POP3", "WS", "WSS", "MQTT", "AMQP", "SMB", "NFS", "TCP", "UDP", "DNS",
        "DTLS", "RDP", "SCTP", "SNMP", "LDAP", "LDAPS", "NTLM", "KERBEROS", "SOCKS", "SOCKS4", "SOCKS5",
        "STUN", "TURN", "ICE", "WEBRTC", "TFTP", "SFTP", "FTPS", "SMTPS", "IMAPS", "POP3S", "COAP", "COAPS",
        "XMPP", "IRC", "NNTP", "WEBDAV", "SOAP", "ICMP", "ICMPV6", "IGMP", "BGP", "OSPF", "DHCP", "NTP",
        "PTP", "RADIUS", "DIAMETER", "TACACS", "SYSLOG", "NETBIOS", "WINRM", "WSMAN", "RPC", "MSRPC", "DCERPC",
        "CIFS", "AFP", "ISCSI", "H2", "H3", "IPV4", "IPV6", "WARC", "SRTP", "RTCP", "RTP"
    };

    static bool StartsSeparateProfileToken(string text, int word, int end, char? labelSeparator, bool singleQuoted)
    {
        if (end == text.Length) return false;
        if (text[end] == '=') return true;
        // ProfileWordEnd stops at the colon in any scheme:// or drive prefix.
        if (text[end] == ':')
            return (end + 1 < text.Length && text[end + 1] is '/' or '\\') ||
                DiagnosticLabels.Contains(text[word..end]);
        if (text[end] is not ('/' or '\\')) return false;
        if (labelSeparator.HasValue && text[end] != labelSeparator) return true;
        if (!TryReadProfileDiagnostic(text, word, end, singleQuoted, out int tail)) return false;

        int httpCursor = tail;
        int status = text.AsSpan(word, end - word) is "HTTP" or "HTTPS" ? ReadHttpStatus(text, ref httpCursor) : 0;
        bool allowErrorPair = status >= 400;

        // A spaced suffix can still be part of the child directory (10.0 (old)/log).
        // Skip complete diagnostic tokens, but keep looking for a child separator.
        int nextWord = tail;
        for (int i = tail; i < text.Length; i++)
        {
            char c = text[i];
            if (c is '\r' or '\n' || (!singleQuoted && c is '=' or ';' or '|' or '"' or ':')) break;
            // Allow O'Brien and Users' Data, but stop at the path's closing quote.
            if (c == '\'')
            {
                if (singleQuoted && i + 1 < text.Length && text[i + 1] == '\'')
                {
                    i++;
                    continue;
                }
                if (i == nextWord || !char.IsLetterOrDigit(text[i - 1])) break;
                if (singleQuoted && (i + 1 == text.Length || !char.IsLetterOrDigit(text[i + 1]))) break;
                continue;
            }
            if (char.IsWhiteSpace(c)) nextWord = i + 1;
            else if (c is '/' or '\\')
            {
                if (i == nextWord || (labelSeparator.HasValue && c != labelSeparator)) return true;
                while (nextWord < i && text[nextWord] is '(' or '[' or '{') nextWord++;
                if (nextWord == i) return false;
                if (!TryReadProfileDiagnostic(text, nextWord, i, singleQuoted, out int after) &&
                    !TryReadDiagnosticRatio(text, nextWord, i, singleQuoted, out after))
                {
                    if (status == 0 || !TryReadHttpToken(text, httpCursor, nextWord, i, allowErrorPair, singleQuoted, out after))
                        return false;
                    // Only the first HTTP token can be a free-form error pair.
                    // A media type may still follow it, but a child path may not.
                    allowErrorPair = false;
                    httpCursor = after;
                }
                i = after - 1;
            }
        }
        return true;
    }

    static bool IsDiagnosticPunctuation(char c) =>
        c is ',' or ';' or ':' or '.' or '!' or '?' or ')' or ']' or '}' or '"' or '\'';

    static readonly HashSet<string> RateUnits = new(StringComparer.OrdinalIgnoreCase)
    {
        "B", "KB", "MB", "GB", "TB", "PB", "KiB", "MiB", "GiB", "TiB", "Kbit", "Mbit", "Gbit",
        "kbps", "mbps", "gbps", "op", "ops", "req", "reqs", "pkt", "pkts", "msg", "msgs", "tx", "rx",
        "ms", "us", "ns", "s", "m", "km", "mi", "ft", "px", "fps", "frame", "frames", "tick", "ticks",
        "call", "calls", "row", "rows", "item", "items", "byte", "bytes", "bit", "bits", "err", "errs", "ev", "events"
    };

    static bool IsRateNumerator(string text, int word, int slash)
    {
        int unit = word;
        while (unit < slash && char.IsAsciiDigit(text[unit])) unit++;
        if (unit > word && unit + 1 < slash && text[unit] == '.' && char.IsAsciiDigit(text[unit + 1]))
        {
            unit++;
            while (unit < slash && char.IsAsciiDigit(text[unit])) unit++;
        }
        return RateUnits.Contains(text[unit..slash]);
    }

    static bool TryReadDiagnosticRatio(string text, int word, int slash, bool singleQuoted, out int end)
    {
        end = slash + 1;
        if (text[slash] != '/' || end == text.Length) return false;
        if (char.IsAsciiDigit(text[end]))
        {
            if (slash - word > 9 || text.AsSpan(word, slash - word).ContainsAnyExceptInRange('0', '9')) return false;
            while (end < text.Length && char.IsAsciiDigit(text[end])) end++;
            if (end - slash - 1 > 9) return false;
        }
        else
        {
            while (end < text.Length && char.IsAsciiLetter(text[end])) end++;
            var unit = text.AsSpan(slash + 1, end - slash - 1);
            if (unit is "s" or "sec" or "ms" or "us" or "ns" or "min" or "hr" or "h" or "op" or "req" or "frame" or "tick")
            {
                if (!IsRateNumerator(text, word, slash)) return false;
            }
            else if (text.AsSpan(word, end - word) is not ("N/A" or "n/a" or "I/O" or "i/o" or "R/W" or "r/w" or
                     "R/O" or "r/o" or "W/O" or "w/o" or "C/O" or "c/o")) return false;
        }
        return TryFinishDiagnostic(text, singleQuoted, ref end);
    }

    static readonly HashSet<string> MediaTypes = new(StringComparer.OrdinalIgnoreCase)
    {
        "application", "audio", "example", "font", "haptics", "image", "message", "model", "multipart", "text", "video"
    };

    static int ReadHttpStatus(string text, ref int cursor)
    {
        while (cursor < text.Length && IsHorizontalWhitespace(text[cursor])) cursor++;
        if (text.Length - cursor < 4 || !IsHorizontalWhitespace(text[cursor + 3]) ||
            !int.TryParse(text.AsSpan(cursor, 3), NumberStyles.None, CultureInfo.InvariantCulture, out int status) ||
            status is < 100 or > 599) return 0;
        cursor += 3;
        return status;
    }

    static bool TryReadHttpToken(string text, int cursor, int word, int slash, bool allowErrorPair,
        bool singleQuoted, out int end)
    {
        end = slash + 1;
        if (text[slash] != '/' || word <= cursor) return false;
        var prefix = text.AsSpan(cursor, word - cursor);
        char close = prefix[^1] switch { '(' => ')', '[' => ']', '{' => '}', _ => '\0' };
        if (close != '\0') prefix = prefix[..^1];
        foreach (char c in prefix)
            if (!IsHorizontalWhitespace(c) && !char.IsAsciiLetter(c)) return false;
        for (int i = word; i < slash; i++)
            if (!char.IsAsciiLetter(text[i])) return false;

        if (MediaTypes.Contains(text[word..slash]))
        {
            if (end == text.Length || !char.IsAsciiLetterOrDigit(text[end])) return false;
            while (end < text.Length && (char.IsAsciiLetterOrDigit(text[end]) || text[end] is '.' or '+' or '-')) end++;
            if (!TrySkipMediaParameters(text, close, singleQuoted, ref end)) return false;
            if (close != '\0')
                while (end < text.Length && IsHorizontalWhitespace(text[end])) end++;
        }
        else
        {
            // A free-form pair such as missing/page is only diagnostic for errors.
            if (!allowErrorPair) return false;
            while (end < text.Length && char.IsAsciiLetter(text[end])) end++;
            if (end == slash + 1) return false;
        }
        if (close != '\0' && (end == text.Length || text[end] != close)) return false;
        return TryFinishDiagnostic(text, singleQuoted, ref end);
    }

    static bool IsDiagnosticFieldChar(char c) => char.IsAsciiLetterOrDigit(c) || c is '_' or '-' or '.';

    static bool IsMediaProseTail(string text, int name, int end, bool singleQuoted)
    {
        if (end == text.Length || text[end] is '\r' or '\n') return true;
        if (end == name)
            return singleQuoted && text[end] == '\'' && (end + 1 == text.Length || text[end + 1] != '\'');
        if (!char.IsWhiteSpace(text[end]) && !IsDiagnosticPunctuation(text[end])) return false;

        // A spaced assignment or a child separator still belongs to the path.
        for (int i = end; i < text.Length && text[i] is not ('\r' or '\n'); i++)
        {
            if (text[i] is '=' or '/' or '\\') return false;
            if (singleQuoted && text[i] == '\'')
            {
                if (i + 1 == text.Length || text[i + 1] != '\'') break;
                i++;
            }
        }
        return true;
    }

    static bool TrySkipMediaParameters(string text, char close, bool singleQuoted, ref int end)
    {
        while (true)
        {
            // Leave trailing whitespace for the path scan unless a parameter follows.
            int semi = end;
            while (semi < text.Length && IsHorizontalWhitespace(text[semi])) semi++;
            if (semi == text.Length || text[semi] != ';') return true;
            end = semi + 1;
            while (end < text.Length && IsHorizontalWhitespace(text[end])) end++;
            int name = end;
            while (end < text.Length && IsDiagnosticFieldChar(text[end])) end++;
            if (end == name || end == text.Length || text[end] != '=')
            {
                if (close != '\0' || !IsMediaProseTail(text, name, end, singleQuoted)) return false;
                end = semi;
                return true;
            }
            end++;
            if (end < text.Length && text[end] == '"')
            {
                end++;
                while (end < text.Length && text[end] is not ('"' or '/' or '\\' or '\r' or '\n')) end++;
                if (end == text.Length || text[end] != '"') return false;
                end++;
            }
            else
            {
                int value = end;
                while (end < text.Length && (IsDiagnosticFieldChar(text[end]) || text[end] is ':' or '+')) end++;
                if (end == value) return false;
            }
        }
    }

    static bool TryFinishDiagnostic(string text, bool singleQuoted, ref int end)
    {
        bool fieldDelimiter = false, stopLookahead = false;
        while (end < text.Length && IsDiagnosticPunctuation(text[end]))
        {
            char c = text[end];
            if (singleQuoted && c == '\'')
            {
                if (end + 1 < text.Length && text[end + 1] == '\'') break;
                end = text.Length;
                return true;
            }
            end++;
            fieldDelimiter |= c is ',' or ';' or ':' or ')' or ']' or '}' or '"' or '\'';
            stopLookahead |= c is ';' or '"' or '\'';
        }
        if (end < text.Length && !char.IsWhiteSpace(text[end]))
        {
            // A compact field can follow a closing delimiter without whitespace.
            if (!fieldDelimiter) return false;
            int key = end;
            while (end < text.Length && IsDiagnosticFieldChar(text[end])) end++;
            if (end == key || end == text.Length || text[end] != '=') return false;
            stopLookahead = true;
        }
        if (stopLookahead && !singleQuoted) end = text.Length;
        return true;
    }

    static bool TryReadProfileDiagnostic(string text, int word, int end, bool singleQuoted, out int tail)
    {
        tail = text.Length;
        if (text[end] != '/' || end + 1 >= text.Length || !char.IsAsciiDigit(text[end + 1])) return false;

        // Dates and protocol versions must end at a clause boundary. A further
        // path separator or a suffix such as "-rc1" belongs to a child directory.
        var token = text.AsSpan(word, end - word);
        int after = end + 2;
        if (token.Length <= 4 && !token.ContainsAnyExceptInRange('0', '9'))
        {
            if (after < text.Length && char.IsAsciiDigit(text[after])) after++;
            if (after < text.Length && text[after] == '/')
            {
                int lastPart = ++after;
                while (after < text.Length && char.IsAsciiDigit(text[after])) after++;
                if (after - lastPart is < 1 or > 4) return false;
            }
        }
        else
        {
            if (!token.StartsWith("X-", StringComparison.Ordinal) && !ProfileProtocolTokens.Contains(text[word..end]))
                return false;
            while (after < text.Length && (char.IsAsciiDigit(text[after]) ||
                (text[after] == '.' && after + 1 < text.Length && char.IsAsciiDigit(text[after + 1])))) after++;
        }
        tail = after;
        return TryFinishDiagnostic(text, singleQuoted, ref tail);
    }

    enum ProfileLabel { None, Name, Index, NeedsChild, Separate }

    static bool IsShortIndex(ReadOnlySpan<char> index) =>
        index.Length is > 0 and <= MaxShortNumberDigits && !index.ContainsAnyExceptInRange('0', '9');

    static ProfileLabel ClassifyProfileLabel(string text, int start, int end, char separator, bool singleQuoted)
    {
        // Validate just the bracketed token, leaving sentence punctuation outside.
        var utf8 = Encoding.UTF8.GetBytes(text, start, end - start);
        if (!HasValidJsonOpening(utf8)) return ProfileLabel.Name;
        var reader = new Utf8JsonReader(utf8);
        try { if (!reader.Read() || !reader.TrySkip()) return ProfileLabel.Name; }
        catch (JsonException) { return ProfileLabel.Name; }

        // Only a single short unsigned index can join two parts of a name.
        // Keep long IDs and multi-value arrays available to the JSON writer.
        var index = text.AsSpan(start + 1, end - start - 2).Trim();
        if (text[start] != '[' || !IsShortIndex(index) || end == text.Length) return ProfileLabel.Separate;
        if (text[end] != ' ') return ProfileLabel.NeedsChild;

        int word = end + 1;
        while (word < text.Length && text[word] == ' ') word++;
        if (word == text.Length) return ProfileLabel.Separate;
        if (text[word] is '[' or '{') return ProfileLabel.NeedsChild;
        if (!char.IsLetterOrDigit(text[word])) return ProfileLabel.Separate;
        int next = ProfileWordEnd(text, word);
        var name = text.AsSpan(word, next - word);
        if (!char.IsLetterOrDigit(text[next - 1]) || StartsSeparateProfileToken(text, word, next, separator, singleQuoted) ||
            name.Equals("failed", StringComparison.OrdinalIgnoreCase))
            return ProfileLabel.Separate;
        return ProfileLabel.Index;
    }

    static int ProfileEnd(string text, int root, int start)
    {
        int end = ProfileWordEnd(text, start);
        if (end == start || end == text.Length || text[end] != ' ') return end;

        int firstEnd = end;
        while (root > 0 && IsHorizontalWhitespace(text[root - 1])) root--;
        bool singleQuoted = root > 0 && text[root - 1] == '\'';
        bool quoted = singleQuoted || (root > 0 && text[root - 1] == '"');
        int terminalEnd = -1;
        var label = ProfileLabel.None;
        while (end < text.Length && text[end] == ' ')
        {
            int word = end + 1;
            while (word < text.Length && text[word] == ' ') word++;
            if (word < text.Length && text[word] is '[' or '{' && TryPathLabelEnd(text, word, out int labelEnd))
            {
                label = ClassifyProfileLabel(text, word, labelEnd, text[start - 1], singleQuoted);
                if (label == ProfileLabel.Separate) return terminalEnd >= 0 ? terminalEnd : end;
                if (label == ProfileLabel.NeedsChild && terminalEnd < 0) terminalEnd = end;
            }
            int next = ProfileWordEnd(text, word, lookingForChild: terminalEnd >= 0);
            if (next == word) break;
            // Only a space between [1] and the next word makes the slash
            // ambiguous. Attached [1]-Doe/logs accepts mixed separators.
            char? labelSeparator = label == ProfileLabel.Index ? text[start - 1] : null;
            if (StartsSeparateProfileToken(text, word, next, labelSeparator, singleQuoted))
                return terminalEnd >= 0 ? terminalEnd : end;
            // An unknown word before a colon may be part of the profile.
            if (next < text.Length && text[next] == ':') return terminalEnd >= 0 ? terminalEnd : next;
            if (terminalEnd < 0 && !quoted && text.AsSpan(word, next - word) is "failed") terminalEnd = end;
            end = next;
        }

        // A child path confirms the segment. At a terminal boundary, allow
        // spaces in standalone paths and field values, but retain inline prose.
        if (end < text.Length && text[end] is '/' or '\\') return end;
        if (terminalEnd >= 0) return terminalEnd;
        return label != ProfileLabel.None || root == 0 || text[root - 1] is '\r' or '\n' or '"' or '\'' or '=' or ':' or '(' or '[' or '{' or ',' or ';' or '|'
            ? end : firstEnd;
    }

    static string ApplyNonCredentialScrubs(string s)
    {
        try
        {
            if (s.Contains("7656119", StringComparison.Ordinal))
                s = SteamIdRegex.Replace(s, "<steam-id>");
            s = ScrubUserPaths(s, "<user>");
            if (s.Contains('@'))
                s = DiscordMentionRegex.Replace(s, "at-mention");
            if (s.Contains(".json", StringComparison.OrdinalIgnoreCase) || s.Contains("account-snapshot", StringComparison.OrdinalIgnoreCase))
                s = AccountFileRegex.Replace(s, "[account-redacted]");
            return s;
        }
        catch (RegexMatchTimeoutException)
        {
            return "[redacted]";
        }
    }

    static string TruncateJsonStringLiteral(string decoded, int maxLength)
    {
        if (maxLength < 2) return "";
        var sb = new StringBuilder(Math.Min(maxLength, decoded.Length + 2));
        sb.Append('"');
        int budget = maxLength - 2;
        for (int i = 0; i < decoded.Length && budget > 0;)
        {
            int step = (i + 1 < decoded.Length && char.IsHighSurrogate(decoded[i]) && char.IsLowSurrogate(decoded[i + 1])) ? 2 : 1;
            var enc = JsonEncodedText.Encode(decoded.AsSpan(i, step), JavaScriptEncoder.UnsafeRelaxedJsonEscaping).ToString();
            if (enc.Length > budget) break;
            sb.Append(enc);
            budget -= enc.Length;
            i += step;
        }
        sb.Append('"');
        return sb.ToString();
    }

    static string TruncatePreservingJson(string s, int maxLength, List<JsonSpan> jsonSpans)
    {
        foreach (var span in jsonSpans)
        {
            if (span.End <= maxLength) continue;
            if (span.Start >= maxLength) break;
            int avail = maxLength - span.Start;
            var prefix = s[..span.Start];
            return span.Kind switch
            {
                '{' => avail >= 18 ? prefix + "{\"truncated\":true}" : avail >= 2 ? prefix + "{}" : prefix,
                '[' => avail >= 2 ? prefix + "[]" : prefix,
                '"' => prefix + TruncateJsonStringLiteral(span.DecodedString ?? "", avail),
                '0' => prefix + TruncateJsonNumberPrefix(s.AsSpan(span.Start, avail)),
                _ => prefix
            };
        }
        int cut = maxLength;
        if (cut > 0 && cut < s.Length && char.IsHighSurrogate(s[cut - 1]) && char.IsLowSurrogate(s[cut]))
            cut--;
        return s[..cut];
    }

    static string TruncateJsonNumberPrefix(ReadOnlySpan<char> numPrefix)
    {
        int len = numPrefix.Length;
        while (len > 0 && !char.IsAsciiDigit(numPrefix[len - 1])) len--;
        return numPrefix[..len].ToString();
    }

    /// <summary>Strips Steam IDs, Bearer/auth tokens, hex secrets, Discord @everyone/@here mentions, URL queries, account capture files, and OS user home paths.</summary>
    public static string ScrubSensitiveText(string? value, int maxLength = 240) =>
        ScrubSingleLine(value, maxLength, new(FullSensitive: true));

    // Human-readable exports also mask non-Steam 17-digit identifiers.
    internal static string ScrubDiagnosticText(string? value, int maxLength, bool keepUrl = false, bool maskPaths = true) =>
        ScrubSingleLine(value, maxLength, new(FullSensitive: !keepUrl, Diagnostic: true, MaskPaths: maskPaths));

    static string ScrubSingleLine(string? value, int maxLength, ScrubPolicy policy)
    {
        if (string.IsNullOrWhiteSpace(value) || maxLength <= 0) return "";
        var normalized = NormalizeControlChars(value);
        if (normalized.Length == 0) return "";
        var jsonSpans = new List<JsonSpan>(2);
        var s = FlattenNewlines(ScrubStructuredOrPlain(normalized, policy, depth: 0, jsonSpans), jsonSpans);
        return s.Length <= maxLength ? s : TruncatePreservingJson(s, maxLength, jsonSpans);
    }

    static string SanitizeToken(string? value, int maxLength)
    {
        if (string.IsNullOrWhiteSpace(value)) return "unknown";
        var clean = Regex.Replace(ScrubDiagnosticText(value, int.MaxValue), @"[^A-Za-z0-9._+-]", "");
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

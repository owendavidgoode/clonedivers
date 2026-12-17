using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

public enum CrashKind
{
    Clean,
    HarmlessQuit,
    OutOfVram,
    ModMismatch,
    MissingLinuxNetwork,
    UnexpectedCrash,
    NoSession,
    AssistedStop,
    UnconfirmedExit
}

public sealed record StepDownSuggestion(bool ShouldSuggest, string? SuggestedTierId, string? Reason)
{
    public static implicit operator bool(StepDownSuggestion suggestion) => suggestion.ShouldSuggest;
}

public sealed record CrashTriageResult(
    CrashKind Kind,
    int? ExitCode,
    string Summary,
    string? RecommendedAction,
    bool SuggestStepDown,
    string? SuggestedTierId,
    bool ShouldUploadCrash,
    IReadOnlyList<string> RelevantLogLines,
    string? SessionId = null,
    DateTimeOffset? CompletedUtc = null)
{
    internal bool ResultLocked { get; init; }
}

/// <summary>
/// Reads result.json and a bounded 64 KB tail of modloader.log (symlink-safe) to classify
/// the last game session in plain English and advise automatic performance step-downs.
/// </summary>
public static class CrashTriage
{
    public const int MaxLogTailBytes = 64 * 1024;
    public const int HellForgeStopExitCode = unchecked((int)0xB7520003);
    public const double LowFpsThreshold = 35.0;
    public const string HarmlessQuitMessage = "Known game-exit fault — check the mission result.";

    internal static bool HasEngineCrashLine(string line) =>
        line.Contains("Access violation", StringComparison.OrdinalIgnoreCase) ||
        line.Contains("Crash report", StringComparison.OrdinalIgnoreCase) ||
        line.Contains("[Crash]", StringComparison.OrdinalIgnoreCase) ||
        line.Contains("c0000005", StringComparison.OrdinalIgnoreCase);

    static readonly Regex QuitCrashLine = new(
        @"helldivers2\.exe\+0x0*626296\b",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    internal static bool HasKnownQuitLocation(string line) => QuitCrashLine.IsMatch(line);

    static readonly Regex NativeExceptionCode = new(
        @"\b(?:0x)?(c[0-9a-f]{7})\b",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    internal static bool HasKnownQuitFault(string line) => HasKnownQuitLocation(line) &&
        // The documented exit fault is an access violation, not every exception here.
        !NativeExceptionCode.Matches(line).Any(match =>
            !match.Groups[1].Value.Equals("c0000005", StringComparison.OrdinalIgnoreCase));

    static readonly Regex VramFaultPattern = new(
        @"(DXGI_ERROR_DEVICE_HUNG|DXGI_ERROR_DEVICE_REMOVED|DXGI_ERROR_DEVICE_RESET|device\s+hung|device\s+removed|" +
        @"out\s+of\s+video\s+memory|out\s+of\s+vram|insufficient\s+vram|0x887a0005|0x887a0006|" +
        @"(?:D3D12|DXGI)[^\r\n]{0,80}(?:hung|oom|E_OUTOFMEMORY|0x8007000e|out\s+of\s+memory|failed|fault|removed|crash)|" +
        @"(?:E_OUTOFMEMORY|0x8007000e)[^\r\n]{0,80}(?:D3D12|DXGI)|" +
        @"(?:\+0x0*|\b)700AFB\b)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    static readonly Regex ModMismatchPattern = new(
        @"(\bALAMO041\b|mod(?:list)?\s+mismatch|incompatible\s+mod\s+list|host\s+mod\s+mismatch)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    static readonly Regex MissingPastaPattern = new(
        @"(\bpasta\b[^\r\n]{0,80}(?:missing|not\s+found|unavailable|install\b|required|no\s+such\s+file)|" +
        @"(?:missing|not\s+found|install|requires?)\s+[^\r\n]{0,40}\b(?:pasta|passt)\b|" +
        @"\bpasst\b[^\r\n]{0,80}(?:missing|not\s+found|unavailable|install\b|required))",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    public static StepDownSuggestion ShouldSuggestStepDownFromFps(double? avgFps, string? currentTierId)
    {
        if (avgFps is not { } fps || !double.IsFinite(fps) || fps <= 0d || fps >= LowFpsThreshold)
            return new(false, null, null);

        var next = PerformanceTierAdvisor.NextLowerTier(currentTierId);
        if (next == null)
            return new(false, null, null);

        var tierDef = PerformanceTierAdvisor.GetTier(next);
        return new(
            ShouldSuggest: true,
            SuggestedTierId: next,
            Reason: $"Average frame rate was {fps:0.#} FPS (< 35 FPS). Stepping down to {tierDef.DisplayName} lowers GPU load.");
    }

    public static CrashTriageResult AnalyzeLastSession(string? installRoot, HellForgeStatus? status, string? currentTierId = null)
    {
        var statusHints = string.Join("\n", new[] { status?.LastFailure, status?.LastNotice, status?.CompatibilityProblem }
            .Where(s => !string.IsNullOrWhiteSpace(s)));

        var sessionDir = FindSessionDirectory(installRoot, status?.RunFolder);
        // A startup prerequisite notice is useful when no session evidence exists yet.
        if (sessionDir == null && MissingPastaPattern.IsMatch(statusHints))
        {
            return new(
                Kind: CrashKind.MissingLinuxNetwork,
                ExitCode: null,
                Summary: "Linux network isolation tool 'passt' (pasta) is missing.",
                RecommendedAction: "Run: sudo apt install passt",
                SuggestStepDown: false,
                SuggestedTierId: null,
                ShouldUploadCrash: false,
                RelevantLogLines: ExtractRelevantLines([statusHints]));
        }

        if (sessionDir == null)
        {
            if (!string.IsNullOrWhiteSpace(status?.LastFailure))
            {
                if (ModMismatchPattern.IsMatch(status.LastFailure))
                    return BuildModMismatch(null, [status.LastFailure], null, null);
                if (VramFaultPattern.IsMatch(status.LastFailure))
                    return BuildOutOfVram(null, currentTierId, [status.LastFailure], null, null);

                return new(
                    Kind: CrashKind.UnexpectedCrash,
                    ExitCode: null,
                    Summary: "Last session reported an unexpected error.",
                    RecommendedAction: "Run Verify & Repair or copy the Discord support report if this repeats.",
                    SuggestStepDown: false,
                    SuggestedTierId: null,
                    ShouldUploadCrash: true,
                    RelevantLogLines: ExtractRelevantLines([status.LastFailure]));
            }

            return new(
                Kind: CrashKind.NoSession,
                ExitCode: null,
                Summary: "No session record is available yet.",
                RecommendedAction: null,
                SuggestStepDown: false,
                SuggestedTierId: null,
                ShouldUploadCrash: false,
                RelevantLogLines: []);
        }

        var sessionId = Path.GetFileName(sessionDir);
        var (exitCode, completedUtc, resultText, evidence, cleanupFailed) = ReadResultJson(sessionDir, out bool resultLocked);
        var logLines = ReadBoundedModloaderEvidence(sessionDir);
        var engineLines = ReadBoundedEngineLogTail(sessionDir);
        var allSessionLines = logLines.Count > 0 && engineLines.Count > 0
            ? logLines.Concat(engineLines).ToList()
            : (logLines.Count > 0 ? logLines : engineLines);
        bool hasCrashDump = HasCrashDumpFile(sessionDir);
        bool hasEngineCrashLine = engineLines.Any(HasEngineCrashLine);
        bool hasModloaderCrashLine = logLines.Any(l => l.Contains(" crash: ", StringComparison.OrdinalIgnoreCase));
        bool hasNativeCrash = evidence?.Fault == true || hasCrashDump || hasEngineCrashLine || hasModloaderCrashLine ||
            (exitCode is { } nativeExit && (uint)nativeExit >= 0xC0000000u);
        var combinedText = string.Join("\n", new[] { statusHints, resultText, string.Join("\n", allSessionLines) }
            .Where(s => !string.IsNullOrWhiteSpace(s)));

        // 1. Missing Linux pasta / passt network helper
        if (!hasNativeCrash && MissingPastaPattern.IsMatch(combinedText))
        {
            return new(
                Kind: CrashKind.MissingLinuxNetwork,
                ExitCode: exitCode,
                Summary: "Linux network isolation tool 'passt' (pasta) is missing.",
                RecommendedAction: "Install passt with: sudo apt install passt",
                SuggestStepDown: false,
                SuggestedTierId: null,
                ShouldUploadCrash: false,
                RelevantLogLines: ExtractRelevantLines(allSessionLines.Count > 0 ? allSessionLines : [combinedText]),
                SessionId: sessionId,
                CompletedUtc: completedUtc);
        }

        // 2. Co-op mod mismatch (ALAMO041)
        if (!hasNativeCrash && ModMismatchPattern.IsMatch(combinedText))
        {
            return BuildModMismatch(exitCode, allSessionLines.Count > 0 ? allSessionLines : [combinedText], sessionId, completedUtc);
        }

        // 3. Out of VRAM / D3D12 device hung / 700AFB (check before exitCode==0 so sandboxed GPU hangs with wrapper exit 0 are caught)
        if (VramFaultPattern.IsMatch(combinedText))
        {
            return BuildOutOfVram(exitCode, currentTierId, allSessionLines.Count > 0 ? allSessionLines : [combinedText], sessionId, completedUtc);
        }

        // A zero game exit cannot certify that the runner restored the session.
        // Keep native faults and assisted stops distinct from cleanup errors.
        if (!hasNativeCrash && cleanupFailed && exitCode is 0 or HellForgeStopExitCode)
        {
            bool assisted = evidence?.Assisted == true;
            return new(assisted ? CrashKind.AssistedStop : CrashKind.UnconfirmedExit, exitCode,
                assisted ? "Forge intervened during shutdown and reported incomplete session cleanup."
                         : "HellForge reported incomplete session cleanup.",
                "Open Session details before launching again.", false, null, false, [], sessionId, completedUtc);
        }

        // Preserve the runner stop separately. A forced end does not establish a crash or a clean quit.
        if (!hasNativeCrash && exitCode is 0 or HellForgeStopExitCode && evidence is { Assisted: true } or { Unconfirmed: true })
        {
            return new(evidence.Assisted ? CrashKind.AssistedStop : CrashKind.UnconfirmedExit,
                exitCode, evidence.Assisted ? ForgeExitEvidence.AssistedMessage : ForgeExitEvidence.UnconfirmedMessage,
                null, false, null, false, [], sessionId, completedUtc);
        }
        if (exitCode == 0 && !hasNativeCrash)
        {
            return new(
                Kind: CrashKind.Clean,
                ExitCode: exitCode ?? 0,
                Summary: "Last session exited cleanly.",
                RecommendedAction: null,
                SuggestStepDown: false,
                SuggestedTierId: null,
                ShouldUploadCrash: false,
                RelevantLogLines: [],
                SessionId: sessionId,
                CompletedUtc: completedUtc);
        }

        // 5. Harmless documented quit-time crash (helldivers2.exe+0x626296, exit 1)
        if (status?.Build == HellForgePack.SupportedBuild &&
            (exitCode == 1 || exitCode == 0 || exitCode == null) && IsHarmlessQuitCrash(allSessionLines, status.LastNotice))
        {
            return new(
                Kind: CrashKind.HarmlessQuit,
                ExitCode: exitCode ?? 1,
                Summary: HarmlessQuitMessage,
                RecommendedAction: null,
                SuggestStepDown: false,
                SuggestedTierId: null,
                ShouldUploadCrash: false,
                RelevantLogLines: ExtractRelevantLines(allSessionLines),
                SessionId: sessionId,
                CompletedUtc: completedUtc);
        }

        // A sharing violation is not crash evidence. Keep any independent
        // failure above and let the next idle poll retry this specific run.
        if (resultLocked && !hasNativeCrash && string.IsNullOrWhiteSpace(status?.LastFailure) &&
            status?.LastStatus is not ("failed" or "cleanup_failed"))
            return new(CrashKind.UnconfirmedExit, null, "The session result is temporarily locked.",
                "Check Session details again shortly.", false, null, false, [], sessionId) { ResultLocked = true };

        // 6. Other non-zero or crash-dumped unexpected crash
        var codeLabel = exitCode is { } code && code != 0
            ? ((uint)code >= 0x10000u ? $"exit 0x{(uint)code:X8}" : $"exit {code}")
            : (hasCrashDump ? "crash dump recorded" : "abnormal exit");
        var freezeReported = allSessionLines.Any(line => line.Contains(
            "freeze: the game's clock has not moved", StringComparison.OrdinalIgnoreCase));
        return new(
            Kind: CrashKind.UnexpectedCrash,
            ExitCode: exitCode,
            Summary: $"Helldivers 2 closed unexpectedly ({codeLabel})." +
                (freezeReported ? " This session also recorded a game-clock freeze." : ""),
            RecommendedAction: "Run Verify & Repair if files changed, or share the Discord report for help.",
            SuggestStepDown: false,
            SuggestedTierId: null,
            ShouldUploadCrash: true,
            RelevantLogLines: ExtractRelevantLines(allSessionLines.Count > 0 ? allSessionLines : [combinedText]),
            SessionId: sessionId,
            CompletedUtc: completedUtc);
    }

    static CrashTriageResult BuildOutOfVram(
        int? exitCode,
        string? currentTierId,
        IReadOnlyList<string> lines,
        string? sessionId,
        DateTimeOffset? completedUtc)
    {
        var nextTier = PerformanceTierAdvisor.NextLowerTier(currentTierId);
        if (nextTier != null)
        {
            var nextDef = PerformanceTierAdvisor.GetTier(nextTier);
            return new(
                Kind: CrashKind.OutOfVram,
                ExitCode: exitCode,
                Summary: $"GPU ran out of video memory or hung (D3D12) — try stepping down to {nextDef.DisplayName}.",
                RecommendedAction: $"Switch Performance Tier to {nextDef.DisplayName} ({nextDef.MappedPackTexture}) to cut GPU memory pressure.",
                SuggestStepDown: true,
                SuggestedTierId: nextTier,
                ShouldUploadCrash: true,
                RelevantLogLines: ExtractRelevantLines(lines),
                SessionId: sessionId,
                CompletedUtc: completedUtc);
        }

        return new(
            Kind: CrashKind.OutOfVram,
            ExitCode: exitCode,
            Summary: "GPU ran out of video memory or hung (D3D12) even on Ultra Potato.",
            RecommendedAction: "Lower in-game Helldivers 2 texture/render scale settings and close background GPU apps.",
            SuggestStepDown: false,
            SuggestedTierId: null,
            ShouldUploadCrash: true,
            RelevantLogLines: ExtractRelevantLines(lines),
            SessionId: sessionId,
            CompletedUtc: completedUtc);
    }

    static CrashTriageResult BuildModMismatch(
        int? exitCode,
        IReadOnlyList<string> lines,
        string? sessionId,
        DateTimeOffset? completedUtc) =>
        new(
            Kind: CrashKind.ModMismatch,
            ExitCode: exitCode,
            Summary: "Co-op mod mismatch (ALAMO041) — squad gameplay mods are out of sync.",
            RecommendedAction: "Click Verify & Repair and confirm everyone shows the same Squad Match Code.",
            SuggestStepDown: false,
            SuggestedTierId: null,
            ShouldUploadCrash: false,
            RelevantLogLines: ExtractRelevantLines(lines),
            SessionId: sessionId,
            CompletedUtc: completedUtc);

    static bool IsHarmlessQuitCrash(IReadOnlyList<string> logLines, string? statusNotice)
    {
        bool sawQuitOffset = statusNotice != null && HasKnownQuitFault(statusNotice);
        foreach (var line in logLines)
        {
            var marker = line.IndexOf(" crash: ", StringComparison.OrdinalIgnoreCase);
            if (marker >= 0)
            {
                var crashPart = line[(marker + 8)..];
                if (HasKnownQuitFault(crashPart))
                {
                    sawQuitOffset = true;
                }
                else if (!crashPart.StartsWith("fail-fast about to end the game", StringComparison.OrdinalIgnoreCase))
                {
                    // Another distinct crash address was logged in the same session.
                    return false;
                }
            }
            else if (HasKnownQuitFault(line))
            {
                sawQuitOffset = true;
            }
            else if (HasEngineCrashLine(line))
            {
                // A known exit address cannot explain a separate/unattributed engine fault.
                return false;
            }
        }
        return sawQuitOffset;
    }

    static string? FindSessionDirectory(string? installRoot, string? reportedRun)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return null;
        try
        {
            var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
            var logs = Path.Combine(root, "logs");
            var sessions = Path.Combine(logs, "sessions");
            FileSafety.RejectLink(root);
            FileSafety.RejectLink(logs);
            FileSafety.RejectLink(sessions);
            if (!Directory.Exists(sessions)) return null;

            // An explicit session is authoritative. Never substitute a newer
            // folder if that run has gone missing or belongs elsewhere.
            if (!string.IsNullOrWhiteSpace(reportedRun))
            {
                if (!Path.IsPathFullyQualified(reportedRun)) return null;
                var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(reportedRun));
                if (!string.Equals(Path.GetDirectoryName(folder), sessions, PlatformPaths.Comparison) ||
                    !Guid.TryParseExact(Path.GetFileName(folder), "N", out _)) return null;
                FileSafety.RejectLink(folder);
                return Directory.Exists(folder) ? folder : null;
            }

            string? bestFolder = null;
            DateTimeOffset bestStamp = DateTimeOffset.MinValue;

            foreach (var dir in new DirectoryInfo(sessions).EnumerateDirectories())
            {
                if (dir.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
                var resultFile = Path.Combine(dir.FullName, "result.json");
                DateTimeOffset stamp = dir.LastWriteTimeUtc;
                try
                {
                    if (File.Exists(resultFile) && (File.GetAttributes(resultFile) & FileAttributes.ReparsePoint) == 0 &&
                        new FileInfo(resultFile).Length <= 1024 * 1024)
                    {
                        using var doc = ReadSessionResult(resultFile);
                        if (doc.RootElement.ValueKind == JsonValueKind.Object &&
                            doc.RootElement.TryGetProperty("completedUtc", out var comp) &&
                            comp.ValueKind == JsonValueKind.String &&
                            DateTimeOffset.TryParse(comp.GetString(), out var parsedUtc))
                        {
                            stamp = parsedUtc;
                        }
                        else
                        {
                            stamp = File.GetLastWriteTimeUtc(resultFile);
                        }
                    }
                }
                catch { }

                if (bestFolder == null || stamp >= bestStamp)
                {
                    bestStamp = stamp;
                    bestFolder = dir.FullName;
                }
            }

            return bestFolder;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
        {
            return null;
        }
    }

    internal static int? ParseSessionExitCode(JsonElement json)
    {
        if (json.ValueKind != JsonValueKind.Object) return null;
        int? fallbackZero = null;
        if (json.TryGetProperty("exitCode", out var codeEl))
        {
            if (TryParseExitElement(codeEl, out var parsed))
            {
                if (parsed != 0) return parsed;
                fallbackZero = 0;
            }
        }
        if (json.TryGetProperty("gameExitCode", out var gameCodeEl) && TryParseExitElement(gameCodeEl, out var gameCode))
        {
            if (gameCode != 0) return gameCode;
            fallbackZero = 0;
        }
        if (json.TryGetProperty("sandboxExit", out var sbEl) && sbEl.ValueKind == JsonValueKind.Object)
        {
            if (sbEl.TryGetProperty("exitCode", out var sbCodeEl) && TryParseExitElement(sbCodeEl, out var sbCode))
            {
                if (sbCode != 0) return sbCode;
                fallbackZero = 0;
            }
            if (sbEl.TryGetProperty("signal", out var sigEl) && sigEl.ValueKind == JsonValueKind.Number &&
                sigEl.TryGetInt32(out var sig) && sig > 0 && sig <= int.MaxValue - 128)
                return 128 + sig;
        }
        return fallbackZero;
    }

    static bool TryParseExitElement(JsonElement el, out int code)
    {
        code = 0;
        if (el.ValueKind == JsonValueKind.Number)
        {
            if (el.TryGetInt32(out code)) return true;
            if (el.TryGetUInt32(out var unsignedCode))
            {
                code = unchecked((int)unsignedCode);
                return true;
            }
        }
        if (el.ValueKind == JsonValueKind.String && el.GetString() is { Length: > 0 } text)
        {
            var trimmed = text.Trim();
            if (trimmed.StartsWith("0x", StringComparison.OrdinalIgnoreCase) &&
                uint.TryParse(trimmed[2..], System.Globalization.NumberStyles.HexNumber, System.Globalization.CultureInfo.InvariantCulture, out var hex))
            {
                code = unchecked((int)hex);
                return true;
            }
            if (int.TryParse(trimmed, System.Globalization.NumberStyles.Integer, System.Globalization.CultureInfo.InvariantCulture, out code))
                return true;
            if (uint.TryParse(trimmed, System.Globalization.NumberStyles.Integer, System.Globalization.CultureInfo.InvariantCulture, out var unsignedCode))
            {
                code = unchecked((int)unsignedCode);
                return true;
            }
        }
        return false;
    }

    // Status polls re-read the last session. Keep BOM detection and replacement
    // decoding, but don't allocate a large UTF-16 string for every result.
    internal static JsonDocument ReadSessionResult(string path)
    {
        using var reader = new StreamReader(path);
        var length = reader.BaseStream.Length;
        if (length > 1024 * 1024) throw new JsonException("Session result is too large.");
        // Supported encodings produce at most one UTF-16 unit per source byte.
        var chars = System.Buffers.ArrayPool<char>.Shared.Rent((int)length);
        try
        {
            int count = reader.ReadBlock(chars, 0, (int)length);
            if (reader.Peek() != -1) throw new IOException("Session result changed during the read.");
            // The character overload copies into the document's own UTF-8 storage.
            return JsonDocument.Parse(chars.AsMemory(0, count));
        }
        finally { System.Buffers.ArrayPool<char>.Shared.Return(chars, clearArray: true); }
    }

    static (int? ExitCode, DateTimeOffset? CompletedUtc, string RawSummary, ForgeExitEvidence.Evidence? Exit,
        bool CleanupFailed) ReadResultJson(string sessionDir, out bool resultLocked)
    {
        resultLocked = false;
        var path = Path.Combine(sessionDir, "result.json");
        try
        {
            FileSafety.RejectLink(sessionDir);
            FileSafety.RejectLink(path);
            if (!File.Exists(path) || new FileInfo(path).Length > 1024 * 1024)
                return (null, null, "", null, false);

            using var doc = ReadSessionResult(path);
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
                return (null, null, "", null, false);

            int? exitCode = ParseSessionExitCode(doc.RootElement);
            var evidence = ForgeExitEvidence.Read(sessionDir, doc.RootElement);
            if (exitCode is null or 0 or HellForgeStopExitCode && evidence.FinalCode is not null and not 0)
                exitCode = evidence.FinalCode;

            DateTimeOffset? completedUtc = null;
            if (doc.RootElement.TryGetProperty("completedUtc", out var compEl) &&
                compEl.ValueKind == JsonValueKind.String &&
                DateTimeOffset.TryParse(compEl.GetString(), out var dt))
                completedUtc = dt;

            var summaryBuilder = new StringBuilder();
            foreach (var key in new[] { "error", "failure", "message", "status", "cleanupError", "gameExitCode", "sandboxDomainState" })
            {
                if (doc.RootElement.TryGetProperty(key, out var val) && val.ValueKind == JsonValueKind.String && val.GetString() is { Length: > 0 } str)
                    summaryBuilder.AppendLine($"{key}: {str}");
            }

            return (exitCode, completedUtc, summaryBuilder.ToString(), evidence,
                ForgeExitEvidence.CleanupProblem(doc.RootElement) != null);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidDataException)
        {
            resultLocked = OperatingSystem.IsWindows() && e is IOException &&
                e.HResult is unchecked((int)0x80070020) or unchecked((int)0x80070021);
            return (null, null, "", null, false);
        }
    }

    public static IReadOnlyList<string> ReadBoundedModloaderTail(string sessionDir) =>
        SquadReportClient.ScrubMultilineLines(ReadBoundedModloaderEvidence(sessionDir)).Select(SanitizeLogLine).ToList();

    // Classify the bounded original text before display truncation can hide a fault.
    // Raw evidence stays internal; report lines are sanitized in ExtractRelevantLines.
    internal static IReadOnlyList<string> ReadBoundedModloaderEvidence(string sessionDir)
    {
        string? logPath = null;
        try
        {
            FileSafety.RejectLink(sessionDir);
            var gameDir = Path.Combine(sessionDir, "game");
            if (Directory.Exists(gameDir))
            {
                FileSafety.RejectLink(gameDir);
                var candidate = Path.Combine(gameDir, "modloader.log");
                if (File.Exists(candidate))
                {
                    FileSafety.RejectLink(candidate);
                    logPath = candidate;
                }
            }

            if (logPath == null)
            {
                var directCandidate = Path.Combine(sessionDir, "modloader.log");
                if (File.Exists(directCandidate))
                {
                    FileSafety.RejectLink(directCandidate);
                    logPath = directCandidate;
                }
            }

            if (logPath == null) return [];

            using var stream = new FileStream(logPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var start = Math.Max(0L, stream.Length - MaxLogTailBytes);
            stream.Position = start;
            using var reader = new StreamReader(stream, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
            if (start > 0) _ = reader.ReadLine(); // Discard partial leading line

            var lines = new List<string>();
            while (reader.ReadLine() is { } line)
            {
                if (!string.IsNullOrWhiteSpace(line))
                    lines.Add(line);
            }
            return lines;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            return [];
        }
    }

    static bool HasCrashDumpFile(string sessionDir)
    {
        try
        {
            FileSafety.RejectLink(sessionDir);
            foreach (var sub in new[] { sessionDir, Path.Combine(sessionDir, "game"), Path.Combine(sessionDir, "game", "userdata") })
            {
                if (!Directory.Exists(sub)) continue;
                FileSafety.RejectLink(sub);
                foreach (var dmp in Directory.EnumerateFiles(sub, "crash-*.dmp"))
                {
                    FileSafety.RejectLink(dmp);
                    return true;
                }
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        return false;
    }

    internal static IReadOnlyList<string> FindEngineLogCandidates(string sessionDir)
    {
        FileSafety.RejectLink(sessionDir);
        var candidates = new List<string>();
        var engineDir = Path.Combine(sessionDir, "engine-logs");
        if (Directory.Exists(engineDir))
        {
            FileSafety.RejectLink(engineDir);
            candidates.AddRange(Directory.EnumerateFiles(engineDir, "*.txt").OrderBy(p => p, StringComparer.Ordinal));
        }
        var userLogs = Path.Combine(sessionDir, "game", "userdata", "logs");
        if (candidates.Count == 0 && Directory.Exists(userLogs))
        {
            FileSafety.RejectLink(userLogs);
            candidates.AddRange(Directory.EnumerateFiles(userLogs, "*console*.txt").OrderBy(p => p, StringComparer.Ordinal));
        }
        return candidates;
    }

    internal static IReadOnlyList<string> ReadBoundedEngineLogTail(string sessionDir)
    {
        var lines = new List<string>();
        AnyEngineLogLine(sessionDir, line => { lines.Add(line); return false; });
        return lines;
    }

    // A console can still be rotating after exit. A sharing failure must not
    // suppress an independent sibling or expand the two-file selection.
    internal static bool AnyEngineLogLine(string sessionDir, Func<string, bool> matches)
    {
        IReadOnlyList<string> candidates;
        try { candidates = FindEngineLogCandidates(sessionDir); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { return false; }

        foreach (var file in candidates.TakeLast(2))
        {
            try
            {
                FileSafety.RejectLink(file);
                using var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                var start = Math.Max(0L, stream.Length - MaxLogTailBytes);
                stream.Position = start;
                using var reader = new StreamReader(stream, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
                if (start > 0) _ = reader.ReadLine();
                while (reader.ReadLine() is { } line)
                {
                    if (!string.IsNullOrWhiteSpace(line) && matches(line)) return true;
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
        return false;
    }

    static readonly Regex RelevantDiagnosticRegex = new(
        @"(\bcrash:|freeze: (?:the game's clock has not moved|thread\b)|(?<![A-Za-z])(?:errors?|faults?|fail(?:ed|ure|s|ing)?|hung)(?![A-Za-z])|exceptions?(?![A-Za-z])|\bout\s+of\s+memory\b|\b(?:pasta|passt)\b)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.Compiled);

    internal static bool IsRelevantDiagnosticLine(string line) =>
        HasEngineCrashLine(line) ||
        HasKnownQuitLocation(line) ||
        NativeExceptionCode.IsMatch(line) ||
        VramFaultPattern.IsMatch(line) ||
        ModMismatchPattern.IsMatch(line) ||
        RelevantDiagnosticRegex.IsMatch(line);

    internal sealed class PreselectedLogLines(IEnumerable<string> items) : List<string>(items);

    internal static IReadOnlyList<string> SelectDiagnosticLines(IReadOnlyList<string> lines, int maxLines, bool preserveAllNonFrames = false)
    {
        if (maxLines <= 0 || lines.Count == 0) return [];
        var blocks = new List<List<string>>();
        List<string>? currentBlock = null;
        bool isFrame = SquadReportClient.IsDiagnosticFrameLine(lines[0]);
        for (int idx = 0; idx < lines.Count; idx++)
        {
            string line = lines[idx];
            bool nextIsFrame = idx + 1 < lines.Count && SquadReportClient.IsDiagnosticFrameLine(lines[idx + 1]);
            if (isFrame)
            {
                currentBlock?.Add(line);
            }
            else if (preserveAllNonFrames || IsRelevantDiagnosticLine(line) || nextIsFrame)
            {
                currentBlock = [line];
                blocks.Add(currentBlock);
            }
            else
            {
                currentBlock = null;
            }
            isFrame = nextIsFrame;
        }

        if (blocks.Count == 0)
            return lines.Count <= maxLines ? lines : lines.TakeLast(maxLines).ToList();

        var chosen = new List<(List<string> Block, int Count)>();
        int remaining = maxLines;
        for (int i = blocks.Count - 1; i >= 0 && remaining > 0; i--)
        {
            int take = Math.Min(blocks[i].Count, remaining);
            chosen.Add((blocks[i], take));
            remaining -= take;
        }

        var result = new List<string>(maxLines - remaining);
        for (int i = chosen.Count - 1; i >= 0; i--)
        {
            var (block, count) = chosen[i];
            for (int j = 0; j < count; j++)
                result.Add(block[j]);
        }
        return result;
    }

    static IReadOnlyList<string> ExtractRelevantLines(IReadOnlyList<string> allLines, int maxLines = 8)
    {
        if (allLines.Count == 0) return [];
        var scrubbed = SquadReportClient.ScrubMultilineLines(allLines);
        return new PreselectedLogLines(SelectDiagnosticLines(scrubbed, maxLines).Select(SanitizeLogLine));
    }

    public static string SanitizeLogLine(string line)
    {
        if (string.IsNullOrWhiteSpace(line)) return "";
        var clean = Regex.Replace(line, @"[\r\n\t\p{C}]+", " ").Trim();
        clean = SquadReportClient.ScrubCredentials(clean);
        clean = Regex.Replace(clean, @"(?i)([A-Z]:[\\/]+Users[\\/]+)[^\\/\s""']+", "$1<user>");
        clean = Regex.Replace(clean, @"(?i)(/(?:home|Users)/)[^/\s""']+", "$1<user>");
        clean = Regex.Replace(clean, @"\b7656119\d{10}\b", "<steam-id>");
        return clean.Length > 240 ? clean[..240] + "…" : clean;
    }
}

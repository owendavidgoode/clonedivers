using System.Buffers;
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

    static bool IsUtf8Probe(ReadOnlySpan<byte> sample, bool tail)
    {
        // The bounded tail may start inside a scalar, and either probe may
        // end before the writer has supplied the final continuation byte.
        if (tail)
            for (int i = 0; i < 3 && !sample.IsEmpty && (sample[0] & 0xc0) == 0x80; i++)
                sample = sample[1..];
        while (!sample.IsEmpty)
        {
            var status = Rune.DecodeFromUtf8(sample, out _, out int width);
            if (status != OperationStatus.Done) return status == OperationStatus.NeedMoreData;
            sample = sample[width..];
        }
        return true;
    }

    static bool HasAsciiLine(ReadOnlySpan<byte> sample, bool alignedBreak)
    {
        int run = 0, wordLength = 0, words = 0;
        bool separator = false, afterBreak = false;
        foreach (byte b in sample)
        {
            // Two words after a line break are stronger than a printable
            // fragment. Ignore isolated printable bytes inside CJK units.
            if (afterBreak && b is 9 or >= 32 and <= 126)
            {
                wordLength = char.IsAsciiLetterOrDigit((char)b) ? wordLength + 1 : 0;
                if (wordLength == 2 && ++words == 2) return true;
            }
            else
            {
                afterBreak = b is 10 or 13;
                wordLength = words = 0;
            }
            if (b is >= 32 and <= 126)
            {
                separator |= b is 32 or (byte)'_';
                if (++run >= 8 && (afterBreak || separator || !alignedBreak)) return true;
            }
            else
            {
                run = 0;
                separator = false;
            }
        }
        return false;
    }

    // A low-byte LF (上) can start two apparent ASCII words inside a CJK
    // line. Require consecutive CJK units up to a real line boundary, not
    // just a sample-wide count of English letters in the high byte lane.
    static int CjkLineEnd(ReadOnlySpan<byte> sample, int low)
    {
        int end = 0;
        for (int i = 0; i + 1 < sample.Length; i += 2)
        {
            if (sample[i + low] is not (10 or 13)) continue;
            int start = i;
            while (i + 1 < sample.Length && sample[i + 1 - low] is >= 0x4e and <= 0x9f) i += 2;
            if (i - start < 4) continue;
            bool atEnd = i + 1 >= sample.Length;
            if (!atEnd && (sample[i + 1 - low] != 0 || sample[i + low] is not (10 or 13))) continue;

            // A later candidate (e.g. LF + "exiting") cannot erase an
            // earlier printable line. Check each intervening span once.
            if (HasAsciiLine(sample[end..start], alignedBreak: true) || HasLogEvidence(sample[start..i])) break;
            end = atEnd ? sample.Length : i + 2;
        }
        return end;
    }

    static bool IsNulPaddedAscii(ReadOnlySpan<byte> sample)
    {
        if (sample.IsEmpty || sample[^1] != 0) return false;
        sample = sample.Trim((byte)0);
        foreach (byte b in sample)
            if (b is not (9 or 10 or 13 or >= 32 and <= 126)) return false;
        return !sample.IsEmpty;
    }

    // Look back only through the final aligned page-zero run. An earlier
    // NUL-interleaved header says nothing about a later UTF-8 line.
    static bool HasPageZeroTail(ReadOnlySpan<byte> sample, int low)
    {
        bool printable = false;
        for (int i = (sample.Length & ~1) - 2; i >= 0 && sample[i + 1 - low] == 0; i -= 2)
        {
            byte b = sample[i + low];
            if (printable && b is 10 or 13) return true;
            printable |= b is >= 32 and <= 126;
        }
        return false;
    }

    static readonly Regex LogLevel = new(@"\b(?:trace|debug|info|notice|warn(?:ing)?|error|fatal|critical)\b",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    // When every pair also encodes CJK, even word spacing can be accidental:
    // 上海传奇 reads as LF + "Nwm OGY", 上海嘉兴 as LF + "Nwm\tVtQ".
    // Look for log tags or prose at the start of the line. An acronym can
    // introduce a message ("TCP ready"), but a trailing acronym needs a
    // uniform-case prefix so "Nwm OGY" still favors UTF-16.
    static readonly Regex AsciiProse = new(
        @"(?:^|[\r\n\0])[ \t]*(?:(?:\[[A-Za-z0-9_.:-]+\][ \t]+)+[A-Za-z0-9]+|" +
        @"(?:[A-Z]{2,}|[A-Za-z][a-z]+)[ \t]+[A-Za-z][a-z]+|(?:[A-Z]{2,}|[a-z]{2,})[ \t]+[A-Z]{2,}|" +
        @"[A-Za-z0-9][a-z0-9]*(?:[ \t]+[A-Za-z0-9][a-z0-9]*){2}|[A-Z0-9]+(?:[ \t]+[A-Z0-9]+){2})\b",
        RegexOptions.CultureInvariant);

    static bool HasLogEvidence(ReadOnlySpan<byte> sample, bool paddedAscii = false)
    {
        // In an otherwise consistent CJK line, even two ASCII-looking
        // fields can be accidental (上海为界 reads as LF + "Nwm:NLu").
        // Break the tie with log syntax, including bracketed GPU labels.
        // Keep NULs intact so the UTF-16 suffix cannot supply a match.
        string text = Encoding.UTF8.GetString(sample); // at most 512 bytes
        // Even a negated GPU incident identifies the encoding of a log.
        return LogLevel.IsMatch(text) || HasDiagnosticMarker(text) ||
            VramFaultPattern.IsMatch(text) || (paddedAscii && AsciiProse.IsMatch(text));
    }

    static Encoding LogEncoding(FileStream file, long length, out int bom)
    {
        file.Position = 0;
        Span<byte> head = stackalloc byte[(int)Math.Min(length, 512)];
        file.ReadExactly(head);
        if (head.StartsWith(Encoding.Unicode.Preamble)) { bom = 2; return Encoding.Unicode; }
        if (head.StartsWith(Encoding.BigEndianUnicode.Preamble)) { bom = 2; return Encoding.BigEndianUnicode; }
        if (head.StartsWith(Encoding.UTF8.Preamble)) { bom = 3; return Encoding.UTF8; }
        bom = 0;
        // A NUL-padded or non-Latin header can be inconclusive. Probe the end
        // on an even file offset even if the writer is halfway through a unit.
        for (int probe = 0; ; probe++)
        {
            int even = 0, odd = 0, pairs = 0;
            int leCjk = 0, beCjk = 0, leBreaks = 0, beBreaks = 0;
            int leControls = 0, beControls = 0, leEmbeddedBreaks = 0, beEmbeddedBreaks = 0;
            int leRun = 0, beRun = 0, leLongest = 0, beLongest = 0;
            int leLineEnd = 0, beLineEnd = 0;
            for (int i = 1; i < head.Length; i += 2)
            {
                byte a = head[i - 1], b = head[i];
                leRun = b == 0 && a is >= 32 and <= 126 ? leRun + 1 : 0;
                beRun = a == 0 && b is >= 32 and <= 126 ? beRun + 1 : 0;
                leLongest = Math.Max(leLongest, leRun);
                beLongest = Math.Max(beLongest, beRun);
                if (leBreaks > 0 && leRun >= 4) leLineEnd = i + 1;
                if (beBreaks > 0 && beRun >= 4) beLineEnd = i + 1;
                if (a == 0 && b == 0) continue;
                pairs++;
                if (a == 0) even++;
                if (b == 0) odd++;
                if (a != 0 && b is >= 0x4e and <= 0x9f)
                {
                    leCjk++;
                    if (a is 10 or 13) leEmbeddedBreaks++;
                    else if (a < 32 && a is not (9 or 27)) leControls++;
                }
                if (b != 0 && a is >= 0x4e and <= 0x9f)
                {
                    beCjk++;
                    if (b is 10 or 13) beEmbeddedBreaks++;
                    else if (b < 32 && b is not (9 or 27)) beControls++;
                }
                if (b == 0 && a is 10 or 13) leBreaks++;
                if (a == 0 && b is 10 or 13) beBreaks++;
            }
            // A NUL-padded suffix can follow a readable UTF-8 log. Give
            // complete diagnostic fields priority over that suffix.
            bool utf8 = IsUtf8Probe(head, probe != 0);
            bool leTail = leEmbeddedBreaks > 0 && even == 0 && leCjk + odd == pairs && HasPageZeroTail(head, 0);
            bool beTail = beEmbeddedBreaks > 0 && odd == 0 && beCjk + even == pairs && HasPageZeroTail(head, 1);
            if (leTail || beTail)
            {
                if (utf8 && HasLogEvidence(head)) return Encoding.UTF8;
                return leTail ? Encoding.Unicode : Encoding.BigEndianUnicode;
            }

            // Even alignment can leave the last byte outside the tail probe.
            // Trim padding only for the ASCII test, never for byte pairing.
            // A line like 在上海 + LF is also printable as bytes. Prefer LE
            // only if every pair before the newline is CJK, including the
            // apparent extra line break (the low byte of 上).
            if (length - file.Position <= 1 && IsNulPaddedAscii(head))
            {
                if (leBreaks == 1 && leEmbeddedBreaks > 0 && leCjk >= 2 && leCjk == pairs - 1 &&
                    !HasLogEvidence(head, paddedAscii: true))
                    return Encoding.Unicode;
                return Encoding.UTF8;
            }
            if (leBreaks > 0 && leEmbeddedBreaks > 0 && leCjk > beCjk)
                leLineEnd = Math.Max(leLineEnd, CjkLineEnd(head, 0));
            if (beBreaks > 0 && beEmbeddedBreaks > 0 && beCjk > leCjk)
                beLineEnd = Math.Max(beLineEnd, CjkLineEnd(head, 1));
            // Trust a printable UTF-8 tail over a NUL-interleaved header. A
            // consistent page-zero run after a UTF-16 newline likewise wins
            // over ASCII-looking header bytes (including spaces in 张).
            if (utf8 && odd + even + leControls + beControls > 0 &&
                HasAsciiLine(head[Math.Max(leLineEnd, beLineEnd)..], leBreaks + beBreaks != 0)) return Encoding.UTF8;
            if (leLineEnd > 0 && odd > 2 * even) return Encoding.Unicode;
            if (beLineEnd > 0 && even > 2 * odd) return Encoding.BigEndianUnicode;

            // Short localized lines may have no ASCII run. The low bytes of
            // 上 and 市 look like LF and STX. Count an embedded LF/CR only
            // when a genuine UTF-16 line break confirms the same byte order.
            if (pairs >= 3)
            {
                if (leBreaks > beBreaks) leControls += leEmbeddedBreaks;
                if (beBreaks > leBreaks) beControls += beEmbeddedBreaks;
                if (leCjk * 2 >= pairs && leCjk > beCjk && (leControls > beControls || !utf8)) return Encoding.Unicode;
                if (beCjk * 2 >= pairs && beCjk > leCjk && (beControls > leControls || !utf8)) return Encoding.BigEndianUnicode;
                if (leCjk * 2 >= pairs && (leBreaks > beBreaks || (odd >= 4 && odd > 2 * even)) &&
                    (!utf8 || (leLongest >= 4 && leCjk + odd > beCjk + even + pairs / 4))) return Encoding.Unicode;
                if (beCjk * 2 >= pairs && (beBreaks > leBreaks || (even >= 4 && even > 2 * odd)) &&
                    (!utf8 || (beLongest >= 4 && beCjk + even > leCjk + odd + pairs / 4))) return Encoding.BigEndianUnicode;
            }
            // Require consistent page-zero code units, not one byte at the edge of a NUL pad.
            if (odd >= 4 && odd > pairs / 2 && odd > 2 * even) return Encoding.Unicode;
            if (even >= 4 && even > pairs / 2 && even > 2 * odd) return Encoding.BigEndianUnicode;
            if (probe != 0 || length <= head.Length) return Encoding.UTF8;
            file.Position = (length - head.Length) & ~1L;
            file.ReadExactly(head);
        }
    }

    // Include one preceding code unit so a cut exactly at a line boundary keeps that line.
    internal static T ReadLogTail<T>(FileStream file, int limit, ReadOnlySpanFunc<T> consume)
    {
        long length = file.Length;
        Encoding encoding = LogEncoding(file, length, out int bom);
        int unit = encoding == Encoding.UTF8 ? 1 : 2;
        length -= length % unit;
        long start = Math.Max(bom, length - limit);
        start -= (start - bom) % unit;
        bool partial = start > bom;
        if (partial) start -= unit;
        int count = (int)(length - start);
        file.Position = start;
        var bytes = ArrayPool<byte>.Shared.Rent(count);
        var chars = ArrayPool<char>.Shared.Rent(count);
        try
        {
            file.ReadExactly(bytes.AsSpan(0, count));
            // A live writer may still be appending the last scalar.
            encoding.GetDecoder().Convert(bytes.AsSpan(0, count), chars, flush: false, out _, out int n, out _);
            int first = 0;
            if (partial)
            {
                // A fragment may start in a credential, UTF-8 sequence or surrogate pair.
                int newline = chars.AsSpan(0, n).IndexOfAny('\r', '\n');
                first = newline < 0 ? n : newline + 1;
            }
            var tail = chars.AsSpan(first, n - first);
            int used = SquadReportClient.CleanControls(tail);
            return consume(tail[..used]);
        }
        finally
        {
            ArrayPool<byte>.Shared.Return(bytes, clearArray: true);
            ArrayPool<char>.Shared.Return(chars, clearArray: true);
        }
    }

    internal delegate T ReadOnlySpanFunc<T>(ReadOnlySpan<char> text);

    static StringReader LogReader(FileStream file) =>
        new(ReadLogTail(file, MaxLogTailBytes, static text => text.ToString()));
    public const int HellForgeStopExitCode = unchecked((int)0xB7520003);
    public const double LowFpsThreshold = 35.0;
    public const string HarmlessQuitMessage = "Known game-exit fault — check the mission result.";

    const string FeatureState = @"(?:enabled|initialized|configured|active|ready|available|supported)";
    const string NotFeatureState = @"(?![ \t:=-]+(?:(?:is|was)[ \t]+)?(?:" + FeatureState +
        "|disabled" + StatusEnd + @"|dir(?:ectory)?|path)\b)";
    static readonly Regex EngineCrashReport = new(
        @"\bcrash[ \t]+report\b" + NotFeatureState,
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    internal static bool HasEngineCrashLine(string line) =>
        line.Contains("Access violation", StringComparison.OrdinalIgnoreCase) ||
        HasIncident(EngineCrashReport, line) ||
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

    // API names can be fragments of COM types and function names. Keep
    // individual failure words bounded and require GPU context for generic OOMs.
    const string GraphicsApi = @"(?:D3D12|DX12|DXGI)";
    const string IndexSeparator = @"(?:[ \t]+|[ \t]*[:=-][ \t]*)#?";
    const string GraphicsContext = @"(?:" + GraphicsApi + @"|\b(?:DRED|GPU|(?:adapter|device|card)" + IndexSeparator + @"[0-9]+)\b)";
    const string AllocationError = @"(?:E_OUTOFMEMORY|0x8007000e(?![0-9a-f]))";
    const string MemoryFailure = @"out[ \t]+of[ \t]+memory";
    const string VideoMemoryFailure = @"(?:out[ \t]+of[ \t]+(?:video[ \t]+memory|vram)|insufficient[ \t]+vram)";
    const string DeviceFailure = @"device[ \t]+(?:hung|removed)";
    const string GraphicsError = @"(?:\bDXGI_ERROR_(?:DEVICE_(?:HUNG|REMOVED|RESET)|DRIVER_INTERNAL_ERROR)\b|0x887a00(?:05|06|07|20)(?![0-9a-f]))";
    // Exclude feature names locally, never the entire line. A completed dump
    // or another independent error on a configuration line is still evidence.
    const string FeatureName = @"(?:dumps?|report(?:s|ing)?|telemetry|handler|tracking|diagnostics|detection|" +
        @"(?:auto[ \t-]?)?breadcrumbs?|extended[ \t]+data|feature)";
    const string NotFeature = @"(?![ \t-]+" + FeatureName + @"\b)" + NotFeatureState;
    const string PluralAuxiliary = @"(?:were|are|have[ \t]+been)[ \t]+";
    const string Auxiliary = @"(?:(?:was|is|has[ \t]+been)[ \t]+|" + PluralAuxiliary + ")?";
    const string CaptureVerb = @"(?:written|saved|created|captured|generated)";
    const string DumpCaptured = @"\bcrash[ \t-]+(?:dumps?|reports?)[ \t:=]+" + Auxiliary + CaptureVerb + @"\b";
    // A mechanism name alone describes a feature. Require a reported outcome
    // in the same clause, allowing intervening fields such as "adapter=0".
    const string HangMechanism = @"[ \t-]+(?:(?:recover|polic)(?:y|ies)|" +
        @"(?:timeout|monitor(?:ing)?|watchdog|prevention|protection|threshold|limit|interval|check)s?)\b";
    const string HangSubject = @"\bhangs?" + HangMechanism;
    const string HangOutcome = @"(?:failed|expired|timed[ \t-]+out|exceeded|triggered|tripped|elapsed|unresponsive|aborted)";
    const string FieldAssignment = @"[a-z_][a-z0-9_.-]*[ \t]*[:=]";
    const string CounterField = "(?:" + FieldAssignment + @"[ \t]*[0-9]+|" + CountedResult + ")";
    const string OutcomeJoin = @"(?:(?:and|but|--)[ \t]+(?:then[ \t]+)?|then[ \t]+)";
    const string CounterJoin = "(?:" + OutcomeJoin + @"|or[ \t]+)";
    const string PositiveCount = @"0*[1-9][0-9]*\b(?!\.[0-9])";
    // A singular field needs an explicit count label. "timeout=60" is a setting.
    const string CountedField = @"(?:s\b(?=" + StatusField + @"[ \t]*" + PositiveCount +
        @")|\b(?=" + CountField + @"[ \t]*" + PositiveCount + "))";
    const string ThresholdLabel = @"(?:threshold|limit|budget|tolerance)s?\b";
    const string ThresholdKind = @"[ \t-]+" + ThresholdLabel;
    const string QualifiedNoun = IncidentQualifier + IncidentNoun;
    const string ThresholdName = @"(?:that[ \t]+)?(?:the[ \t]+)?" + QualifiedNoun + ThresholdKind;
    // A noun with its own observation or consequence starts a report, even
    // when a location separates it from the verb ("on the primary adapter").
    const string IndependentReport = PredicateModifier + @"[ \t]+(?:" + ActiveImpact + "|" + Predicate + @"\b)";
    const string ThresholdOutcome = @"[ \t]+" + VerbModifiers + @"(?:exceeded|triggered|tripped)\b";
    // Remove the whole setting value before looking for incident counts.
    // "5 faults was exceeded" describes the limit. "60 GPU crash detected"
    // ends the setting at 60, as does a separate field like "timeout count=1".
    const string TimeUnit = @"(?:ms|milliseconds?|s|secs?|seconds?|m|mins?|minutes?|h|hours?)";
    const string ThresholdAmount = @"[0-9]+(?:\.[0-9]+)?(?:[ \t]*" + TimeUnit + "|" +
        @"[ \t]+(?>" + QualifiedNoun + ")(?!" + StatusField + "|(?!" + ThresholdOutcome + ")" + IndependentReport + @"))?\b";
    // "Of" and parentheses introduce an explicit quantity. A descriptor
    // such as "fixed" still names a setting, whereas "frame limit=60"
    // cannot absorb a separate "GPU crash" after the value.
    const string IncidentLimit = @"(?:(?<![\w-][ \t-]+)|(?<=\b(?:" + IncidentNoun + "|" + HangSubject +
        @"|an?|the|fixed|default|configured|minimum|maximum|min|max|hard|soft)[ \t-]+))" + ThresholdLabel;
    static readonly Regex ThresholdSetting = new(@"\b(" + ThresholdLabel + @"(?=[ \t]+of\b|[ \t]*\()|" +
        IncidentLimit + @")(?:(?:[ \t]+of[ \t]+|[ \t]*[:=][ \t]*)" +
        ThresholdAmount + @"|[ \t]*\([ \t]*" + ThresholdAmount + @"[ \t]*\))",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    // Remove the allowance as a unit so a bare "failure" or "hang" cannot
    // fire independently of its count. "Up to" alone can describe an observation.
    const string OptionalUpperBound = @"(?:[ \t]+up[ \t]+to)?";
    const string Allowance = @"(?:configure[ds]?[ \t]+(?:with|for)|(?:allow|tolerate|permit|ignore|accept|expect)s?|" +
        @"cap(?:ped)?[ \t]+at)" + OptionalUpperBound;
    // A later count with its own predicate starts a new report.
    const string AllowedResult = "(?>" + CountedResult + ")(?!" + IndependentReport + ")";
    static readonly Regex HangAllowance = new(@"(?<=\b" + Allowance + @"[ \t]+)" + CountedResult +
        "(?:" + IncidentSeparator + AllowedResult + ")*",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    const string TimeoutDuration = @"(?:(?:[ \t]+(?:of|set(?:[ \t]+to)?|at|is|was)\b|[ \t]*[:=])[ \t]*[0-9]|" +
        @"[ \t]+[0-9]+(?:\.[0-9]+)?[ \t]*(?:ms|s|sec|m|min)|" + ThresholdKind + ")";
    const string TimeoutSetting = @"(?:with|set|setting|configure[ds]?|using|has|have)[ \t]+";
    const string PositiveResult = CountPrefix + PositiveCount + @"[ \t]+" + IncidentQualifier;
    const string TimeoutCount = "(?:timeout" + CountedField + @"|(?<!\b" + TimeoutSetting + ")(?:" +
        PositiveResult + @"timeouts?\b|(?:a|one)[ \t]+" + IncidentQualifier + @"timeout\b)(?!" + TimeoutDuration + "))";
    // A generic error can belong to the next clause ("1 error, login failed").
    // A graphics failure in that clause still belongs to the monitor.
    const string UnrelatedFailure = @"(?:[0-9]+|an?|one)[ \t]+errors?[ \t]*,[ \t]*(?:(?!" + GraphicsContext +
        @")[a-z][a-z0-9_-]*[ \t]+)+" + HangOutcome + @"\b";
    const string ErrorCount = "(?:error" + CountedField + @"|(?:(?<![,;][ \t]*)|(?<=" + PreviousResult +
        @"[ \t]*[,;][ \t]*)(?!" + UnrelatedFailure + "))(?:" +
        PositiveResult + @"errors?\b|(?:an?|one)[ \t]+" + IncidentQualifier + @"error\b)(?!" + ThresholdKind + "))";
    const string UnrelatedAction = @"[ \t]+to[ \t]+(?:log[ \t]*in|sign[ \t]*in|authenticate|connect|reach|resolve|upload|download|sync|fetch|send)\b";
    const string PassiveReport = @"(?:[ \t]+(?!(?:and|or|but|then)\b)[a-z0-9_-]+){0,4}[ \t]+" +
        @"(?:was|were|is|are|has[ \t]+been|have[ \t]+been)[ \t]+" + ObservationVerb + @"\b";
    // Decide whether a connector continues the counter list before testing
    // the value. All result types share both "1 GPU error" and "errors=1".
    // An explicit number directly tied to an observation belongs to the
    // counter list. A separate passive report ("a failure was reported") doesn't.
    const string CountedObservation = PositiveResult + IncidentNoun + @"(?=[ \t]+" + Auxiliary + ObservationVerb + @"\b)";
    const string HangCount = "(?:" + CountedObservation + "|(?:" + CountedResult + "|" + QualifiedNoun + @"\b" + StatusField +
        ")(?!" + ThresholdKind + "|" + UnrelatedAction + "|" + PassiveReport + "))";
    // Only continue the hang subject through verb modifiers. A new subject
    // ("then the network timed out") ends the report.
    const string VerbModifiers = @"(?>(?:(?:it|was|is|were|are|has|have|had|been|got|became|eventually|later|" +
        @"subsequently|immediately|soon|finally|unexpectedly|repeatedly|quickly|suddenly|still|already|again|ultimately|shortly)[ \t]+)*)";
    const string ThresholdReport = ActiveObservation + ThresholdName + @"[ \t]+" + VerbModifiers;
    // Require a separate preposition ("in session" vs "in-game overlay").
    // Keep "logged in" together even when reading back from "dump not found".
    const string WhileStart = @"[ \t]+while[ \t]+";
    const string SignIn = @"(?:logged|signed)[ \t]+";
    const string SignedIn = SignIn + @"(?:in|on)";
    const string Preposition = @"(?:while[ \t]+)?(?:(?<!" + WhileStart + SignIn +
        @")(?:on|in)|at|for|during|by|after|before|within|under)";
    const string ModifierStart = @"[ \t]+" + Preposition + @"[ \t]+";
    const string PassiveDetection = @"detected(?:" + StatusEnd + "|(?=" + StatusField + "|" + ModifierStart +
        "|" + WhileStart + "|" + WithSetting + "))";
    const string JoinedOutcome = "(?:(?:" + CounterJoin + VerbModifiers + ")?" + ThresholdReport + HangOutcome +
        "|" + OutcomeJoin + VerbModifiers + "(?:" + HangOutcome + "|occurred|" + PassiveDetection + @"))\b";
    // Preserve the position of a removed observation ("detected 0 errors").
    // A device index by itself supplies no context for a following count.
    const string OmittedIncident = "\u001f";
    const string HardwareIndex = IndexLabel + "(?:" + IndexSeparator + @"|#)[0-9]+\b";
    const string HardwareLocation = @"(?:on|for|at|in)[ \t]+" + HardwareIndex;
    // Consume the whole time before interpreting a colon as a status delimiter.
    const string ClockOffset = @"[ \t]*[+-][0-9]{2}:?[0-5][0-9]";
    const string ClockTime = @"(?:[0-9]{4}-[0-9]{2}-[0-9]{2}T)?[0-9]{1,2}:[0-5][0-9]" +
        @"(?::[0-5][0-9])?(?:\.[0-9]+)?(?:[ \t]*[ap]m)?(?:Z|[ \t]+(?:UTC|GMT)(?:" + ClockOffset +
        ")?|" + ClockOffset + @"|[ \t]+[ECMP][DS]T)?\b";
    // A status may end a description ("under heavy load: false"). Stop at
    // the first complete object so "at shutdown session=0" starts a new field.
    const string ModifierHead = "(?:" + IndexLabel +
        @"|session|mission|run|match|round|game|launch|startup|shutdown|exit|load|pressure|stress|driver|init|initialization)\b";
    const string CompoundModifier = @"(?:game[ \t]+(?=(?:session|startup|launch|shutdown|exit|run|match|round)\b)|" +
        @"(?:GPU|mission|level)[ \t]+(?=load\b)|driver[ \t]+(?=init(?:ialization)?\b))";
    const string AfterPreposition = "(?<=" + ModifierStart + @"(?:(?:the|this|that|an?)[ \t]+)?)";
    // Keep a numeric field such as "at frame.id=0" intact in either scan
    // direction. A known object ("at exit=0") can instead carry a status.
    const string ModifierIndex = "(?!(?:" + CountLabel + @"\b|" + ModifierHead +
        @")[ \t]*[:=])" + FieldAssignment + @"[ \t]*[0-9]+\b";
    const string ModifierObject = AfterPreposition + "(?!" + ModifierIndex + ")|" +
        "(?=" + ModifierHead + @"[ \t]*[:=])(?<=" + ModifierStart + "(?:(?!" + ModifierHead +
        @")[a-z-]+[ \t]+)*(?:" + CompoundModifier + ")?)";
    const string CountedResult = @"(?:[0-9]+|no|none|zero|one|an?)[ \t]+" + QualifiedNoun + @"\b";
    // "In session 1" names a location, but "during this session 1 failure"
    // leaves the number attached to the following incident.
    const string PositionPrefix = @"\b(?:thread|worker|process|core|context|session|frame|step|tick|pass|stage|phase|" +
        @"attempt|retry|run|round|match|mission|level|wave|batch|draw|dispatch|call|line)[ \t]+";
    const string PositionIndex = PositionPrefix + "(?!" + CountedResult + @")#?[0-9]+\b";
    const string ModifierUnit = "(?>" + AfterPreposition + ModifierIndex + "|" + HardwareIndex + "|" + PositionIndex +
        "|" + ClockTime + @"|[0-9]+(?:\.[0-9]+)?[ \t]*" + TimeUnit + @"\b|""[^""\r\n]+""|'[^'\r\n]+')";
    const string ModifierWord = "(?>(?:(?!" + FieldAssignment + ")|" + ModifierObject + ")" +
        "(?!" + HardwareIndex + "|" + PositionIndex + "|" + Setting + "|" + CountedResult + "|" +
        NegativeValue + "|(?:" + Preposition + @"|while|with|and|or|nor|but|then|" +
        CountLabel + "|" + IncidentPredicate + "|" + IncidentType + "|" + HangOutcome + "|" + ImpactVerb +
        @")\b)[a-z_][a-z0-9_]*(?:[.-][a-z0-9_]+)*)";
    // An index completes its object. Only a new preposition can continue
    // "on GPU 0", so an adjacent setting cannot supply the crash verdict.
    const string ModifierWords = @"(?>(?:[ \t]+" + ModifierWord + ")+)";
    // Only activities and explicit complements ("connected to Steam") take
    // objects. A bare state ("idle") ends before a new subject such as "dump file".
    // Keep a missing resource and its optional identifier ("audio device 0
    // not found") together. A standalone frame index still belongs to the activity.
    const string ActivityUnit = @"(?:[ \t]+" + ModifierUnit + ")?";
    const string ActivityObject = @"[ \t]+(?!(?:is|was|were|are)\b)" + ModifierWord +
        "(?!" + ActivityUnit + @"[ \t]+" + Auxiliary + @"(?:not|never)[ \t]+(?:found|present)\b)";
    const string SignInComplement = SignedIn + "(?!" + WithSetting +
        @")[ \t]+(?:via|as|to|with|through|using)\b";
    const string Activity = @"(?:[a-z]+ing(?![ \t:=-]+(?:(?:is|was)[ \t]+)?(?:disabled|off)\b)|" +
        @"[a-z]+ed(?=[ \t]+(?:to|from|into|via|out[ \t]+of)\b)|" + SignInComplement + ")" +
        "(?:" + ActivityObject + ")*" + ActivityUnit;
    const string WhileCondition = WhileStart + "(?:" + Activity +
        @"|idle|active|busy|online|offline|" + SignedIn + @"|[a-z]+ed(?:[ \t]+(?:out|off|up|down))?)(?!\w)";
    const string IncidentModifierPhrase = "(?>(?:" + WhileCondition + @"|[ \t]+" + Preposition + "(?>" +
        ModifierWords + @"?[ \t]+" + ModifierUnit + "|" + ModifierWords + "))+)";
    const string ResultField = "(?:" + QualifiedNoun + @"[ \t]*[:=][ \t]*[0-9]+|" + CountedResult + ")";
    const string PreviousResult = "(?:" + OmittedIncident + "|" + ResultField + @")(?:[ \t]+" + HardwareLocation + @")*";
    const string CounterContext = @"(?<=(?:[,;:]|" + HangSubject + "|" + PreviousResult + @")[ \t]*|" + CounterJoin + ")";
    const string JoinedCounter = "(?:" + CounterJoin + VerbModifiers + ActiveObservation + "|" +
        CounterContext + CounterJoin + VerbModifiers + ")";
    const string CounterTail = @"(?:[ \t]*[,;]|[ \t]+(?:" + JoinedCounter + HangCount + "|" + JoinedOutcome + "))";
    // Removing zero-valued observations can leave adjacent separators or
    // connectors ("then ... and 1 failure"). Each connector is checked in turn.
    const string CounterSeparator = @"(?:[,;]|[ \t](?=" + CounterJoin + @"))(?=[ \t]*(?:" + JoinedOutcome + "|" +
        JoinedCounter + CounterJoin + "|(?:" + JoinedCounter + "|" + ActiveObservation + ")?(?:[,;" + OmittedIncident + "]|" +
        HangCount + "|" + CounterField + CounterTail + ")))";
    // Keep periods inside decimals and dotted field names, not sentence breaks.
    const string HangDetail = @"(?:[^ \t.,;|!?\r\n]|[ \t](?!" + CounterJoin +
        @")|\.(?=\d)|(?<=\w)\.(?=[a-z_])|" + CounterSeparator + ")";
    // In "0 failures were detected" the count governs the whole observation.
    const string HangFailure = HangSubject + HangDetail + @"{0,80}?\b" +
        @"(?<!(?:\b(?:no|not|never|without|zero)|n['’]t)[ \t]+(?:been[ \t]+)?)" +
        @"(?:(?<!\b" + ZeroCount + @")failures?(?!" + ThresholdKind + "|" + UnrelatedAction + @")|(?<!\bfailures?[ \t]+" + Auxiliary + @")" +
        @"(?:detected|occurred)(?!(?:[ \t]+(?:a|one|[0-9]+))?[ \t]+failures?" + UnrelatedAction + ")" +
        @"(?![ \t]+" + ThresholdName + ")|" +
        TimeoutCount + "|" + ErrorCount + "|" + HangOutcome + @")\b" +
        NotFeature + "(?!" + PredicateModifier + AbsentPredicate + ")";
    // A threshold name is a setting until the log reports a breach.
    const string ThresholdBreach = ThresholdKind + ThresholdOutcome + "(?!" + AbsentPredicate + ")";
    const string GraphicsIncident = @"\b(?:crash(?:es)?|faults?|hangs?(?!" + HangMechanism + @")|hung|oom|" +
        MemoryFailure + @")\b(?:" + ThresholdBreach + "|(?!" + ThresholdKind + ")" + NotFeature + ")";
    // Suppress only the absent incident, not independent evidence in the same
    // line. In particular a zero counter must not hide a later device error.
    // These results participate in negation, but aren't graphics failures on
    // their own. Leave "hang timeout" intact when it names a configured timer.
    const string ResultNoun = @"(?:errors?|failures?|issues?|problems?|(?<!\bhangs?[ \t-]+)timeouts?)";
    const string GraphicsNoun = @"(?:crash(?:es)?(?:[ \t-]+(?:dumps?|reports?))?|(?:page[ \t-]+)?faults?|hangs?)";
    const string IncidentNoun = "(?:" + GraphicsNoun + "|" + ResultNoun + ")";
    const string IncidentType = "(?:" + IncidentNoun + "|PageFaultVA|hung|oom|" + MemoryFailure + "|" +
        VideoMemoryFailure + "|" + DeviceFailure + "|" + GraphicsError + "|" + AllocationError + @"|failed|removed)";
    const string IncidentName = IncidentType + @"(?:(?!" + CountField + @")[ \t]+(?:errors?|events?))?";
    const string IndexLabel = @"\b(?:gpu|adapter|device|card|node|queue|engine|display|index|slot|id)";
    const string IndexPrefix = IndexLabel + IndexSeparator;
    const string ObservationVerb = @"(?:detected|found|observed|recorded|reported)";
    const string ActiveObservation = "(?:" + ObservationVerb + "|saw)" + OptionalUpperBound + @"[ \t]+";
    const string NegatedObservation = @"(?:not|never|[a-z]+n['’]t)[ \t]+(?:" + ObservationVerb +
        @"|detect|find|observe|record|report|see|seen)[ \t]+(?:either[ \t]+)?";
    const string IncidentVerb = "(?:" + ObservationVerb + "|present|occurred|seen)";
    const string PredicateVerb = "(?:" + IncidentVerb + "|" + CaptureVerb + ")";
    // Occurrences take "has occurred", unlike passive "has been detected".
    const string Perfect = @"(?:has|have|had)";
    const string DoAuxiliary = @"(?:do|does|did)";
    const string PerfectOccurrence = Perfect + @"[ \t]+(?:(?:already|just|now|since|recently)[ \t]+)?occurred";
    const string IncidentPredicate = "(?:" + Auxiliary + IncidentVerb + "|" + PerfectOccurrence + "|" + DoAuxiliary + @"[ \t]+occur)";
    const string Predicate = "(?:" + IncidentPredicate + "|" + Auxiliary + CaptureVerb + ")";
    const string StatusEnd = @"(?=[ \t]*(?:$|\.(?!\d)|[\r\n,;|)\]}!]))";
    const string NegativeScalar = @"(?:0+|false|no|none|null|n/a|off|disabled|zero)";
    // A new field or coordinated clause ends a status value ("failures: 0 and login failed").
    const string FieldEnd = "(?:" + StatusEnd + @"|(?=[ \t]+(?:" + FieldAssignment + "|" + CounterJoin + ")))";
    const string NegativeValue = NegativeScalar + FieldEnd;
    const string AuxiliaryNegation = @"(?:[ \t]+(?:not|never)|n['’]t)[ \t]+(?:yet[ \t]+)?";
    const string NegatedVerb = "(?:" + Auxiliary + @"(?:not|never)[ \t]+" + PredicateVerb + "|" +
        Perfect + AuxiliaryNegation + @"(?:occurred|been[ \t]+" + PredicateVerb + ")|" +
        DoAuxiliary + AuxiliaryNegation + "occur)";
    const string IncidentModifier = @"(?:an?|any|other|fatal|critical|severe|unrecoverable|GPU|DRED|DX12|D3D12|device)[ \t]+";
    const string IncidentQualifier = "(?:" + IncidentModifier + "|" + IndexPrefix + @"[0-9]+[ \t]+){0,3}";
    // Each noun in a shared observation may name its own device.
    const string IncidentLocation = @"(?<location>[ \t]+" + HardwareLocation + @")?";
    const string LocatedIncident = IncidentName + @"\b" + IncidentLocation;
    const string LocatedNoun = IncidentNoun + @"\b" + IncidentLocation;
    const string QualifiedIncident = IncidentQualifier + LocatedIncident;
    // An index or assigned number belongs to the preceding field. A section
    // header can introduce a count ("GPU: 0 crashes"), never a count of a bare HRESULT.
    const string GraphicsHeading = "(?:" + GraphicsContext + @"|\bGPU" + IndexSeparator + @"[0-9]+\b)";
    const string MonitorHeading = HangSubject + @"(?:[ \t]+" + HardwareLocation + ")?";
    const string CountPrefix = @"(?:(?<![.#]|[:=][ \t]*|" + IndexPrefix + "|" + ClockTime + @"[ \t]*[+-])|(?<=\b(?:" +
        GraphicsHeading + "|" + MonitorHeading + @")[ \t]*:[ \t]*))";
    const string ZeroCount = CountPrefix + @"0+[ \t]+";
    // "Frame 0" labels a position, but "this game session 0 crashes" is
    // a summary. Stop the description at a new location or clause.
    const string PositionDescription = @"\b(?:this|that|the|current|last|previous)[ \t]+" +
        "(?:(?!" + PositionPrefix + ")" + ModifierWord + @"[ \t]+)*";
    const string IndexedZero = "(?<!" + PositionDescription + ")" + PositionPrefix + @"0+[ \t]+";
    const string ZeroIncidents = ZeroCount + "(?:" + IncidentQualifier + ResultNoun + "|(?<!" + IndexedZero + ")" +
        IncidentQualifier + "(?:" + IncidentType + @"[ \t]+(?:errors?|events?)|" + GraphicsNoun + @"))\b" + IncidentLocation;
    const string Coordination = @"(?:or|nor|and)[ \t]+";
    const string IncidentSeparator = @"(?:,[ \t]*(?:" + Coordination + @")?|[ \t]+" + Coordination + ")";
    // After a bare comma only continue a list of nouns. A diagnostic code
    // or an incident with its own predicate starts independent evidence.
    const string ListedNoun = IncidentQualifier + LocatedNoun + "(?!" + StatusField + ")" +
        @"(?=" + IncidentSeparator + "|" + StatusEnd + ")";
    // A named predicate with its own value is a separate field even after
    // a conjunction. NegativePredicate handles its value independently.
    const string CountLabel = @"(?:count|total|events?)";
    const string CountField = @"(?:[ \t]*[(,][ \t]*|[ \t]+)" + CountLabel + @"\b(?:[ \t]*[:=-]|(?=[ \t]+[0-9]))";
    const string AssignedField = @"(?:[ \t]*=|" + CountField + ")";
    const string StatusField = @"(?:[ \t]*:|" + AssignedField + ")";
    // Treat "failures: 0 on adapter 1" as a counter. Other colons may
    // introduce prose ("crash: no dump") and need a field boundary.
    const string ResultCounter = @"(?<=\b" + ResultNoun + @")(?<=s)[ \t]*:";
    const string NegativeStatus = "(?:(?:" + AssignedField + "|" + ResultCounter + @")[ \t]*" + NegativeScalar +
        @"(?!\.\d)|[ \t]*:[ \t]*" + NegativeValue + ")";
    // A consequence belongs to a new clause even after "or". A shared
    // observation such as "no crash or page fault detected" remains negative.
    const string ImpactVerb = @"(?:caused|triggered|forced|produced|resulted|led|crashed|hung|reset|terminated|" +
        @"killed|aborted|exceeded|expired|timed|tripped|corrupted|stalled|blocked)";
    // "has caused a reset" asserts an impact. "caused by the driver"
    // describes the incidents covered by the same negative observation.
    const string ActiveImpact = VerbModifiers + ImpactVerb + @"\b(?![ \t]+by\b)";
    const string JoinedNoun = "(?>" + QualifiedIncident + ")(?!" + PredicateModifier + @"(?:[ \t]+(?:" +
        CountLabel + @"\b|" + ActiveImpact + @")|(?:[ \t]+" + Predicate + ")?" + StatusField + "))";
    // "or/nor" closes a shared negative list, including standalone codes
    // like OOM that would be independent evidence after a bare comma.
    const string Or = @"(?:,[ \t]*|[ \t]+)(?:or|nor)[ \t]+";
    // "Nor a fault" shares the leading "neither", unlike "0 errors or a fault".
    const string Alternative = @"(?:,[ \t]*|[ \t]+)(?:nor[ \t]+|or[ \t]+" + NoNewCount + ")" + JoinedNoun;
    // "and" may close a plain noun series ("no crash, hang and page fault
    // found"), but a new subject with its own verb starts an affirmative clause.
    const string And = @"(?:,[ \t]*|[ \t]+)and[ \t]+";
    const string NoNewCount = @"(?!an?[ \t]+)";
    const string SharedObservation = IncidentVerb + @"\b(?!" + StatusField + ")";
    // A qualified final noun shares the observation only in the plural.
    // "and DRED page fault detected" is an independent report.
    const string PluralNoun = IncidentNoun + @"(?<=s)";
    const string LocatedPlural = PluralNoun + IncidentLocation;
    // "No crashes and hangs have occurred" shares one predicate. A separately
    // located subject ("and hangs on GPU 1 have occurred") starts a new report.
    const string SharedOccurrence = @"(?=[ \t]+" + PerfectOccurrence + @"\b(?!" + StatusField + "))";
    const string SeriesEnd = "(?:" + LocatedNoun + @"(?=[ \t]+" + Auxiliary + SharedObservation + ")|" +
        IncidentQualifier + LocatedPlural + "(?:" + SharedOccurrence + @"|(?=[ \t]+" + PluralAuxiliary + SharedObservation + ")))";
    const string NounSeries = @"(?:,[ \t]*" + ListedNoun + ")+" + And + NoNewCount + SeriesEnd;
    // A shared plural verb can be implicit in "no errors and hangs detected".
    // A category such as DRED can share "have occurred". An explicit
    // device index or a comma before "and" still separates the clauses.
    const string SharedPair = @"[ \t]+and[ \t]+" + NoNewCount + "(?:" +
        JoinedNoun + @"(?=[ \t]+" + PluralAuxiliary + SharedObservation + ")|" +
        @"(?<location>(?:" + IncidentModifier + "){1,3})?" + PluralNoun + SharedOccurrence + "|" +
        LocatedPlural + @"(?=[ \t]+" + SharedObservation + "))";
    // "0 errors and a failure" introduces a new count after the zero.
    const string AdditionalIncident = And + NoNewCount + @"(?!failed\b)" + JoinedNoun + @"(?![ \t]+" + Predicate + @"\b)";
    // The same final conjunction rules apply with or without a comma list.
    const string ListEnd = "(?:" + Alternative + "|" + AdditionalIncident + ")";
    const string ClosedList = @"(?:,[ \t]*" + JoinedNoun + ")+" + ListEnd;
    // Remove the observation verb with its empty result in either word order.
    // Otherwise "watchdog detected no hangs" leaves "watchdog detected".
    const string EmptyObservation = "(?:" + ActiveObservation + @"nothing|nothing[ \t]+" + IncidentPredicate +
        "|(?:" + ActiveObservation + @")?(?:(?:an?|one)[ \t]+)?" + IncidentNoun + @"-free)\b";
    // In a recovery summary, errors are inputs when the recovery itself
    // reports zero failures. An explicit observation remains independent.
    const string RecoveryField = "(?:" + HardwareLocation + "|" + IndexPrefix + @"[0-9]+\b|" +
        @"(?:(?:attempts?|retr(?:y|ies)|recovered)[ \t]*[:=]|" + IncidentQualifier + @"errors?\b" + StatusField +
        @")[ \t]*[0-9]+\b(?!\.[0-9])|" + IncidentQualifier +
        @"(?:timeouts?|issues?|problems?|hangs?)\b(?>" + NegativeStatus + @")\b)";
    const string NoFailures = IncidentQualifier + @"failures?\b" + NegativeStatus + @"\b";
    const string FieldSeparator = @"(?:[ \t]*,[ \t]*|[ \t]+)";
    const string SuccessfulRecovery = @"(?<=\bhang[ \t-]+recovery(?:[ \t]*:[ \t]*|[ \t]+))" +
        "(?:" + RecoveryField + FieldSeparator + ")*" + NoFailures + "(?:" + FieldSeparator + RecoveryField + ")*";
    // A monitor can label one total with a list of plural result categories
    // ("hangs and failures count=0"). Device errors and assignments are separate.
    const string ResultCategory = @"(?:other[ \t]+)?(?:hangs|errors|failures|timeouts|issues|problems)\b";
    const string EmptyMonitorTotal = @"(?<=" + MonitorHeading + @"[ \t:]+)(?:" + ActiveObservation +
        @")?(?:(?:no|zero|0+)[ \t]+)?" + ResultCategory + @"(?:,[ \t]*" + ResultCategory +
        @")*(?:,[ \t]*|[ \t]+)" + Coordination + ResultCategory + "(?:" + CountField +
        @"[ \t]*" + NegativeScalar + @"\b(?!\.\d)|[ \t]*:[ \t]*" + NegativeValue + ")";
    // A section heading can introduce one collection summary, as in
    // "GPU: crash, hang, page fault count: 0". Only bare categories qualify.
    const string EmptyGraphicsSummary = @"(?<=" + GraphicsHeading + @"[ \t]*:[ \t]*)(?:" +
        GraphicsNoun + @",[ \t]*)+(?:(?:or|nor)[ \t]+)?(?:GPU[ \t]+)?" + GraphicsNoun +
        @"[ \t]+(?:" + CountLabel + @"[ \t]*:[ \t]*" + NegativeValue + "|" + Predicate + NegativeStatus + @")\b";
    const string AbsentCount = @"(?:(?:no|none|zero|neither)[ \t]+" + QualifiedIncident + "|" + ZeroIncidents + ")";
    // "Found no issues" already has a verb. A following "and ... were
    // recorded" starts a separate report, unlike "no issues and hangs were recorded".
    const string AbsentSubject = "(?:" + AbsentCount + @"|(?:without|not|never)[ \t]+" +
        QualifiedIncident + ")(?:" + NounSeries + "|" + SharedPair + ")?";
    // Quotes can enclose a device ID or a driver path. Only discard sources
    // with a file extension, so "GPU #0" survives but "GPU #0.dll" does not.
    const string SourceFile = @"(?:""[^""\r\n]*\.[a-z0-9_-]+""|'[^'\r\n]*\.[a-z0-9_-]+'|" +
        @"(?:[a-z]:)?[a-z0-9_/\\-]+(?:\.[a-z0-9_/\\-]+)+)";
    // Look past fields and locations to distinguish a source list from
    // "dxgi.dll retries=0 on GPU 0 failed". Leave the counts for triage.
    // A failed call can look like a field or an observation ("Present: failed").
    const string NotFailedCall = "(?!" + GraphicsCallFailure + @"\b)";
    const string SourceField = "(?:" + CountedResult + "|" + NotFailedCall +
        FieldAssignment + @"[ \t]*[^ \t\r\n,;|]+)";
    const string SourceFields = @"(?>(?:[ \t]+" + SourceField + "(?:" + IncidentModifierPhrase + ")?)*)";
    const string SourceEnd = "(?>(?:" + Location + "|" + WithSetting + ")*)(?=" + SourceFields +
        "(?:" + StatusEnd + "|" + NegativeStatus + @"\b|[ \t]+(?:" + CounterJoin + "|" + ResultNoun + StatusField +
        "|" + NotFailedCall + "(?:nor|" + IncidentPredicate + @")\b)))";
    const string SourceFiles = SourceFile + "(?:" + IncidentSeparator + "(?>" + SourceFile + ")" + SourceEnd + ")*";
    // Leave the whole count or setting for the incident matcher, including
    // the distinction between "a timeout" and "with a timeout".
    const string SourceResult = "(?:(?:" + TimeoutSetting + @")?(?:[0-9]+|an?|one)[ \t]+" + IncidentQualifier + ")?" + IncidentType;
    // Don't strip a following field name and leave its value attached to the
    // previous location ("GPU 0 retries: 0 failures=1" is not "GPU 0: 0 failures").
    const string SourceWord = @"(?>(?:(?<=\bby)|(?![ \t]+" + FieldAssignment + @"))(?:[ \t]+" + SourceFiles + @"|(?<location>[ \t]+(?:" +
        HardwareIndex + @"|""[^""\r\n]+""|'[^'\r\n]+'|" + GraphicsContext + @"))|" +
        @"[ \t]+(?!(?:and|or|nor|but|then|no|none|zero|0+|not|never|neither|without|" +
        IncidentPredicate + "|" + SourceResult + "|" + HangOutcome + @")\b)[a-z0-9_][a-z0-9_-]*))";
    const string AbsentImpact = @"[ \t]+" + Auxiliary + ImpactVerb + @"[ \t]+by\b" +
        SourceWord + @"*(?:[ \t]+" + IncidentPredicate + @"\b)?";
    // The closing "or/nor" confirms that the preceding objects share the
    // negation, even if the final noun has its own count or consequence.
    const string AbsentObjects = NegatedObservation + QualifiedIncident +
        @"(?:(?:,[ \t]*" + JoinedNoun + ")+(?=" + Or + QualifiedIncident + ")|" + Or + JoinedNoun + ")*";
    const string AbsentList = "(?:" + ActiveObservation + AbsentCount + "|" + AbsentObjects +
        "|" + AbsentSubject + ")(?:" + ClosedList + ")?(?:" +
        ListEnd + @"|(?<!\b" + ResultNoun + @"),[ \t]*" + NoNewCount + ListedNoun +
        @")*(?:" + AbsentImpact + @"|[ \t]+" + IncidentPredicate + @"\b)?";
    // Read outwards from the negation so a long affirmative list is not
    // scanned again at every noun. An intervening verb ends the list.
    static readonly Regex NegativePrefix = new(@"\b(?:" + EmptyObservation + "|" + SuccessfulRecovery + "|" +
        EmptyMonitorTotal + "|" + EmptyGraphicsSummary + "|" + AbsentList + ")",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    // A predicate takes an explicit value. "detected, no dump" is affirmative.
    const string AbsentPredicate = @"(?:(?:[ \t]+" + Predicate + ")?" + NegativeStatus + "|" +
        @"(?:[ \t]+" + CountLabel + @")?(?:(?:[ \t]*[:=-][ \t]*|[ \t]+)(?:" + NegatedVerb + "|" + NegativeValue +
        @")|[ \t]*,[ \t]*(?:" + NegatedVerb + StatusEnd + "|" + NegativeValue + @")))\b";
    // A shared predicate cannot reach back past a count or an observation.
    // Include "page" so retrying at "fault" cannot bypass the guard.
    const string BeforeNoun = IncidentQualifier + @"(?:page[ \t-]+)?";
    const string Uncounted = @"(?<!\b(?:" + ActiveObservation + "|" + CountPrefix +
        "(?:" + PositiveCount + @"|one)[ \t]+)" + BeforeNoun + ")";
    const string PredicateSubject = "(?:" + Uncounted + "(?:" + LocatedNoun + @",[ \t]*|" + LocatedIncident +
        @"(?:,[ \t]*|[ \t]+)" + Coordination + ")" + IncidentQualifier + ")+" + LocatedIncident;
    const string SharedNegation = @"(?:(?:[ \t]*[:=-][ \t]*|[ \t]+)" + NegatedVerb +
        @"|[ \t]*,[ \t]*" + NegatedVerb + StatusEnd + @")\b";
    // A comma can separate nouns or introduce a status. Check the value
    // before treating a result such as "errors, 0" as an independent field.
    const string ListStatus = @"[ \t]*[,:-][ \t]*" + NegativeValue;
    // An article establishes a singular count before a status field, but
    // still allows "a crash or page fault was not detected".
    const string StatusSubject = "(?:" + Uncounted + @"(?<!\ban?[ \t]+" + BeforeNoun + ")(?:" + LocatedIncident + Or + "|" + LocatedNoun +
        "(?:" + And + @"|,[ \t]*)(?!" + IncidentQualifier + ResultNoun + @"\b" + IncidentLocation + ListStatus + "))" +
        IncidentQualifier + ")+" + LocatedIncident;
    // "With" introduces a different subject. Only skip a complete setting
    // before a later incident verdict. "With dump file not found" reports
    // a missing file, whereas "during this session false" denies the crash.
    const string Setting = @"(?:(?:the|automatic|GPU|crash|hang|page|fault)[ \t-]+)*" +
        "(?:" + FeatureName + "|" + GraphicsApi + @"|DRED|validation|debug(?:ging)?|recovery|watchdog|" +
        @"monitor(?:ing)?|logging|overlay|vsync|HDR)[ \t:=-]+(?:(?:is|was|turned)[ \t]+)?(?:" +
        FeatureState + "|" + NegativeScalar + @"|on|true)\b";
    const string WithSetting = @"[ \t]+with[ \t]+" + Setting + "(?:" + IncidentSeparator + Setting + ")*";
    // Don't split an index or clock time when reading backwards from a status.
    const string Location = "(?<location>" + IncidentModifierPhrase + ")";
    const string PredicateLocation = Location + @"(?![ \t]+[0-9]|(?<=[0-9]):[0-9]{2}\b|(?<=" +
        ClockTime + ")" + ClockOffset + @"\b|(?<=" + IndexLabel + ")" + IndexSeparator + @"[0-9])";
    const string PredicateModifier = "(?>(?:" + PredicateLocation + "|" + WithSetting + ")*)";
    static readonly Regex NegativePredicate = new(@"\b(?:" +
        PredicateSubject + PredicateModifier + SharedNegation + "|" + StatusSubject + PredicateModifier + ListStatus + "|" +
        "(?:" + ActiveObservation + ")?" + LocatedIncident + PredicateModifier + AbsentPredicate + ")",
        RegexOptions.RightToLeft | RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    // Retain every location. The last noun may name a queue rather than the GPU
    // that gives a later affirmative incident its graphics context.
    static string WithoutAbsentIncidents(string text, string replacement = " ")
    {
        string PreserveLocations(Match match)
        {
            Group location = match.Groups["location"];
            return location.Success ? replacement + string.Concat(location.Captures) : replacement;
        }
        return NegativePredicate.Replace(NegativePrefix.Replace(text, PreserveLocations), PreserveLocations);
    }

    internal static bool HasGraphicsIncident(string text)
    {
        // Keep the threshold label next to its outcome, and preserve the
        // counter position of an allowance for any independent report after it.
        text = ThresholdSetting.Replace(text, "$1");
        if (text.Contains("hang", StringComparison.OrdinalIgnoreCase))
            return VramFaultPattern.IsMatch(WithoutAbsentIncidents(HangAllowance.Replace(text, OmittedIncident), OmittedIncident));
        return HasIncident(VramFaultPattern, text, OmittedIncident);
    }

    static bool HasIncident(Regex pattern, string text, string replacement = " ")
    {
        if (!pattern.IsMatch(text)) return false;
        string reported = WithoutAbsentIncidents(text, replacement);
        return ReferenceEquals(text, reported) || pattern.IsMatch(reported);
    }
    static readonly Regex AllocationHResult = new(@"\b0x8007000e\b", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    // A later clause can name its own graphics call or describe the operation
    // in prose. Keep "failed" bound to that operation so login failures stay unrelated.
    const string GraphicsObject = @"(?:SwapChain|Adapter|Output|Factory|Buffer|Texture|Shader|View|Query|Fence|Heap|" +
        @"Resource|Pipeline|Device|Command|RootSignature)";
    // Match complete API families. A generic verb and a suffix like Device
    // or View are also common in unrelated audio, UI and database calls.
    const string GraphicsCreate = @"Create(?:Device|(?:DXGI)?Factory|SwapChain(?:For(?:Hwnd|CoreWindow|Composition(?:SurfaceHandle)?))?|" +
        @"(?:Committed|Placed|Reserved)?Resource|(?:Graphics|Compute)?PipelineState|PipelineLibrary|Command(?:Queue|List|Allocator|Signature)|" +
        @"RootSignature|(?:Descriptor|Query)?Heap|Fence|Buffer|Texture(?:[123]D)?|Query|(?:Vertex|Pixel|Geometry|Hull|Domain|Compute)Shader|" +
        @"(?:ConstantBuffer|ShaderResource|UnorderedAccess|RenderTarget|DepthStencil)View)";
    const string GraphicsMethod = "(?:" + GraphicsCreate +
        @"|Enum(?:Adapters|AdapterBy(?:Luid|GpuPreference)|WarpAdapter|Outputs)|Get(?:Adapter|Buffer|Device(?:RemovedReason)?|ContainingOutput)|" +
        @"OpenSharedResource|Set(?:GraphicsRootSignature|ComputeRootSignature|PipelineState|DescriptorHeaps)" +
        @"|Present|Resize(?:Buffers|Target)|Execute(?:CommandLists|Indirect|Bundle|MetaCommand)|" +
        @"Map|Unmap|Signal|MakeWindowAssociation|CheckFeatureSupport|OpenSharedHandle(?:ByName)?)[0-9]*\b";
    const string GraphicsCallFailure = @"\b" + GraphicsMethod + @"(?:[ \t]*\([^\r\n;|)]{0,80}\))?[ \t:=]+failed";
    const string GraphicsClauseFailure = @"[,;|][ \t]*(?:" + GraphicsObject + @"|swap[ \t-]+chain|root[ \t-]+signature)" +
        @"(?:[ \t-]+(?:creation|allocation|initialization|setup|resize|map|upload|copy|compilation|submission|execution))?[ \t:]+failed";
    static readonly Regex VramFaultPattern = new(
        @"\b" + DeviceFailure + @"\b" + NotFeature + "|" +
        GraphicsError + @"|\b" + VideoMemoryFailure + @"\b|" +
        @"\bPageFaultVA\b" + NotFeature + "|" +
        GraphicsContext + @"[^\r\n]{0,80}(?:" + GraphicsIncident + "|" + HangFailure + "|" + DumpCaptured + "|" + AllocationError + ")|" +
        GraphicsApi + @"(?:[^\r\n]{0,80}(?:\bremoved|" + GraphicsCallFailure + "|" + GraphicsClauseFailure + ")|(?:(?!" + HangSubject +
        @")[^\r\n]){0,80}\bfailed)\b" + NotFeature + "|" +
        AllocationError + @"[^\r\n]{0,80}" + GraphicsContext + "|" +
        @"(?:\+0x0*|\b)700AFB\b",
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
        var failure = SquadReportClient.CleanControls(status?.LastFailure ?? "");
        var statusHints = string.Join("\n", new[] { failure, SquadReportClient.CleanControls(status?.LastNotice ?? ""),
            SquadReportClient.CleanControls(status?.CompatibilityProblem ?? "") }.Where(s => !string.IsNullOrWhiteSpace(s)));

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
            if (!string.IsNullOrWhiteSpace(failure))
            {
                if (ModMismatchPattern.IsMatch(failure))
                    return BuildModMismatch(null, [failure], null, null);
                if (HasGraphicsIncident(failure))
                    return BuildOutOfVram(null, currentTierId, [failure], null, null);

                return new(
                    Kind: CrashKind.UnexpectedCrash,
                    ExitCode: null,
                    Summary: "Last session reported an unexpected error.",
                    RecommendedAction: "Run Verify & Repair or copy the Discord support report if this repeats.",
                    SuggestStepDown: false,
                    SuggestedTierId: null,
                    ShouldUploadCrash: true,
                    RelevantLogLines: ExtractRelevantLines([failure]));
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
        if (SanitizeLogLine(sessionId) != sessionId) sessionId = null;
        var (exitCode, completedUtc, resultText, evidence, cleanupFailed, flightWindow) = ReadResultJson(sessionDir, out bool resultLocked);
        var logLines = ReadBoundedModloaderEvidence(sessionDir);
        var engineLines = ReadBoundedEngineLogTail(sessionDir);
        var allSessionLines = logLines.Count > 0 && engineLines.Count > 0
            ? logLines.Concat(engineLines).ToList()
            : (logLines.Count > 0 ? logLines : engineLines);
        IReadOnlyList<string> WithFlightRecorderLines() =>
            MergeCompanionFlightRecorderLines(installRoot, sessionDir, flightWindow, completedUtc, allSessionLines);
        bool hasCrashDump = HasCrashDumpFile(sessionDir);
        bool hasEngineCrashLine = engineLines.Any(HasEngineCrashLine);
        bool hasModloaderCrashLine = logLines.Any(l => l.Contains(" crash: ", StringComparison.OrdinalIgnoreCase) &&
            WithoutAbsentIncidents(l).Contains(" crash: ", StringComparison.OrdinalIgnoreCase));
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
        if (HasGraphicsIncident(combinedText))
        {
            var vramLines = WithFlightRecorderLines();
            return BuildOutOfVram(exitCode, currentTierId, vramLines.Count > 0 ? vramLines : [combinedText], sessionId, completedUtc);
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
        // E_OUTOFMEMORY alone is not GPU-specific, but its HRESULT in the
        // session evidence still contradicts a successful wrapper exit.
        if (exitCode == 0 && !hasNativeCrash && !HasIncident(AllocationHResult, resultText) &&
            !allSessionLines.Any(line => HasIncident(AllocationHResult, line)))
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
                RelevantLogLines: ExtractRelevantLines(WithFlightRecorderLines()),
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
        var crashLines = WithFlightRecorderLines();
        return new(
            Kind: CrashKind.UnexpectedCrash,
            ExitCode: exitCode,
            Summary: $"Helldivers 2 closed unexpectedly ({codeLabel})." +
                (freezeReported ? " This session also recorded a game-clock freeze." : ""),
            RecommendedAction: "Run Verify & Repair if files changed, or share the Discord report for help.",
            SuggestStepDown: false,
            SuggestedTierId: null,
            ShouldUploadCrash: true,
            RelevantLogLines: ExtractRelevantLines(crashLines.Count > 0 ? crashLines : [combinedText]),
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
            FileSafety.RejectLinkedAncestors(root);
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

    internal static List<T> ReadHistory<T>(string path, int maxBytes)
    {
        if (!File.Exists(path)) return [];
        using var doc = ReadDiagnosticJson(path, maxBytes, FileShare.Read | FileShare.Delete);
        return doc.RootElement.Deserialize<List<T>>() ?? [];
    }

    // Status polls re-read the last session. Keep BOM detection and replacement
    // decoding, but don't allocate a large UTF-16 string for every result.
    static JsonDocument ReadDiagnosticJson(string path, int maxBytes, FileShare share)
    {
        FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(Path.GetFullPath(path))!);
        FileSafety.RejectLink(path);
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, share);
        var length = stream.Length;
        if (length > maxBytes) throw new JsonException("Diagnostic metadata is too large.");
        var encoding = LogEncoding(stream, length, out int bom);
        stream.Position = 0;
        // Let StreamReader disambiguate BOMs (UTF-32LE starts with the UTF-16LE BOM).
        using var reader = new StreamReader(stream, bom == 0 ? encoding : Encoding.UTF8);
        // Supported encodings produce at most one UTF-16 unit per source byte.
        var chars = System.Buffers.ArrayPool<char>.Shared.Rent((int)length);
        try
        {
            int count = reader.ReadBlock(chars, 0, (int)length);
            if (reader.Peek() != -1) throw new IOException("Session result changed during the read.");
            // The character overload copies into the document's own UTF-8 storage.
            return JsonDocument.Parse(chars.AsMemory(0, count));
        }
        finally { ArrayPool<char>.Shared.Return(chars, clearArray: true); }
    }

    internal static JsonDocument ReadSessionResult(string path, FileShare share = FileShare.Read) =>
        ReadDiagnosticJson(path, 1024 * 1024, share);

    readonly record struct SessionFlightWindow(int? GamePid, DateTimeOffset? StartedUtc, bool ValidRunId, bool HasArchivedGuard);

    static (int? ExitCode, DateTimeOffset? CompletedUtc, string RawSummary, ForgeExitEvidence.Evidence? Exit,
        bool CleanupFailed, SessionFlightWindow FlightWindow) ReadResultJson(string sessionDir, out bool resultLocked)
    {
        resultLocked = false;
        var path = Path.Combine(sessionDir, "result.json");
        try
        {
            FileSafety.RejectLink(sessionDir);
            FileSafety.RejectLink(path);
            if (!File.Exists(path) || new FileInfo(path).Length > 1024 * 1024)
                return (null, null, "", null, false, default);

            using var doc = ReadSessionResult(path);
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
                return (null, null, "", null, false, default);

            int? exitCode = ParseSessionExitCode(doc.RootElement);
            var evidence = ForgeExitEvidence.Read(sessionDir, doc.RootElement);
            if (exitCode is null or 0 or HellForgeStopExitCode && evidence.FinalCode is not null and not 0)
                exitCode = evidence.FinalCode;

            DateTimeOffset? startedUtc = null;
            if (doc.RootElement.TryGetProperty("startedUtc", out var startEl) &&
                startEl.ValueKind == JsonValueKind.String &&
                DateTimeOffset.TryParse(startEl.GetString(), System.Globalization.CultureInfo.InvariantCulture,
                    System.Globalization.DateTimeStyles.AssumeUniversal | System.Globalization.DateTimeStyles.AdjustToUniversal, out var sdt))
                startedUtc = sdt;

            DateTimeOffset? completedUtc = null;
            if (doc.RootElement.TryGetProperty("completedUtc", out var compEl) &&
                compEl.ValueKind == JsonValueKind.String &&
                DateTimeOffset.TryParse(compEl.GetString(), System.Globalization.CultureInfo.InvariantCulture,
                    System.Globalization.DateTimeStyles.AssumeUniversal | System.Globalization.DateTimeStyles.AdjustToUniversal, out var dt))
                completedUtc = dt;

            int? gamePid = null;
            if (doc.RootElement.TryGetProperty("gamePid", out var pidEl) &&
                pidEl.ValueKind == JsonValueKind.Number &&
                pidEl.TryGetInt32(out var parsedPid) && parsedPid > 0)
                gamePid = parsedPid;

            bool validRunId = doc.RootElement.TryGetProperty("runId", out var runEl) &&
                runEl.ValueKind == JsonValueKind.String &&
                runEl.GetString() is { } rid &&
                Guid.TryParseExact(rid, "N", out _) &&
                rid == Path.GetFileName(sessionDir);

            bool hasArchivedGuard = false;
            if (doc.RootElement.TryGetProperty("engineLogFiles", out var filesEl) && filesEl.ValueKind == JsonValueKind.Array)
            {
                foreach (var item in filesEl.EnumerateArray())
                {
                    if (item.ValueKind == JsonValueKind.String &&
                        item.GetString()!.Replace('\\', '/').EndsWith("/userdata/environment/Local/Clonedivers/clean-exit.log", StringComparison.OrdinalIgnoreCase))
                    {
                        hasArchivedGuard = true;
                        break;
                    }
                }
            }

            var summaryBuilder = new StringBuilder();
            foreach (var key in new[] { "error", "failure", "message", "status", "cleanupError", "gameExitCode", "sandboxDomainState" })
            {
                if (doc.RootElement.TryGetProperty(key, out var val) && val.ValueKind == JsonValueKind.String && val.GetString() is { Length: > 0 } str)
                    summaryBuilder.AppendLine($"{key}: {SquadReportClient.CleanControls(str)}");
            }

            return (exitCode, completedUtc, summaryBuilder.ToString(), evidence,
                ForgeExitEvidence.CleanupProblem(doc.RootElement) != null,
                new SessionFlightWindow(gamePid, startedUtc, validRunId, hasArchivedGuard));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException or InvalidDataException)
        {
            resultLocked = OperatingSystem.IsWindows() && e is IOException &&
                e.HResult is unchecked((int)0x80070020) or unchecked((int)0x80070021);
            return (null, null, "", null, false, default);
        }
    }

    static string FlightRecorderPayloadKey(string line)
    {
        var m = FlightRecorderMarkerRegex.Match(line);
        return m.Success ? line[m.Index..].Trim() : line.Trim();
    }

    static string NormalizeCompanionFlightRecorderLine(string line)
    {
        int idx = line.IndexOf("clean-exit flight_recorder:", StringComparison.OrdinalIgnoreCase);
        if (idx < 0)
        {
            var m = FlightRecorderMarkerRegex.Match(line);
            idx = m.Success ? m.Index : -1;
        }
        return idx > 0 ? line[idx..].Trim() : line.Trim();
    }

    static IReadOnlyList<string> MergeCompanionFlightRecorderLines(
        string? installRoot,
        string sessionDir,
        SessionFlightWindow window,
        DateTimeOffset? completedUtc,
        IReadOnlyList<string> existingLines)
    {
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var existing in existingLines)
        {
            if (HasFlightRecorderMarker(existing))
                seen.Add(FlightRecorderPayloadKey(existing));
        }

        var extra = new List<string>();
        void CollectPerSessionModLog(string? candidatePath)
        {
            if (candidatePath == null || !File.Exists(candidatePath)) return;
            try
            {
                FileSafety.RejectLinkedAncestors(Path.GetDirectoryName(candidatePath)!);
                FileSafety.RejectLink(candidatePath);
                using var stream = new FileStream(candidatePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                using var reader = LogReader(stream);
                while (reader.ReadLine() is { } line)
                {
                    if (!string.IsNullOrWhiteSpace(line) && HasFlightRecorderMarker(line) &&
                        seen.Add(FlightRecorderPayloadKey(line)))
                    {
                        extra.Add(NormalizeCompanionFlightRecorderLine(line));
                    }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException) { }
        }

        CollectPerSessionModLog(Path.Combine(sessionDir, "game", "mod-clonedivers.clean-exit.log"));
        CollectPerSessionModLog(Path.Combine(sessionDir, "mod-clonedivers.clean-exit.log"));

        if (window.ValidRunId && window.GamePid is { } pid &&
            window.StartedUtc is { } start && completedUtc is { } end && end >= start)
        {
            var owner = $"pid={pid}";
            DateTimeOffset maxStamp = end.AddSeconds(2);
            void CollectPidScopedGuardFile(string parentDir, string fileName)
            {
                try
                {
                    var path = FileSafety.Child(parentDir, fileName);
                    if (!File.Exists(path)) return;
                    using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                    using var reader = LogReader(stream);
                    Span<Range> fields = stackalloc Range[3];
                    while (reader.ReadLine() is { } line)
                    {
                        var span = line.AsSpan();
                        if (span.Split(fields, ' ') != 3 || !span[fields[1]].SequenceEqual(owner)) continue;
                        var msgSpan = span[fields[2]];
                        if (!DateTimeOffset.TryParse(span[fields[0]], System.Globalization.CultureInfo.InvariantCulture,
                                System.Globalization.DateTimeStyles.AssumeUniversal | System.Globalization.DateTimeStyles.AdjustToUniversal, out var stamp) ||
                            stamp < start || stamp > maxStamp) continue;
                        var msg = msgSpan.ToString();
                        if (HasFlightRecorderMarker(msg) && seen.Add(FlightRecorderPayloadKey(msg)))
                            extra.Add(msg);
                    }
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException) { }
            }

            if (window.HasArchivedGuard)
                CollectPidScopedGuardFile(Path.Combine(sessionDir, "engine-logs"), "Clonedivers-clean-exit.log");

            var resolvedRoot = !string.IsNullOrWhiteSpace(installRoot)
                ? Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot))
                : Directory.GetParent(sessionDir)?.Parent?.Parent?.FullName;
            if (resolvedRoot != null)
            {
                try
                {
                    var ownerDir = FileSafety.Child(
                        FileSafety.Child(FileSafety.Child(FileSafety.Child(resolvedRoot, "userdata"), "environment"), "Local"),
                        "Clonedivers");
                    CollectPidScopedGuardFile(ownerDir, "clean-exit.log");
                    CollectPidScopedGuardFile(ownerDir, "clean-exit.journal");
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException) { }
            }
        }

        if (extra.Count == 0) return existingLines;
        var merged = new List<string>(extra.Count + existingLines.Count);
        merged.AddRange(extra);
        merged.AddRange(existingLines);
        return merged;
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
            FileSafety.RejectLinkedAncestors(sessionDir);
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
            using var reader = LogReader(stream);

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
            foreach (var sub in new[] { sessionDir, Path.Combine(sessionDir, "game"), Path.Combine(sessionDir, "game", "userdata") })
            {
                FileSafety.RejectLinkedAncestors(sub);
                if (!Directory.Exists(sub)) continue;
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
        FileSafety.RejectLinkedAncestors(sessionDir);
        // Keep the same last two names without materializing a whole log archive.
        var candidates = new SortedSet<string>(StringComparer.Ordinal);
        void Include(string directory, string pattern)
        {
            if (!Directory.Exists(directory)) return;
            FileSafety.RejectLinkedAncestors(directory);
            foreach (var path in Directory.EnumerateFiles(directory, pattern))
            {
                candidates.Add(path);
                if (candidates.Count > 2) candidates.Remove(candidates.Min!);
            }
        }
        Include(Path.Combine(sessionDir, "engine-logs"), "*.txt");
        if (candidates.Count == 0) Include(Path.Combine(sessionDir, "game", "userdata", "logs"), "*console*.txt");
        return candidates.ToArray();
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

        foreach (var file in candidates)
        {
            try
            {
                FileSafety.RejectLink(file);
                using var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                using var reader = LogReader(stream);
                while (reader.ReadLine() is { } line)
                {
                    if (!string.IsNullOrWhiteSpace(line) && matches(line)) return true;
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
        return false;
    }

    static readonly Regex FlightRecorderMarkerRegex = new(
        @"\bflight_recorder:",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.Compiled);

    internal static bool HasFlightRecorderMarker(string line) =>
        FlightRecorderMarkerRegex.IsMatch(line);

    static readonly Regex RelevantDiagnosticRegex = new(
        @"(\bcrash:|freeze: (?:the game's clock has not moved|thread\b)|(?<![A-Za-z])(?:errors?|faults?|fail(?:ed|ure|s|ing)?|hung)(?![A-Za-z])|exceptions?(?![A-Za-z])|\bout\s+of\s+memory\b|\b(?:E_OUTOFMEMORY|0x8007000e)\b|\b(?:pasta|passt)\b)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.Compiled);

    static bool HasDiagnosticMarker(string line) =>
        HasFlightRecorderMarker(line) ||
        HasEngineCrashLine(line) ||
        HasKnownQuitLocation(line) ||
        NativeExceptionCode.IsMatch(line) ||
        ModMismatchPattern.IsMatch(line) ||
        RelevantDiagnosticRegex.IsMatch(line);

    internal static bool IsRelevantDiagnosticLine(string line) =>
        HasDiagnosticMarker(line) || HasGraphicsIncident(line);

    internal sealed class PreselectedLogLines(IEnumerable<string> items, bool tailFallback) : List<string>(items)
    {
        internal bool TailFallback { get; } = tailFallback;
    }

    internal static IReadOnlyList<string> SelectDiagnosticLines(IReadOnlyList<string> lines, int maxLines,
        bool preserveAllNonFrames = false, bool allowFallback = true)
    {
        if (maxLines <= 0 || lines.Count == 0) return [];
        var result = new List<string>(Math.Min(lines.Count, maxLines));
        int remaining = maxLines;
        int idx = lines.Count - 1;
        while (idx >= 0 && remaining > 0)
        {
            int frameEnd = idx;
            while (idx >= 0 && SquadReportClient.IsDiagnosticFrameLine(lines[idx]))
                idx--;
            if (idx < 0)
                break;
            if (frameEnd > idx || preserveAllNonFrames || IsRelevantDiagnosticLine(lines[idx]))
            {
                int take = Math.Min(1 + (frameEnd - idx), remaining);
                for (int j = idx + take - 1; j >= idx; j--)
                    result.Add(lines[j]);
                remaining -= take;
            }
            idx--;
        }

        if (result.Count == 0 && allowFallback)
            return lines.Count <= maxLines ? lines : lines.TakeLast(maxLines).ToList();

        if (!preserveAllNonFrames && maxLines >= 2 && result.Count >= maxLines &&
            !result.Any(HasFlightRecorderMarker))
        {
            for (int k = idx; k >= 0; k--)
            {
                if (!SquadReportClient.IsDiagnosticFrameLine(lines[k]) && HasFlightRecorderMarker(lines[k]))
                {
                    int evictIdx = result.Count - 1;
                    while (evictIdx > 0 && SquadReportClient.IsDiagnosticFrameLine(result[evictIdx - 1]))
                        evictIdx--;
                    result.RemoveAt(evictIdx);
                    result.Add(lines[k]);
                    break;
                }
            }
        }

        result.Reverse();
        return result;
    }

    static IReadOnlyList<string> ExtractRelevantLines(IReadOnlyList<string> allLines, int maxLines = 8)
    {
        if (allLines.Count == 0) return [];
        var scrubbed = SquadReportClient.ScrubMultilineLines(allLines);
        var selected = SelectDiagnosticLines(scrubbed, maxLines, allowFallback: false);
        // Keep context for the local Copy Report, but never treat it as uploadable evidence.
        if (selected.Count == 0)
            return new PreselectedLogLines(scrubbed.TakeLast(maxLines).Select(SanitizeLogLine), tailFallback: true);

        return new PreselectedLogLines(selected.Select(line =>
        {
            var local = SquadReportClient.ScrubDiagnosticText(line, int.MaxValue, keepUrl: true);
            // Don't split an identifier before the upload mask can recognize it.
            return local.Length <= 240 ? local : SquadReportClient.ScrubUploadText(line, 240);
        }), tailFallback: false);
    }

    public static string SanitizeLogLine(string line)
    {
        return SquadReportClient.ScrubDiagnosticText(line, 240, keepUrl: true);
    }
}

using System.Text;
using System.Text.Json;

namespace Clonedivers;

public sealed record DiscordReportInput(
    string? AppVersion,
    string? Platform,
    string? GameBuild,
    string? SquadMatchCode,
    string Mode,
    string EnemySkin,
    bool Covenant,
    bool DeltaSquad,
    string PerformanceTier,
    string PackTexture,
    HardwarePerformanceRecommendation? Hardware,
    string? InstallRoot,
    CrashTriageResult? Triage,
    bool RedactUserPaths = true,
    string? SquidSkin = null,
    string? HostTheaterPreset = null);

/// <summary>
/// Formats a concise 10–14 line Discord markdown diagnostic snippet covering version,
/// squad match code, mode/tier, GPU/RAM, install root, last session triage, and bounded error lines.
/// </summary>
public static class DiscordReportFormatter
{
    public const int MinLineCount = 10;
    public const int MaxLineCount = 14;
    public const int MaxTailErrorLines = 4;

    public static string Format(DiscordReportInput input)
    {
        ArgumentNullException.ThrowIfNull(input);

        var version = string.IsNullOrWhiteSpace(input.AppVersion) ? AppInfo.Version : SingleLine(input.AppVersion, 48);
        var platform = string.IsNullOrWhiteSpace(input.Platform)
            ? (OperatingSystem.IsLinux() ? "Linux" : "Windows")
            : SingleLine(input.Platform, 48);
        var build = string.IsNullOrWhiteSpace(input.GameBuild) ? HellForgePack.SupportedBuild : SingleLine(input.GameBuild, 48);
        var matchCode = string.IsNullOrWhiteSpace(input.SquadMatchCode)
            ? SquadFingerprint.Compute(HellForgeGameplayCatalog.Current)
            : SingleLine(input.SquadMatchCode, 64);

        var hw = input.Hardware ?? PerformanceTierAdvisor.ScanHardware();
        var gpuLabel = string.IsNullOrWhiteSpace(hw.GpuName) ? "Unknown GPU" : SingleLine(hw.GpuName, 64);
        var vramText = hw.VramGb is > 0 and < 1e12 ? $"{hw.VramGb:0.#} GB VRAM" : "VRAM n/a";
        var ramText = hw.RamGb is > 0 and < 1e12 ? $"{hw.RamGb:0.#} GB RAM" : "RAM n/a";

        var modeSummary = FormatModeSummary(input.Mode, input.EnemySkin, input.Covenant, input.DeltaSquad, input.SquidSkin, input.HostTheaterPreset);
        var tierSummary = FormatTierSummary(input.PerformanceTier, input.PackTexture, hw);
        var rootText = FormatInstallRoot(input.InstallRoot, input.RedactUserPaths);
        var sessionSummary = FormatTriageSummary(input.Triage);

        // Exactly 8 header lines + opening code fence + 1..4 tail lines + closing code fence = 11..14 lines!
        var lines = new List<string>(MaxLineCount)
        {
            "**Clonedivers Support Report**",
            $"- **Version:** `v{version}` ({platform} · Build `{build}`)",
            $"- **Squad Match:** `{matchCode}`",
            $"- **Mode & Mix:** {modeSummary}",
            $"- **Performance Tier:** {tierSummary}",
            $"- **Hardware:** {gpuLabel} ({vramText}) · {ramText}",
            $"- **Install Root:** `{rootText}`",
            $"- **Last Session:** {sessionSummary}",
            "```text"
        };

        // Collection failures limit available evidence without changing exit classification.
        // Read only the session named by triage; never silently substitute a newer session.
        var collectionLines = ReadCollectionDiagnostics(input);
        var collectionSlots = collectionLines.Count == 0 ? 0 : collectionLines.Count + 1;
        bool preselected = input.Triage?.RelevantLogLines is CrashTriage.PreselectedLogLines;
        var scrubbedLines = SquadReportClient.ScrubMultilineLines(input.Triage?.RelevantLogLines);
        var errorLines = CrashTriage.SelectDiagnosticLines(scrubbedLines, MaxTailErrorLines - collectionSlots, preserveAllNonFrames: preselected)
            .Select(l => SingleLine(l, 140))
            .Where(l => !string.IsNullOrWhiteSpace(l))
            .ToList();
        if (collectionLines.Count > 0)
        {
            errorLines.Insert(0, "Diagnostic collection incomplete; exit cause not established.");
            errorLines.InsertRange(1, collectionLines);
        }

        if (errorLines.Count == 0)
        {
            lines.Add(input.Triage is null or { Kind: CrashKind.NoSession }
                ? "No session record is available yet."
                : input.Triage is { Kind: CrashKind.Clean }
                ? "No error lines recorded (clean session)."
                : "No modloader error lines recorded.");
        }
        else
        {
            lines.AddRange(errorLines);
        }

        lines.Add("```");

        var sb = new StringBuilder();
        for (int i = 0; i < lines.Count; i++)
        {
            if (i > 0) sb.Append('\n');
            sb.Append(lines[i]);
        }
        return sb.ToString();
    }

    static IReadOnlyList<string> ReadCollectionDiagnostics(DiscordReportInput input)
    {
        if (string.IsNullOrWhiteSpace(input.InstallRoot) ||
            input.Triage is null or { Kind: CrashKind.NoSession } ||
            input.Triage.SessionId is not { Length: > 0 } sessionId ||
            input.Triage.CompletedUtc is not { } completedUtc)
            return [];
        try
        {
            // ReadSessionResult checks the path for links. Reject either platform's separators here.
            if (sessionId.IndexOfAny(['/', '\\', ':']) >= 0) return [];
            FileSafety.ValidateLeaf(sessionId);
            var root = Path.GetFullPath(input.InstallRoot);
            var path = Path.Combine(root, "logs", "sessions", sessionId, "result.json");
            using var doc = CrashTriage.ReadSessionResult(path, FileShare.ReadWrite | FileShare.Delete);
            var record = doc.RootElement;
            if (record.ValueKind != JsonValueKind.Object ||
                !record.TryGetProperty("completedUtc", out var stamp) || stamp.ValueKind != JsonValueKind.String ||
                !DateTimeOffset.TryParse(stamp.GetString(), out var recordedUtc) || recordedUtc != completedUtc)
                return [];
            var lines = new List<string>(2);
            foreach (var key in new[] { "engineLogError", "networkCensusError" })
            {
                if (!record.TryGetProperty(key, out var value) || value.ValueKind != JsonValueKind.String) continue;
                var message = SquadReportClient.CleanControls(value.GetString()!);
                if (!string.IsNullOrWhiteSpace(message)) lines.Add(SingleLine($"{key}: {message}", 140));
            }
            return lines;
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException or UnauthorizedAccessException or InvalidOperationException or JsonException or ArgumentException or NotSupportedException)
        {
            // Local diagnostics must not prevent copying the remaining support report.
            return [];
        }
    }

    public static string Format(
        string? appVersion,
        string? squadMatchCode,
        string mode,
        string enemySkin,
        bool covenant,
        bool deltaSquad,
        string performanceTier,
        string packTexture,
        HardwarePerformanceRecommendation? hardware,
        string? installRoot,
        CrashTriageResult? triage,
        bool redactUserPaths = true,
        string? squidSkin = null,
        string? hostTheaterPreset = null) =>
        Format(new DiscordReportInput(
            AppVersion: appVersion,
            Platform: OperatingSystem.IsLinux() ? "Linux" : "Windows",
            GameBuild: HellForgePack.SupportedBuild,
            SquadMatchCode: squadMatchCode,
            Mode: mode,
            EnemySkin: enemySkin,
            Covenant: covenant,
            DeltaSquad: deltaSquad,
            PerformanceTier: performanceTier,
            PackTexture: packTexture,
            Hardware: hardware,
            InstallRoot: installRoot,
            Triage: triage,
            RedactUserPaths: redactUserPaths,
            SquidSkin: squidSkin,
            HostTheaterPreset: hostTheaterPreset));

    static string FormatModeSummary(string mode, string enemySkin, bool covenant, bool deltaSquad, string? squidSkin, string? hostTheaterPreset)
    {
        bool isEmpire = string.Equals(mode, "empire", StringComparison.OrdinalIgnoreCase);
        var theaterSuffix = HostMutatorConfig.IsUltrakillTheater(hostTheaterPreset)
            ? (isEmpire ? " · L12 ULTRAKILL (Stormtrooper)" : " · L12 ULTRAKILL")
            : "";
        if (string.Equals(mode, "regular", StringComparison.OrdinalIgnoreCase))
            return "Regular HellForge (Vanilla visuals)" + theaterSuffix;

        var universe = isEmpire
            ? "EmpireDivers"
            : (deltaSquad ? "Clonedivers (Delta Squad)" : "Clonedivers");

        var bots = enemySkin switch
        {
            "mixed-droids" => "Mixed Droids+Bots",
            "native-automatons" => "Native Automatons",
            _ => "All CIS Droids"
        };

        var cov = squidSkin switch
        {
            "mixed-covenant" => "Mixed Cov+Squids",
            "all-covenant" => "Covenant ON",
            "native-squids" => "Covenant OFF",
            _ => covenant ? "Covenant ON" : "Covenant OFF"
        };
        return $"{universe} · {bots} · {cov}{theaterSuffix}";
    }

    static string FormatTierSummary(string performanceTier, string packTexture, HardwarePerformanceRecommendation hw)
    {
        var tex = string.IsNullOrWhiteSpace(packTexture) ? "full" : SingleLine(packTexture, 48);
        if (string.IsNullOrWhiteSpace(performanceTier) || string.Equals(performanceTier, PerformanceTierAdvisor.Auto, StringComparison.OrdinalIgnoreCase))
        {
            var resolved = PerformanceTierAdvisor.GetTier(hw.RecommendedTierId, hw);
            return $"Auto → {resolved.DisplayName} (`{tex}`)";
        }
        var tier = PerformanceTierAdvisor.GetTier(performanceTier, hw);
        return $"{tier.DisplayName} (`{tex}`)";
    }

    static string FormatInstallRoot(string? installRoot, bool redactUserPaths)
    {
        if (string.IsNullOrWhiteSpace(installRoot))
            return "not configured";

        if (redactUserPaths) return SingleLine(installRoot, 120);
        return SquadReportClient.ScrubDiagnosticText(installRoot, 120, keepUrl: true, maskPaths: false).Replace('`', '\'');
    }

    static string FormatTriageSummary(CrashTriageResult? triage)
    {
        if (triage is null or { Kind: CrashKind.NoSession })
            return "No session record is available yet.";

        var exitPart = triage.ExitCode is { } code ? $"exit {code}" : "no exit code";
        var summary = SingleLine(triage.Summary, 110);
        return $"{triage.Kind} ({exitPart}) — {summary}";
    }

    static string SingleLine(string? value, int maxLen) =>
        SquadReportClient.ScrubDiagnosticText(value, maxLen).Replace('`', '\'');

    /// <summary>
    /// Formats a concise Star Wars faction-themed Discord After-Action Report card summarizing
    /// theater, Battle Director, squad match code, mission tally, duration, and privacy-safe outcome.
    /// </summary>
    public static string FormatAfterActionReport(
        DiscordReportInput input,
        string? directorMode = null,
        bool legoArcade = false,
        int? lobbyPeerCount = null)
    {
        ArgumentNullException.ThrowIfNull(input);

        var version = string.IsNullOrWhiteSpace(input.AppVersion) ? AppInfo.Version : SingleLine(input.AppVersion, 48);
        var platform = string.IsNullOrWhiteSpace(input.Platform)
            ? (OperatingSystem.IsLinux() ? "Linux" : "Windows")
            : SingleLine(input.Platform, 48);
        var matchCode = string.IsNullOrWhiteSpace(input.SquadMatchCode)
            ? SquadFingerprint.Compute(HellForgeGameplayCatalog.Current)
            : SingleLine(input.SquadMatchCode, 64);

        bool isEmpire = string.Equals(input.Mode, "empire", StringComparison.OrdinalIgnoreCase);
        bool isRegular = string.Equals(input.Mode, "regular", StringComparison.OrdinalIgnoreCase);
        var header = isEmpire
            ? "**Imperial High Command · After-Action Report**"
            : isRegular
                ? "**SEAF High Command · After-Action Report**"
                : input.DeltaSquad
                    ? "**Republic Special Operations · Delta Squad After-Action Report**"
                    : "**Grand Army of the Republic · After-Action Report**";

        var modeSummary = FormatModeSummary(input.Mode, input.EnemySkin, input.Covenant, input.DeltaSquad, input.SquidSkin, input.HostTheaterPreset);
        var normDirector = SquadReportClient.NormalizeDirectorMode(directorMode);
        var directorTitle = normDirector switch
        {
            HostMutatorConfig.CampaignArcDirectorMode => "Campaign Arc",
            HostMutatorConfig.AdaptiveFrontlineDirectorMode => "Adaptive Frontline",
            HostMutatorConfig.BehindEnemyLinesDirectorMode => "Behind Enemy Lines",
            _ => "Standard"
        };
        if (legoArcade && !isRegular) directorTitle += " · LEGO Star Wars Arcade";

        var metrics = SquadReportClient.ExtractSessionOperationMetrics(input.InstallRoot, input.Triage, lobbyPeerCount);
        var squadLabel = metrics.SquadSize is { } sq && sq > 1 ? $"{sq}-Trooper Squad" : "Solo / Host";
        var missionTally = metrics.MissionsStarted is { } ms
            ? $"{metrics.MissionsCompleted ?? 0}/{ms} missions completed"
            : (input.Triage is null or { Kind: CrashKind.NoSession } ? "Awaiting deployment" : "Bridge / patrol sortie");
        var durLabel = metrics.ObservedSeconds is { } sec && sec > 0
            ? (sec >= 60 ? $"{Math.Round(sec / 60d)}m" : $"{Math.Round(sec)}s")
            : "n/a";
        var outcomeSummary = FormatTriageSummary(input.Triage);

        var lines = new List<string>(8)
        {
            header,
            $"- **Theater & Front:** {modeSummary}",
            $"- **Battle Director:** {directorTitle}",
            $"- **Squad & Comms:** `{matchCode}` · {squadLabel} (`v{version}` {platform})",
            $"- **Operation Tally:** {missionTally} · Duration `{durLabel}`",
            $"- **Debrief Status:** {outcomeSummary}"
        };
        if (!string.IsNullOrWhiteSpace(metrics.FlightRecorderTag))
            lines.Add($"- **Flight Recorder:** `{metrics.FlightRecorderTag}`");

        return string.Join("\n", lines);
    }
}

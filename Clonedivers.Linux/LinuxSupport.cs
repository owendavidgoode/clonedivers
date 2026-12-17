using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

public static class LinuxSupport
{
    public sealed record Observation(DateTimeOffset Utc, string Event, string Detail);
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };
    const RegexOptions FastRegex = RegexOptions.Compiled | RegexOptions.NonBacktracking;
    static readonly Regex SensitiveKeywordRegex = new(
        @"authorization|bearer[^\S\r\n]|password|steamloginsecure|sessionid|access[_-]?token|refresh[_-]?token|\btoken\b|api[_-]?key|invitation",
        RegexOptions.IgnoreCase | FastRegex);
    static readonly Regex EmailRegex = new(@"\b[A-Z0-9._%+-]+@[A-Z0-9.-]+\.[A-Z]{2,}\b", RegexOptions.IgnoreCase | FastRegex);

    public static string Redact(string value, string? home = null) =>
        RedactCore(value, home, omitSensitiveLines: true);

    static string RedactCore(string value, string? home, bool omitSensitiveLines, bool decodedString = false)
    {
        home ??= Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        value = SquadReportClient.CleanControls(value);
        home = SquadReportClient.CleanControls(home);
        if (home.Length > 0) value = value.Replace(home, "$HOME", StringComparison.Ordinal);
        value = SquadReportClient.ScrubCredentials(value, decodedString);
        if (omitSensitiveLines)
            value = OmitSensitiveLines(value);
        value = SquadReportClient.SupportIdRegex.Replace(value, "[Steam ID]");
        value = SquadReportClient.ScrubUserPaths(value, "[user]");
        if (value.Contains('@'))
            value = EmailRegex.Replace(value, "[email]");
        return value;
    }

    static string OmitSensitiveLines(string text)
    {
        StringBuilder? sb = null;
        int lastCopied = 0;
        int lineStart = 0;
        while (lineStart <= text.Length)
        {
            int relEnd = text.AsSpan(lineStart).IndexOfAny('\r', '\n');
            int lineEnd = relEnd < 0 ? text.Length : lineStart + relEnd;
            var lineSpan = text.AsSpan(lineStart, lineEnd - lineStart);
            if (lineSpan.Length > 0 && IsSensitiveLine(lineSpan))
            {
                sb ??= new StringBuilder(text.Length);
                if (lineStart > lastCopied)
                    sb.Append(text, lastCopied, lineStart - lastCopied);
                sb.Append("[sensitive line omitted]");
                lastCopied = lineEnd;
            }
            if (relEnd < 0) break;
            lineStart = (lineEnd + 1 < text.Length && text[lineEnd] == '\r' && text[lineEnd + 1] == '\n')
                ? lineEnd + 2
                : lineEnd + 1;
        }
        if (sb is null) return text;
        if (lastCopied < text.Length)
            sb.Append(text, lastCopied, text.Length - lastCopied);
        return sb.ToString();
    }

    static bool IsSensitiveLine(ReadOnlySpan<char> line)
    {
        if (SensitiveKeywordRegex.IsMatch(line))
            return true;
        const string Marker = "[redacted-credential]";
        int searchFrom = 0;
        while (searchFrom < line.Length)
        {
            int rel = line[searchFrom..].IndexOf(Marker, StringComparison.Ordinal);
            if (rel < 0) break;
            int idx = searchFrom + rel;
            int after = idx + Marker.Length;
            bool isUrlUserInfo = after < line.Length && line[after] == '@' &&
                ((idx >= 8 && line.Slice(idx - 8, 8).Equals("https://", StringComparison.OrdinalIgnoreCase)) ||
                 (idx >= 7 && line.Slice(idx - 7, 7).Equals("http://", StringComparison.OrdinalIgnoreCase)) ||
                 (idx >= 10 && line.Slice(idx - 10, 10).Equals("https:\\/\\/", StringComparison.OrdinalIgnoreCase)) ||
                 (idx >= 9 && line.Slice(idx - 9, 9).Equals("http:\\/\\/", StringComparison.OrdinalIgnoreCase)));
            if (!isUrlUserInfo)
                return true;
            searchFrom = after;
        }
        return false;
    }

    internal static string Tail(string path, int limit = 256 * 1024, bool raw = false)
    {
        try
        {
            FileSafety.RejectLink(path);
            using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            // Recording markers and script signatures require byte-exact UTF-8 reads.
            if (!raw)
                return (file.Length > limit ? "[Only the end of this file is included.]\n" : "") +
                    CrashTriage.ReadLogTail(file, limit, static text => text.ToString());
            var length = (int)Math.Min(file.Length, limit);
            var truncated = file.Length > length;
            if (truncated) file.Seek(-length, SeekOrigin.End);
            var bytes = new byte[length]; var read = file.ReadAtLeast(bytes, length, throwOnEndOfStream: false);
            return (truncated ? "[Only the end of this file is included.]\n" : "") + Encoding.UTF8.GetString(bytes, 0, read);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException) { return "Unavailable: " + ex.GetType().Name; }
    }

    public static void Record(string kind, string detail, string? configDirectory = null)
    {
        try
        {
            var directory = configDirectory ?? PlatformPaths.ConfigDirectory;
            var path = FileSafety.Child(directory, "linux-history.json");
            var safe = Redact(detail);
            int end = Math.Min(safe.Length, 2000);
            if (end > 0 && char.IsHighSurrogate(safe[end - 1])) end--;
            var history = ReadHistory(directory).Append(new Observation(DateTimeOffset.UtcNow, Redact(kind), safe[..end])).TakeLast(40).ToArray();
            Directory.CreateDirectory(directory);
            WritePrivate(path, JsonSerializer.Serialize(history, Json));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException) { /* Reporting must not break launching. */ }
    }

    static IReadOnlyList<Observation> ReadHistory(string directory)
    {
        var path = Path.Combine(directory, "linux-history.json");
        try
        {
            FileSafety.RejectLink(path);
            if (!File.Exists(path) || new FileInfo(path).Length > 256 * 1024) return Array.Empty<Observation>();
            return (JsonSerializer.Deserialize<List<Observation>>(File.ReadAllText(path)) ?? new()).Where(x => x is not null).TakeLast(40).ToArray();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidOperationException or JsonException or InvalidDataException) { return Array.Empty<Observation>(); }
    }

    public static object Selection(string? gameDir, Settings settings)
    {
        var receipt = gameDir is null ? null : InstallReceipt.Load(Settings.ReceiptPathFor(gameDir), gameDir);
        return new
        {
            CapturedUtc = DateTimeOffset.UtcNow,
            Launcher = AppInfo.Version,
            GameFound = GameLocator.IsGameDir(gameDir),
            ModState = ModFiles.GetState(gameDir).ToString(),
            GameBuild = SafeLabel(SteamAcf.Read(gameDir)?.BuildId),
            SteamRouting = SteamRouting(gameDir),
            Pack = SafeLabel(receipt?.PackVersion ?? settings.InstalledPackVersion),
            PackGameBuild = SafeLabel(receipt?.GameBuild ?? settings.InstalledGameBuild),
            TextureProfile = SafeLabel(receipt?.TextureProfile ?? settings.InstalledTextureProfile),
            Options = (receipt?.Options ?? settings.Options).Where(p => p.Key is "droids" or "covenant" or "commandos" or "aimpoints" or "empire" or "skinny").ToDictionary(p => p.Key, p => p.Value),
            ReceiptMatchesLayout = receipt is not null && gameDir is not null && receipt.MatchesLayout(gameDir),
            Note = "Selection is observed from launcher metadata and file layout, not a fresh content hash check."
        };
    }

    static string? SafeLabel(string? label) => label is null ? null : Redact(label);

    static object SteamRouting(string? gameDir)
    {
        if (gameDir is null) return new { Unavailable = "Game folder not selected." };
        try
        {
            var target = LinuxPlatform.SteamLaunchForGame(gameDir);
            return new { target.Client, SteamRoot = Redact(target.SteamRoot) };
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidOperationException or ArgumentException)
        { return new { Unavailable = Redact(ex.Message) }; }
    }

    static object SafeSelection(string? gameDir, Settings settings)
    {
        try { return Selection(gameDir, settings); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        { return new { Unavailable = ex.Message }; }
    }

    internal static string RedactJsonDocument(string content, string? home)
    {
        using var doc = JsonDocument.Parse(content);
        using var ms = new MemoryStream();
        using (var jw = new Utf8JsonWriter(ms, new JsonWriterOptions { Indented = true }))
            WriteRedactedElement(jw, doc.RootElement, home);
        return Encoding.UTF8.GetString(ms.ToArray());
    }

    static void WriteRedactedElement(Utf8JsonWriter jw, JsonElement el, string? home, bool secret = false)
    {
        switch (el.ValueKind)
        {
            case JsonValueKind.Object:
                jw.WriteStartObject();
                foreach (var prop in el.EnumerateObject())
                {
                    string name = prop.Name;
                    bool secretProp = SquadReportClient.IsSecretKeyName(name);
                    jw.WritePropertyName(RedactCore(name, home, omitSensitiveLines: !secretProp, decodedString: true));
                    WriteRedactedElement(jw, prop.Value, home, secret || secretProp);
                }
                jw.WriteEndObject();
                break;
            case JsonValueKind.Array:
                jw.WriteStartArray();
                foreach (var item in el.EnumerateArray())
                    WriteRedactedElement(jw, item, home, secret);
                jw.WriteEndArray();
                break;
            case JsonValueKind.String:
                // Decode even masked strings so invalid surrogate pairs reject the document.
                string value = el.GetString()!;
                jw.WriteStringValue(secret ? "[redacted-credential]" :
                    RedactCore(value, home, omitSensitiveLines: true, decodedString: true));
                break;
            case not JsonValueKind.Null when secret:
                jw.WriteStringValue("[redacted-credential]");
                break;
            case JsonValueKind.Number when SquadReportClient.JsonNumberMarker(el.GetRawText(), fullSensitive: false) is string marker:
                jw.WriteStringValue(marker);
                break;
            default:
                el.WriteTo(jw);
                break;
        }
    }

    public sealed record ForgeReport(string? InstallRoot, string Mode, object? ObservedState, string? Error, object? SessionMemory = null)
    {
        // Keep the time series in the local memory entry only.
        [System.Text.Json.Serialization.JsonIgnore]
        public SessionMemoryHistory? MemoryHistory { get; init; }
    }

    public static string SaveReport(string? gameDir, Settings settings, string? output = null, string? configDirectory = null, string? home = null, ForgeReport? forge = null)
    {
        var config = configDirectory ?? PlatformPaths.ConfigDirectory;
        output ??= Path.Combine(config, "reports", $"clonedivers-linux-{DateTime.UtcNow:yyyyMMdd-HHmmss}-{Guid.NewGuid():N}.zip");
        output = Path.GetFullPath(output);
        FileSafety.RejectLink(Path.GetDirectoryName(output)!); FileSafety.RejectLink(output);
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        using (var stream = new FileStream(output, FileMode.CreateNew, FileAccess.Write))
        {
            if (OperatingSystem.IsLinux()) File.SetUnixFileMode(output, UnixFileMode.UserRead | UnixFileMode.UserWrite);
            using var zip = new ZipArchive(stream, ZipArchiveMode.Create);
            void Add(string name, string content)
            {
                using var writer = new StreamWriter(zip.CreateEntry(name, CompressionLevel.Optimal).Open(), new UTF8Encoding(false));
                if (name.EndsWith(".json", StringComparison.Ordinal))
                {
                    try { writer.Write(RedactJsonDocument(content, home)); }
                    catch (Exception ex) when (ex is JsonException or InvalidOperationException or DecoderFallbackException or EncoderFallbackException)
                    {
                        writer.Write("{\"Unavailable\":\"Source metadata was invalid or exceeded the excerpt limit.\"}");
                    }
                }
                else writer.Write(Redact(content, home));
            }
            Add("report.json", JsonSerializer.Serialize(new
            {
                CreatedUtc = DateTimeOffset.UtcNow,
                Kernel = LinuxSystemInfo.Head("/proc/sys/kernel/osrelease", 256),
                OperatingSystem = RuntimeInformation.OSDescription,
                Architecture = RuntimeInformation.OSArchitecture.ToString(),
                Distribution = LinuxSystemInfo.Head("/etc/os-release", 8192),
                Cpu = LinuxSystemInfo.Cpu(),
                Gpus = LinuxSystemInfo.Gpus(), Workflow = forge == null ? "Steam" : "Forge",
                Selection = forge == null ? SafeSelection(gameDir, settings) : null,
                Forge = forge,
                SteamRoots = LinuxPlatform.SteamRoots(home).Where(Directory.Exists).Select(p => Redact(p, home)).ToArray(),
                Privacy = "Local export only. No raw settings, environment dump, game memory or automatic upload. Credential-like lines are filtered; text redaction is best-effort. Inspect before sharing."
            }, Json));
            Add("launcher-history.json", JsonSerializer.Serialize(ReadHistory(config), Json));
            Add("memory-telemetry.json", JsonSerializer.Serialize(new
            {
                CapturedAtReportUtc = ProcessMemorySampler.CaptureObservation(includeSessionProcesses: true),
                ForgeSessionMemory = forge?.SessionMemory,
                History = forge?.MemoryHistory
            }, Json));
            try
            {
            var session = forge != null || gameDir is null ? null : LinuxRecording.LatestSession(gameDir);
            if (session is not null)
            {
                foreach (var name in new[] { "selection-at-launch.json", "selection.json", "status.txt", "proton-version.txt" })
                    if (File.Exists(Path.Combine(session, name))) Add("session/" + name, Tail(Path.Combine(session, name), 32768));
                FileSafety.RejectLink(Path.Combine(session, "proton"));
                Add("session/proton.log", Tail(Path.Combine(session, "proton", "steam-553850.log")));
                var mango = Path.Combine(session, "mangohud");
                FileSafety.RejectLink(mango);
                if (Directory.Exists(mango))
                    foreach (var csv in Directory.EnumerateFiles(mango, "*.csv").OrderByDescending(File.GetLastWriteTimeUtc).Take(2).Select((path, i) => (path, i)))
                        Add($"session/mangohud-{csv.i + 1}.csv", Tail(csv.path, 1024 * 1024));
            }
            else if (forge != null)
            {
                Add("session.txt", "Forge status is the launcher's last observed state, not proof of mission completion or multiplayer. Steam fallback recordings are excluded. For a game crash also export the session report from HellForge; this ZIP does not collect raw account captures, profile data or crash memory.");
            }
            else
            {
                var userHome = home ?? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
                var protonLog = new[] { Path.Combine(userHome, "steam-553850.log"), Path.Combine(userHome, "snap/steam/common/steam-553850.log") }
                    .Where(File.Exists).OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault() ?? Path.Combine(userHome, "steam-553850.log");
                Add("proton.log", Tail(protonLog));
                Add("session.txt", "No recorded session is available. Selected Proton version is unknown; use recording setup and record a launch to capture the actual runtime version.");
            }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
            { Add("collection-note.txt", "Some session files were unavailable: " + ex.Message); }
            Add("README.txt", "Support report saved locally. Log excerpts are size-limited and redacted on a best-effort basis. Review before sharing. Missing metrics or a missing Proton log mean they were unavailable; they are not evidence of a successful capture. Full recordings remain in the game's mods_diagnostics/sessions folder.");
        }
        return output;
    }

    internal static void WritePrivate(string path, string text)
    {
        FileSafety.RejectLink(Path.GetDirectoryName(path)!); FileSafety.RejectLink(path);
        var temporary = FileSafety.Child(Path.GetDirectoryName(path)!, Guid.NewGuid().ToString("N") + ".tmp");
        try
        {
            using (var file = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write))
            {
                if (OperatingSystem.IsLinux()) File.SetUnixFileMode(temporary, UnixFileMode.UserRead | UnixFileMode.UserWrite);
                file.Write(Encoding.UTF8.GetBytes(text));
            }
            File.Move(temporary, path, true);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}

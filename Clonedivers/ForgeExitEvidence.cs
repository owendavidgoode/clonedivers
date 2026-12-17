using System.Buffers;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

/// <summary>Correlates a completed Forge run with its process handle and bounded shutdown records.</summary>
internal static class ForgeExitEvidence
{
    internal const string AssistedMessage = "Forge finished closing the game. Check the last mission result before continuing.";
    internal const string UnconfirmedMessage = "The session ended, but the final game exit could not be confirmed.";
    internal sealed record Evidence(int? FinalCode, bool Assisted, bool Unconfirmed, bool Fault);
    sealed record Observed(string Directory, int Pid, DateTimeOffset Started, DateTimeOffset Created, Process Game);
    sealed record Receipt(string Run, int Pid, long StartedTicks, long CreatedTicks, int FinalCode);

    // HellForge 0.4 never writes "cleanup_failed": PlaySession.CleanUp records each failed step under its own key while
    // status stays "observed". Mirror its SessionIntegrity.LastEndedUnclean, plus the steps that put files back.
    internal static string? CleanupProblem(JsonElement result)
    {
        foreach (var key in new[] { "cleanupError", "jobStopTimeout", "jobStopError", "releaseHoldsError", "sdkShimRestoreFailure", "sandboxCopyBackError" })
            if (result.TryGetProperty(key, out var value)) return value.ValueKind == JsonValueKind.String ? key + ": " + value.GetString() : key;
        foreach (var key in new[] { "jobEmpty", "sdkShimOriginalsRestored" })
            if (result.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.False) return key + " = false";
        return null;
    }

    static readonly object Gate = new();
    static Observed? current;
    static (string Directory, Receipt Value)? lastConfirmed;
    const string Primary = "clonedivers-process-exit.json";
    const string Recovery = "clonedivers-process-exit.recovered.json";

    static bool Recoverable(Exception ex) => ex is IOException or UnauthorizedAccessException or InvalidDataException
        or InvalidOperationException or ArgumentException or Win32Exception or JsonException or NotSupportedException;

    // Keep a single handle to the exact game. On Windows a non-active exit code can precede
    // the process signal. A later job stop can still change that code during teardown.
    internal static void Observe(string root, string? run)
    {
        if (!OperatingSystem.IsWindows() || string.IsNullOrWhiteSpace(run)) return;
        try
        {
            var logs = FileSafety.Child(root, "logs");
            var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(run));
            var id = Path.GetFileName(folder);
            if (!Guid.TryParseExact(id, "N", out _) ||
                !PathEquals(folder, FileSafety.Child(FileSafety.Child(logs, "sessions"), id))) return;
            lock (Gate) if (current != null && PathEquals(folder, current.Directory)) return;
            var path = FileSafety.Child(logs, "play-session.json");
            if (!Small(path)) return;
            using var doc = JsonDocument.Parse(File.ReadAllBytes(path));
            var launch = doc.RootElement;
            if (!Text(launch, "runId", out var token) || token != id ||
                !Text(launch, "run", out var observedPath) || !PathEquals(folder, observedPath) ||
                !Time(launch, "startedUtc", out var when)) return;
            var line = ReadTail(FileSafety.Child(folder, "session.log"));
            var match = Regex.Match(line, @"The game is running against the local backend \(PID ([0-9]{1,10})\)\.");
            if (!match.Success || !int.TryParse(match.Groups[1].Value, out var pid) || pid <= 0) return;
            Process? game = Process.GetProcessById(pid);
            try
            {
                var exe = Path.Combine(root, "game", "bin", "helldivers2.exe");
                var start = new DateTimeOffset(game.StartTime);
                if (game.MainModule?.FileName is not { } file || !PathEquals(file, exe) ||
                    start < when || game.WaitForExit(0)) return;
                _ = game.SafeHandle;
                lock (Gate)
                {
                    current?.Game.Dispose();
                    current = new(folder, pid, when, start, game);
                    game = null;
                }
            }
            finally { game?.Dispose(); }
        }
        catch (Exception error) when (Recoverable(error)) { }
    }

    static bool PathEquals(string a, string b) =>
        string.Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(a)),
                      Path.TrimEndingDirectorySeparator(Path.GetFullPath(b)), PlatformPaths.Comparison);

    static bool Small(string file) => File.Exists(file) && new FileInfo(file).Length is > 0 and <= 16 * 1024;

    static bool Text(JsonElement obj, string key, out string value)
    {
        value = "";
        if (obj.ValueKind != JsonValueKind.Object || !obj.TryGetProperty(key, out var element)
            || element.ValueKind != JsonValueKind.String) return false;
        value = element.GetString() ?? "";
        return value.Length > 0;
    }

    static bool Time(JsonElement obj, string key, out DateTimeOffset time)
    {
        time = default;
        return Text(obj, key, out var value) && DateTimeOffset.TryParse(value, CultureInfo.InvariantCulture,
            DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out time);
    }

    static string ReadTail(string path) => ReadTail(path, static bytes => Encoding.UTF8.GetString(bytes));

    // Consume the exact snapshot before returning the buffer. Status polling
    // must see replacements and appends, even at an unchanged file length.
    delegate T TailReader<T>(ReadOnlySpan<byte> bytes);
    static T ReadTail<T>(string path, TailReader<T> parse)
    {
        if (!File.Exists(path)) return parse([]);
        for (int attempt = 0; ; attempt++)
        {
            try
            {
                using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                var length = file.Length;
                int count = (int)Math.Min(length, CrashTriage.MaxLogTailBytes);
                file.Seek(length - count, SeekOrigin.Begin);
                var bytes = ArrayPool<byte>.Shared.Rent(count);
                try
                {
                    file.ReadExactly(bytes.AsSpan(0, count));
                    return parse(bytes.AsSpan(0, count));
                }
                finally { ArrayPool<byte>.Shared.Return(bytes, clearArray: true); }
            }
            catch (IOException) when (attempt < 3) { Thread.Sleep(15 << attempt); }
        }
    }

    static int? FinalCode(string folder, int pid, DateTimeOffset start, DateTimeOffset end, ref bool pending)
    {
        lock (Gate)
        {
            // A session report can precede process signaling. Never substitute a file
            // or a provisional zero while we still own the exact unsignaled handle.
            if (current is { } observed && PathEquals(folder, observed.Directory))
            {
                pending = true;
                if (observed.Pid != pid || observed.Started != start || observed.Created < start ||
                    observed.Created > end || !observed.Game.WaitForExit(0)) return null;
                observed.Game.Refresh();
                var code = observed.Game.ExitCode;
                observed.Game.Dispose();
                current = null;
                var receipt = new Receipt(Path.GetFileName(folder), pid, start.UtcTicks, observed.Created.UtcTicks, code);
                lastConfirmed = (folder, receipt);
                // Status and triage may run back to back. Keep the terminal code even
                // if a stale sidecar or transient write failure prevents persistence.
                foreach (var name in new[] { Primary, Recovery })
                {
                    try
                    {
                        var path = FileSafety.Child(folder, name);
                        if (!File.Exists(path) && TryPersist(path, receipt)) break;
                    }
                    catch (Exception error) when (Recoverable(error)) { }
                }
                return code;
            }
            if (lastConfirmed is { } last && PathEquals(folder, last.Directory))
            {
                pending = true;
                var saved = last.Value;
                return saved.Pid == pid && saved.StartedTicks == start.UtcTicks &&
                    saved.CreatedTicks <= end.UtcTicks ? saved.FinalCode : null;
            }
        }
        return ReadReceipt(folder, Recovery, pid, start, end, ref pending) ??
            ReadReceipt(folder, Primary, pid, start, end, ref pending);
    }

    static int? ReadReceipt(string folder, string name, int pid, DateTimeOffset start, DateTimeOffset end, ref bool pending)
    {
        // An incomplete positional record can deserialize a missing FinalCode as zero.
        // Do not let a corrupt sidecar suppress the process handle or independent journal.
        try
        {
            var path = FileSafety.Child(folder, name);
            if (!File.Exists(path)) return null;
            pending = true;
            if (Small(path))
            {
                using var doc = JsonDocument.Parse(File.ReadAllBytes(path));
                var row = doc.RootElement;
                if (row.ValueKind == JsonValueKind.Object && row.EnumerateObject().Count() == 5 &&
                    Text(row, nameof(Receipt.Run), out var id) && id == Path.GetFileName(folder) &&
                    row.TryGetProperty(nameof(Receipt.Pid), out var p) && p.TryGetInt32(out var savedPid) && savedPid == pid &&
                    row.TryGetProperty(nameof(Receipt.StartedTicks), out var s) && s.TryGetInt64(out var begin) && begin == start.UtcTicks &&
                    row.TryGetProperty(nameof(Receipt.CreatedTicks), out var c) && c.TryGetInt64(out var created) &&
                    created >= start.UtcTicks && created <= end.UtcTicks &&
                    row.TryGetProperty(nameof(Receipt.FinalCode), out var f) && f.TryGetInt32(out var codeOnDisk))
                    return codeOnDisk;
            }
        }
        catch (Exception error) when (Recoverable(error)) { }
        return null;
    }

    static bool TryPersist<T>(string path, T value)
    {
        var temp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        bool owned = false;
        try
        {
            if (File.Exists(path)) return false;
            using (var output = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                owned = true;
                JsonSerializer.Serialize(output, value);
                output.Flush(flushToDisk: true);
            }
            File.Move(temp, path, overwrite: false);
            owned = false;
            return true;
        }
        catch (Exception error) when (Recoverable(error)) { return false; }
        finally
        {
            if (owned)
                try { File.Delete(temp); }
                catch (Exception error) when (Recoverable(error)) { }
        }
    }

    static (bool Assisted, bool Fault) GuardFlags(ReadOnlySpan<byte> bytes, int pid, DateTimeOffset start, DateTimeOffset end)
    {
        if (bytes.IsEmpty) return default;
        // UTF-8 with replacement decoding produces at most one UTF-16 unit per byte.
        var chars = ArrayPool<char>.Shared.Rent(bytes.Length);
        try
        {
            var length = Encoding.UTF8.GetChars(bytes, chars);
            return GuardFlags(chars.AsSpan(0, length), pid, start, end);
        }
        finally { ArrayPool<char>.Shared.Return(chars, clearArray: true); }
    }

    static (bool Assisted, bool Fault) GuardFlags(ReadOnlySpan<char> tail, int pid, DateTimeOffset start, DateTimeOffset end)
    {
        bool assisted = false, fault = false;
        var owner = $"pid={pid}";
        Span<Range> fields = stackalloc Range[3];
        while (!tail.IsEmpty)
        {
            var lf = tail.IndexOf('\n');
            var line = lf < 0 ? tail : tail[..lf];
            tail = lf < 0 ? default : tail[(lf + 1)..];
            if (line.Split(fields, ' ') != 3 || !line[fields[1]].SequenceEqual(owner)) continue;
            var message = line[fields[2]];
            var intervention = message.Contains("guard_intervention=1", StringComparison.Ordinal) ||
                message.Contains("TerminateProcess(", StringComparison.Ordinal);
            var failure = message.Contains("teardown fault", StringComparison.Ordinal) ||
                message.Contains("unhandled fault", StringComparison.Ordinal) ||
                message.StartsWith("passed on: exception", StringComparison.Ordinal) ||
                message.StartsWith("passed on: severe fault", StringComparison.Ordinal);
            if ((!intervention && !failure) ||
                !DateTimeOffset.TryParse(line[fields[0]], CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out var stamp)
                || stamp < start || stamp > end) continue;
            assisted |= intervention;
            fault |= failure;
        }
        return (assisted, fault);
    }

    // Retry only the recognized log name under the known profile. A diagnostic message
    // never supplies an arbitrary path. Preserve the runner's original result unchanged.
    static (bool Assisted, bool Fault) RetryCollection(string local, string folder, string error,
        int pid, DateTimeOffset start, DateTimeOffset end)
    {
        if (!error.Contains("SharingViolation", StringComparison.OrdinalIgnoreCase)) return default;
        var path = error.Replace('\\', '/');
        var name = path.Split('/').Last();
        if (!name.EndsWith(".log", StringComparison.OrdinalIgnoreCase)) return default;
        var allowed = new[] { "Clonedivers", "CowboyBingus/Helldivers2/Logs" }.FirstOrDefault(dir =>
            path.EndsWith("/Local/" + dir + "/" + name, StringComparison.OrdinalIgnoreCase));
        if (allowed == null) return default;
        var receipt = FileSafety.Child(folder, "clonedivers-log-retry.json");
        bool guard = allowed == "Clonedivers" && name.Equals("clean-exit.log", StringComparison.OrdinalIgnoreCase);
        // A recovered log can rotate before the next Diagnostics read. Keep
        // only positive, session-bound signals. Never regrade display snippets.
        var scope = FormattableString.Invariant($"{Path.GetFileName(folder)}/{pid}/{start.UtcTicks}/{end.UtcTicks}");
        if (File.Exists(receipt))
        {
            if (!guard || !Small(receipt)) return default;
            using var doc = JsonDocument.Parse(File.ReadAllBytes(receipt));
            var row = doc.RootElement;
            if (row.ValueKind != JsonValueKind.Object || row.EnumerateObject().Count() != 8 ||
                !Text(row, "File", out var sourceName) || sourceName != name ||
                !Text(row, "TailSha256", out var sha) || !FileSafety.IsSha256(sha) ||
                !row.TryGetProperty("Lines", out var linesOnDisk) || linesOnDisk.ValueKind != JsonValueKind.Array ||
                !Text(row, "InitialError", out var initial) || initial != "SharingViolation" ||
                !row.TryGetProperty("Recovered", out var ok) || ok.ValueKind != JsonValueKind.True ||
                !Text(row, "GuardScope", out var saved) || saved != scope ||
                !row.TryGetProperty("GuardAssisted", out var assisted) || assisted.ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
                !row.TryGetProperty("GuardFault", out var fault) || fault.ValueKind is not (JsonValueKind.True or JsonValueKind.False)) return default;
            return (assisted.GetBoolean(), fault.GetBoolean());
        }
        var source = local;
        foreach (var segment in allowed.Split('/')) source = FileSafety.Child(source, segment);
        source = FileSafety.Child(source, name);
        var file = new FileInfo(source);
        if (!file.Exists || file.LastWriteTimeUtc < start.UtcDateTime || file.LastWriteTimeUtc > end.UtcDateTime.AddSeconds(5)) return default;
        var text = ReadTail(source);
        if (text.Length == 0) return default;
        var lines = SquadReportClient.ScrubMultilineLines(text.Split('\n'))
            .Where(line => line.Contains("guard_intervention=1", StringComparison.Ordinal)
                || line.Contains("crash: ", StringComparison.OrdinalIgnoreCase) || line.Contains("error", StringComparison.OrdinalIgnoreCase))
            .TakeLast(8).Select(CrashTriage.SanitizeLogLine).ToArray();
        var flags = guard ? GuardFlags(text, pid, start, end) : default;
        TryPersist(receipt, new { File = name, InitialError = "SharingViolation", Recovered = true,
            TailSha256 = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))), Lines = lines,
            GuardScope = guard ? scope : null, GuardAssisted = flags.Assisted, GuardFault = flags.Fault });
        return flags;
    }

    // The runner copies successful log collections as "<parent>-<name>".
    // A profile can rotate between exit and Diagnostics. Never follow a result path.
    static bool HasArchivedGuard(JsonElement result)
    {
        if (!result.TryGetProperty("engineLogFiles", out var files) || files.ValueKind != JsonValueKind.Array)
            return false;
        string? declared = null;
        foreach (var item in files.EnumerateArray())
        {
            if (item.ValueKind != JsonValueKind.String) return false;
            var source = item.GetString()!.Replace('\\', '/');
            if (!source.EndsWith("/Clonedivers/clean-exit.log", StringComparison.OrdinalIgnoreCase)) continue;
            if (!source.EndsWith("/userdata/environment/Local/Clonedivers/clean-exit.log", StringComparison.OrdinalIgnoreCase))
                return false;
            // The profile and userdata collections can enumerate the same file twice.
            if (declared != null && declared != source) return false;
            declared = source;
        }
        return declared != null;
    }

    internal static Evidence Read(string folder, JsonElement result)
    {
        bool assisted = CrashTriage.ParseSessionExitCode(result) == CrashTriage.HellForgeStopExitCode ||
            (result.TryGetProperty("gameExitedNaturally", out var natural) && natural.ValueKind == JsonValueKind.False);
        bool jobBusy = result.TryGetProperty("jobActiveAtStop", out var active) && active.ValueKind == JsonValueKind.Number
            && active.TryGetInt32(out int count) && count > 0;
        // An upstream signal timeout also disqualifies a provisional zero.
        jobBusy |= result.TryGetProperty("gameExitWaitTimedOut", out var wait) && wait.ValueKind == JsonValueKind.True;
        bool fault = false;
        int? final = null;
        try
        {
            if (!Text(result, "runId", out var run) || !Guid.TryParseExact(run, "N", out _) || run != Path.GetFileName(folder)
                || !Time(result, "startedUtc", out var start) || !Time(result, "completedUtc", out var end) || end < start
                || !result.TryGetProperty("gamePid", out var process) || process.ValueKind != JsonValueKind.Number
                || !process.TryGetInt32(out var pid) || pid <= 0)
                return new(null, assisted, jobBusy, false);
            try { final = FinalCode(folder, pid, start, end, ref jobBusy); }
            catch (Exception err) when (Recoverable(err)) { }
            if (final == CrashTriage.HellForgeStopExitCode) assisted = true;
            void ReadGuard(string parent, string name)
            {
                (bool Assisted, bool Fault) flags;
                try { flags = ReadTail(FileSafety.Child(parent, name), bytes => GuardFlags(bytes, pid, start, end)); }
                catch (Exception err) when (Recoverable(err)) { return; }
                assisted |= flags.Assisted;
                fault |= flags.Fault;
            }

            // The retained copy can add evidence, never clear local or runner signals.
            if (HasArchivedGuard(result))
            {
                try { ReadGuard(FileSafety.Child(folder, "engine-logs"), "Clonedivers-clean-exit.log"); }
                catch (Exception error) when (Recoverable(error)) { }
            }
            var root = Directory.GetParent(folder)?.Parent?.Parent?.FullName;
            if (root != null)
            {
                var local = FileSafety.Child(FileSafety.Child(FileSafety.Child(root, "userdata"), "environment"), "Local");
                var owner = FileSafety.Child(local, "Clonedivers");
                ReadGuard(owner, "clean-exit.log");
                ReadGuard(owner, "clean-exit.journal");
                if (Text(result, "engineLogError", out var error))
                {
                    var retry = RetryCollection(local, folder, error, pid, start, end);
                    assisted |= retry.Assisted;
                    fault |= retry.Fault;
                }
            }
        }
        catch (Exception error) when (Recoverable(error)) { }
        return new(final, assisted, jobBusy && final == null, fault);
    }
}

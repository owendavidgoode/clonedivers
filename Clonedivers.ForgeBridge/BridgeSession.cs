using System.Text;
using System.Text.Json;

namespace Clonedivers.ForgeBridge;

/// <summary>A persistent Windows-side CLI proxy so Linux never re-enters another namespace for status/stop.</summary>
internal sealed class BridgeSession(Func<IReadOnlyList<string>, CancellationToken, Task<JsonElement>> execute)
{
    readonly PlayerCommands? player;
    internal BridgeSession(PlayerCommands player) : this(player.RunAsync) => this.player = player;
    internal const int MaxRequest = 16 * 1024;
    internal const string Build = HellForgePack.SupportedBuild;
    string? ownedRun;

    static StringComparison RunComparison =>
        OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;

    static string? SessionRun(JsonElement session) =>
        session.TryGetProperty("lastRun", out var path) && path.ValueKind == JsonValueKind.String ? path.GetString() : null;

    // The session owns both ends of the protocol for its entire lifetime,
    // including the final owned-run check and stop on EOF.
    internal async Task ServeAsync(TextReader input, TextWriter output, CancellationToken ct = default)
    {
        using var ownedInput = input;
        await using var ownedOutput = output;
        try
        {
            while (await ReadLineAsync(input, MaxRequest, ct) is { } line)
            {
                long? id = null;
                object reply;
                try
                {
                    using var request = JsonDocument.Parse(line);
                    var fields = new HashSet<string>(StringComparer.Ordinal);
                    if (request.RootElement.EnumerateObject().Any(field => !fields.Add(field.Name)))
                        throw new InvalidDataException("Duplicate bridge request field.");
                    id = request.RootElement.GetProperty("id").GetInt64();
                    if (id <= 0) throw new InvalidDataException("Request id must be positive.");
                    var args = request.RootElement.GetProperty("args").EnumerateArray().Select(a => a.GetString()
                        ?? throw new InvalidDataException("Command arguments must be strings.")).ToArray();
                    Validate(args);
                    JsonElement? accountStatus = null;
                    if (args[0] is not ("status" or "mods" or "profiles" or "settings" or "logs" or "account-status" or "player-status" or "gameplay-status") || args.Length > 1)
                    {
                        var status = await execute(["status"], ct);
                        // Cleanup must remain available when readiness/version checks have changed.
                        if (args[0] is not ("stop" or "select-mode" or "open-manager")) RequirePinnedIsolation(status);
                        var running = status.GetProperty("session").GetProperty("running").GetBoolean();
                        if (args[0] == "stop")
                        {
                            var session = status.GetProperty("session");
                            var current = SessionRun(session);
                            if (ownedRun != null && (!running || !string.IsNullOrWhiteSpace(current)) &&
                                !string.Equals(current, ownedRun, RunComparison))
                            {
                                ownedRun = null;
                                if (!running) throw new InvalidOperationException("Forge could not confirm cleanup for the original session. Check Session details before retrying.");
                            }
                            if (!running) { ownedRun = null; RequireCompletedCleanup(status); reply = new { id, ok = true, result = new { @event = "already-stopped" } }; await WriteAsync(output, reply, ct); continue; }
                            if (ownedRun == null || !string.Equals(current, ownedRun, RunComparison))
                                throw new InvalidOperationException("This bridge does not own the running session. End it in the launcher that started it.");
                            reply = new { id, ok = true, result = await StopOwnedAsync(ownedRun, ct) }; await WriteAsync(output, reply, ct); continue;
                        }
                        else if (running) throw new InvalidOperationException("Finish the running session before changing or launching Forge.");
                        if (args[0] is "select-account" or "account-import") accountStatus = status;
                    }
                    var result = player != null && accountStatus.HasValue
                        ? await player.RunAsync(args, ct, accountStatus) : await execute(args, ct);
                    if (args[0] == "play")
                    {
                        if (result.GetProperty("event").GetString() != "started" || result.GetProperty("run").GetString() is not { Length: > 0 } run)
                            throw new InvalidDataException("Official CLI did not acknowledge a session with a run folder.");
                        ownedRun = run;
                    }
                    reply = new { id, ok = true, result };
                }
                // Only the caller's token ends the bridge. A CLI time limit (the killed CLI is confirmed
                // exited, else OutcomeUnknown) is a definitive failure reply that keeps the stream usable.
                catch (Exception error) when (error is not OperationCanceledException || !ct.IsCancellationRequested)
                {
                    reply = new { id, ok = false, error = error is OperationCanceledException
                        ? "The official Forge CLI did not finish in time and was stopped. Review Session details and the mod state before retrying." : error.Message };
                }
                await WriteAsync(output, reply, ct);
            }
        }
        finally
        {
            // EOF is a crashed/closed native frontend. Ask the official CLI to end only our session.
            // Never kill Wine/game/process trees: the official runner owns all cleanup.
            if (ownedRun != null)
            {
                using var cleanup = new CancellationTokenSource(StopWait + TimeSpan.FromMinutes(1));
                var status = await execute(["status"], cleanup.Token);
                var session = status.GetProperty("session");
                if (session.GetProperty("running").GetBoolean() &&
                    string.Equals(SessionRun(session), ownedRun, RunComparison))
                    await StopOwnedAsync(ownedRun, cleanup.Token);
            }
        }
    }

    internal TimeSpan StopWait { get; init; } = TimeSpan.FromMinutes(2);
    internal TimeSpan StopPoll { get; init; } = TimeSpan.FromMilliseconds(250);

    // `stop --wait yes` prints one JSON line per status until "ended", which is not one reply document.
    // Request the stop alone, then poll status as the Windows client's End session does.
    async Task<JsonElement> StopOwnedAsync(string run, CancellationToken ct)
    {
        if ((await execute(["stop", "--run", run], ct)).GetProperty("event").GetString() != "stopping")
            throw new InvalidDataException("Official CLI did not acknowledge the stop request.");
        var status = await HellForgeClient.WaitForCleanupAsync(token => execute(["status"], token),
            s =>
            {
                var observed = s.GetProperty("session");
                var running = observed.GetProperty("running").GetBoolean();
                var current = SessionRun(observed);
                // A live runner can briefly omit its path. Keep the existing
                // deadline for that case, but never certify a different run.
                if (string.IsNullOrWhiteSpace(current) && running) return true;
                if (!string.Equals(current, run, RunComparison))
                {
                    ownedRun = null;
                    throw new InvalidOperationException("Forge could not confirm cleanup for the original session. Check Session details before retrying.");
                }
                return running;
            }, StopWait, StopPoll,
            "HellForge accepted End session. The wait timed out before the launcher could confirm whether cleanup is still running. Keep the launcher open and retry End session. Do not repair an active game.", ct);
        ownedRun = null;
        var session = status.GetProperty("session");
        var last = session.TryGetProperty("lastStatus", out var text) && text.ValueKind == JsonValueKind.String ? text.GetString() : null;
        RequireCompletedCleanup(status);
        return JsonSerializer.SerializeToElement(new { @event = "ended", status = last, logs = run });
    }

    static void RequireCompletedCleanup(JsonElement status)
    {
        var session = status.GetProperty("session");
        var run = SessionRun(session);
        var last = session.TryGetProperty("lastStatus", out var text) && text.ValueKind == JsonValueKind.String ? text.GetString() : null;
        var failure = session.TryGetProperty("lastFailure", out var error) && error.ValueKind == JsonValueKind.String ? error.GetString() : null;
        failure ??= CompletedCleanupProblem(status.GetProperty("install").GetString()!, run);
        // "observed" only describes runner completion; separate result keys record copy-back/restore failures.
        if (failure != null || run != null && last != "observed" || !status.GetProperty("ready").GetProperty("gameCopy").GetBoolean())
            throw new InvalidOperationException("The session stopped, but HellForge cleanup needs attention. " +
                (failure ?? "Open Session details before launching again."));
    }

    static string? CompletedCleanupProblem(string root, string? run)
    {
        if (string.IsNullOrWhiteSpace(run)) return null;
        try
        {
            root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
            var sessions = Path.Combine(root, "logs", "sessions");
            var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(run));
            if (!string.Equals(Path.GetDirectoryName(folder), sessions, OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal) ||
                !Guid.TryParseExact(Path.GetFileName(folder), "N", out _)) return null;
            var path = Path.Combine(folder, "result.json");
            using var result = JsonDocument.Parse(FileSafety.ReadMetadata(path, 1024 * 1024));
            return result.RootElement.ValueKind == JsonValueKind.Object ? ForgeExitEvidence.CleanupProblem(result.RootElement) : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or ArgumentException or InvalidOperationException) { return null; }
    }

    static async Task WriteAsync(TextWriter output, object reply, CancellationToken ct)
    {
        await output.WriteLineAsync(JsonSerializer.Serialize(reply).AsMemory(), ct);
        await output.FlushAsync(ct);
    }

    internal static async Task<string?> ReadLineAsync(TextReader reader, int limit, CancellationToken ct)
    {
        var line = new StringBuilder();
        var one = new char[1];
        while (await reader.ReadAsync(one.AsMemory(), ct) != 0)
        {
            if (one[0] == '\n') return line.ToString().TrimEnd('\r');
            if (line.Length >= limit && !(line.Length == limit && one[0] == '\r')) throw new InvalidDataException("Bridge input exceeds the request limit.");
            line.Append(one[0]);
        }
        return line.Length == 0 ? null : throw new EndOfStreamException("Bridge closed mid-request.");
    }

    internal static void RequirePinnedIsolation(JsonElement status)
    {
        static string? PropText(JsonElement obj, string key) =>
            obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString() : null;
        static int? PropInt(JsonElement obj, string key) =>
            obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.Number && v.TryGetInt32(out var n) ? n : null;
        static bool PropBool(JsonElement obj, string key) =>
            obj.ValueKind == JsonValueKind.Object && obj.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.True;

        if (!HellForgeRelease.Supports(PropText(status, "hellforge")) ||
            PropText(status, "engine") != HellForgeRelease.Engine ||
            PropInt(status, "modSdk") != HellForgeRelease.Sdk)
            throw new InvalidDataException("This Forge version is outside the pinned Clonedivers trial. No engine upgrade is applied.");
        if (PropText(status, "gameBuild") != Build)
            throw new InvalidDataException(HellForgeClient.UnsupportedGameBuildMessage);
        if (PropText(status, "networkBlock") != "linux-netns" ||
            !OperatingSystem.IsLinux() && (!status.TryGetProperty("ready", out var ready) || !PropBool(ready, "linuxNamespace")) ||
            !status.TryGetProperty("settings", out var settings) || !PropBool(settings, "sandbox"))
            throw new InvalidOperationException("Official Linux namespace and sandbox checks must pass; no isolation setting will be changed.");
    }

    internal static void Validate(string[] args)
    {
        if (args.Length == 0 || args.Length > 23 || args.Any(a => string.IsNullOrWhiteSpace(a) || a.Length > 4096 || a.Contains('\0') || a.Contains('\n') || a.Contains('\r')))
            throw new ArgumentException("Invalid bridge command.");
        if (args.Length == 1 && args[0] is "status" or "mods" or "profiles" or "settings" or "logs" or "stop" or "account-status" or "account-import" or "select-account" or "player-status" or "prepare-regular" or "activate-pack" or "recover-pack" or "open-manager" or "gameplay-status" or "recover-gameplay") return;
        if (args.SequenceEqual(new[] { "play", "--profile", "default" })) return;
        var allowed = args[0] switch {
            "mod-switch" => new[] { "--id", "--on" },
            "mod-order" => ["--ids"],
            "mod-pack" => ["--id", "--option", "--on", "--variant", "--all"],
            "mod-add" => ["--file"],
            "prepare-pack" => ["--file"],
            "install-gameplay" => ["--file"],
                "select-mode" => ["--mode", "--delta", "--texture", "--droids", "--covenant", "--enemy-skin", "--squid-skin", "--theater", "--play-without-sync"],
                "settings" => ["--profile", "--local-playfab", "--multiplayer", "--war"],
                _ => throw new ArgumentException("Unsupported bridge command.")
            };
        var values = new Dictionary<string, string>(StringComparer.Ordinal);
        for (var i = 1; i < args.Length; i += 2)
            if (i + 1 == args.Length || !allowed.Contains(args[i]) || !values.TryAdd(args[i], args[i + 1]))
                throw new ArgumentException("Unknown, duplicate or incomplete command option.");
        if (values.Count == 0) throw new ArgumentException("Missing command options.");
        foreach (var key in new[] { "--on", "--all" })
            if (values.TryGetValue(key, out var on) && on is not ("yes" or "no")) throw new ArgumentException("Expected yes or no.");
        if (args[0] == "mod-switch" && (!values.ContainsKey("--id") || !values.ContainsKey("--on"))) throw new ArgumentException("Missing mod switch options.");
        if (args[0] == "mod-pack" && (!values.ContainsKey("--id") || (!values.ContainsKey("--all") && !values.ContainsKey("--option")))) throw new ArgumentException("Missing pack options.");
        if (args[0] is "mod-add" or "prepare-pack" or "install-gameplay" && (!values.TryGetValue("--file", out var file) ||
            (OperatingSystem.IsLinux() ? !Path.IsPathFullyQualified(file) || file.Split('/').Contains("..") : !file.StartsWith("C:\\", StringComparison.OrdinalIgnoreCase) || file.Split('\\', '/').Contains(".."))))
            throw new ArgumentException("Import the verified artifact from this platform's staging cache.");
        if (args[0] == "select-mode" && (values.Count is < 5 or > 9 ||
            values.GetValueOrDefault("--mode") is not ("regular" or "clonedivers" or "empire") ||
            values.GetValueOrDefault("--texture") is not ("full" or "lighter" or "reduced1024" or "reduced512" or "potato256") ||
            new[] { "--delta", "--droids", "--covenant" }.Any(k => values.GetValueOrDefault(k) is not ("yes" or "no")) ||
            (values.TryGetValue("--enemy-skin", out var skin) && skin is not ("all-droids" or "mixed-droids" or "native-automatons")) ||
            (values.TryGetValue("--squid-skin", out var squid) && squid is not ("all-covenant" or "mixed-covenant" or "native-squids")) ||
            (values.TryGetValue("--theater", out var th) && !HostMutatorConfig.IsValidTheaterPreset(th)) ||
            (values.TryGetValue("--play-without-sync", out var pws) && pws is not ("yes" or "no"))))
            throw new ArgumentException("Choose Regular, Clones or Empire with known texture/options values.");
        if (args[0] == "settings")
            foreach (var (key, value) in values)
                if (key == "--profile" && value != "default" || key is "--local-playfab" or "--multiplayer" && value != "yes" || key == "--war" && !Clonedivers.HellForgeClient.IsValidWarMode(value))
                    throw new ArgumentException("Player settings use the default account, local backend, Steam multiplayer and a supported Galactic War mode.");
    }
}

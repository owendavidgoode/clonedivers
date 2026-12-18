using System.Text;
using System.Text.Json;
using Clonedivers.ForgeBridge;

namespace Clonedivers.ForgeBridge.Tests;

internal static class CleanupFlowTests
{
    // Delay only the first read after the stop acknowledgement. The normal CLI has its
    // own, longer timeout, and must finish unwinding before a retry can be attempted.
    sealed class SlowStatus : IHellForgeCommands
    {
        internal readonly Fake Cli = new() { Root = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N")) };
        internal bool Cancelled;
        internal bool Finished;
        bool block = true;
        internal CancellationTokenSource? Caller;
        bool stopping;

        public async Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            if (args[0] == "stop") stopping = true;
            if (args[0] == "status" && stopping && block)
            {
                block = false;
                Caller?.Cancel();
                try { await Task.Delay(900, ct); }
                finally { Cancelled = ct.IsCancellationRequested; Finished = true; }
            }
            return await Cli.Execute(args, ct);
        }
    }

    static async Task Deadlines(Action<bool, string> check)
    {
        var limit = TimeSpan.FromMilliseconds(100);
        var windows = new SlowStatus();
        windows.Cli.Running = true;
        var client = new HellForgeClient(windows.Cli.Root, windows);
        var clock = System.Diagnostics.Stopwatch.StartNew();
        var timedOut = false;
        try { await client.EndSessionAsync(wait: limit); }
        catch (TimeoutException error) when (error.Message.Contains("cleanup is still running")) { timedOut = true; }
        Console.WriteLine($"Windows slow status: {clock.ElapsedMilliseconds} ms, cancelled={windows.Cancelled}, timeout={timedOut}");

        var bridge = new SlowStatus();
        bridge.Cli.StatusesUntilEnded = 1;
        var output = new StringWriter();
        string Request(int id, params string[] args) => JsonSerializer.Serialize(new { id, args }) + "\n";
        clock.Restart();
        await new BridgeSession(bridge.RunAsync) { StopWait = limit, StopPoll = TimeSpan.FromMilliseconds(1) }
            .ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop") + Request(3, "stop")), output);
        Console.WriteLine($"Bridge slow status with retry: {clock.ElapsedMilliseconds} ms, cancelled={bridge.Cancelled}");
        var replies = output.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries).Select(line => JsonSerializer.Deserialize<JsonElement>(line)).ToArray();
        check(timedOut && windows.Cancelled && windows.Finished, "Windows cleanup deadline interrupts and drains the slow status command");
        check(bridge.Cancelled && bridge.Finished && !replies[1].GetProperty("ok").GetBoolean() &&
            replies[1].GetProperty("error").GetString()!.Contains("cleanup is still running") &&
            replies[2].GetProperty("result").GetProperty("event").GetString() == "ended" &&
            bridge.Cli.Calls.Count(a => a.SequenceEqual(new[] { "stop", "--run", bridge.Cli.Run })) == 2,
            "Bridge cleanup deadline interrupts the poll, retains ownership and permits an explicit retry");

        // A normal status reply still saying "running" must not buy another poll
        // after the 250 ms delay overruns the remaining budget.
        var busy = new Fake { Root = windows.Cli.Root, Running = true, StatusesUntilEnded = 2 };
        timedOut = false;
        try { await new HellForgeClient(busy.Root, busy).EndSessionAsync(wait: limit); }
        catch (TimeoutException) { timedOut = true; }
        check(timedOut && busy.Running && busy.Calls.Count(a => a[0] == "status") == 2,
            "cleanup deadline includes the poll delay and prevents a late second status");
        await new HellForgeClient(busy.Root, busy).EndSessionAsync(wait: TimeSpan.Zero);
        check(!busy.Running && busy.Calls.Count(a => a[0] == "stop") == 2,
            "an immediately available stopped result remains valid with a zero budget");

        using var caller = new CancellationTokenSource();
        var cancel = new SlowStatus { Caller = caller };
        cancel.Cli.Running = true;
        var cancelled = false;
        try { await new HellForgeClient(cancel.Cli.Root, cancel).EndSessionAsync(caller.Token, limit); }
        catch (OperationCanceledException) when (caller.IsCancellationRequested) { cancelled = true; }
        check(cancelled && cancel.Finished, "player cancellation during cleanup stays distinct from timeout");
    }

    internal static async Task Run(Action<bool, string> check)
    {
        await Deadlines(check);
        // The next session can start and finish between stop acknowledgement
        // and the first status poll. A later result cannot certify this run.
        foreach (var state in new[] { "ended", "running", "unidentified", "transient", "before-ended", "before-unidentified", "before-original" })
        {
            var cli = new Fake { Root = Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString("N")) };
            int stops = 0, polls = 0;
            bool beforeStop = state.StartsWith("before-", StringComparison.Ordinal);
            async Task<JsonElement> Execute(IReadOnlyList<string> args, CancellationToken ct)
            {
                if (args[0] == "stop") ++stops;
                if (args[0] == "status" && (stops > 0 || beforeStop && cli.Running))
                {
                    ++polls;
                    var replacement = state == "transient" ? (polls == 1 ? null : cli.Run) :
                        state == "before-original" ? cli.Run : state is "unidentified" or "before-unidentified" ? null :
                        Path.Combine(cli.Root, "logs", "sessions", Guid.NewGuid().ToString("N"));
                    return JsonSerializer.SerializeToElement(new {
                        install = cli.Root, ready = new { gameCopy = true },
                        session = new { running = (state is "running" or "transient") && polls == 1, lastRun = replacement, lastStatus = "observed" }
                    });
                }
                return await cli.Execute(args, ct);
            }
            var output = new StringWriter();
            await new BridgeSession(Execute) { StopPoll = TimeSpan.FromMilliseconds(1) }.ServeAsync(
                new StringReader("{\"id\":1,\"args\":[\"play\",\"--profile\",\"default\"]}\n{\"id\":2,\"args\":[\"stop\"]}\n"), output);
            var response = JsonSerializer.Deserialize<JsonElement>(output.ToString().Split('\n')[1]);
            if (state == "before-original")
            {
                check(response.GetProperty("ok").GetBoolean() && stops == 0 && polls == 1,
                    "a completed original run is recognized when the game ends before the stop request");
                continue;
            }
            if (state == "transient")
            {
                check(response.GetProperty("ok").GetBoolean() && stops == 1 && polls == 2,
                    "temporary missing path while running waits for the original completed session");
                continue;
            }
            check(!response.GetProperty("ok").GetBoolean() && response.GetProperty("error").GetString()!.Contains("confirm cleanup") &&
                stops == (beforeStop ? 0 : 1) && polls == 1, "unrelated or unidentified status cannot certify cleanup or extend the stop wait: " + state);
        }
        var root = Path.Combine(Path.GetTempPath(), "bridge-cleanup-flow-" + Guid.NewGuid().ToString("N"));
        var run = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")); Directory.CreateDirectory(run);
        try
        {
            foreach (var encoding in new Encoding[] { new UTF8Encoding(false), Encoding.Unicode, Encoding.BigEndianUnicode })
            foreach (var (json, expected) in new (string, string?)[]
            {
                ("""{"status":"observed","sandboxCopyBackError":"fixture copy-back failed"}""", "sandboxCopyBackError"),
                ("""{"status":"observed","sdkShimRestoreFailure":"fixture restore failed"}""", "sdkShimRestoreFailure"),
                ("""{"status":"observed","sdkShimOriginalsRestored":false}""", "sdkShimOriginalsRestored"),
                ("""{"status":"observed","cleanupError":""", "Could not verify result.json"),
                ("""{"status":"observed","sdkShimOriginalsRestored":true}""", null)
            })
            {
                File.WriteAllText(Path.Combine(run, "result.json"), json, encoding);
                var running = false; var stops = 0; var statusesAfterStop = 0;
                Task<JsonElement> Execute(IReadOnlyList<string> args, CancellationToken ct)
                {
                    object result;
                    // Reuse even the SAME run folder after failed cleanup: only cleared ownership can refuse this stop.
                    if (args[0] == "status" && stops == 1) running = ++statusesAfterStop == 2;
                    if (args[0] == "status") result = new { install = root, gameBuild = BridgeSession.Build, hellforge = "0.5.0-beta (d8a8b46)", engine = "0.1.58", modSdk = 20,
                        networkBlock = "linux-netns", ready = new { linuxNamespace = true, gameCopy = true }, settings = new { sandbox = true },
                        session = new { running, lastRun = run, lastStatus = "observed", lastFailure = (string?)null } };
                    else if (args[0] == "play") { running = true; result = new { @event = "started", run }; }
                    else { stops++; running = false; result = new { @event = "stopping" }; }
                    return Task.FromResult(JsonSerializer.SerializeToElement(result));
                }
                string Request(int id, params string[] args) => JsonSerializer.Serialize(new { id, args }) + "\n";
                var output = new StringWriter();
                await new BridgeSession(Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop") + Request(3, "stop") + Request(4, "status")), output);
                var replies = output.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries).Select(line => JsonSerializer.Deserialize<JsonElement>(line)).ToArray();
                var key = encoding.WebName + " " + (expected ?? "clean");
                bool ok = replies[1].GetProperty("ok").GetBoolean();
                check(expected == null ? ok && replies[1].GetProperty("result").GetProperty("event").GetString() == "ended"
                    : !ok && replies[1].GetProperty("error").GetString()!.Contains(expected),
                    "observed stop checks retained result.json cleanup evidence: " + key);
                check(!replies[2].GetProperty("ok").GetBoolean() && replies[2].GetProperty("error").GetString()!.Contains("does not own the running session") && stops == 1,
                    "completed cleanup releases ownership even when another session reuses the same run: " + key);
                check(replies[3].GetProperty("ok").GetBoolean() && !running && stops == 1, "completed cleanup keeps diagnostics available without another stop at EOF: " + key);
            }
        }
        finally { Directory.Delete(root, true); }
    }
}

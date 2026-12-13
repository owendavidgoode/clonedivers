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
            bridge.Cli.Calls.Count(a => a.SequenceEqual(new[] { "stop", "--run", Fake.Run })) == 2,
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
        var root = Path.Combine(Path.GetTempPath(), "bridge-cleanup-flow-" + Guid.NewGuid().ToString("N"));
        var run = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N")); Directory.CreateDirectory(run);
        try
        {
            foreach (var cleanup in new[] { "\"sandboxCopyBackError\":\"fixture copy-back failed\"", "\"sdkShimRestoreFailure\":\"fixture restore failed\"", "\"sdkShimOriginalsRestored\":false" })
            {
                File.WriteAllText(Path.Combine(run, "result.json"), "{\"status\":\"observed\"," + cleanup + "}");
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
                var key = cleanup.Split('"')[1];
                check(!replies[1].GetProperty("ok").GetBoolean() && replies[1].GetProperty("error").GetString()!.Contains(key), "observed stop rejects retained result.json cleanup error: " + key);
                check(!replies[2].GetProperty("ok").GetBoolean() && replies[2].GetProperty("error").GetString()!.Contains("does not own the running session") && stops == 1,
                    "failed completed cleanup releases ownership even when another session reuses the same run: " + key);
                check(replies[3].GetProperty("ok").GetBoolean() && !running && stops == 1, "failed completed cleanup keeps diagnostics available without another stop at EOF: " + key);
            }
        }
        finally { Directory.Delete(root, true); }
    }
}

using System.Net;
using System.Net.Sockets;
using System.Reflection;
using System.Text;
using System.Text.Json;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

// Invoked only from LauncherUiFixture on a private desktop. No service discovery.
internal static class LauncherLoopbackFixture
{
    public static void WindowsStatus(Action<bool, string> check)
    {
        // Exercise the real CanClose branch without constructor hardware probes, timers,
        // installation discovery or the production process detector.
        var host = (WindowsForgeHost)System.Runtime.CompilerServices.RuntimeHelpers.GetUninitializedObject(typeof(WindowsForgeHost));
        var status = new HellForgeStatus("preview", "0", "25480438", true, true, true, false, true,
                                         null, null, GameLaunched: false);
        void Set(string field, object value) =>
            typeof(WindowsForgeHost).GetField(field, BindingFlags.NonPublic | BindingFlags.Instance)!.SetValue(host, value);
        bool processSeen = false;
        host.IsGameProcessRunning = () => processSeen;
        Set("lastStatus", status);
        check(!host.CanClose(out string? reason) && reason?.Contains("Cancel Launch") == true,
            "Windows pre-window launch prevents shutdown");
        processSeen = true;
        check(host.CanClose(out _), "observed game permits closing only the launcher");
        processSeen = false;
        check(host.CanClose(out _), "transient process failure does not resurrect pending launch");
        Set("gameProcessObserved", false);
        Set("lastStatus", status with { GameLaunched = true });
        check(host.CanClose(out _), "runner launch evidence permits closing");
        Set("lastStatus", status with { Running = false });
        Set("working", true);
        check(!host.CanClose(out _), "pending work blocks shutdown");
        Set("working", false);
        check(host.CanClose(out _), "idle after shutdown is closable");
    }

    public static async Task Services(string output, Action<bool, string> check)
    {
        using var clock = new CancellationTokenSource(TimeSpan.FromSeconds(15));
        await Dashboard(output, check, clock.Token);
        await Presence(check, clock.Token);
    }

    // Only this injected test transport maps the synthetic HTTPS origin to the
    // ephemeral loopback socket. The product still rejects cleartext origins.
    sealed class LocalOnly(int port) : DelegatingHandler(new SocketsHttpHandler
    {
        UseProxy = false, AllowAutoRedirect = false, UseCookies = false
    })
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            var uri = request.RequestUri!;
            if (uri.Scheme != "https" || uri.Host != "fixture.invalid" ||
                uri.AbsolutePath is not ("/session" or "/crash")) throw new InvalidOperationException();
            request.RequestUri = new Uri($"http://127.0.0.1:{port}{uri.AbsolutePath}");
            return base.SendAsync(request, ct);
        }
    }

    static async Task Dashboard(string output, Action<bool, string> check, CancellationToken ct)
    {
        using var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        int port = ((IPEndPoint)listener.LocalEndpoint).Port;
        var queue = Path.Combine(output, "disabled-queue");
        var settings = new TelemetrySettings
        {
            Endpoint = $"https://127.0.0.1:{port}/", Enabled = false, DeviceId = new('a',32), Token = new('b',64)
        };
        var path = TelemetryStore.Save(new(1, settings.DeviceId, new('c',32), new('d',32), "Fixture",
            [new("event", DateTimeOffset.UtcNow, new() { ["event"] = "exit" })]), queue);
        var original = File.ReadAllBytes(path);
        check(await TelemetryStore.Upload(settings, ct, queue) == 0 && !listener.Pending() &&
              original.SequenceEqual(File.ReadAllBytes(path)), "disabled telemetry keeps a real queued chunk intact without connecting");

        using var http = new HttpClient(new LocalOnly(port));
        var reports = new SquadReportClient(http, "https://fixture.invalid");
        var sample = new SquadSessionReport("Tester", "2.4.0", 7, Mode: "empire", AvgFps: double.NaN);
        var crash = new CrashTriageResult(CrashKind.UnexpectedCrash, 7, "fixture", null, false, null, true, ["fixture"]);
        await reports.ReportSessionCompletedAsync(sample, crash with { Kind = CrashKind.NoSession });
        check(!listener.Pending(), "no dashboard report without a session");

        async Task Observe(string route, int status)
        {
            using var peer = await listener.AcceptTcpClientAsync(ct);
            using var stream = peer.GetStream();
            using var reader = new StreamReader(stream, Encoding.ASCII, false, 1024, true);
            var request = await reader.ReadLineAsync(ct);
            int length = 0;
            while (await reader.ReadLineAsync(ct) is { Length: > 0 } line)
                if (line.StartsWith("Content-Length:", StringComparison.OrdinalIgnoreCase)) length = int.Parse(line.Split(':')[1]);
            if (length is <= 0 or > SquadReportClient.MaxPayloadBytes) throw new InvalidDataException();
            var body = new char[length];
            if (await reader.ReadBlockAsync(body.AsMemory(), ct) != length) throw new EndOfStreamException();
            using var payload = JsonDocument.Parse(new string(body));
            var root = payload.RootElement;
            check(request == $"POST /{route} HTTP/1.1" && root.GetProperty("mode").GetString() == "empire" &&
                  !root.TryGetProperty("avgFps", out _) && (route != "crash" ||
                  root.GetProperty("crashClass").GetString() == "UnexpectedCrash"), $"localhost dashboard {route} schema");
            await stream.WriteAsync(Encoding.ASCII.GetBytes(
                $"HTTP/1.1 {status} Fixture\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"), ct);
        }
        var send = reports.ReportSessionCompletedAsync(sample, crash);
        await Observe("session", 200);
        await Observe("crash", 200);
        await send.WaitAsync(ct);
        send = reports.ReportSessionCompletedAsync(sample, crash with { Kind = CrashKind.HarmlessQuit });
        await Observe("session", 200);
        await send.WaitAsync(ct);
        check(!listener.Pending(), "harmless exit does not upload a crash");
        var error = reports.SendSessionAsync(sample, ct);
        await Observe("session", 503);
        check(!await error, "dashboard failure stays optional");
        listener.Stop();
        check(!await reports.SendSessionAsync(sample, ct), "offline dashboard returns failure without throwing");
    }

    static async Task Presence(Action<bool, string> check, CancellationToken ct)
    {
        using var listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start();
        using var peer = new TcpClient();
        await using var rpc = new DiscordRpcClient("123456789012345678", async token =>
        {
            await peer.ConnectAsync((IPEndPoint)listener.LocalEndpoint, token);
            return peer.GetStream();
        });
        rpc.Enabled = false;
        check(!await rpc.SetPresenceAsync("off", "off", ct: ct) && !listener.Pending(), "disabled Discord opens no transport");
        rpc.Enabled = true;
        var presence = rpc.SetPresenceAsync("fixture", "playing", ct: ct);
        using var server = await listener.AcceptTcpClientAsync(ct);
        using var socket = server.GetStream();
        var hello = await DiscordRpcClient.ReadFrameAsync(socket, ct);
        check(hello?.Opcode == DiscordRpcClient.OpcodeHandshake, "presence starts with handshake");
        await DiscordRpcClient.WriteFrameAsync(socket, 1, """{"cmd":"DISPATCH","evt":"READY"}""", ct);
        async Task Acknowledge(bool clear)
        {
            var frame = await DiscordRpcClient.ReadFrameAsync(socket, ct) ?? throw new EndOfStreamException();
            using var json = JsonDocument.Parse(frame.Json);
            var root = json.RootElement;
            var activity = root.GetProperty("args").GetProperty("activity");
            check(root.GetProperty("cmd").GetString() == "SET_ACTIVITY" && (clear
                ? activity.ValueKind == JsonValueKind.Null : activity.GetProperty("state").GetString() == "fixture"),
                clear ? "presence clears during shutdown" : "presence reaches local responder");
            await DiscordRpcClient.WriteFrameAsync(socket, 1, JsonSerializer.Serialize(new
                { cmd = "SET_ACTIVITY", nonce = root.GetProperty("nonce").GetString() }), ct);
        }
        await Acknowledge(false);
        check(await presence && rpc.IsConnected, "presence acknowledged");
        rpc.Enabled = false;
        var closing = rpc.DisposeAsync().AsTask();
        await Acknowledge(true);
        await closing.WaitAsync(ct);
        check(!rpc.IsConnected && !await rpc.SetPresenceAsync("late", "late", ct: ct), "disposed presence rejects future work");
    }
}

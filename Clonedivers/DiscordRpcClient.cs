using System.Buffers.Binary;
using System.IO.Pipes;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

namespace Clonedivers;

/// <summary>
/// Lightweight zero-dependency Discord local IPC Rich Presence client
/// (\\.\pipe\discord-ipc-0..9 on Windows, $XDG_RUNTIME_DIR/discord-ipc-0..9 on Linux).
/// Gracefully no-ops if App ID is empty or Discord is not running; never throws.
/// </summary>
public sealed class DiscordRpcClient : IDisposable, IAsyncDisposable
{
    public const string AppIdEnvVar = "CLONEDIVERS_DISCORD_APP_ID";
    public const string DefaultAppId = "";

    public const int OpcodeHandshake = 0;
    public const int OpcodeFrame = 1;
    public const int OpcodeClose = 2;
    public const int OpcodePing = 3;
    public const int OpcodePong = 4;

    readonly string appId;
    readonly Func<CancellationToken, Task<Stream?>>? connectOverride;
    readonly SemaphoreSlim gate = new(1, 1);
    readonly CancellationTokenSource shutdown = new();
    readonly CancellationToken stopped;
    readonly long sessionStartUnix = DateTimeOffset.UtcNow.ToUnixTimeSeconds();
    Stream? transport;
    bool handshakeCompleted;
    int disposedFlag;
    long presenceGeneration;

    bool IsDisposed => Volatile.Read(ref disposedFlag) != 0;

    public bool Enabled { get; set; } = true;
    public bool IsConnected => Volatile.Read(ref transport) != null && Volatile.Read(ref handshakeCompleted) && !IsDisposed;
    public string AppId => appId;

    public DiscordRpcClient(string? appId = null, Func<CancellationToken, Task<Stream?>>? connectOverride = null)
    {
        stopped = shutdown.Token;
        this.appId = ResolveAppId(appId);
        this.connectOverride = connectOverride;
    }

    public static string ResolveAppId(string? explicitAppId = null)
    {
        var candidate = !string.IsNullOrWhiteSpace(explicitAppId)
            ? explicitAppId.Trim()
            : Environment.GetEnvironmentVariable(AppIdEnvVar)?.Trim();
        return string.IsNullOrWhiteSpace(candidate) ? DefaultAppId : candidate;
    }

    public static string FormatDirectorLabel(string? directorMode) =>
        (directorMode ?? "").Trim().ToLowerInvariant() switch
        {
            "campaign-arc" => "Campaign Arc",
            "adaptive-frontline" => "Adaptive Frontline",
            "behind-enemy-lines" => "Behind Enemy Lines",
            _ => "Standard"
        };

    public static string FormatPresenceDetails(string mode, bool deltaSquad = false, string? directorMode = null, bool legoArcade = false)
    {
        var baseDetails = ForgeTacticalCopy.DiscordPresenceDetails(mode, deltaSquad);
        var parts = new List<string>(3) { baseDetails };
        var normalizedDirector = (directorMode ?? "").Trim().ToLowerInvariant();
        if (normalizedDirector is "campaign-arc" or "adaptive-frontline" or "behind-enemy-lines")
            parts.Add(FormatDirectorLabel(normalizedDirector));
        if (legoArcade)
            parts.Add("LEGO Arcade");
        return ClampString(string.Join(" · ", parts), 128);
    }

    public static string FormatPresenceState(string? squadMatchHash, int onlineSquadCount = 0, bool isLinux = false)
    {
        var hash = string.IsNullOrWhiteSpace(squadMatchHash) ? "r31-0000" : squadMatchHash.Trim();
        var buildLabel = isLinux
            ? $"Linux Build {HellForgePack.SupportedBuild}"
            : $"Build {HellForgePack.SupportedBuild}";
        var squadPart = onlineSquadCount > 1
            ? $"Squad {hash} · {Math.Min(onlineSquadCount, 4)}/4 Online"
            : $"Squad {hash}";
        return ClampString($"{squadPart} · {buildLabel}", 128);
    }

    public static string BuildSetActivityPayload(
        int pid,
        long startUnixSeconds,
        string state,
        string details,
        string largeImageKey = "clonedivers",
        string? nonce = null,
        int partySize = 0,
        int partyMax = 4)
    {
        var activity = new Dictionary<string, object?>
        {
            ["timestamps"] = new { start = startUnixSeconds }
        };
        if (!string.IsNullOrWhiteSpace(state))
            activity["state"] = ClampString(state, 128);
        if (!string.IsNullOrWhiteSpace(details))
            activity["details"] = ClampString(details, 128);
        if (!string.IsNullOrWhiteSpace(largeImageKey))
        {
            activity["assets"] = new
            {
                large_image = ClampString(largeImageKey, 64),
                large_text = "Clonedivers"
            };
        }
        if (partySize > 0 && partyMax >= partySize)
        {
            activity["party"] = new
            {
                size = new[] { partySize, partyMax }
            };
        }

        return JsonSerializer.Serialize(new
        {
            cmd = "SET_ACTIVITY",
            args = new
            {
                pid,
                activity
            },
            nonce = string.IsNullOrWhiteSpace(nonce) ? Guid.NewGuid().ToString("N") : nonce
        });
    }

    public void SetPresence(string state, string details, string largeImageKey = "clonedivers", int partySize = 0, int partyMax = 4)
    {
        if (IsDisposed || !Enabled || string.IsNullOrWhiteSpace(appId)) return;
        var generation = Interlocked.Increment(ref presenceGeneration);
        _ = Task.Run(() => SetPresenceCoreAsync(state, details, largeImageKey, partySize, partyMax, generation, CancellationToken.None));
    }

    public void ClearPresence()
    {
        if (IsDisposed || string.IsNullOrWhiteSpace(appId)) return;
        var generation = Interlocked.Increment(ref presenceGeneration);
        _ = Task.Run(() => ClearPresenceCoreAsync(generation, CancellationToken.None));
    }

    public Task<bool> SetPresenceAsync(string state, string details, string largeImageKey = "clonedivers", CancellationToken ct = default) =>
        SetPresenceAsync(state, details, largeImageKey, partySize: 0, partyMax: 4, ct: ct);

    public Task<bool> SetPresenceAsync(string state, string details, string largeImageKey, int partySize, int partyMax = 4, CancellationToken ct = default)
    {
        if (IsDisposed || !Enabled || string.IsNullOrWhiteSpace(appId)) return Task.FromResult(false);
        var generation = Interlocked.Increment(ref presenceGeneration);
        return SetPresenceCoreAsync(state, details, largeImageKey, partySize, partyMax, generation, ct);
    }

    async Task<bool> SetPresenceCoreAsync(string state, string details, string largeImageKey, int partySize, int partyMax, long generation, CancellationToken ct)
    {
        if (IsDisposed || !Enabled || string.IsNullOrWhiteSpace(appId)) return false;
        if (generation != Volatile.Read(ref presenceGeneration)) return false;

        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct, stopped);
        timeout.CancelAfter(TimeSpan.FromSeconds(3));

        try
        {
            await gate.WaitAsync(timeout.Token).ConfigureAwait(false);
        }
        catch
        {
            // Never call ResetConnection() outside gate when WaitAsync times out or is cancelled.
            return false;
        }

        try
        {
            if (IsDisposed || !Enabled || generation != Volatile.Read(ref presenceGeneration))
                return false;
            if (!await EnsureConnectedAsync(timeout.Token).ConfigureAwait(false))
                return false;
            if (IsDisposed || !Enabled || generation != Volatile.Read(ref presenceGeneration))
                return false;

            var nonce = Guid.NewGuid().ToString("N");
            var payload = BuildSetActivityPayload(
                Environment.ProcessId,
                sessionStartUnix,
                state,
                details,
                largeImageKey,
                nonce,
                partySize,
                partyMax);

            await WriteFrameAsync(transport!, OpcodeFrame, payload, timeout.Token).ConfigureAwait(false);
            if (!await ReadReplyAsync(transport!, nonce, timeout.Token).ConfigureAwait(false))
            {
                ResetConnection();
                return false;
            }
            return true;
        }
        catch
        {
            ResetConnection();
            return false;
        }
        finally
        {
            gate.Release();
        }
    }

    public Task<bool> ClearPresenceAsync(CancellationToken ct = default)
    {
        if (IsDisposed || string.IsNullOrWhiteSpace(appId)) return Task.FromResult(false);
        var generation = Interlocked.Increment(ref presenceGeneration);
        return ClearPresenceCoreAsync(generation, ct);
    }

    async Task<bool> ClearPresenceCoreAsync(long generation, CancellationToken ct)
    {
        if (IsDisposed || string.IsNullOrWhiteSpace(appId)) return false;
        if (generation != Volatile.Read(ref presenceGeneration)) return false;

        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct, stopped);
        timeout.CancelAfter(TimeSpan.FromSeconds(2));

        try
        {
            await gate.WaitAsync(timeout.Token).ConfigureAwait(false);
        }
        catch
        {
            // Never call ResetConnection() outside gate when WaitAsync times out or is cancelled.
            return false;
        }

        try
        {
            if (IsDisposed || generation != Volatile.Read(ref presenceGeneration))
                return false;
            if (transport == null || !handshakeCompleted)
                return true; // Already cleared / not connected

            var nonce = Guid.NewGuid().ToString("N");
            var payload = JsonSerializer.Serialize(new
            {
                cmd = "SET_ACTIVITY",
                args = new
                {
                    pid = Environment.ProcessId,
                    activity = (object?)null
                },
                nonce
            });

            await WriteFrameAsync(transport, OpcodeFrame, payload, timeout.Token).ConfigureAwait(false);
            if (!await ReadReplyAsync(transport, nonce, timeout.Token).ConfigureAwait(false))
            {
                ResetConnection();
                return false;
            }
            return true;
        }
        catch
        {
            ResetConnection();
            return false;
        }
        finally
        {
            gate.Release();
        }
    }

    async Task<bool> EnsureConnectedAsync(CancellationToken ct)
    {
        if (transport != null && handshakeCompleted)
            return true;

        ResetConnection();
        var stream = connectOverride != null
            ? await connectOverride(ct).ConfigureAwait(false)
            : await OpenLocalIpcStreamAsync(ct).ConfigureAwait(false);

        if (stream == null) return false;
        // Dispose may have already swept the previous connection while the
        // connector was awaiting IPC. Publish first so either side can close it.
        Interlocked.Exchange(ref transport, stream);
        if (IsDisposed || ct.IsCancellationRequested)
        {
            ResetConnection();
            return false;
        }

        var handshakeJson = JsonSerializer.Serialize(new { v = 1, client_id = appId });
        await WriteFrameAsync(stream, OpcodeHandshake, handshakeJson, ct).ConfigureAwait(false);
        if (!await ReadReplyAsync(stream, null, ct).ConfigureAwait(false) || IsDisposed || ct.IsCancellationRequested)
        {
            ResetConnection();
            return false;
        }

        Volatile.Write(ref handshakeCompleted, true);
        return true;
    }

    static async Task<bool> ReadReplyAsync(Stream stream, string? nonce, CancellationToken ct)
    {
        // Discord can send lifecycle events or liveness checks between replies.
        // Neither is an acknowledgement of the command we just submitted.
        for (int frames = 0; frames < 64; frames++)
        {
            var reply = await ReadFrameAsync(stream, ct).ConfigureAwait(false);
            if (reply == null || reply.Value.Opcode == OpcodeClose) return false;
            if (reply.Value.Opcode == OpcodePing)
            {
                await WriteFrameAsync(stream, OpcodePong, reply.Value.Json, ct).ConfigureAwait(false);
                continue;
            }
            if (reply.Value.Opcode == OpcodePong) continue;
            if (reply.Value.Opcode != OpcodeFrame) return false;
            using var document = JsonDocument.Parse(reply.Value.Json);
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object) return false;
            static string? Text(JsonElement json, string key) => json.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;
            var command = Text(root, "cmd");
            var eventName = Text(root, "evt");
            if (eventName == "ERROR") return false;
            if (nonce == null) return command == "DISPATCH" && eventName == "READY";
            if (command != "SET_ACTIVITY" || Text(root, "nonce") != nonce) continue;
            return !root.TryGetProperty("evt", out var evt) || evt.ValueKind == JsonValueKind.Null;
        }
        return false;
    }

    static async Task<Stream?> OpenLocalIpcStreamAsync(CancellationToken ct)
    {
        if (OperatingSystem.IsWindows())
        {
            for (int i = 0; i <= 9; i++)
            {
                ct.ThrowIfCancellationRequested();
                NamedPipeClientStream? pipe = null;
                try
                {
                    pipe = new NamedPipeClientStream(".", $"discord-ipc-{i}", PipeDirection.InOut, PipeOptions.Asynchronous);
                    await pipe.ConnectAsync(150, ct).ConfigureAwait(false);
                    return pipe;
                }
                catch
                {
                    try { pipe?.Dispose(); } catch { }
                }
            }
            return null;
        }

        if (OperatingSystem.IsLinux())
        {
            foreach (var socketPath in CandidateLinuxSocketPaths())
            {
                ct.ThrowIfCancellationRequested();
                if (!File.Exists(socketPath)) continue;
                Socket? socket = null;
                try
                {
                    socket = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);
                    using var connectBudget = CancellationTokenSource.CreateLinkedTokenSource(ct);
                    connectBudget.CancelAfter(150);
                    await socket.ConnectAsync(new UnixDomainSocketEndPoint(socketPath), connectBudget.Token).ConfigureAwait(false);
                    return new NetworkStream(socket, ownsSocket: true);
                }
                catch
                {
                    try { socket?.Dispose(); } catch { }
                }
            }
        }

        return null;
    }

    public static IReadOnlyList<string> CandidateLinuxSocketPaths(string? xdgRuntimeDir = null, string? tmpDir = null)
    {
        var roots = new List<string>();
        var xdg = xdgRuntimeDir ?? Environment.GetEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!string.IsNullOrWhiteSpace(xdg))
        {
            roots.Add(xdg);
            roots.Add(Path.Combine(xdg, "app", "com.discordapp.Discord"));
            roots.Add(Path.Combine(xdg, "snap.discord"));
        }
        else
        {
            var temp = tmpDir
                ?? Environment.GetEnvironmentVariable("TMPDIR")
                ?? Environment.GetEnvironmentVariable("TMP")
                ?? Environment.GetEnvironmentVariable("TEMP")
                ?? "/tmp";
            if (!string.IsNullOrWhiteSpace(temp))
                roots.Add(temp);
        }

        var paths = new List<string>();
        foreach (var root in roots.Distinct(StringComparer.Ordinal))
        {
            for (int i = 0; i <= 9; i++)
                paths.Add(Path.Combine(root, $"discord-ipc-{i}"));
        }
        return paths;
    }

    public static async Task WriteFrameAsync(Stream stream, int opcode, string jsonPayload, CancellationToken ct = default)
    {
        var payloadBytes = Encoding.UTF8.GetBytes(jsonPayload);
        var frame = new byte[8 + payloadBytes.Length];
        BinaryPrimitives.WriteInt32LittleEndian(frame.AsSpan(0, 4), opcode);
        BinaryPrimitives.WriteInt32LittleEndian(frame.AsSpan(4, 4), payloadBytes.Length);
        Buffer.BlockCopy(payloadBytes, 0, frame, 8, payloadBytes.Length);
        await stream.WriteAsync(frame, ct).ConfigureAwait(false);
        await stream.FlushAsync(ct).ConfigureAwait(false);
    }

    public static async Task<(int Opcode, string Json)?> ReadFrameAsync(Stream stream, CancellationToken ct = default)
    {
        var header = new byte[8];
        if (!await ReadExactAsync(stream, header, ct).ConfigureAwait(false))
            return null;

        var opcode = BinaryPrimitives.ReadInt32LittleEndian(header.AsSpan(0, 4));
        var length = BinaryPrimitives.ReadInt32LittleEndian(header.AsSpan(4, 4));
        if (length < 0 || length > 64 * 1024)
            return null;

        var body = new byte[length];
        if (length > 0 && !await ReadExactAsync(stream, body, ct).ConfigureAwait(false))
            return null;

        return (opcode, Encoding.UTF8.GetString(body));
    }

    static async Task<bool> ReadExactAsync(Stream stream, byte[] buffer, CancellationToken ct)
    {
        int offset = 0;
        while (offset < buffer.Length)
        {
            var read = await stream.ReadAsync(buffer.AsMemory(offset, buffer.Length - offset), ct).ConfigureAwait(false);
            if (read <= 0) return false;
            offset += read;
        }
        return true;
    }

    static string ClampString(string value, int maxChars)
    {
        var clean = value.Trim();
        return clean.Length <= maxChars ? clean : clean[..maxChars];
    }

    void ResetConnection()
    {
        Volatile.Write(ref handshakeCompleted, false);
        var current = Interlocked.Exchange(ref transport, null);
        try { current?.Dispose(); } catch { }
    }

    public void Dispose()
    {
        if (Interlocked.Exchange(ref disposedFlag, 1) != 0) return;
        Interlocked.Increment(ref presenceGeneration);
        // Closing the stream alone cannot stop pending connects or queued changes.
        try { shutdown.Cancel(); } catch (AggregateException) { }
        shutdown.Dispose();
        ResetConnection();
        // Disposing SemaphoreSlim concurrently can strand its asynchronous
        // waiters. This gate never uses AvailableWaitHandle. Let in-flight
        // operations release it and queued operations observe IsDisposed.
    }

    public async ValueTask DisposeAsync()
    {
        if (IsDisposed) return;
        // No activity can have been sent before READY. Avoid waiting for a
        // pending connector to relinquish the gate just to clear an empty session.
        if (IsConnected)
        {
            try { await ClearPresenceAsync().ConfigureAwait(false); } catch { }
        }
        Dispose();
    }
}

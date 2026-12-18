using System.Diagnostics;
using System.Text;
using System.Text.Json;

namespace Clonedivers;

internal sealed class ForgeCommandException(string message) : IOException(message);

/// <summary>Serialized bounded protocol; cancellation after write never abandons a committing CLI reply.</summary>
internal sealed class ForgeProtocol(TextReader input, TextWriter output, Action<string> diagnostic)
{
    // prepare-pack includes hash verification, backup, a bounded official import and possible recovery.
    // Do not abandon its authoritative reply at the direct mod-add deadline.
    internal static TimeSpan ResultBudget(string? command) => TimeSpan.FromMinutes(command switch {
        "prepare-pack" or "activate-pack" or "prepare-regular" => 45,
        "install-gameplay" => 35,
        "recover-gameplay" => 15,
        "mod-add" or "account-import" or "recover-pack" => 20,
        "play" => 10,
        _ => 3
    });
    readonly SemaphoreSlim requests = new(1, 1);
    volatile bool closing;
    internal async Task DrainRequestsAsync()
    {
        closing = true;
        await requests.WaitAsync();
        requests.Release();
    }
    bool connected, faulted;
    internal bool Faulted => faulted;
    long nextId;
    static void CheckEnvelope(JsonElement root)
    {
        var fields = new HashSet<string>(StringComparer.Ordinal);
        if (root.EnumerateObject().Any(field => !fields.Add(field.Name)))
            throw new InvalidDataException("Duplicate Forge bridge field.");
    }
    internal async Task ConnectAsync(CancellationToken ct)
    {
        if (connected || faulted) throw new InvalidOperationException("Forge protocol already initialized or closed.");
        try
        {
            for (var i = 0; i < 256; i++)
            {
                var line = await ReadLineAsync(input, 4 * 1024 * 1024, ct) ?? throw new EndOfStreamException("Forge bridge closed before its handshake.");
                try
                {
                    using var doc = JsonDocument.Parse(line);
                    if (doc.RootElement.ValueKind == JsonValueKind.Object && doc.RootElement.TryGetProperty("bridge", out var name) && name.GetString() == "clonedivers-forge")
                    {
                        CheckEnvelope(doc.RootElement);
                        if (!doc.RootElement.TryGetProperty("format", out var format) || format.ValueKind != JsonValueKind.Number ||
                            !format.TryGetInt32(out var version) || version != 1) throw new InvalidDataException("Unsupported Forge bridge protocol.");
                        connected = true; return;
                    }
                }
                catch (JsonException) { }
                diagnostic(line);
            }
            throw new InvalidDataException("Forge bridge handshake was not found within the diagnostic limit.");
        }
        catch { faulted = true; throw; }
    }

    internal async Task<JsonElement> SendAsync(IReadOnlyList<string> args, CancellationToken ct = default, TimeSpan? limit = null)
    {
        await requests.WaitAsync(ct);
        try
        {
            if (closing || !connected || faulted) throw new InvalidOperationException("Forge bridge is not connected; review cleanup before reconnecting.");
            ct.ThrowIfCancellationRequested();
            var id = checked(++nextId);
            var line = JsonSerializer.Serialize(new { id, args });
            if (line.Length > 16 * 1024) throw new ArgumentException("Forge request exceeds the bridge limit.");
            using var timeout = new CancellationTokenSource(limit ?? ResultBudget(args.FirstOrDefault()));
            try
            {
                // Once sent, await the authoritative result. A user cancellation cannot imply rollback.
                await output.WriteLineAsync(line.AsMemory(), timeout.Token);
                await output.FlushAsync(timeout.Token);
                for (var i = 0; i < 256; i++)
                {
                    var response = await ReadLineAsync(input, 4 * 1024 * 1024, timeout.Token) ?? throw new EndOfStreamException("Forge bridge closed before the command result; do not retry mutations blindly.");
                    JsonDocument doc;
                    try { doc = JsonDocument.Parse(response); }
                    catch (JsonException) { diagnostic(response); continue; }
                    using (doc)
                    {
                        if (doc.RootElement.ValueKind != JsonValueKind.Object || !doc.RootElement.TryGetProperty("id", out var key)) { diagnostic(response); continue; }
                        var root = doc.RootElement;
                        CheckEnvelope(root);
                        if (key.ValueKind != JsonValueKind.Number || !key.TryGetInt64(out var replyId) || replyId != id)
                            throw new InvalidDataException("Forge response id does not match the pending request.");
                        var hasResult = root.TryGetProperty("result", out var result);
                        var hasError = root.TryGetProperty("error", out var error);
                        if (root.TryGetProperty("ok", out var ok))
                        {
                            if (ok.ValueKind == JsonValueKind.True && hasResult && !hasError) return result.Clone();
                            if (ok.ValueKind == JsonValueKind.False && !hasResult && hasError && error.ValueKind == JsonValueKind.String)
                                throw new ForgeCommandException(error.GetString()!);
                        }
                        throw new InvalidDataException("Incomplete or conflicting Forge command result.");
                    }
                }
                throw new InvalidDataException("Forge result was not found within the diagnostic limit.");
            }
            catch (ForgeCommandException) { throw; } // a definitive failure preserves protocol synchronization
            catch { faulted = true; throw; } // an unknown outcome must never reuse/replay this stream
        }
        finally { requests.Release(); }
    }

    internal static async Task<string?> ReadLineAsync(TextReader input, int limit, CancellationToken ct)
    {
        var result = new StringBuilder(); var one = new char[1];
        while (await input.ReadAsync(one.AsMemory(), ct) > 0)
        {
            if (one[0] == '\n') return result.ToString().TrimEnd('\r');
            if (result.Length >= limit && !(result.Length == limit && one[0] == '\r')) throw new InvalidDataException("Forge protocol line exceeds the size limit.");
            result.Append(one[0]);
        }
        return result.Length == 0 ? null : throw new EndOfStreamException("Forge bridge closed mid-frame. Check the outcome before retrying.");
    }
}

/// <summary>Owns one official wrapper, without killing Wine, Steam or game descendants.</summary>
internal sealed class LinuxForgeTransport : IForgeConnection
{
    readonly Process process;
    readonly StreamReader stdout;
    readonly ForgeProtocol protocol;
    readonly Queue<string> diagnostics = new();
    readonly CancellationTokenSource readers = new();
    readonly Task errorReader;
    volatile bool disposed;
    Task? closeTask;
    public bool NativePaths { get; }
    public string InstanceId { get; private init; } = "";
    public bool Faulted => disposed || protocol.Faulted;
    internal LinuxForgeTransport(Process process, bool nativePaths = false)
    {
        NativePaths = nativePaths;
        this.process = process;
        // Allow the UTF-8 preamble, but never switch decoders based on pipe contents.
        stdout = new StreamReader(process.StandardOutput.BaseStream, new UTF8Encoding(true, true),
            detectEncodingFromByteOrderMarks: false, leaveOpen: true);
        protocol = new(stdout, process.StandardInput, Record);
        errorReader = DrainAsync(process.StandardError, record: true);
    }
    void Record(string value)
    {
        lock (diagnostics) { diagnostics.Enqueue(value.Length > 1024 ? value[..1024] : value); while (diagnostics.Count > 40) diagnostics.Dequeue(); }
    }
    internal string Diagnostics { get { lock (diagnostics) return string.Join("\n", diagnostics); } }
    async Task DrainAsync(StreamReader pipe, bool record)
    {
        try
        {
            if (record)
            {
                var buffer = new char[1024]; int count;
                try
                {
                    while ((count = await pipe.ReadAsync(buffer.AsMemory(), readers.Token)) > 0)
                        Record(new string(buffer, 0, count));
                    return;
                }
                catch (DecoderFallbackException) { } // Still drain the remaining bytes.
            }
            // Once commands finish, malformed stdout must not block the wrapper's exit.
            await pipe.BaseStream.CopyToAsync(Stream.Null, readers.Token);
        }
        catch (OperationCanceledException) when (readers.IsCancellationRequested) { }
        catch (Exception e) when (e is IOException or ObjectDisposedException) { }
    }
    internal static async Task<LinuxForgeTransport> StartAsync(LinuxForgePlan plan, CancellationToken ct = default)
    {
        if (!OperatingSystem.IsLinux()) throw new PlatformNotSupportedException("The official Forge namespace wrapper runs on Linux.");
        var start = plan.StartInfo();
        var instance = Guid.NewGuid().ToString("N");
        start.Environment[LinuxStaleSessionGuard.InstanceVariable] = instance;
        ct.ThrowIfCancellationRequested();
        var process = Process.Start(start) ?? throw new IOException("Official Forge Linux script did not start.");
        var transport = new LinuxForgeTransport(process, plan.NativeControl) { InstanceId = instance };
        try { await transport.ConnectAsync(ct); return transport; }
        catch (Exception error)
        {
            try { await transport.CloseAsync(checkExitCode: false); } catch (Exception cleanup) { throw new IOException("Forge startup failed and wrapper cleanup is unconfirmed. " + transport.Diagnostics, new AggregateException(error, cleanup)); }
            throw new IOException("Forge startup did not complete. " + transport.Diagnostics, error);
        }
    }
    internal async Task ConnectAsync(CancellationToken ct)
    {
        using var startup = CancellationTokenSource.CreateLinkedTokenSource(ct);
        startup.CancelAfter(TimeSpan.FromMinutes(20)); // official script may obtain pinned mod tools on first start
        await protocol.ConnectAsync(startup.Token);
    }
    public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
    {
        ObjectDisposedException.ThrowIf(disposed, this);
        return protocol.SendAsync(args, ct);
    }
    public ValueTask DisposeAsync()
    {
        lock (process) return new(closeTask ??= CloseAsync(checkExitCode: true));
    }
    async Task CloseAsync(bool checkExitCode)
    {
        disposed = true;
        await protocol.DrainRequestsAsync();
        // Frontend must await pending commands and confirm End session before disposing.
        // EOF is an additional bridge-side official cleanup safeguard after a frontend failure.
        using var cleanup = new CancellationTokenSource(TimeSpan.FromMinutes(3));
        var drains = Task.WhenAll(DrainAsync(stdout, record: false), errorReader);
        try
        {
            try { process.StandardInput.Close(); } catch (IOException) { } catch (ObjectDisposedException) { }
            await process.WaitForExitAsync(cleanup.Token);
            // A separate runner can inherit the pipes even after the wrapper has exited.
            readers.CancelAfter(TimeSpan.FromSeconds(2));
            await drains;
            if (checkExitCode && process.ExitCode != 0) throw new IOException("Official Linux wrapper ended abnormally; review its logs. " + Diagnostics);
        }
        catch (OperationCanceledException)
        {
            throw new TimeoutException("Official Forge wrapper cleanup is not confirmed. Keep the logs and check the session before starting another instance. " + Diagnostics);
        }
        finally
        {
            if (!drains.IsCompleted)
            {
                readers.Cancel();
                await drains;
            }
            readers.Dispose();
            stdout.Dispose();
            process.StandardOutput.Dispose();
            process.StandardError.Dispose();
            process.Dispose();
        }
    }
}

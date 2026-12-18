using System.Diagnostics;
using System.Reflection;
using Clonedivers;

namespace Clonedivers.ForgeBridge.Tests;

internal static class CliTests
{
    static ProcessStartInfo FixtureStart()
    {
        var start = new ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        if (Path.GetFileNameWithoutExtension(start.FileName).Equals("dotnet", StringComparison.OrdinalIgnoreCase)) start.ArgumentList.Add(Assembly.GetExecutingAssembly().Location);
        return start;
    }

    static async Task RedirectedEncodingAsync(Action<bool, string> check)
    {
        foreach (var mode in new[] { "utf8", "invalid", "utf16", "drain" })
        {
            var start = FixtureStart();
            start.ArgumentList.Add("--pipe-encoding-fixture");
            start.ArgumentList.Add(mode);
            using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(10));
            if (mode != "drain")
            {
                bool accepted;
                try { accepted = (await HellForgeCommands.ReadJsonProcessAsync(start, false, deadline.Token)).GetProperty("format").GetInt32() == 1; }
                catch (System.Text.DecoderFallbackException) { accepted = false; }
                check(accepted == (mode == "utf8"), "CLI accepts only well-formed UTF-8 on a BOM-prefixed pipe: " + mode);
            }
            start.RedirectStandardInput = true;
            using var child = Process.Start(start)!;
            var transport = new LinuxForgeTransport(child);
            try
            {
                try { await transport.ConnectAsync(deadline.Token); }
                catch (System.Text.DecoderFallbackException) { }
                check(transport.Faulted == (mode is "invalid" or "utf16"), "bridge accepts only well-formed UTF-8 on a BOM-prefixed pipe: " + mode);
            }
            finally
            {
                var cleanup = transport.DisposeAsync().AsTask();
                try { await cleanup.WaitAsync(deadline.Token); }
                catch (OperationCanceledException) { child.Kill(); await cleanup; throw; }
            }
            if (mode == "drain") check(transport.Diagnostics == "drained", "an invalid byte followed by 1 MiB of stdout drains fully on wrapper shutdown");
        }
    }

    sealed class RequestStream(byte[] bytes, int chunk) : MemoryStream(bytes)
    {
        public override ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken ct = default) =>
            base.ReadAsync(buffer[..Math.Min(chunk, buffer.Length)], ct);
    }

    internal static async Task OutputAsync(Action<bool, string> check)
    {
        await RedirectedEncodingAsync(check);
        foreach (var delivery in new[] { "together", "split" })
        {
            var request = "{\"id\":1,\"args\":[\"status\"]}\n"u8.ToArray();
            using var input = new RequestStream([.. request, 0xff, 10], delivery == "split" ? request.Length : int.MaxValue);
            var output = new StringWriter();
            var fake = new Fake();
            try { await new BridgeSession(fake.Execute).ServeAsync(new ForgeFrameReader(input), output); throw new Exception("FAIL: invalid bridge stdin accepted"); }
            catch (System.Text.DecoderFallbackException)
            {
                check(fake.Calls.Count == 1 && fake.Calls[0].SequenceEqual(new[] { "status" }) &&
                      output.ToString().Contains("\"id\":1,\"ok\":true"), "bridge dispatches and acknowledges exactly one valid request before malformed UTF-8: " + delivery);
            }

            using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(10));
            var start = FixtureStart();
            start.ArgumentList.Add("--pipe-frame-fixture");
            start.ArgumentList.Add(delivery);
            start.ArgumentList.Add("cli");
            var launch = await HellForgeCommands.ReadJsonProcessAsync(start, true, deadline.Token);
            check(launch.GetProperty("event").GetString() == "started", "CLI launch ignores invalid bytes after acknowledgement: " + delivery);
            try { await HellForgeCommands.ReadJsonProcessAsync(start, false, deadline.Token); throw new Exception("FAIL: malformed multiline output accepted"); }
            catch (System.Text.DecoderFallbackException) { check(true, "ordinary CLI output is validated to EOF: " + delivery); }

            start.ArgumentList[^1] = "bridge";
            start.RedirectStandardInput = true;
            await using var transport = new LinuxForgeTransport(Process.Start(start)!);
            await transport.ConnectAsync(deadline.Token);
            var reply = await transport.RunAsync(["play", "--profile", "default"]).WaitAsync(deadline.Token);
            check(reply.GetProperty("event").GetString() == "started" && !transport.Faulted,
                "bridge launch acknowledgement survives malformed subsequent frame: " + delivery);
            try { await transport.RunAsync(["status"]).WaitAsync(deadline.Token); throw new Exception("FAIL: malformed following frame accepted"); }
            catch (System.Text.DecoderFallbackException) { check(transport.Faulted, "next request detects malformed frame and faults the bridge: " + delivery); }
        }
        check(await HellForgeCommands.ReadBoundedOutputAsync(new StringReader("12345678"), 8, false, CancellationToken.None) == "12345678", "output exactly at the bound remains valid");
        check(await HellForgeCommands.ReadBoundedOutputAsync(new StringReader("{\"ok\":1}\r\nignored independent session text"), 8, true, CancellationToken.None) == "{\"ok\":1}",
            "a single acknowledgement stops at its first newline and removes CR");
        check(await HellForgeCommands.ReadBoundedOutputAsync(new StringReader("{\n  \"ok\":1\n}"), 1024, false, CancellationToken.None) == "{\n  \"ok\":1\n}", "ordinary JSON retains all lines");
        foreach (var single in new[] { false, true })
        {
            bool refused = false;
            try { await HellForgeCommands.ReadBoundedOutputAsync(new StringReader(new string('x', 9)), 8, single, CancellationToken.None); } catch (InvalidDataException) { refused = true; }
            check(refused, "oversized output is refused during reading: " + (single ? "acknowledgement" : "ordinary JSON"));
        }
        foreach (var mode in new[] { "stdout-json", "stdout-line", "stderr", "partial", "close", "started" })
        {
            var root = Path.Combine(Path.GetTempPath(), "clonedivers-cli-flood-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(root);
            var probe = Path.Combine(root, "pid.txt"); Process? child = null; Process? sentinel = null;
            using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(10));
            try
            {
                var start = FixtureStart();
                start.ArgumentList.Add("--cli-flood-fixture"); start.ArgumentList.Add(probe); start.ArgumentList.Add(mode.StartsWith("stdout") ? "stdout" : mode);
                var timer = Stopwatch.StartNew();
                bool verified = false;
                if (mode == "started")
                {
                    var reply = await HellForgeCommands.ReadJsonProcessAsync(start, true, limit.Token);
                    verified = reply.GetProperty("event").GetString() == "started";
                }
                else if (mode == "close")
                {
                    start.RedirectStandardInput = true;
                    var transport = new LinuxForgeTransport(Process.Start(start)!);
                    var first = transport.DisposeAsync().AsTask();
                    var second = transport.DisposeAsync().AsTask();
                    await Task.WhenAll(first, second).WaitAsync(limit.Token);
                    verified = first == second && transport.Diagnostics.Replace("\n", "").EndsWith("cleanup complete") && transport.Diagnostics.Length < 42000;
                }
                else
                {
                    try { await HellForgeCommands.ReadJsonProcessAsync(start, mode is "stdout-line" or "partial", limit.Token); }
                    catch (InvalidDataException error) { verified = error.Message.Contains(mode == "partial" ? "without closing" : "limit"); }
                }
                var pid = int.Parse(await File.ReadAllTextAsync(probe));
                bool exited;
                try { child = Process.GetProcessById(pid); exited = child.HasExited; } catch (ArgumentException) { exited = true; }
                check(verified && exited && timer.Elapsed < TimeSpan.FromSeconds(10), "pipe cleanup completes before deadline and confirms only its owned CLI exited: " + mode);
                sentinel = Process.GetProcessById(int.Parse(await File.ReadAllTextAsync(probe + ".sentinel")));
                check(!sentinel.HasExited, "independent session-like descendants keep running after broken CLI output: " + mode);
            }
            finally
            {
                if (child != null) { if (!child.HasExited) { child.Kill(); await child.WaitForExitAsync(); } child.Dispose(); }
                if (sentinel == null && File.Exists(probe + ".sentinel"))
                {
                    try { sentinel = Process.GetProcessById(int.Parse(File.ReadAllText(probe + ".sentinel"))); } catch (ArgumentException) { }
                }
                if (sentinel != null) { if (!sentinel.HasExited) { sentinel.Kill(); await sentinel.WaitForExitAsync(); } sentinel.Dispose(); } // owned fixture only
                var full = Path.GetFullPath(root);
                if (!full.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
                    !Path.GetFileName(full).StartsWith("clonedivers-cli-flood-", StringComparison.Ordinal)) throw new IOException("Invalid fixture cleanup root.");
                Directory.Delete(full, true);
            }
        }
    }
    internal static async Task RunAsync(Action<bool, string> check)
    {
        check(HellForgeCommands.ReadAfterUncertain(["status"]) && HellForgeCommands.ReadAfterUncertain(["stop", "--wait", "yes"]) &&
            !new[] { new[] { "play" }, new[] { "mod-add", "--file", "fixture" }, new[] { "settings" }, new[] { "profiles", "--create", "fixture" } }.Any(HellForgeCommands.ReadAfterUncertain),
            "uncertain CLI outcomes retain Stop/diagnostics while excluding launch, import, settings and profile mutations");
        check(HellForgeClient.SteamRelay(["/opt/HellForge/app/cli-linux/HellForge.Cli", "steam-bridge", "host"]) && HellForgeClient.SteamRelay(["HellForge.Cli", "steam-bridge", "check", "/run/user/1000/hf-steam-27036.sock"]) &&
            !new[] { null, new[] { "HellForge.Cli" }, ["HellForge.Cli", "steam-bridge"], ["HellForge.Cli", "mod-add", "--file", "steam-bridge"], ["HellForge.Cli", "play", "steam-bridge", "host"] }.Any(HellForgeClient.SteamRelay),
            "the official persistent Steam relay does not block launch/recovery, while every mutating or unreadable CLI still does");
        var root = Path.Combine(Path.GetTempPath(), "clonedivers-cli-exit-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(root);
        var probe = Path.Combine(root, "pid.txt");
        using var cancel = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        var start = FixtureStart();
        start.ArgumentList.Add("--cli-wait-fixture"); start.ArgumentList.Add(probe);
        Task? request = null; Process? child = null;
        try
        {
            request = HellForgeCommands.ReadJsonProcessAsync(start, false, cancel.Token);
            int pid;
            while (true)
            {
                cancel.Token.ThrowIfCancellationRequested();
                string text = "";
                try { if (File.Exists(probe)) text = await File.ReadAllTextAsync(probe, cancel.Token); } catch (IOException) { }
                if (int.TryParse(text, out pid)) break;
                if (request.IsCompleted) await request;
                await Task.Delay(10, cancel.Token);
            }
            child = Process.GetProcessById(pid);
            cancel.Cancel(); bool cancelled = false;
            try { await request; } catch (OperationCanceledException) { cancelled = true; }
            check(cancelled && child.HasExited, "a cancelled CLI is confirmed exited before the import caller can start recovery");
        }
        finally
        {
            cancel.Cancel();
            if (request != null) { try { await request; } catch (OperationCanceledException) { } }
            child?.Dispose();
            var full = Path.GetFullPath(root);
            if (!full.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
                !Path.GetFileName(full).StartsWith("clonedivers-cli-exit-", StringComparison.Ordinal)) throw new IOException("Fixture cleanup escaped its temporary root.");
            Directory.Delete(full, true);
        }
    }
}

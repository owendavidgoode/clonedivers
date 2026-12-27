using System.Text.Json;
using Clonedivers.ForgeBridge;
using Clonedivers;
using System.Security.Cryptography;
using System.Runtime.InteropServices;

var passed = 0;
Game.IsRunningCheck = () => false; // unit fixtures must not depend on an active host game session
HellForgeWarbonds.AnyProcessNamed = _ => false;
HellForgeClient.DefaultCliQuiescentOverride = () => { };
void Check(bool ok, string name) { if (!ok) throw new Exception("FAIL: " + name); Console.WriteLine("PASS: " + name); passed++; }
void Reject(Action action, string name) { try { action(); } catch (ArgumentException) { Check(true, name); return; } throw new Exception("FAIL: " + name); }
if (args.Contains("--native-control-only"))
{
    var area = Path.Combine(Path.GetTempPath(), "clonedivers-native-control-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(area);
    await Clonedivers.ForgeBridge.Tests.NativeControlTests.Run(area, Check);
    Console.WriteLine($"{passed} native-control boundary fixtures passed; no game/account/namespace was started."); return;
}
if (args is ["--hard-exit-import-fixture", var root]) { await Clonedivers.ForgeBridge.Tests.ImportTests.CrashChildAsync(root); return; }
if (args.Contains("--compatibility-only"))
{
    await Clonedivers.ForgeBridge.Tests.CompatibilityTests.RunAsync(Check);
    Console.WriteLine($"{passed} pinned-compatibility fixtures passed; no engine/isolation changes made."); return;
}
if (args.Contains("--recovery-only"))
{
    await Clonedivers.ForgeBridge.Tests.ImportTests.RecoveryAsync(Check);
    await Clonedivers.ForgeBridge.Tests.ImportTests.RegularAsync(Check);
    Console.WriteLine($"{passed} durable interruption/recovery fixtures passed; no installed game/account changed."); return;
}
if (args.Contains("--budget-only"))
{
    Check(ForgeProtocol.ResultBudget("prepare-pack") >= TimeSpan.FromMinutes(10 + 10 + 20), "pack preparation's reply budget includes official import, recovery and IO work");
    Check(ForgeProtocol.ResultBudget("prepare-regular") == ForgeProtocol.ResultBudget("prepare-pack"), "Regular mode also retains an authoritative reply through bounded rollback");
    Check(ForgeProtocol.ResultBudget("install-gameplay") >= TimeSpan.FromMinutes(35) && ForgeProtocol.ResultBudget("recover-gameplay") >= TimeSpan.FromMinutes(15), "gameplay setup retains its reply through bounded import and recovery");
    Check(ForgeProtocol.ResultBudget("mod-add") == TimeSpan.FromMinutes(20) && ForgeProtocol.ResultBudget("status") == TimeSpan.FromMinutes(3), "direct imports and diagnostic calls retain their narrower result budgets");
    Console.WriteLine($"{passed} timeout-budget checks passed without a wall-clock delay."); return;
}
if (args.FirstOrDefault() == "--cli-wait-fixture")
{
    var folder = Path.GetFullPath(Path.GetDirectoryName(args[1])!);
    if (!folder.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
        !Path.GetFileName(folder).StartsWith("clonedivers-cli-exit-", StringComparison.Ordinal)) throw new IOException("Invalid fixture probe path.");
    await File.WriteAllTextAsync(args[1], Environment.ProcessId.ToString());
    Console.WriteLine("{\"fixture\":true}");
    await Task.Delay(TimeSpan.FromMinutes(1)); return;
}
if (args.Contains("--cli-only"))
{
    await Clonedivers.ForgeBridge.Tests.CliTests.RunAsync(Check);
    Console.WriteLine($"{passed} CLI quiescence fixtures passed; only the owned fixture process was stopped."); return;
}
if (args is ["--pipe-frame-fixture", var delivery, var channel])
{
    using var pipe = Console.OpenStandardOutput();
    var bridge = channel == "bridge";
    if (bridge)
    {
        pipe.Write("{\"bridge\":\"clonedivers-forge\",\"format\":1}\n"u8);
        if (await Console.In.ReadLineAsync() == null) return;
    }
    var started = bridge ? "{\"id\":1,\"ok\":true,\"result\":{\"event\":\"started\"}}" : "{\"event\":\"started\"}";
    // End the split CLI line at the read buffer boundary even if the OS combines writes.
    if (!bridge && delivery == "split") started = started.PadRight(4095);
    var frame = System.Text.Encoding.UTF8.GetBytes(started + "\n");
    if (delivery == "together") pipe.Write([.. frame, 0xff, 10]);
    else pipe.Write(frame);
    // Keep stdin open for the next command, gating the split write on that request.
    if (bridge && await Console.In.ReadLineAsync() == null) return;
    if (delivery == "split") pipe.Write([0xff, 10]);
    return;
}
if (args is ["--pipe-encoding-fixture", var encodingMode])
{
    using var pipe = Console.OpenStandardOutput();
    var encoding = encodingMode == "utf16" ? System.Text.Encoding.Unicode : System.Text.Encoding.UTF8;
    var bytes = encoding.GetBytes("{\"bridge\":\"clonedivers-forge\",\"format\":1,\"note\":\"x\"}\n");
    if (encodingMode == "invalid") bytes[Array.IndexOf(bytes, (byte)'x')] = 0xff;
    pipe.Write(encoding.GetPreamble());
    pipe.Write(bytes);
    if (encodingMode == "drain")
    {
        await Console.In.ReadToEndAsync();
        pipe.WriteByte(0xff);
        await pipe.WriteAsync(new byte[1024 * 1024]);
        Console.Error.Write("drained");
    }
    return;
}
if (args is ["--cli-sentinel-fixture", var sentinelProbe])
{
    var folder = Path.GetFullPath(Path.GetDirectoryName(sentinelProbe)!);
    if (!folder.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
        !Path.GetFileName(folder).StartsWith("clonedivers-cli-flood-", StringComparison.Ordinal)) throw new IOException("Invalid independent-child fixture.");
    // The parent waits for this path before flooding its inherited pipes.
    // Publish only a complete, closed PID file: existence alone otherwise
    // races WriteAllTextAsync and Windows readers can see an exclusive writer.
    await File.WriteAllTextAsync(sentinelProbe + ".tmp", Environment.ProcessId.ToString());
    File.Move(sentinelProbe + ".tmp", sentinelProbe);
    await Task.Delay(TimeSpan.FromSeconds(30)); return;
}
if (args is ["--cli-flood-fixture", var probe, var stream])
{
    var folder = Path.GetFullPath(Path.GetDirectoryName(probe)!);
    if (!folder.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
        !Path.GetFileName(folder).StartsWith("clonedivers-cli-flood-", StringComparison.Ordinal) || stream is not ("stdout" or "stderr" or "partial" or "close" or "started")) throw new IOException("Invalid flood fixture.");
    await File.WriteAllTextAsync(probe, Environment.ProcessId.ToString());
    var start = new System.Diagnostics.ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = false, CreateNoWindow = true };
    if (Path.GetFileNameWithoutExtension(start.FileName).Equals("dotnet", StringComparison.OrdinalIgnoreCase)) start.ArgumentList.Add(System.Reflection.Assembly.GetExecutingAssembly().Location);
    start.ArgumentList.Add("--cli-sentinel-fixture"); start.ArgumentList.Add(probe + ".sentinel");
    using var sentinel = System.Diagnostics.Process.Start(start)!; // inherits these pipe handles, like an independent session
    for (var i = 0; i < 500 && !File.Exists(probe + ".sentinel"); i++) await Task.Delay(10);
    if (!File.Exists(probe + ".sentinel")) throw new IOException("Independent child fixture did not start.");
    if (stream == "partial") { Console.Write("{"); return; }
    if (stream == "started")
    {
        using var pipe = Console.OpenStandardOutput();
        pipe.Write("{\"event\":\"started\"}\r\n"u8);
        pipe.WriteByte(0xff);
        await pipe.WriteAsync(new byte[1024 * 1024]);
        return;
    }
    if (stream == "close")
    {
        await Console.In.ReadToEndAsync();
        await Console.Error.WriteAsync(new string('x', 65536) + "cleanup complete");
        return;
    }
    var writer = stream == "stderr" ? Console.Error : Console.Out;
    for (var i = 0; i < (stream == "stderr" ? 24 : 640); i++) await writer.WriteAsync(new string('x', 8192));
    await writer.FlushAsync();
    await Task.Delay(TimeSpan.FromSeconds(30)); return;
}
if (args.Contains("--output-only"))
{
    await Clonedivers.ForgeBridge.Tests.CliTests.OutputAsync(Check);
    Console.WriteLine($"{passed} bounded CLI output fixtures passed; no installed game/account changed."); return;
}
if (args.Contains("--import-only"))
{
    await Clonedivers.ForgeBridge.Tests.ImportTests.RunAsync(Check);
    Console.WriteLine($"{passed} appearance transaction fixtures passed; no installed game/account changed.");
    return;
}
if (args.Contains("--export-only"))
{
    await Clonedivers.ForgeBridge.Tests.ExportTests.RunAsync(Check);
    Console.WriteLine($"{passed} export I/O fixtures passed; no installed game/account changed.");
    return;
}
string Request(long id, params string[] args) => JsonSerializer.Serialize(new { id, args }) + "\n";
BridgeSession.Validate(["activate-pack"]);
Check(ForgeProtocol.ResultBudget("activate-pack") == ForgeProtocol.ResultBudget("prepare-pack"), "Installed pack activation includes full verification and recovery budget");
await Clonedivers.ForgeBridge.Tests.CleanupFlowTests.Run(Check);
if (args.Contains("--cleanup-only")) return;
await Clonedivers.ForgeBridge.Tests.PlayerReviewTests.Run(Check);
Check(ForgeEntryPolicy.Normalize([], true).SequenceEqual(new[] { "--forge" }), "Forge package defaults to Forge rather than silently opening the Steam-era UI");
Check(ForgeEntryPolicy.Normalize(["--steam", "--gui"], true).SequenceEqual(new[] { "--gui" }), "explicit Steam fallback retains the existing desktop route");
Check(ForgeEntryPolicy.Normalize(["--forge-preview", "running", "--gui"], true).SequenceEqual(new[] { "--forge-preview", "running", "--gui" }), "preview entry remains disconnected from live Forge routing");
Check(ForgeEntryPolicy.Normalize(["--gui"], false).SequenceEqual(new[] { "--gui" }), "ordinary Linux package behavior remains unchanged without Forge edition");
Check(ForgeEntryPolicy.Normalize(["--steam", "--forge", "--gui"], true).SequenceEqual(new[] { "--gui" }) && ForgeEntryPolicy.Normalize(["--steam", "--gui"], false).SequenceEqual(new[] { "--gui" }),
    "explicit Steam fallback takes precedence consistently in both package editions");

foreach (var command in new[] { new[] { "play", "--profile", "clonedivers-armory" }, ["profiles", "--create", "default", "--template", "unlock-all"],
    ["settings", "--sandbox", "no"], ["settings", "--game-options", "--unsafe"], ["settings", "--profile", "other"],
    ["settings", "--multiplayer", "no"], ["settings", "--profile", "default", "--profile", "other"],
    ["mod-add", "--file", "Z:\\home\\user\\mod.zip"], ["mod-add", "--file", "C:\\cache/../mod.zip"],
    ["mod-add", "--file", "/cache/../mod.zip"], ["mod-switch", "--install", "C:\\Other", "--on", "yes"] })
    Reject(() => BridgeSession.Validate(command), "restricted command: " + string.Join(" ", command));
BridgeSession.Validate(["mod-pack", "--id", "guard-dogs", "--option", "Targeting Marker", "--on", "no"]);
BridgeSession.Validate(["settings", "--profile", "default", "--multiplayer", "yes", "--local-playfab", "yes"]);
Check(true, "normal option and account-only settings requests are accepted");
BridgeSession.Validate(["open-manager"]);
Reject(() => BridgeSession.Validate(["open-manager", "--file", "C:\\arbitrary.exe"]), "manager action cannot select an arbitrary executable");

var fake = new Fake(); var output = new StringWriter();
var input = new StringReader(Request(1, "play", "--profile", "default"));
var eofStopFailed = false;
try
{
    await new BridgeSession((args, token) => args[0] == "stop" ? throw new IOException("stop failed") : fake.Execute(args, token))
        .ServeAsync(input, output);
}
catch (IOException ex) when (ex.Message == "stop failed") { eofStopFailed = true; }
var closed = 0;
try { input.Read(); } catch (ObjectDisposedException) { closed++; }
try { output.Write("x"); } catch (ObjectDisposedException) { closed++; }
Check(eofStopFailed && closed == 2, "EOF stop failure closes both protocol streams");
fake = new Fake(); output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "mods") + Request(3, "stop")), output);
var replies = output.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries).Select(line => JsonDocument.Parse(line)).ToArray();
Check(replies.Length == 3 && replies.All(r => r.RootElement.GetProperty("ok").GetBoolean()), "persistent proxy serves launch, status and stop in one namespace lifetime");
Check(fake.Calls.Any(c => c.SequenceEqual(new[] { "stop", "--run", fake.Run })) && !fake.Running,
    "stop targets the acknowledged run and waits through official cleanup");

fake = new Fake { StatusesUntilEnded = 2 }; output = new StringWriter();
await new BridgeSession(fake.Execute) { StopPoll = TimeSpan.FromMilliseconds(1) }.ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop") + Request(3, "stop")), output);
replies = output.ToString().Split('\n', StringSplitOptions.RemoveEmptyEntries).Select(line => JsonDocument.Parse(line)).ToArray();
Check(replies.All(r => r.RootElement.GetProperty("ok").GetBoolean()) && replies[1].RootElement.GetProperty("result").GetProperty("event").GetString() == "ended" &&
    replies[2].RootElement.GetProperty("result").GetProperty("event").GetString() == "already-stopped" && !fake.Running && !fake.Calls.Any(c => c.Contains("--wait")),
    "End session polls status after the single-line official stop instead of parsing --wait's JSON line stream");

fake = new Fake { StatusesUntilEnded = 2 }; output = new StringWriter();
await new BridgeSession(fake.Execute) { StopWait = TimeSpan.Zero, StopPoll = TimeSpan.FromMilliseconds(1) }.ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop") + Request(3, "stop")), output);
Check(output.ToString().Contains("\"id\":2,\"ok\":false") && output.ToString().Contains("cleanup is still running") && output.ToString().Contains("\"id\":3,\"ok\":true") && !fake.Running,
    "slow official cleanup is a definitive failure that keeps ownership so End session can be retried");

fake = new Fake { LastStatus = "cleanup_failed", LastFailure = "fixture cleanup failure" }; output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop") + Request(3, "stop")), output);
Check(output.ToString().Contains("\"id\":2,\"ok\":false") && output.ToString().Contains("fixture cleanup failure") && output.ToString().Contains("\"id\":3,\"ok\":false") && fake.Calls.Count(c => c[0] == "stop") == 1,
    "an ended session with failed cleanup is reported like the official --wait exit code without a second stop");

fake = new Fake(); output = new StringWriter();
await new BridgeSession((a, c) => a[0] == "mods" ? Task.FromException<JsonElement>(new TaskCanceledException()) : fake.Execute(a, c))
    .ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "mods") + Request(3, "status")), output);
Check(output.ToString().Contains("\"id\":2,\"ok\":false") && output.ToString().Contains("did not finish in time") && output.ToString().Contains("\"id\":3,\"ok\":true") &&
    fake.Calls.Count(c => c[0] == "stop") == 1, "an internal CLI time limit replies ok=false and keeps serving instead of ending the bridge and its session");

fake = new Fake(); output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default")), output);
Check(!fake.Running && fake.Calls.Last()[0] == "status" && fake.Calls.Any(c => c.SequenceEqual(new[] { "stop", "--run", fake.Run })), "frontend EOF cleans up its owned session using official stop");

fake = new Fake { IsolationAfterPlay = "other-engine" }; output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + Request(2, "stop")), output);
Check(!fake.Running && !output.ToString().Contains("\"ok\":false"), "a changed build/readiness cannot block cleanup of an owned active session");

fake = new Fake { Running = true }; output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "stop") + Request(2, "mod-switch", "--id", "fixture", "--on", "no")), output);
Check(fake.Calls.All(c => c[0] == "status") && fake.Running, "preexisting sessions cannot be stopped or mutated by a new bridge");

foreach (var isolation in new[] { "none", "sandbox-off", "other-engine" })
{
    fake = new Fake { Isolation = isolation }; output = new StringWriter();
    await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default")), output);
    Check(fake.Calls.All(c => c[0] == "status") && output.ToString().Contains("\"ok\":false"), "no launch outside pinned isolation: " + isolation);
}

fake = new Fake(); output = new StringWriter();
await new BridgeSession(fake.Execute).ServeAsync(new StringReader("malformed\n" + Request(2, "status")), output);
Check(output.ToString().Contains("\"ok\":false") && output.ToString().Contains("\"id\":2,\"ok\":true"), "a malformed request reports failure without corrupting the next response");
fake = new Fake(); output = new StringWriter();
try { await new BridgeSession(fake.Execute).ServeAsync(new StringReader(Request(1, "play", "--profile", "default") + new string('x', BridgeSession.MaxRequest + 1)), output); throw new Exception("FAIL: oversized bridge input was accepted"); }
catch (InvalidDataException) { Check(!fake.Running && fake.Calls.Any(c => c[0] == "stop"),"oversized input is bounded and still cleans up the owned session"); }
const string hello = "{\"bridge\":\"clonedivers-forge\",\"format\":1}\n";
fake = new Fake(); output = new StringWriter();
var ambiguous = "{\"id\":1,\"args\":[\"mods\"],\"args\":[\"status\"]}\n";
try
{
    await new BridgeSession(fake.Execute).ServeAsync(new StringReader(ambiguous + Request(2, "mod-switch", "--id", "a\0b", "--on", "yes")
        + Request(3, "play", "--profile", "default").TrimEnd()), output);
    throw new Exception("FAIL: unterminated command dispatched");
}
catch (EndOfStreamException)
{
    Check(fake.Calls.Count == 0 && output.ToString().Split("\"ok\":false").Length == 3,
        "ambiguous fields, embedded NUL and EOF before the frame terminator never dispatch a command");
}
using (var lines = new StringReader("abc\r\nabc\n"))
    Check(await ForgeFrameReader.ReadLineAsync(lines, 3, default) == "abc" &&
          await ForgeFrameReader.ReadLineAsync(lines, 3, default) == "abc" &&
          await ForgeFrameReader.ReadLineAsync(lines, 3, default) == null, "CRLF and LF preserve the frame budget and allow EOF between frames");
const string ack = "{\"id\":1,\"ok\":true,\"result\":{}}";
foreach (var frame in new[] { "", "{", ack, ack + "\0\n", ack.Replace("\"id\":1", "\"id\":9,\"id\":1") + "\n",
    ack.Replace(":1,", ":1.5,") + "\n", ack.Replace("\"result\"", "\"error\":\"failed\",\"result\"") + "\n",
    "{\"id\":1,\"ok\":false}\n", new string('x', 4 * 1024 * 1024 + 1) + "\n" })
{
    var broken = new ForgeProtocol(new StringReader(hello + frame), new StringWriter(), _ => { });
    await broken.ConnectAsync(default);
    try { await broken.SendAsync(["account-import"]); throw new Exception("FAIL: incomplete or ambiguous acknowledgement accepted"); }
    catch (Exception e) when (e is EndOfStreamException or InvalidDataException)
    { Check(broken.Faulted, "broken reply poisons stream without authorizing retry, frame length " + frame.Length); }
}
foreach (var split in new[] { 1, 2, 3 })
{
    var splitFrame = new string('x', 4096 - split) + "🚀";
    var bytes = System.Text.Encoding.UTF8.GetBytes(splitFrame + "\r\nnext\n");
    using var framed = new ForgeFrameReader(new MemoryStream(bytes));
    Check(await ForgeFrameReader.ReadLineAsync(framed, 4097, default) == splitFrame &&
          await ForgeFrameReader.ReadLineAsync(framed, 4, default) == "next", "production reader preserves split UTF-8 and the next buffered frame " + split);

    using var truncated = new ForgeFrameReader(new MemoryStream(bytes, 0, 4096, writable: false));
    try { await ForgeFrameReader.ReadLineAsync(truncated, 4097, default); throw new Exception("FAIL: incomplete UTF-8 accepted"); }
    catch (System.Text.DecoderFallbackException) { Check(true, "production reader rejects EOF after UTF-8 scalar byte " + split); }
}
var stalled = new ForgeProtocol(new StalledReply(hello), new StringWriter(), _ => { });
await stalled.ConnectAsync(default);
try { await stalled.SendAsync(["status"], limit: TimeSpan.FromMilliseconds(50)); throw new Exception("FAIL: stalled reply accepted"); }
catch (OperationCanceledException) { Check(stalled.Faulted, "reply timeout closes the protocol"); }
await stalled.DrainRequestsAsync().WaitAsync(TimeSpan.FromSeconds(2));
var diagnostics = new List<string>(); var writes = new StringWriter();
var protocol = new ForgeProtocol(new StringReader("Steam bridge ready\n{\"war\":true}\n" + hello + "Proton diagnostic\n{\"id\":1,\"ok\":true,\"result\":{\"running\":false}}\n"), writes, diagnostics.Add);
await protocol.ConnectAsync(CancellationToken.None);
Check(!(await protocol.SendAsync(["status"])).GetProperty("running").GetBoolean() && diagnostics.Count == 3,
    "native protocol separates script/Proton diagnostics from handshake and correlated CLI result");
Check(writes.ToString().Contains("\"id\":1,\"args\":[\"status\"]"), "native requests serialize argument arrays without shell construction");
protocol = new ForgeProtocol(new StringReader(hello + "{\"id\":1,\"ok\":false,\"error\":\"fixture refusal\"}\n{\"id\":2,\"ok\":true,\"result\":{}}\n"), new StringWriter(), _ => { });
await protocol.ConnectAsync(CancellationToken.None);
try { await protocol.SendAsync(["mods"]); throw new Exception("FAIL: command refusal was ignored"); } catch (ForgeCommandException e) { Check(e.Message == "fixture refusal", "a definitive official command failure is preserved"); }
Check((await protocol.SendAsync(["status"])).ValueKind == JsonValueKind.Object, "a definitive failure leaves protocol synchronization usable");
protocol = new ForgeProtocol(new StringReader(hello + "{\"id\":99,\"ok\":true,\"result\":{}}\n"), new StringWriter(), _ => { });
await protocol.ConnectAsync(CancellationToken.None);
try { await protocol.SendAsync(["status"]); throw new Exception("FAIL: wrong response id was accepted"); } catch (InvalidDataException) { Check(true, "mismatched response ids fail the transport"); }
try { await protocol.SendAsync(["status"]); throw new Exception("FAIL: poisoned stream was reused"); } catch (InvalidOperationException) { Check(true, "an unknown result cannot be retried on a poisoned stream"); }
using (var cancelled = new CancellationTokenSource())
{
    cancelled.Cancel(); writes = new StringWriter();
    protocol = new ForgeProtocol(new StringReader(hello), writes, _ => { }); await protocol.ConnectAsync(CancellationToken.None);
    try { await protocol.SendAsync(["mod-switch", "--id", "fixture", "--on", "no"], cancelled.Token); throw new Exception("FAIL: cancelled request was accepted"); }
    catch (OperationCanceledException) { Check(writes.ToString() == "", "cancelling before send writes no partial mutation request"); }
}
using (var cancelled = new CancellationTokenSource())
{
    var writer = new CancelOnWrite(cancelled);
    protocol = new ForgeProtocol(new StringReader(hello + "{\"id\":1,\"ok\":true,\"result\":{\"committed\":true}}\n"), writer, _ => { }); await protocol.ConnectAsync(CancellationToken.None);
    Check((await protocol.SendAsync(["mod-switch", "--id", "fixture", "--on", "no"], cancelled.Token)).GetProperty("committed").GetBoolean() && cancelled.IsCancellationRequested,
        "cancellation after send waits for the authoritative commit result");
}
try { await ForgeFrameReader.ReadLineAsync(new StringReader(new string('x', 33)), 32, CancellationToken.None); throw new Exception("FAIL: oversized native line was accepted"); }
catch (InvalidDataException) { Check(true, "native protocol rejects an oversized line before accumulating unbounded output"); }

var fixture = Path.Combine(Path.GetTempPath(), "clonedivers-forge-plan-" + Guid.NewGuid().ToString("N"));
await Clonedivers.ForgeBridge.Tests.GameplayNativeTests.Run(fixture, Check);
await Clonedivers.Tests.WarbondTests.Run(fixture, Check);
Check(new[] { "helldivers2", "helldivers2.exe", "HellForge", "HellForge.exe", "HellForge.Launcher", "HellForge.Launc" }.All(HellForgeWarbonds.BlocksLinuxProcess),
    "native and Proton game/manager process names, including Linux's truncated comm, defer Warbond opening");
Check(new[] { "HellForge.Cli", "HellForge.Local", "steam-bridge", "clonedivers" }.All(name => !HellForgeWarbonds.BlocksLinuxProcess(name)),
    "idle Linux CLI/Steam bridge infrastructure does not prevent opening owned Warbonds");
Check(LinuxForgePlan.SupportsArchitecture(Architecture.X64) && !LinuxForgePlan.SupportsArchitecture(Architecture.Arm64) && !LinuxForgePlan.SupportsArchitecture(Architecture.X86),
    "Forge refuses unsupported architectures without confusing the separate ARM64 Steam package with Proton qualification");
try
{
    var install = Path.Combine(fixture, "Prefix Space", "pfx", "drive_c", "users", "steamuser", "Documents", "Forge Ω $(whoami)");
    Directory.CreateDirectory(Path.Combine(install, "app", "cli"));
    var marker = Path.Combine(install, "hellforge-install.json");
    File.WriteAllText(marker, """{"schemaVersion":1,"buildId":"25480438"}""");
    File.WriteAllText(Path.Combine(install, "HellForge.exe"), "fixture launcher, never executed");
    File.WriteAllText(Path.Combine(install, "app", "cli", "HellForge.Cli.exe"), "fixture CLI, never executed");
    var helper = Path.Combine(fixture, "source-bridge.exe"); File.WriteAllText(helper, "fixture bridge, never executed");
    string Hash(string file) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(file))).ToLowerInvariant();
    var bundle = Path.Combine(fixture, "script-bundle"); Directory.CreateDirectory(bundle);
    foreach (var name in LinuxForgePlan.Scripts) File.WriteAllText(Path.Combine(bundle, name), "#!/bin/bash\n# fixture only\n");
    File.WriteAllText(Path.Combine(bundle, "COPYING"), "fixture notice");
    File.WriteAllText(Path.Combine(bundle, "bundle.json"), JsonSerializer.Serialize(new { Format = 1, Scripts = LinuxForgePlan.Scripts.Select(name => new { Name = name, BundleSha256 = Hash(Path.Combine(bundle, name)) }) }));
    var before = Hash(marker);
    var plan = LinuxForgePlan.Stage(install, helper, Hash(helper), bundle);
    var start = plan.StartInfo();
    Check(plan.WindowsInstall == @"C:\users\steamuser\Documents\Forge Ω $(whoami)" && start.ArgumentList.Last() == plan.WindowsInstall,
        "Linux-to-C: mapping preserves spaces, Unicode and shell metacharacters as literal arguments");
    Check(start.FileName == "bash" && !start.UseShellExecute && start.ArgumentList[0] == plan.Script && start.ArgumentList[1] == plan.Bridge,
        "native plan enters the official script before the persistent bridge, never direct Wine/Proton");
    Check(start.Environment["INSTALL"] == install && start.Environment["STEAM_COMPAT_DATA_PATH"] == plan.Prefix && !start.Environment.ContainsKey("HELLFORGE_LINUX_NETNS"),
        "native plan binds the dedicated prefix and leaves namespace marking to the official script");
    Check(Hash(marker) == before && !plan.Bridge.StartsWith(install, StringComparison.Ordinal) && Hash(plan.Bridge) == Hash(helper),
        "staging writes only a verified launcher cache, leaving the Forge installation untouched");
    Check(LinuxForgePlan.Stage(install, helper, Hash(helper), bundle) == plan, "an unchanged verified helper cache is reused");
    var invalidHash = new string('0', 64);
    void RefusePlan(Action action, string name) { try { action(); } catch (InvalidDataException) { Check(true, name); return; } throw new Exception("FAIL: " + name); }
    RefusePlan(() => LinuxForgePlan.Stage(install, helper, invalidHash, bundle), "a helper SHA mismatch is rejected before cache mutation");
    File.WriteAllText(Path.Combine(bundle, "hf-inner.sh"), "tampered");
    RefusePlan(() => LinuxForgePlan.Stage(install, helper, Hash(helper), bundle), "script drift is rejected against bundle checksums");
    File.WriteAllText(Path.Combine(bundle, "hf-inner.sh"), "#!/bin/bash\n# fixture only\n");
    var bundleMetadata = Path.Combine(bundle, "bundle.json"); var originalBundleMetadata = File.ReadAllText(bundleMetadata);
    File.WriteAllText(bundleMetadata, originalBundleMetadata.Replace("hf-inner.sh", "../untrusted.sh"));
    RefusePlan(() => LinuxForgePlan.Stage(install, helper, Hash(helper), bundle), "unknown/traversing script names fail before any bundle copy");
    File.WriteAllText(bundleMetadata, originalBundleMetadata);
    try
    {
        var linked = Path.Combine(fixture, "linked-prefix"); Directory.CreateSymbolicLink(linked, plan.Prefix);
        var linkedInstall = Path.Combine(linked, Path.GetRelativePath(plan.Prefix, install));
        Check(LinuxForgePlan.Stage(linkedInstall, helper, Hash(helper), bundle) == plan, "a linked prefix ancestor resolves to the same verified staging plan");
        var dangling = Path.Combine(fixture, "dangling-prefix"); Directory.CreateSymbolicLink(dangling, Path.Combine(fixture, "missing-target"));
        RefusePlan(() => LinuxForgePlan.Stage(Path.Combine(dangling, "pfx", "drive_c", "Forge"), helper, Hash(helper), bundle), "a dangling link is rejected even though Exists follows it and reports false");
    }
    catch (UnauthorizedAccessException) when (OperatingSystem.IsWindows()) { Console.WriteLine("SKIP: symlink fixture creation requires Windows privileges; Linux CI must run these cases."); }
    catch (IOException error) when (OperatingSystem.IsWindows() && (error.HResult & 0xffff) == 1314) { Console.WriteLine("SKIP: symlink fixture creation requires Windows privileges; Linux CI must run these cases."); }
    File.WriteAllText(plan.Bridge, "tampered cache");
    RefusePlan(() => LinuxForgePlan.Stage(install, helper, Hash(helper), bundle), "existing cache tampering is reported and never overwritten");
    RefusePlan(() => LinuxForgePlan.Stage(Path.Combine(fixture, "steamapps", "compatdata", "553850", "pfx", "drive_c", "Forge"), helper, Hash(helper), bundle),
        "Steam's shared/live prefix is rejected before looking for installation files");
    File.WriteAllText(marker, """{"schemaVersion":1,"buildId":"26251122"}""");
    RefusePlan(() => LinuxForgePlan.Stage(install, helper, Hash(helper), bundle), "the live Steam build cannot satisfy the pinned Forge plan");
    File.WriteAllText(marker, """{"schemaVersion":1,"buildId":"25480438"}""");
    Game.IsRunningCheck = () => false;
    var playerOfficial = new Fake { Root = install };
    var managerOpened = false;
    var player = new PlayerCommands(install, playerOfficial, () => managerOpened = true);
    await player.RunAsync(["open-manager"], CancellationToken.None);
    Check(managerOpened && playerOfficial.Calls.Count == 0, "the manager dispatcher opens only the installed manager without running profile/CLI mutations");
    var managerStart = PlayerCommands.ManagerStart(install);
    Check(managerStart.FileName.StartsWith(install, StringComparison.Ordinal) && !managerStart.UseShellExecute &&
        managerStart.RedirectStandardInput && managerStart.RedirectStandardOutput && managerStart.RedirectStandardError,
        "the long-lived official manager never inherits the bridge's protocol stdio, so closing Clonedivers reaches EOF");
    var accountState = await player.RunAsync(["account-status"], CancellationToken.None);
    Check(!accountState.GetProperty("Imported").GetBoolean() && playerOfficial.Calls.Count == 0 && !Directory.Exists(Path.Combine(install, "profiles")),
        "native account status reuses verified account logic without creating/resetting a missing profile");
    try { await player.RunAsync(["play", "--profile", "default"], CancellationToken.None); throw new Exception("FAIL: missing account reached launch"); }
    catch (InvalidOperationException e) { Check(e.Message.Contains("No complete HD2 capture") && playerOfficial.Calls.All(c => c[0] != "play"), "the actual player dispatcher blocks launch without a verified imported account"); }
    Check(playerOfficial.Calls.All(c => c[0] != "profiles" || c.Length == 1) && !Directory.Exists(Path.Combine(install, "profiles")),
        "account gating offers no profile creation, lab or unlock-all fallback");
    var selectionArgs = new[] { "select-mode", "--mode", "regular", "--delta", "yes", "--texture", "full", "--droids", "yes", "--covenant", "no" };
    BridgeSession.Validate(selectionArgs);
    foreach (var texture in new[] { "full", "lighter", "reduced512" })
    foreach (var droids in new[] { "yes", "no" })
    {
        var callCount = playerOfficial.Calls.Count;
        string[] empireArgs = ["select-mode", "--mode", "empire", "--delta", "yes", "--texture", texture, "--droids", droids, "--covenant", "yes"];
        BridgeSession.Validate(empireArgs);
        var selected = await player.RunAsync(empireArgs, CancellationToken.None);
        Check(selected.GetProperty("Mode").GetString() == "empire" && selected.GetProperty("Texture").GetString() == texture &&
            selected.GetProperty("Droids").GetBoolean() == (droids == "yes") && selected.GetProperty("Covenant").GetBoolean() && playerOfficial.Calls.Count == callCount,
            $"the actual bridge accepts Empire {texture}/droids={droids}/covenant=yes cleanly without running official commands");
    }
    await player.RunAsync(selectionArgs, CancellationToken.None);
    var state = await player.RunAsync(["player-status"], CancellationToken.None);
    Check(!state.GetProperty("ready").GetBoolean() && state.GetProperty("detail").GetString()!.Contains("turn OFF automatic gameplay-mod sharing"),
        "the native player dispatcher blocks the official default sharing-ON state before offering the private preset");
    Directory.CreateDirectory(Path.Combine(install, "mods"));
    File.WriteAllText(Path.Combine(install, "mods", "hellforge-mods.json"), "{\"share\":false}"); // isolated fixture, never the owner's settings
    state = await player.RunAsync(["player-status"], CancellationToken.None);
    Check(!state.GetProperty("ready").GetBoolean() && state.GetProperty("detail").GetString()!.Contains("preset"), "a fresh native Regular mode cannot appear ready with an empty gameplay preset");
    playerOfficial.Running = true; playerOfficial.Calls.Clear();
    state = await player.RunAsync(["player-status"], CancellationToken.None);
    Check(state.GetProperty("status").GetProperty("Running").GetBoolean() && playerOfficial.Calls.Count == 1 && playerOfficial.Calls[0][0] == "status",
        "active staged gameCopy=false preserves session status without account/mod queries or repair");
    var preferences = new LinuxForgePreferences { InstallRoot = install };
    var preferencesFile = Path.Combine(fixture, "forge.json"); preferences.Save(preferencesFile);
    Check(LinuxForgePreferences.Load(preferencesFile).InstallRoot == install && !File.Exists(Path.Combine(fixture, "config.json")), "Forge choices persist separately from Steam preferences");
    preferences.Texture = "unknown";
    RefusePlan(() => preferences.Save(preferencesFile), "invalid Forge texture choices cannot replace saved preferences"); preferences.Texture = "full";
    var connection = new FakeConnection { FailAfterPlay = true };
    var native = new LinuxForgePlayer(connection, preferences);
    await native.ApplySelectionAsync();
    try { await native.LaunchAsync(); throw new Exception("FAIL: expected post-start status failure"); }
    catch (IOException) { Check(native.OwnsSession && native.SessionActive && !native.CanLaunch, "a post-launch poll failure retains End session and blocks another launch"); }
    try { await native.OpenManagerAsync(); throw new Exception("FAIL: opened manager during active play"); }
    catch (InvalidOperationException) { Check(connection.Managers == 0, "setup/mod manager cannot be opened through the native player during an active session"); }
    connection.FailStop = true;
    try { await native.EndSessionAsync(); throw new Exception("FAIL: expected failed official stop"); }
    catch (IOException) { Check(native.OwnsSession, "a failed Stop keeps ownership available for recovery"); }
    await native.EndSessionAsync();
    Check(!native.SessionActive && native.CanLaunch && connection.Stops == 2, "successful Stop refreshes readiness and clears session ownership");
    await native.OpenManagerAsync(); Check(connection.Managers == 1, "idle native setup routes through the same isolated connection");
    await native.DisposeAsync(); Check(connection.Disposed, "native disposal closes a clean connection");
    connection = new FakeConnection { Running = true }; native = new LinuxForgePlayer(connection, preferences); await native.RefreshAsync();
    try { await native.EndSessionAsync(); throw new Exception("FAIL: foreign session was stopped"); }
    catch (InvalidOperationException) { Check(connection.Stops == 0 && native.SessionActive, "native End session never stops a session it did not launch"); }
    connection = new FakeConnection { Ready = false }; native = new LinuxForgePlayer(connection, preferences);
    try { await native.LaunchAsync(); throw new Exception("FAIL: incomplete setup reached play"); }
    catch (InvalidOperationException) { Check(connection.Plays == 0 && !native.CanLaunch, "native launch refuses incomplete account/preset readiness"); }
    var appearancePlan = new HellForgePack.Plan(preferences.PackSelection(), Path.Combine(fixture, "outside-prefix-output"), new());
    preferences.Mode = "empire";
    try { await native.PrepareAppearanceAsync(appearancePlan, true); throw new Exception("FAIL: changed selection was exported"); }
    catch (InvalidDataException) { Check(!Directory.Exists(appearancePlan.Output), "changed appearance selection is rejected before downloads or file creation"); }
    preferences.Mode = "clonedivers";
    try { await native.PrepareAppearanceAsync(appearancePlan, true); throw new Exception("FAIL: outside-prefix export was written"); }
    catch (InvalidDataException) { Check(!Directory.Exists(appearancePlan.Output), "an outside-prefix export path is rejected before any download/write"); }
}
finally
{
    var resolved = Path.GetFullPath(fixture);
    if (!resolved.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
        !Path.GetFileName(resolved).StartsWith("clonedivers-forge-plan-", StringComparison.Ordinal)) throw new IOException("Fixture cleanup escaped its temporary root.");
    if (Directory.Exists(resolved)) { PackArtifactEngine.ClearReadOnlyInDirectory(resolved); Directory.Delete(resolved, true); }
}
await Clonedivers.ForgeBridge.Tests.ExportTests.RunAsync(Check);
await Clonedivers.ForgeBridge.Tests.ImportTests.RunAsync(Check);
await Clonedivers.ForgeBridge.Tests.ImportTests.RecoveryAsync(Check);
await Clonedivers.ForgeBridge.Tests.ImportTests.RegularAsync(Check);
await Clonedivers.ForgeBridge.Tests.CliTests.RunAsync(Check);
await Clonedivers.ForgeBridge.Tests.CliTests.OutputAsync(Check);
await Clonedivers.ForgeBridge.Tests.CompatibilityTests.RunAsync(Check);

// Milestone 2 (v2.1/v2.3): BridgeSession & PlayerCommands 5 texture profiles, 3-way --squid-skin, --deathtrooper removal, backwards-compat select-mode, and #66 stray pack guard
foreach (var tex in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
{
    foreach (var sq in new[] { "mixed-covenant", "all-covenant", "native-squids" })
    {
        var args15 = new[]
        {
            "select-mode", "--mode", "empire", "--delta", "no", "--texture", tex,
            "--droids", "yes", "--covenant", sq != "native-squids" ? "yes" : "no",
            "--enemy-skin", "mixed-droids", "--squid-skin", sq
        };
        BridgeSession.Validate(args15);
    }
}
// Legacy 11-arg and 13-arg select-mode still validate cleanly
BridgeSession.Validate(["select-mode", "--mode", "clonedivers", "--delta", "yes", "--texture", "full", "--droids", "yes", "--covenant", "no"]);
BridgeSession.Validate(["select-mode", "--mode", "clonedivers", "--delta", "yes", "--texture", "lighter", "--droids", "yes", "--covenant", "yes", "--enemy-skin", "mixed-droids"]);
Reject(() => BridgeSession.Validate(["select-mode", "--mode", "empire", "--delta", "no", "--texture", "ultra-8k", "--droids", "yes", "--covenant", "yes", "--enemy-skin", "mixed-droids", "--squid-skin", "mixed-covenant"]),
    "BridgeSession.Validate rejects unsupported texture profile");
Reject(() => BridgeSession.Validate(["select-mode", "--mode", "empire", "--delta", "no", "--texture", "full", "--droids", "yes", "--covenant", "yes", "--enemy-skin", "mixed-droids", "--squid-skin", "flood"]),
    "BridgeSession.Validate rejects unsupported --squid-skin value");
Reject(() => BridgeSession.Validate(["select-mode", "--mode", "empire", "--delta", "no", "--texture", "full", "--droids", "yes", "--covenant", "yes", "--enemy-skin", "mixed-droids", "--squid-skin", "mixed-covenant", "--deathtrooper", "yes"]),
    "BridgeSession.Validate rejects removed --deathtrooper option");
Check(true, "BridgeSession.Validate accepts all 5 texture profiles, 3-way --squid-skin, rejects removed --deathtrooper, and supports legacy select-mode");

var v21BridgeRoot = Path.Combine(Path.GetTempPath(), "bridge-v21-" + Guid.NewGuid().ToString("N"));
Directory.CreateDirectory(v21BridgeRoot);
try
{
    var v21Official = new Fake { Root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(v21BridgeRoot)) };
    var v21Player = new PlayerCommands(v21BridgeRoot, v21Official);
    var v21Reply = await v21Player.RunAsync(
        ["select-mode", "--mode", "empire", "--delta", "no", "--texture", "potato256",
         "--droids", "yes", "--covenant", "yes", "--enemy-skin", "mixed-droids",
         "--squid-skin", "mixed-covenant"],
        CancellationToken.None);
    Check(v21Reply.GetProperty("Mode").GetString() == "empire" &&
          v21Reply.GetProperty("Texture").GetString() == "potato256" &&
          v21Reply.GetProperty("SquidSkin").GetString() == "mixed-covenant" &&
          !v21Reply.TryGetProperty("DeathTrooperVoice", out _),
          "PlayerCommands select-mode stores and echoes potato256 & mixed-covenant with DeathTrooperVoice removed");

    // HellForge 0.5: Galactic War modes, --play-without-sync, and live-like profile template validation
    foreach (var war in new[] { "hellforge", "open", "live", "custom" })
        BridgeSession.Validate(["settings", "--war", war]);
    Reject(() => BridgeSession.Validate(["settings", "--war", "galaxy-conquest"]),
        "BridgeSession.Validate rejects unsupported --war mode");
    BridgeSession.Validate(["select-mode", "--mode", "empire", "--delta", "no", "--texture", "full", "--droids", "yes", "--covenant", "yes", "--play-without-sync", "yes"]);
    Reject(() => BridgeSession.Validate(["select-mode", "--mode", "empire", "--delta", "no", "--texture", "full", "--droids", "yes", "--covenant", "yes", "--play-without-sync", "maybe"]),
        "BridgeSession.Validate rejects non-boolean --play-without-sync");
    var syncSkipReply = await v21Player.RunAsync(
        ["select-mode", "--mode", "empire", "--delta", "no", "--texture", "full", "--droids", "yes", "--covenant", "yes", "--play-without-sync", "yes"],
        CancellationToken.None);
    Check(syncSkipReply.GetProperty("PlayWithoutAccountSync").GetBoolean() &&
          HellForgeAccount.IsSupportedAccountTemplate("live-like") &&
          HellForgeAccount.IsSupportedAccountTemplate("starter") &&
          !HellForgeAccount.IsSupportedAccountTemplate("unlock-all"),
          "HellForge 0.5 bridge accepts --war modes, --play-without-sync=yes, and both starter & live-like account templates");
}
finally
{
    if (Directory.Exists(v21BridgeRoot)) { PackArtifactEngine.ClearReadOnlyInDirectory(v21BridgeRoot); Directory.Delete(v21BridgeRoot, true); }
}

Console.WriteLine($"{passed} bridge/plan/protocol assertions passed (fixtures only; no Linux/game qualification).");

sealed class StalledReply(string hello) : StringReader(hello)
{
    public override async ValueTask<int> ReadAsync(Memory<char> buffer, CancellationToken cancellationToken = default)
    {
        if (Peek() == -1) await Task.Delay(Timeout.Infinite, cancellationToken);
        return await base.ReadAsync(buffer, cancellationToken);
    }
}

sealed class CancelOnWrite(CancellationTokenSource source) : StringWriter
{
    public override Task WriteLineAsync(ReadOnlyMemory<char> buffer, CancellationToken cancellationToken = default)
    { source.Cancel(); return base.WriteLineAsync(buffer, cancellationToken); }
}

sealed class FakeConnection : IForgeConnection
{
    internal bool Running, FailAfterPlay, FailStatus, FailStop, Disposed;
    internal bool Ready = true;
    internal int Plays, Stops, Managers;
    public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
    {
        ct.ThrowIfCancellationRequested();
        object result;
        if (args[0] == "player-status")
        {
            if (FailStatus) { FailStatus = false; throw new IOException("fixture status failure"); }
            result = new ForgePlayerState(new(Path.GetTempPath(), "fixture", "25480438", !Running, true, Running, true, true, "observed", null),
                Ready && !Running, Ready ? "Fixture ready" : "Import account and finish preset", new(false, false, "fixture account"), null);
        }
        else if (args[0] == "play") { Plays++; Running = true; FailStatus = FailAfterPlay; result = new { @event = "started" }; }
        else if (args[0] == "stop") { Stops++; if (FailStop) { FailStop = false; throw new IOException("fixture stop failure"); } Running = false; result = new { @event = "stopped" }; }
        else if (args[0] == "open-manager") { Managers++; result = new { opened = "official-manager" }; }
        else result = new { fixture = true };
        return Task.FromResult(JsonSerializer.SerializeToElement(result));
    }
    public ValueTask DisposeAsync() { Disposed = true; return ValueTask.CompletedTask; }
}

sealed class Fake : IHellForgeCommands
{
    internal string Run => Path.Combine(Root, "logs", "sessions", "12345678901234567890123456789012");
    internal bool Running;
    internal int StatusesUntilEnded; // official stop returns at once; the runner ends after this many status polls
    internal string LastStatus = "observed";
    internal string? LastFailure;
    bool stopping;
    internal string Isolation = "normal";
    internal string? IsolationAfterPlay;
    internal string Root = Path.TrimEndingDirectorySeparator(Path.GetTempPath());
    internal readonly List<string[]> Calls = [];
    internal Task<JsonElement> Execute(IReadOnlyList<string> args, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested(); Calls.Add(args.ToArray());
        object result;
        if (args[0] == "status" && stopping && StatusesUntilEnded-- <= 0) { Running = false; stopping = false; }
        if (args[0] == "status") result = new { install = Root, gameBuild = BridgeSession.Build, hellforge = "0.5.0-beta (d8a8b46)", engine = Isolation == "other-engine" ? "0.2.0" : "0.1.58", modSdk = 20,
            networkBlock = Isolation == "none" ? "none" : "linux-netns", ready = new { linuxNamespace = Isolation != "none", gameCopy = !Running, sessionRunner = true }, settings = new { sandbox = Isolation != "sandbox-off", multiplayer = true, localPlayFab = true }, session = new { running = Running, lastRun = Run, lastStatus = LastStatus, lastFailure = LastFailure } };
        else if (args[0] == "play") { Running = true; if (IsolationAfterPlay != null) Isolation = IsolationAfterPlay; result = new { @event = "started", run = Run }; }
        // The real `stop --wait yes` prints a "stopping" line, status lines and an "ended" line: never one JSON reply.
        else if (args[0] == "stop") { if (args.Contains("--wait")) throw new JsonException("'{' is invalid after a single JSON value."); stopping = true; result = new { @event = "stopping", run = Run }; }
        else if (args[0] == "profiles") result = new { profiles = new[] { new { name = "default", template = "starter" } } };
        else if (args[0] == "mods") result = new { mods = Array.Empty<object>(), problems = Array.Empty<string>(), modlist = (string?)null };
        else result = new { fixture = true };
        return Task.FromResult(JsonSerializer.SerializeToElement(result));
    }
    public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default) => Execute(args, ct);
}

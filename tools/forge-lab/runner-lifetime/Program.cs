using System.Diagnostics;
using System.Text;
using System.Text.Json.Nodes;
using HellForge.Session;

if (args.Length == 1 && args[0] == "--fixture-child")
{
    Thread.Sleep(250);
    return 7;
}
if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Win32 process and sharing fixture");

int checks = 0;
void Check(bool ok, string name)
{
    if (!ok) throw new Exception($"FAILED: {name}");
    Console.WriteLine($"ok {++checks} {name}");
}

var diagnostics = new JsonObject { ["failure"] = "primary" };
// quit032-01, relative to the provisional zero. At +63 ms the job changed the
// status and at +532 ms the process watch reported termination.
const int changedStatus = unchecked((int)0xB7520003);
const int signaledAt = 532;
int now = 0, reads = 0, waits = 0;
bool Wait(int ms)
{
    ++waits;
    now += Math.Min(ms, signaledAt - now);
    return now >= signaledAt;
}
int Read()
{
    ++reads;
    if (now < signaledAt) throw new Exception("provisional code read");
    return changedStatus;
}
Check(!Wait(0) && now == 0, "legacy HasExited at 0 ms would still precede handle completion");
var final = RunnerLifetime.FinalCode(diagnostics, true, () => true, Wait, Read);
Check(final == changedStatus && now == signaledAt && reads == 1, "wait for actual signal before sampling final failure");
Check($"0x{final:X8}" == "0xB7520003", "exact final status");
now = reads = waits = 0;
var natural = RunnerLifetime.FinalCode(diagnostics, true, () => true, Wait, () => { ++reads; return 0; });
Check(natural == 0 && now == signaledAt && waits == 2 && reads == 1, "retiring process allowed to finish without a job stop");
Check(RunnerLifetime.FinalCode(diagnostics, true, () => false, _ => true, () => 259) == 259,
    "signaled handle wins even for STILL_ACTIVE numeric exit code");
// The post-mission recording outlasted the original 3 s budget. The
// signal below is simulated, not an estimate of its natural completion.
foreach (int when in new[] { 3001, 6400, 11999, 12000, 12001 })
{
    var trace = new JsonObject();
    int elapsed = 0, count = 0;
    bool Signal(int budget) => (elapsed += Math.Min(budget, when - elapsed)) >= when;
    var code = RunnerLifetime.FinalCode(trace, true, () => true, Signal, () => { ++count; return 0; });
    bool done = when <= 12000;
    Check(elapsed == Math.Min(12000, when) && count == (done ? 1 : 0) &&
          (done ? code == 0 : code is null) && (trace["gameExitWaitTimedOut"] == null) == done &&
          (long?)trace["gameExitRetirementWaitMs"] >= 0, $"one bounded post-mission observation at {when} ms");
}
int spent = 0;
bool Never(int ms) { spent += ms; return false; }
int InvalidRead() => throw new Exception("unsignaled status consumed");
var preparation = new JsonObject { ["status"] = "failed", ["failure"] = "preparation" };
Check(RunnerLifetime.FinalCode(preparation, false, () => true, Never, InvalidRead) == null &&
    spent == 0 && preparation["gameExitCode"] == null && preparation["gameExitWaitTimedOut"] == null,
    "preparation failure does not cache a provisional zero or add a grace interval");
Check(RunnerLifetime.FinalCode(preparation, false, () => false, ms => ms == 0, () => 7) == 7 &&
    (string?)preparation["failure"] == "preparation",
    "cleanup can still classify the signaled child without changing the initial failure");
Check(RunnerLifetime.FinalCode(diagnostics, true, () => false, Never, InvalidRead) == null && spent == 0,
    "ordinary live process never delayed");
Check(RunnerLifetime.FinalCode(diagnostics, false, () => true, Never, InvalidRead) == null && spent == 0,
    "immediate stop never delayed");
Check(RunnerLifetime.FinalCode(diagnostics, true, () => true, Never, InvalidRead) == null &&
    (bool?)diagnostics["gameExitWaitTimedOut"] == true && diagnostics["gameExitCodeError"] != null,
    "unsignaled timeout produces error without code");
Check(RunnerLifetime.FinalCode(diagnostics, true, () => true, Never, InvalidRead) == null &&
    spent == RunnerLifetime.ExitGraceMs, "no second timeout in cleanup");
Check(RunnerLifetime.FinalCode(diagnostics, true, () => true, _ => true, () => 11) == 11 &&
    diagnostics["gameExitCodeError"] != null, "late signal preserves timeout evidence");

// A real wait on an isolated noninteractive .NET child. Never start HellForge.
using (var child = Process.Start(new ProcessStartInfo(Environment.ProcessPath!)
{
    UseShellExecute = false, CreateNoWindow = true,
    ArgumentList = { typeof(Program).Assembly.Location, "--fixture-child" }
})!)
{
    Check(RunnerLifetime.FinalCode(new JsonObject(), true, () => true, child.WaitForExit,
        () => { child.Refresh(); return child.ExitCode; }) == 7, "real child signals during bounded wait");
    Check(RunnerLifetime.FinalCode(child, new JsonObject(), true) == 7, "real process handle and refreshed status");
}

string dir = Path.GetFullPath(args.Single());
Directory.CreateDirectory(dir);
FileInfo Input(string name) => new(Path.Combine(dir, name + ".log"));
string Destination(FileInfo file) => Path.Combine(dir, "copy-" + file.Name);
byte[] Scrub(byte[] bytes) => Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(bytes).Replace("private", "filtered"));
var shared = Input("shared");
var blocked = Input("blocked");
var later = Input("later");
foreach (var file in new[] { shared, blocked, later }) File.WriteAllText(file.FullName, "private");
using (var writer = File.Open(shared.FullName, FileMode.Open, FileAccess.Write, FileShare.Read))
using (var locked = File.Open(blocked.FullName, FileMode.Open, FileAccess.Write, FileShare.None))
{
    bool oldFailed = false;
    try { _ = File.ReadAllBytes(shared.FullName); }
    catch (IOException) { oldFailed = true; }
    Check(oldFailed, "reproduce old incompatible read sharing");
    var timer = Stopwatch.StartNew();
    RunnerLifetime.CopyLogs([shared, blocked, later], diagnostics, Destination, Scrub);
    Check(timer.ElapsedMilliseconds < 5000, "bounded sharing wait");
    Check(File.ReadAllText(Destination(shared)) == "filtered", "active writer shared and content scrubbed");
    Check(File.ReadAllText(Destination(later)) == "filtered", "remaining logs collected after sharing failure");
    Check(!File.Exists(Destination(blocked)) && (int?)diagnostics["engineLogFailureCount"] == 1 &&
        diagnostics["engineLogError"] != null && diagnostics["engineLogFiles"]!.AsArray().Count == 2,
        "locked file reported separately");
    Check((string?)diagnostics["failure"] == "primary", "primary failure unchanged");
}
using (var locked = File.Open(blocked.FullName, FileMode.Open, FileAccess.Write, FileShare.None))
{
    var released = Task.Run(() => { Thread.Sleep(80); locked.Dispose(); });
    var recovered = new JsonObject();
    RunnerLifetime.CopyLogs([blocked], recovered, Destination, Scrub);
    released.Wait();
    Check(File.ReadAllText(Destination(blocked)) == "filtered" && recovered["engineLogError"] == null,
        "temporary sharing violation recovers");
}
Console.WriteLine($"PASS {checks} checks");
return 0;

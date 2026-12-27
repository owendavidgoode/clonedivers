using System.Text.Json;
using System.Diagnostics;
using System.Reflection;
using System.Security.Cryptography;

namespace Clonedivers.Tests;

static class HellForgeTests
{
    public static async Task CrashDiagnosticsTests(string root, Action<bool, string> check)
    {
        async Task Session(string label, string result, string? log, bool dump,
            CrashKind kind, bool failure, bool notice = false, string? build = null, string? engineLog = null,
            bool freezeReported = false, bool cleanupWarning = false)
        {
            var install = Path.Combine(root, Guid.NewGuid().ToString("N"));
            var run = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(run);
            File.WriteAllText(Path.Combine(run, "result.json"), result);
            if (log != null) File.WriteAllText(Path.Combine(run, "modloader.log"), log);
            if (engineLog != null)
            {
                Directory.CreateDirectory(Path.Combine(run, "engine-logs"));
                File.WriteAllText(Path.Combine(run, "engine-logs", "console.txt"), engineLog);
            }
            if (dump) File.WriteAllBytes(Path.Combine(run, "crash-123.dmp"), [1]);
            var client = new HellForgeClient(install, new FakeCommands(install) { LastRun = run, Build = build ?? HellForgePack.SupportedBuild });
            var status = await client.StatusAsync();
            check((status.LastFailure != null) == failure && (status.LastNotice != null) == notice,
                label + ": launcher status preserves the evidence");
            var triage = CrashTriage.AnalyzeLastSession(install, status);
            check(triage.Kind == kind,
                label + ": detailed triage agrees");
            if (cleanupWarning)
            {
                check(triage.ExitCode == 0 && triage.SessionId == Path.GetFileName(run) &&
                    triage.Summary.Contains("cleanup", StringComparison.OrdinalIgnoreCase) &&
                    !triage.Summary.Contains("fixture detail", StringComparison.Ordinal) &&
                    !triage.ShouldUploadCrash && !triage.SuggestStepDown && triage.RecommendedAction != null,
                    label + ": reports incomplete cleanup without diagnosing a game or GPU fault");
            }
            if (freezeReported)
            {
                check(triage.Summary.Contains("game-clock freeze", StringComparison.Ordinal) &&
                    triage.RelevantLogLines.Any(line => line.Contains("freeze: the game's clock has not moved", StringComparison.Ordinal)),
                    label + ": freeze evidence survives without claiming its cause");
                check(!triage.SuggestStepDown, label + ": freeze alone is not a GPU-memory diagnosis");
            }
        }
        const string completed = "\"completedUtc\":\"2026-11-29T11:21:33Z\"";
        // Status rechecks the completed receipt every five seconds. A normal
        // receipt exceeds the large-object threshold even with no fault.
        {
            var install = Path.Combine(root, Guid.NewGuid().ToString("N"));
            var run = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(run);
            var path = Path.Combine(run, "result.json");
            var client = new HellForgeClient(install, new FakeCommands(install) { LastRun = run });
            const int size = 146713, polls = 8;
            var clean = "{" + completed + ",\"exitCode\":0,\"padding\":\"\"}";
            long BytesPerPoll(string receipt)
            {
                File.WriteAllText(path, receipt);
                // The fake status command completes synchronously.
                for (int i = 0; i < 3; i++) client.StatusAsync().GetAwaiter().GetResult();
                var before = GC.GetAllocatedBytesForCurrentThread();
                for (int i = 0; i < polls; i++) client.StatusAsync().GetAwaiter().GetResult();
                return (GC.GetAllocatedBytesForCurrentThread() - before) / polls;
            }
            var small = BytesPerPoll(clean);
            var large = BytesPerPoll(clean.Insert(clean.Length - 2, new string('x', size - clean.Length)));
            check(large - small < size, $"completed session allocations: {small} small, {large} large bytes/poll");
            foreach (var encoding in new[] { System.Text.Encoding.UTF8, System.Text.Encoding.Unicode,
                         System.Text.Encoding.BigEndianUnicode, System.Text.Encoding.UTF32 })
            {
                File.WriteAllText(path, "{" + completed + ",\"exitCode\":2}", encoding);
                var fault = await client.StatusAsync();
                check(fault.LastFailure?.Contains("code 2") == true &&
                    CrashTriage.AnalyzeLastSession(install, fault).Kind == CrashKind.UnexpectedCrash,
                    "recheck encoded exit " + encoding.WebName);
                File.WriteAllText(path, clean);
                check((await client.StatusAsync()).LastFailure == null, "replacement receipt is read again");
            }
            var damaged = System.Text.Encoding.UTF8.GetBytes("{" + completed + ",\"exitCode\":2,\"message\":\"?\"}");
            damaged[^3] = 0xFF;
            File.WriteAllBytes(path, damaged);
            var status = await client.StatusAsync();
            check(status.LastFailure?.Contains("code 2") == true &&
                CrashTriage.AnalyzeLastSession(install, status).Kind == CrashKind.UnexpectedCrash,
                "malformed text in an unrelated message cannot hide the exit");

            // A complete receipt also rechecks the rotating guard log every poll.
            var complete = JsonSerializer.Serialize(new { runId = Path.GetFileName(run), gamePid = 21, exitCode = 0,
                startedUtc = "2026-11-29T11:21:00Z", completedUtc = "2026-11-29T11:21:33Z" });
            var logDir = Directory.CreateDirectory(Path.Combine(install, "userdata", "environment", "Local", "Clonedivers"));
            var guard = Path.Combine(logDir.FullName, "clean-exit.log");
            const string row = "2026-11-29T11:21:13Z pid=21 guard_intervention=0\r\n";
            File.WriteAllText(guard, row);
            var shortTail = BytesPerPoll(complete);
            File.WriteAllText(guard, string.Concat(Enumerable.Repeat(row, CrashTriage.MaxLogTailBytes / row.Length + 1)));
            var fullTail = BytesPerPoll(complete);
            check(fullTail - shortTail < CrashTriage.MaxLogTailBytes,
                $"guard tail allocations: {shortTail} one row, {fullTail} full tail bytes/poll");
            File.AppendAllText(guard, "2026-11-29T11:21:33Z pid=21 guard_intervention=1");
            check((await client.StatusAsync()).LastNotice == ForgeExitEvidence.AssistedMessage,
                "appended guard decision at end of session is visible without a trailing newline");
            File.WriteAllText(guard, "2026-11-29T11:21:13Z pid=021 guard_intervention=1\n" + row);
            check((await client.StatusAsync()).LastNotice == null,
                "replacement guard log ignores noncanonical PID and stale bytes from the longer read");
        }
        const string crash = "11:20:59.076 crash: c0000005 on thread 1 at helldivers2.exe+0xd3e4ac (0x1234)\n";
        const string quit = "11:20:59.076 crash: c0000005 on thread 1 at helldivers2.exe+0x626296 (0x1234)\n";
        const string freeze = "04:17:43.973 freeze: the game's clock has not moved for 3006 ms\n";
        await Session("issue49 game failure despite clean sandbox", "{" + completed +
            ",\"status\":\"observed\",\"exitCode\":0,\"gameExitCode\":\"0x00000001\",\"gameCrashed\":false,\"gameExitedNaturally\":true,\"sandboxExit\":{\"exitCode\":0}}",
            freeze + "network: disconnected\n", false, CrashKind.UnexpectedCrash, true, freezeReported: true);
        await Session("recovered stall does not turn clean quit into crash", "{" + completed +
            ",\"gameExitCode\":\"0x00000000\",\"gameCrashed\":false}", freeze, false, CrashKind.Clean, false);
        await Session("routine corpse counters cannot displace clock-freeze evidence", "{" + completed +
            ",\"gameExitCode\":\"0x00000001\",\"gameCrashed\":false}",
            freeze + string.Concat(Enumerable.Repeat("corpse freeze: 7812 frozen corpses; 0 checks waited for pose sync\n", 12)),
            false, CrashKind.UnexpectedCrash, true, freezeReported: true);
        await Session("root dump with zero exit", "{" + completed + ",\"exitCode\":0}", null, true, CrashKind.UnexpectedCrash, true);
        await Session("root log with zero exit", "{" + completed + ",\"exitCode\":0}", crash, false, CrashKind.UnexpectedCrash, true);
        await Session("old join mismatch cannot hide a later native crash", "{" + completed + ",\"exitCode\":0}", "ALAMO041 mod mismatch\n" + crash, false, CrashKind.UnexpectedCrash, true);
        await Session("network prerequisite cannot hide a native dump", "{" + completed + ",\"exitCode\":0}", "pasta is missing\n", true, CrashKind.UnexpectedCrash, true);
        await Session("long root log with zero exit", "{" + completed + ",\"exitCode\":0}", new string('x', 300) + crash, false, CrashKind.UnexpectedCrash, true);
        await Session("long engine log with zero exit", "{" + completed + ",\"exitCode\":0}", null, false, CrashKind.UnexpectedCrash, true,
            engineLog: new string('x', 300) + " Access violation in game");
        await Session("long GPU fault with zero exit", "{" + completed + ",\"exitCode\":0}", new string('x', 300) + " DXGI_ERROR_DEVICE_HUNG", false, CrashKind.OutOfVram, false);
        await Session("CPU scratch exhaustion is not VRAM", "{" + completed + ",\"exitCode\":1}", "fatal: out of memory reserving CPU scratch arena", false, CrashKind.UnexpectedCrash, true);
        await Session("unattributed allocation HRESULT is not VRAM", "{" + completed + ",\"exitCode\":1}", "E_OUTOFMEMORY (0x8007000e)", false, CrashKind.UnexpectedCrash, true);
        await Session("explicit video allocation failure", "{" + completed + ",\"exitCode\":1}", "renderer: out of video memory", false, CrashKind.OutOfVram, true);
        await Session("D3D12 allocation HRESULT retains GPU advice", "{" + completed + ",\"exitCode\":1}", "E_OUTOFMEMORY (0x8007000e) creating a D3D12 resource", false, CrashKind.OutOfVram, true);
        await Session("ordinary zero exit", "{" + completed + ",\"exitCode\":0}", null, false, CrashKind.Clean, false);
        // A zero game exit does not prove the runner restored the session.
        foreach (var key in new[] { "jobEmpty", "sdkShimOriginalsRestored", "cleanupError",
            "jobStopTimeout", "jobStopError", "releaseHoldsError", "sdkShimRestoreFailure", "sandboxCopyBackError" })
        {
            var value = key is "jobEmpty" or "sdkShimOriginalsRestored" ? "false" : "\"fixture detail\"";
            await Session("incomplete cleanup " + key,
                "{" + completed + ",\"status\":\"observed\",\"exitCode\":0,\"" + key + "\":" + value + "}",
                null, false, CrashKind.UnconfirmedExit, true, cleanupWarning: true);
        }
        await Session("assisted stop and cleanup failure", "{" + completed + ",\"gameExitedNaturally\":false,\"exitCode\":0,\"jobEmpty\":false}",
            null, false, CrashKind.AssistedStop, true, cleanupWarning: true);
        await Session("cleanup failure does not mask native crash", "{" + completed + ",\"exitCode\":0,\"jobEmpty\":false}",
            crash, false, CrashKind.UnexpectedCrash, true);
        await Session("confirmed restoration and optional census failure", "{" + completed +
            ",\"exitCode\":0,\"jobEmpty\":true,\"sdkShimOriginalsRestored\":true,\"networkCensusError\":\"fixture\"}",
            null, false, CrashKind.Clean, false);
        await Session("installed pasta is not missing", "{" + completed + ",\"exitCode\":0}", "pasta installed successfully", false, CrashKind.Clean, false);
        await Session("verified passt installation is not missing", "{" + completed + ",\"exitCode\":0}", "passt installation verified", false, CrashKind.Clean, false);
        await Session("unsigned numeric Windows crash", "{" + completed + ",\"gameExitCode\":3221225477}", null, false, CrashKind.UnexpectedCrash, true);
        await Session("unsigned decimal Windows crash", "{" + completed + ",\"gameExitCode\":\"3221225477\"}", null, false, CrashKind.UnexpectedCrash, true);
        await Session("recorded job stop", "{" + completed + ",\"exitCode\":-1219362813}", null, false, CrashKind.AssistedStop, false, true);
        await Session("unconfirmed job cleanup", "{" + completed + ",\"exitCode\":0,\"jobActiveAtStop\":1}", null, false, CrashKind.UnconfirmedExit, false, true);
        await Session("job stop after root crash", "{" + completed + ",\"exitCode\":-1219362813}", crash, false, CrashKind.UnexpectedCrash, true);
        await Session("root documented quit", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.HarmlessQuit, false, true);
        await Session("engine crash before documented quit", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.UnexpectedCrash, true,
            engineLog: "[Crash] Access violation at helldivers2.exe+0xd3e4ac");
        await Session("unattributed engine fault before documented quit", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.UnexpectedCrash, true,
            engineLog: "[Crash] Access violation; address unavailable");
        await Session("same engine and modloader documented quit", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.HarmlessQuit, false, true,
            engineLog: "[Crash] Access violation at helldivers2.exe+0x626296");
        await Session("same quit address on another build", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.UnexpectedCrash, true, build: "26251122");
        await Session("same quit address on unknown build", "{" + completed + ",\"exitCode\":1}", quit, true, CrashKind.UnexpectedCrash, true, build: "unknown");
        await Session("different exception at known quit address", "{" + completed + ",\"exitCode\":1}",
            quit.Replace("c0000005", "c0000409"), true, CrashKind.UnexpectedCrash, true);
        await Session("different engine exception at known quit address", "{" + completed + ",\"exitCode\":1}",
            quit, true, CrashKind.UnexpectedCrash, true,
            engineLog: "[Crash] Integer divide by zero (c0000094) at helldivers2.exe+0x626296");
        await Session("distinct crash before quit", "{" + completed + ",\"exitCode\":1}", crash + quit, true, CrashKind.UnexpectedCrash, true);
        foreach (var signal in new[] { "\"15\"", "null", "true", "{}" })
        {
            using var doc = JsonDocument.Parse("{\"sandboxExit\":{\"signal\":" + signal + "}}");
            try { check(CrashTriage.ParseSessionExitCode(doc.RootElement) == null, "malformed sandbox signal is ignored: " + signal); }
            catch (Exception e) { check(false, "malformed sandbox signal throws " + e.GetType().Name + ": " + signal); }
        }
        foreach (var (json, expected) in new (string, int?)[]
        {
            ("{\"exitCode\":0,\"gameExitCode\":3221225477}", unchecked((int)0xC0000005)),
            ("{\"gameExitCode\":\"3221225477\"}", unchecked((int)0xC0000005)),
            ("{\"exitCode\":-1073741819}", unchecked((int)0xC0000005)),
            ("{\"gameExitCode\":4294967296}", null),
            ("{\"gameExitCode\":\"4294967296\"}", null),
            ("{\"sandboxExit\":{\"signal\":15}}", 143),
            ("{\"sandboxExit\":{\"signal\":2147483647}}", null),
        })
        {
            using var doc = JsonDocument.Parse(json);
            check(CrashTriage.ParseSessionExitCode(doc.RootElement) == expected,
                "exit-code representation and bounds: " + json);
        }

        // A sharing failure in one console must not erase a readable sibling.
        foreach (bool lockedFirst in new[] { true, false })
        {
            var install = Path.Combine(root, Guid.NewGuid().ToString("N"));
            var run = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
            var logs = Directory.CreateDirectory(Path.Combine(run, "engine-logs")).FullName;
            const string result = "{" + completed + ",\"exitCode\":0}";
            File.WriteAllText(Path.Combine(run, "result.json"), result);
            const string other = "normal console", fault = "Crash report generated by Stingray fatal handler";
            File.WriteAllText(Path.Combine(logs, "0.txt"), "older log outside selection");
            var locked = Path.Combine(logs, lockedFirst ? "1.txt" : "2.txt");
            File.WriteAllText(locked, other);
            File.WriteAllText(Path.Combine(logs, lockedFirst ? "2.txt" : "1.txt"), fault);
            var client = new HellForgeClient(install, new FakeCommands(install) { LastRun = run });
            using (File.Open(locked, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
            {
                var status = await client.StatusAsync();
                var report = CrashTriage.AnalyzeLastSession(install, status);
                check(status.LastFailure != null, $"locked first={lockedFirst} status detects readable crash");
                check(report.Kind == CrashKind.UnexpectedCrash && report.RelevantLogLines.Contains(fault),
                    $"locked first={lockedFirst} report retains crash with wrapper zero");
                check(CrashTriage.ReadBoundedEngineLogTail(run).SequenceEqual([fault]),
                    $"locked first={lockedFirst} stays within the last two candidates");
            }
            check(CrashTriage.ReadBoundedEngineLogTail(run).SequenceEqual(lockedFirst ? [other, fault] : [fault, other]) &&
                  File.ReadAllText(Path.Combine(run, "result.json")) == result,
                $"locked first={lockedFirst} both logs readable after release without altering result");
        }
    }

    internal static async Task FormLifecycleTests(Action<bool, string> check)
    {
        using (var firstRun = new HellForgeForm(new HellForgePreferences()))
        {
            var primary = (Button)typeof(HellForgeForm).GetField("launch", BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(firstRun)!;
            check(primary.Enabled && primary.Text == "SET UP CLONEDIVERS", "a first-time player receives an enabled setup action without locating an engine or reading GitHub");
        }
        const BindingFlags members = BindingFlags.Instance | BindingFlags.NonPublic;
        using var form = new HellForgeForm(new HellForgePreferences { InstallRoot = Path.GetTempPath() });
        var type = typeof(HellForgeForm);
        void Set(string name, object? value) => type.GetField(name, members)!.SetValue(form, value);
        var previousContext = SynchronizationContext.Current;
        var steamReady = HellForgeForm.SteamReadyCheck;
        SynchronizationContext.SetSynchronizationContext(null); // no message pump in this isolated fixture
        try
        {
            var poll = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            Set("refreshing", true);
            type.GetField("refreshCompletion", members)?.SetValue(form, poll);
            int actions = 0;
            Func<Task> action = () => { actions++; throw new InvalidOperationException("isolated action finished"); };
            Task Invoke() => (Task)type.GetMethod("OperationAsync", members)!.Invoke(form, [action])!;
            var request = Invoke();
            check(!request.IsCompleted && actions == 0, "a click during a status poll waits instead of disappearing");
            var closing = new FormClosingEventArgs(CloseReason.UserClosing, false);
            type.GetMethod("OnFormClosing", members)!.Invoke(form, [closing]);
            check(closing.Cancel, "closing waits for a queued operation as well as a running one");
            await Invoke().ConfigureAwait(false);
            Set("refreshing", false); poll.SetResult();
            await request.ConfigureAwait(false);
            check(actions == 1, "a queued operation executes once and ignores a duplicate click");
            string? Diagnostic() => (string?)type.GetProperty("LauncherDiagnostic", members)!.GetValue(form);
            Set("lastError", null); // what the next successful status refresh does
            check(Diagnostic()?.Contains("isolated action finished") == true, "the failed operation's full diagnostic survives the next refresh for Session details");

            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild,
                false, true, true, true, true, "observing", null));
            Set("lastError", "Mods listing failed during an active session");
            Set("launcherRelease", new AppRelease { Version = "999.0.0", Url = "https://github.com/owendavidgoode/clonedivers/releases/download/v999.0.0/Clonedivers.exe", Size = 1, Sha256 = new string('a', 64) });
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            var end = (Button)type.GetField("launch", members)!.GetValue(form)!;
            check(end.Enabled && end.Text == "END SESSION", "a mod/status-detail error cannot hide End session for a known active runner");
            HellForgeForm.SteamReadyCheck = () => false;
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "END SESSION", "Steam going away cannot hide cleanup for a known active session");
            Set("launcherRelease", null);
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, true, true, false, true, true, null, null));
            Set("lastError", null);
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "OPEN STEAM", "missing Steam offers client startup instead of advertising game readiness");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, true, true, false, true, true, null, null,
                RecoveryProblem: "Fixture interrupted appearance; recover the previous selection."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            var recover = (ToolStripMenuItem)type.GetField("prepare", members)!.GetValue(form)!;
            var sync = (ToolStripMenuItem)type.GetField("accountSync", members)!.GetValue(form)!;
            check(recover.Enabled && recover.Text == "RECOVER PREVIOUS APPEARANCE" && end.Enabled && end.Text == "RECOVER PREVIOUS APPEARANCE" && !sync.Enabled,
                "interrupted appearance uses the primary action for recovery while account import stays blocked, even without Steam");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, false, true, true, true, true, null, null,
                RecoveryProblem: "Fixture interrupted appearance."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "END SESSION" && !recover.Enabled, "durable recovery notices never hide End session for an active game");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, true, true, false, true, true, null, null,
                CompatibilityProblem: "Fixture engine/SDK/isolation mismatch."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "INSTALL SEPARATE FORGE" && !recover.Enabled && !sync.Enabled, "incompatible engine/SDK/isolation offers separate install while blocking launch, preparation and account import");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, false, true, true, true, true, null, null,
                CompatibilityProblem: "Fixture engine/SDK/isolation mismatch."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "END SESSION", "compatibility mismatch never hides active-session cleanup");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "0.5.0-beta (4a5373b)", HellForgePack.SupportedBuild, false, true, false, true, true, null, null,
                CompatibilityProblem: "Official WFP isolation has not been set up yet."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "FINISH SETUP" && !recover.Enabled && !sync.Enabled, "fresh pinned Forge offers guided setup while copy/isolation and account steps remain incomplete");
            HellForgeForm.SteamReadyCheck = () => true;
            var selection = (HellForgePreferences)type.GetField("preferences", members)!.GetValue(form)!;
            selection.Mode = "regular";
            var readyMods = HellForgePreset.Required.Select(item => new HellForgeMod(item.Id, item.Name, true, "fixture", [], item.Version,
                item.Id == HellForgePreset.GuardDogs ? [new("Smarter Guard Dogs and Sentries", true), new("Guard Dogs", true), new("Sentries", true), new("Intelligence", true), new("Safety", true), new("Sentry Safety", false), new("SEAF Safety", false), new("Targeting Laser", false), new("Targeting Marker", false)] : null)).ToList();
            readyMods.Add(new("skyeshade.vanilla-plus", "Vanilla Plus", true, "fixture", []));
            readyMods.Sort((a, b) => HellForgeGameplayCatalog.Pinned.Order.IndexOf(a.Id).CompareTo(HellForgeGameplayCatalog.Pinned.Order.IndexOf(b.Id)));
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, true, true, false, true, true, null, null));
            Set("lastMods", new HellForgeMods(readyMods, [], null));
            foreach (var issue in new[] { "difficulty", "order", "sharing", "overlap", "notices" })
            {
                var drift = readyMods.ToList();
                if (issue == "difficulty") { var index = drift.FindIndex(m => m.Id == HellForgeClient.DifficultyId); drift[index] = drift[index] with { Enabled = false }; }
                if (issue == "order") drift.Reverse();
                if (issue == "overlap") drift.Add(new("pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91", "Reinforcement Beacons Fixed", true, "fixture", []));
                Set("lastMods", new HellForgeMods(drift, issue == "notices" ? ["Duplicate custom mod ID"] : [], null, issue == "sharing" ? HellForgePreset.SharingProblem(null) : null));
                type.GetMethod("UpdateView", members)!.Invoke(form, null);
                check(end.Enabled && end.Text == (issue == "notices" ? "REVIEW MOD CHOICES" : "INSTALL REQUIRED MODS"),
                    issue + " has an enabled main action for repair or an explained player choice");
            }
            Set("lastMods", new HellForgeMods(readyMods, [], null));
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), HellForgeRelease.Version, HellForgePack.SupportedBuild, true, true, false, true, true, null, null,
                CompatibilityProblem: "Continue guided setup to enable the official sandbox.", Engine: HellForgeRelease.Engine, ModSdk: HellForgeRelease.Sdk));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "CONTINUE GUIDED SETUP", "sandbox setup has a reachable guided repair with the pinned engine");
            Set("lastStatus", new HellForgeStatus(Path.GetTempPath(), "fixture", HellForgePack.SupportedBuild, true, true, false, true, true, null, null));
            Set("lastAccount", new HellForgeAccountState(false, false, "No verified capture in default."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "SYNC HD2 ACCOUNT", "missing account capture offers an enabled next action instead of a grey launch button");
            Set("lastAccount", new HellForgeAccountState(true, false, "Verified capture ready."));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "FINISH ACCOUNT SYNC", "verified capture offers direct completion from the primary button");
            readyMods.Add(new(HellForgePack.PackId("commandos"), "Republic", true, "fixture", []));
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "SET UP SELECTED MODE", "Regular mode needing appearance removal offers setup from its primary button");
            Set("captureBlock", "Sync is still forwarding the normal game.");
            Set("launcherRelease", new AppRelease { Version = "999.0.0", Url = "https://github.com/owendavidgoode/clonedivers/releases/download/v999.0.0/Clonedivers.exe", Size = 1, Sha256 = new string('a', 64) });
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "CHECK SYNC STATUS" && !recover.Enabled && !sync.Enabled, "active account capture permits a status check without premature cleanup or import");
            Set("captureBlock", null);
            Set("updateFailed", true); Set("failureDetail", "Response status code does not indicate success: 504 (Gateway Time-out).");
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Enabled && end.Text == "RETRY UPDATE", "a failed verified update offers an obvious retry after account capture finishes");
            Set("lastError", null); // the periodic successful poll must not erase the update failure
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Text == "RETRY UPDATE", "update failure survives a successful background status poll");
            Set("lastError", "System.IO.IOException: unrelated status read failure");
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            var updateDetail = (Label)type.GetField("detail", members)!.GetValue(form)!;
            check(end.Text == "RETRY UPDATE" && updateDetail.Text.Contains("GitHub") && Diagnostic()?.Contains("504") == true,
                "a later status failure retains the failed update diagnostic and recovery message");
            Set("lastError", null);
            Set("updateDeferred", true);
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            check(end.Text == "SET UP SELECTED MODE", "deferring an update restores the existing setup or play action");
            Set("launcherRelease", null); Set("updateFailed", false);
            type.GetMethod("UpdateView", members)!.Invoke(form, null);
            bool offered = end.Enabled, reenabled = false;
            EventHandler watch = (_, _) => reenabled |= end.Enabled && end.Text.StartsWith("LAUNCH");
            end.EnabledChanged += watch;
            await ((Task)type.GetMethod("OperationAsync", members)!.Invoke(form, [(Func<Task>)(() => Task.CompletedTask)])!).ConfigureAwait(false);
            end.EnabledChanged -= watch;
            check(offered && !reenabled, "a finished launch cannot re-offer Launch before the follow-up status read replaces the pre-launch status");
            check(Diagnostic()?.Contains("504") != true && Diagnostic()?.Contains("isolated action finished") != true, "a new operation retires the previous failure's diagnostic even when the follow-up refresh fails");
            check(HellForgeForm.SyncInstructions.Contains("Apply import") && HellForgeForm.SyncInstructions.Contains("auto-apply"),
                "sync instructions keep players from applying HellForge's own import, which would refuse the Clonedivers link");
            CancellationToken downloadToken = default;
            Func<Task> download = () => {
                type.GetProperty("Cancellable", members)!.SetValue(form, true);
                downloadToken = (CancellationToken)type.GetProperty("WorkToken", members)!.GetValue(form)!;
                return Task.Delay(Timeout.Infinite, downloadToken);
            };
            var downloading = (Task)type.GetMethod("OperationAsync", members)!.Invoke(form, [download])!;
            check(end.Enabled && end.Text == "CANCEL", "cancellable work makes Cancel the single primary action");
            typeof(Button).GetMethod("OnClick", members)!.Invoke(end, [EventArgs.Empty]);
            await downloading.ConfigureAwait(false);
            check(downloadToken.IsCancellationRequested && type.GetField("operation", members)!.GetValue(form) == null,
                "the primary Cancel action interrupts work and releases its cancellation source");
        }
        finally { HellForgeForm.SteamReadyCheck = steamReady; SynchronizationContext.SetSynchronizationContext(previousContext); }
    }

    internal static void FormLayoutTests(Action<bool, string> check)
    {
        var futureSteamRelease = new AppRelease { Version = "999.0.0", Url = "https://github.com/owendavidgoode/clonedivers/releases/download/v999.0.0/Clonedivers.exe", Size = 1, Sha256 = new string('a', 64), Signature = "G1pudwW/8tIMnSgR/fenifTv3KfaYVp8NnDpWPnGpVPYvrljbgfTtPmOlpbiVcJBUatmFU9Wk+v4XSpW4sObMg==" };
        using (var fallback = new MainForm(new Settings(), null, preview: true, allowAppUpdates: false))
            check(!fallback.CanUpdateApp(futureSteamRelease), "Forge's Steam fallback cannot replace the Forge executable with a future legacy-channel release");
        using (var legacy = new MainForm(new Settings(), null, preview: true))
            check(legacy.CanUpdateApp(futureSteamRelease), "the existing Steam edition retains its valid pinned self-update policy");
        var ownershipFailure = "Steam ownership was not confirmed: Start Steam and sign in.\r\nAt D:\\HellForge\\app\\scripts\\Test-SteamOwnership.ps1:10 char:69\r\nCategoryInfo: OperationStopped";
        var summary = HellForgeForm.FailureSummary(ownershipFailure);
        check(summary.Contains("Steam") && summary.Contains("Session details") && !summary.Contains("CategoryInfo") && !summary.Contains("char:69"),
            "the launch failure remains actionable without pushing the main controls off-screen with a PowerShell stack");
        check(HellForgeForm.FailureSummary(new string('x', 1000)).Length <= 350, "long failure summaries stay bounded while full diagnostics remain in session logs");
        foreach (var code in new[] { 500, 502, 503, 504, 508, 408, 429 })
            check(HellForgeForm.FailureSummary($"Response status code does not indicate success: {code} (fixture).") == "GitHub didn't respond. Try again in a few minutes.",
                "HTTP " + code + " has a plain-language network failure");
        check(!HellForgeForm.FailureSummary("System.InvalidOperationException: secret diagnostic\r\n at fixture:17").Contains("secret diagnostic") &&
            HellForgeForm.FailureSummary("SHA-256 mismatch").Contains("verified") && HellForgeForm.FailureSummary("Access denied").Contains("permissions"),
            "unknown failures keep diagnostics out of the main view and common integrity/access errors stay actionable");
        Exception? failure = null;
        var thread = new Thread(() => {
            try
            {
                using var form = new HellForgeForm(new HellForgePreferences(), preview: true);
                form.SetPreviewState("ready"); form.Show(); Application.DoEvents();
                var defaultClientSize = form.ClientSize;
                const BindingFlags fields = BindingFlags.Instance | BindingFlags.NonPublic;
                var footer = form.Controls.Cast<Control>().SelectMany(Children).OfType<Label>()
                    .Single(c => c.AccessibleName == "Launcher version");
                check(footer.Text == $"v{AppInfo.Version}", "the footer keeps only the version beside the Steam fallback");
                var fullTextures = (RadioButton)typeof(HellForgeForm).GetField("fullTextures", fields)!.GetValue(form)!;
                var lighterTextures = (RadioButton)typeof(HellForgeForm).GetField("lighterTextures", fields)!.GetValue(form)!;
                var preferences = (HellForgePreferences)typeof(HellForgeForm).GetField("preferences", fields)!.GetValue(form)!;
                check(fullTextures.Checked && !lighterTextures.Checked && fullTextures.Parent!.AccessibleName == "Texture profile",
                    "the texture profile retains its accessible name and exposes the selected Full segment");
                lighterTextures.Checked = true;
                check(preferences.Texture == "lighter" && preferences.SelectionKey.Contains("/lighter/") && !fullTextures.Checked &&
                    lighterTextures.FlatAppearance.BorderColor == Palette.BlueHot, "the Lighter segment selects and highlights the streamed profile");
                fullTextures.Checked = true;
                check(preferences.Texture == "full" && !lighterTextures.Checked && preferences.DeltaSquad,
                    "the Full segment restores full textures without altering appearance options");
                var primaryAction = (Button)typeof(HellForgeForm).GetField("launch", fields)!.GetValue(form)!;
                var appearanceHeading = (Label)typeof(HellForgeForm).GetField("optionsLabel", fields)!.GetValue(form)!;
                var actionTop = primaryAction.PointToScreen(Point.Empty).Y;
                foreach (var mode in new[] { "Empire", "Regular", "Clones" })
                {
                    form.Controls.Cast<Control>().SelectMany(Children).OfType<ModeButton>().Single(b => b.Text == mode).PerformClick();
                    Application.DoEvents();
                    check(appearanceHeading.Text == mode + " appearance" && primaryAction.PointToScreen(Point.Empty).Y == actionTop,
                        mode + " keeps a consistently labelled appearance block and a stable action position");
                    if (mode == "Empire")
                    {
                        var delta = (CheckBox)typeof(HellForgeForm).GetField("delta", fields)!.GetValue(form)!;
                        var allDroids = (RadioButton)typeof(HellForgeForm).GetField("allDroids", fields)!.GetValue(form)!;
                        var mixedDroids = (RadioButton)typeof(HellForgeForm).GetField("mixedDroids", fields)!.GetValue(form)!;
                        var nativeAutomatons = (RadioButton)typeof(HellForgeForm).GetField("nativeAutomatons", fields)!.GetValue(form)!;
                        var potatoTextures = (RadioButton)typeof(HellForgeForm).GetField("potatoTextures", fields)!.GetValue(form)!;
                        var advisor = (Label)typeof(HellForgeForm).GetField("textureAdvisor", fields)!.GetValue(form)!;
                        var covenant = (CheckBox)typeof(HellForgeForm).GetField("covenant", fields)!.GetValue(form)!;
                        check(fullTextures.Visible && lighterTextures.Visible && potatoTextures.Visible &&
                            fullTextures.Enabled && lighterTextures.Enabled && potatoTextures.Enabled &&
                            advisor.Visible && advisor.Text.Contains("512px"),
                            "Empire shows and enables all three texture tiers and low-VRAM advisor note");
                        check(allDroids.Visible && mixedDroids.Visible && nativeAutomatons.Visible &&
                            mixedDroids.Checked && !delta.Visible && covenant.Visible && covenant.Enabled && covenant.Checked,
                            "Empire shows Enemy skin selector defaulted to Mixed Bots + CIS Droids and Covenant ON while hiding Clones-only Delta Squad");
                        var applied = preferences.SelectionKey;
                        covenant.Checked = false; nativeAutomatons.Checked = true; Application.DoEvents();
                        check(!preferences.Droids && preferences.EnemySkin == "native-automatons" && !preferences.Selection().Options["droids"] && preferences.SelectionKey != applied &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/full/False/False" && preferences.Selection().Files.Count == 228 && primaryAction.Enabled,
                            "Empire Native Automatons option reaches native 228-file Automaton composition without blocking launch");
                        mixedDroids.Checked = true; Application.DoEvents();
                        check(preferences.Droids && preferences.EnemySkin == "mixed-droids" && preferences.Selection().Options["droids"] && preferences.Selection().Options["mixed-droids"] &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/full/mixed-droids/False" && preferences.Selection().Files.Count == 249,
                            "Empire Mixed Bots + CIS Droids selects dedicated 249-file mixed-droids composition on r74");
                        potatoTextures.Checked = true; Application.DoEvents();
                        check(preferences.Texture == "reduced512" && preferences.Selection().Texture == "reduced512" && preferences.Selection().Options["mixed-droids"] &&
                            advisor.Text.Contains("Ultra-Potato (512px)"),
                            "Johnson Ultra-Potato (512px) selects native reduced512 tier on r56 and updates advisor text");
                        covenant.Checked = true; Application.DoEvents();
                        check(preferences.Covenant && preferences.Selection().Options["covenant"] &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/reduced512/mixed-droids/True",
                            "Empire Covenant toggle updates SelectionKey and enables Wwise-deconflicted Covenant 1670 layer");
                        covenant.Checked = false; lighterTextures.Checked = true; nativeAutomatons.Checked = true; Application.DoEvents();
                        check(preferences.Texture == "lighter" && preferences.Selection().Texture == "lighter" && !preferences.Selection().Options["droids"] &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/lighter/False/False",
                            "Empire Lighter with Native Automatons reaches its pinned streamed Automaton selection");
                        allDroids.Checked = true; Application.DoEvents();
                        check(preferences.Selection().Texture == "lighter" && preferences.Selection().Options["droids"] && !preferences.Selection().Options["mixed-droids"] &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/lighter/True/False",
                            "Empire Lighter with All CIS Droids reaches its pinned streamed selection");
                        fullTextures.Checked = true; Application.DoEvents();
                        check(preferences.Selection().Texture == "full" && preferences.Selection().Options["droids"] &&
                            preferences.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/full/True/False",
                            "restoring Empire Full returns to its full-texture selection cleanly");
                    }
                }
                var more = form.Controls.Cast<Control>().SelectMany(Children).OfType<Button>().Single(b => b.AccessibleName == "More launcher options");
                check(more.FlatAppearance.BorderSize == 1 && more.Font.Size == fullTextures.Font.Size && more.Focus(),
                    "More options is an outlined body-size button with keyboard focus");
                form.SetPreviewState("update-available"); Application.DoEvents();
                var actionRow = (Control)typeof(HellForgeForm).GetField("actions", fields)!.GetValue(form)!;
                var rowCenter = actionRow.PointToScreen(new Point(actionRow.Width / 2, 0)).X;
                var primaryCenter = primaryAction.PointToScreen(new Point(primaryAction.Width / 2, 0)).X;
                var notNow = (Button)typeof(HellForgeForm).GetField("later", fields)!.GetValue(form)!;
                check(Math.Abs(rowCenter - primaryCenter) <= 2 && notNow.Text == "Not now" && notNow.FlatAppearance.BorderSize == 1 &&
                    actionRow.PointToScreen(Point.Empty).Y >= primaryAction.PointToScreen(new Point(0, primaryAction.Height)).Y,
                    "update secondary actions share one centred outlined row directly beneath the primary action");
                form.SetPreviewState("ready"); Application.DoEvents();
                var bottom = form.PointToClient(footer.PointToScreen(new Point(0, footer.Height)));
                check(bottom.Y <= form.ClientSize.Height, "the default Forge layout keeps version and player readiness visible without scrolling");
                var policyDetail = (Label)typeof(HellForgeForm).GetField("detail", fields)!.GetValue(form)!;
                var previousDetail = policyDetail.Text;
                policyDetail.Text = HellForgePreset.SharingProblem(null); Application.DoEvents();
                check(form.PointToClient(footer.PointToScreen(new Point(0, footer.Height))).Y <= form.ClientSize.Height,
                    "the real private-preset sharing instruction keeps the footer visible at the default window size");
                policyDetail.Text = previousDetail; Application.DoEvents();
                form.MinimumSize = Size.Empty;
                form.ClientSize = new Size(760, 600); Application.DoEvents();
                var shortBottom = form.PointToClient(footer.PointToScreen(new Point(0, footer.Height)));
                if (shortBottom.Y > form.ClientSize.Height || shortBottom.Y <= 0)
                    Console.WriteLine($"LAYOUT: client={form.ClientSize}, footerBottom={shortBottom.Y}, footerParent={footer.Parent!.Bounds}, dock={footer.Parent.Dock}, dpi={form.DeviceDpi}");
                check(shortBottom.Y <= form.ClientSize.Height && shortBottom.Y > 0,
                    "a short screen keeps the Steam fallback and version outside the scrolling content");
                var message = (Label)typeof(HellForgeForm).GetField("message", fields)!.GetValue(form)!;
                var activity = (Control)typeof(HellForgeForm).GetField("activity", fields)!.GetValue(form)!;
                message.Text = "Could not open HellForge. Check the selected folder."; Application.DoEvents();
                check(activity.Visible && message.Visible, "a diagnostic raised outside an operation reveals its message instead of hiding it");
                form.ClientSize = new Size(760, 740); message.Text = string.Join(" ", Enumerable.Repeat("Review the selected installation before retrying.", 20));
                Application.DoEvents();
                var scroller = (ScrollableControl)form.Controls[0];
                check(!scroller.HorizontalScroll.Visible, "compact windows wrap long diagnostics instead of requiring horizontal scrolling");
                form.SetPreviewState("running");
                check(!((ToolStripMenuItem)typeof(HellForgeForm).GetField("accountSync", fields)!.GetValue(form)!).Enabled,
                    "running preview matches the real account-sync lock during a session");
                form.ClientSize = defaultClientSize; Application.DoEvents();
                foreach (var preview in HellForgeForm.PreviewStates)
                {
                    form.SetPreviewState(preview); Application.DoEvents();
                    var primary = (Button)typeof(HellForgeForm).GetField("launch", fields)!.GetValue(form)!;
                    var bar = (ProgressBar)typeof(HellForgeForm).GetField("progress", fields)!.GetValue(form)!;
                    check(primary.Visible && form.PointToClient(primary.PointToScreen(new Point(0, primary.Height))).Y < form.ClientSize.Height &&
                        !form.Controls.Cast<Control>().SelectMany(Children).OfType<Button>().Any(b => b.Text == "SET UP SELECTED MODE"),
                        preview + " keeps a single visible primary path and setup in More");
                    check(bar.Visible == (preview is "installing" or "update-downloading"), preview + " exposes progress only while working");
                    check(!((ScrollableControl)form.Controls[0]).VerticalScroll.Visible, preview + " fits the tightened default window without scrolling");
                }
                form.ClientSize = new Size(920, 690); Application.DoEvents();
                foreach (var preview in HellForgeForm.PreviewStates)
                {
                    form.SetPreviewState(preview); Application.DoEvents();
                    check(!((ScrollableControl)form.Controls[0]).VerticalScroll.Visible, preview + " fits the 690px compact floor without scrolling");
                }
                form.ClientSize = defaultClientSize; Application.DoEvents();
                form.SetPreviewState("update-failed");
                check(policyDetail.Text.Contains("Nothing was changed") && !policyDetail.Text.Contains("504"), "failed updates explain recovery without exposing the raw gateway exception");
                var menu = (ContextMenuStrip)typeof(HellForgeForm).GetField("moreMenu", fields)!.GetValue(form)!;
                check(menu.Items.OfType<ToolStripMenuItem>().Any(i => i.AccessibleName == "Sync HD2 account") &&
                    menu.Items.OfType<ToolStripMenuItem>().Any(i => i.Text == "Session details"), "maintenance and account sync retain keyboard/screen-reader menu entries");
                form.Close(); form.Dispose();
                check(form.IsDisposed, "closing and repeated disposal release launcher resources without a disposed-token exception");
                using var setup = new HellForgeSetupForm(preview: true);
                setup.ClientSize = new Size(620, 480); setup.Show(); Application.DoEvents();
                var setupNext = setup.Controls.Cast<Control>().SelectMany(Children).OfType<Button>().Single(b => b.Text == "INSTALL FORGE");
                check(setupNext.Text == "INSTALL FORGE" && setup.PointToClient(setupNext.PointToScreen(new Point(0, setupNext.Height))).Y <= setup.ClientSize.Height,
                    "small first-run windows keep the install action visible outside the scrolling instructions");
                setup.ClientSize = new Size(700, 830);
                var qrRows = Enumerable.Repeat(new string('\u2588', 29), 15).ToArray();
                typeof(HellForgeSetupForm).GetMethod("SetApproval", fields)!.Invoke(setup, [SteamSetupOutput.RenderQr(qrRows)]); Application.DoEvents();
                var qrControl = (PictureBox)typeof(HellForgeSetupForm).GetField("approval", fields)!.GetValue(setup)!;
                var qrParent = qrControl.Parent!;
                var qrTop = qrParent.PointToClient(qrControl.PointToScreen(Point.Empty));
                check(qrControl.Visible && qrTop.Y >= 0 && qrTop.Y + qrControl.Height <= qrParent.ClientSize.Height,
                    "Steam approval scrolls the complete integer-scale QR into the setup viewport");
                setup.Close();
            }
            catch (Exception e) { failure = e; }
        });
        thread.SetApartmentState(ApartmentState.STA); thread.Start(); thread.Join();
        if (failure != null) throw new InvalidOperationException("Forge layout fixture failed.", failure);

        static IEnumerable<Control> Children(Control control) => new[] { control }.Concat(control.Controls.Cast<Control>().SelectMany(Children));
    }

    internal static ProcessStartInfo PipeFixtureStart(string mode, bool redirect = true)
    {
        var start = new ProcessStartInfo(Environment.ProcessPath!) {
            UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = redirect, RedirectStandardError = redirect
        };
        if (Path.GetFileNameWithoutExtension(start.FileName).Equals("dotnet", StringComparison.OrdinalIgnoreCase))
            start.ArgumentList.Add(Assembly.GetExecutingAssembly().Location);
        start.ArgumentList.Add(mode);
        return start;
    }

    static async Task PipeInheritanceTest(Action<bool, string> check)
    {
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(6));
        var response = await HellForgeCommands.ReadJsonProcessAsync(PipeFixtureStart("--hellforge-pipe-parent"), true, timeout.Token);
        using var child = Process.GetProcessById(response.GetProperty("pid").GetInt32());
        try
        {
            check(response.GetProperty("event").GetString() == "started" && !child.HasExited,
                "launch acknowledgement returns while the session child still holds stdout and stderr open");
        }
        finally { if (!child.HasExited) child.Kill(); }
        var status = await HellForgeCommands.ReadJsonProcessAsync(PipeFixtureStart("--hellforge-pipe-json"), false, timeout.Token);
        check(status.GetProperty("ok").GetBoolean(), "ordinary CLI commands still read multiline JSON completely");
        try
        {
            await HellForgeCommands.ReadJsonProcessAsync(PipeFixtureStart("--hellforge-pipe-error"), true, timeout.Token);
            check(false, "failed CLI launch preserves stderr diagnostics");
        }
        catch (IOException error) { check(error.Message.Contains("fixture failure"), "failed CLI launch preserves stderr diagnostics"); }
        static async Task<JsonElement> Hang(CancellationToken ct) { await Task.Delay(Timeout.Infinite, ct); return default; }
        Exception? deadline = null, cancel = null;
        try { await HellForgeCommands.TimedAsync("mods", TimeSpan.FromMilliseconds(50), Hang, CancellationToken.None); } catch (Exception e) { deadline = e; }
        check(deadline is TimeoutException && deadline.Message.Contains("'mods'"), "a CLI deadline is a named timeout, never swallowed or shown as a player cancel");
        using (var player = new CancellationTokenSource(50))
            try { await HellForgeCommands.TimedAsync("mods", TimeSpan.FromMinutes(2), Hang, player.Token); } catch (Exception e) { cancel = e; }
        check(cancel is OperationCanceledException, "a real cancellation still arrives as a cancellation");
    }
    public static async Task Run(string root, Action<bool, string> check)
    {
        Console.WriteLine("HellForge pack isolation, import and session boundaries");
        await PipeInheritanceTest(check);
        await AccountProcessLifetimeTests(root, check);
        var area = Path.Combine(root, "hellforge-tests"); Directory.CreateDirectory(area);
        var source = Path.Combine(area, "blobs"); Directory.CreateDirectory(source);
        PackFile FileRow(string name, string text, string[]? modes = null, string? option = null)
        {
            var bytes = System.Text.Encoding.UTF8.GetBytes(text);
            var sha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
            File.WriteAllBytes(Path.Combine(source, sha), bytes);
            return new() { Name = name, Size = bytes.Length, Sha256 = sha, Modes = modes?.ToList(), Option = option,
                Url = "https://github.com/owendavidgoode/clonedivers/releases/download/test/" + sha };
        }
        var feed = new Manifest { Format = 3, Pack = new PackManifest { Version = "test", GameBuild = HellForgePack.SupportedBuild,
            Options = [new() { Id = "empire" }, new() { Id = "extra" }],
            TextureProfiles = [new() { Id = "full", Name = "Full" }], Files = [
                FileRow("9ba626afa44a3aa3.patch_0", "clone", ["clonedivers"]),
                FileRow("9ba626afa44a3aa3.patch_0", "empire", ["empire"]),
                FileRow("9ba626afa44a3aa3.patch_1", "extra", ["clonedivers"], "extra"),
                FileRow("9ba626afa44a3aa3.patch_2", "last-layer", ["clonedivers"]),
                FileRow("9ba626afa44a3aa3.patch_2.gpu_resources", "", ["clonedivers"])
            ] } };
        var manifestJson = JsonSerializer.Serialize(feed);
        var parsed = Manifest.Parse(manifestJson);
        var sha = Convert.ToHexString(SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(manifestJson))).ToLowerInvariant();
        var selection = HellForgePack.Select(parsed, sha, "clonedivers", "full", new Dictionary<string, bool> { ["extra"] = false });
        check(selection.Files.Count == 3 && selection.Files[1].Name.EndsWith("patch_1") && selection.Files[2].Name.EndsWith("patch_1.gpu_resources"),
            "HellForge export preserves selected mode, layer order and empty companions when options remove a layer");
        var bundle = Path.Combine(area, "local-candidate");
        var assetFolder = Directory.CreateDirectory(Path.Combine(bundle, "appearance-assets")).FullName;
        var blob = selection.Files.First(f => f.Size > 0);
        var assetPath = Path.Combine(assetFolder, blob.Sha256);
        File.Copy(Path.Combine(source, blob.Sha256), assetPath);
        var localSources = HellForgePack.WithLocalAppearanceAssets([], bundle);
        var localOutput = Path.Combine(area, "local-preview");
        var validLocal = await HellForgePack.PlanAsync(selection, localOutput, localSources);
        check(validLocal.Local.ContainsKey(blob.Sha256) && validLocal.Missing.Count == 1,
            "candidate setup reuses adjacent verified audio while retaining missing public downloads");
        File.WriteAllBytes(assetPath, new byte[blob.Size]);
        var corruptLocal = await HellForgePack.PlanAsync(selection, localOutput, localSources);
        check(!corruptLocal.Local.ContainsKey(blob.Sha256) && corruptLocal.Missing.Count == 2,
            "candidate setup rejects same-size corrupt audio despite a matching hash filename");

        var output = Path.Combine(area, "export");
        var plan = await HellForgePack.PlanAsync(selection, output, [source]);
        await HellForgePack.ExportAsync(plan, false);
        await HellForgePack.VerifyAsync(output, selection);
        check(File.ReadAllText(Path.Combine(output, "9ba626afa44a3aa3.patch_0")) == "clone" && plan.Missing.Count == 0,
            "shared exporter reuses hash-verified local bytes and verifies the complete output");

        var checks = new List<OperationProgress>();
        var finder = new HellForgeClient(area, null!);
        var found = await finder.FindPreparedAsync(output, selection, new SyncProgress<OperationProgress>(checks.Add), default);
        check(found == output && checks.First().Stage.StartsWith("Checking cached pack 1 of ") &&
            checks.Last().BytesTotal > 0 && checks.Last().Percent == 100 && checks.All(p => !p.FormatSummary().Contains(output)),
            "cached export verification shows the candidate and verified bytes without exposing the folder");

        var cacheReuseRoot = Path.Combine(area, "cache-reuse");
        var downloadCache = Path.Combine(cacheReuseRoot, "appearance-downloads");
        Directory.CreateDirectory(downloadCache);
        foreach (var file in selection.Files.Where(f => f.Size > 0))
            File.Copy(Path.Combine(source, file.Sha256), Path.Combine(downloadCache, file.Sha256 + ".partial"));
        // Local reuse is established by content, even if a cache filename is stale.
        var renamedSource = Path.Combine(downloadCache, new string('a', 64) + ".partial");
        File.Move(Path.Combine(downloadCache, selection.Files[0].Sha256 + ".partial"), renamedSource);
        var staleDownload = Path.Combine(downloadCache, new string('b', 64) + ".partial");
        File.WriteAllText(staleDownload, "unused incomplete download");
        var cacheReuseOutput = Path.Combine(cacheReuseRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var cacheReusePlan = await HellForgePack.PlanAsync(selection, cacheReuseOutput, [downloadCache]);
        check(cacheReusePlan.Missing.Count == 0, "completed downloads can be the only verified offline export sources");
        await HellForgePack.ExportAsync(cacheReusePlan, false);
        await HellForgePack.VerifyAsync(cacheReuseOutput, selection);
        check(File.Exists(renamedSource) && File.Exists(staleDownload) && File.ReadAllText(staleDownload) == "unused incomplete download",
            "offline export preserves planned local sources and unrelated incomplete downloads");

        async Task<bool> Reject(Func<Task> action)
        {
            try { await action(); return false; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or InvalidOperationException or ArgumentException or KeyNotFoundException or JsonException) { return true; }
        }
        File.WriteAllText(Path.Combine(output, "hellforge-mod.json"), "{}");
        check(await Reject(() => HellForgePack.VerifyAsync(output, selection)), "an added native mod manifest cannot masquerade as the verified cosmetic pack");
        File.Delete(Path.Combine(output, "hellforge-mod.json"));
        var firstFile = Path.Combine(output, "9ba626afa44a3aa3.patch_0");
        PackArtifactEngine.ClearReadOnlyIfPresent(firstFile);
        File.WriteAllText(firstFile, "cl0ne");
        check(await Reject(() => HellForgePack.VerifyAsync(output, selection)), "equal-length tampering is checked against trusted catalog hashes");
        PackArtifactEngine.ClearReadOnlyIfPresent(firstFile);
        File.Copy(Path.Combine(source, selection.Files[0].Sha256), firstFile, true);
        var empire = HellForgePack.Select(parsed, sha, "empire", "full");
        check(await Reject(() => HellForgePack.VerifyAsync(output, empire)), "a Clone export cannot satisfy an Empire selection");
        var empireVariants = new Manifest { Format = 3, Pack = new PackManifest { Version = "fixture-r45", GameBuild = HellForgePack.SupportedBuild,
            Options = [new() { Id = "empire" }], TextureProfiles = [new() { Id = "full", Name = "Full" }, new() { Id = "lighter", Name = "Lighter" }],
            Files = [FileRow("9ba626afa44a3aa3.patch_1000", "shared", ["empire"]),
                FileRow("9ba626afa44a3aa3.patch_1000.gpu_resources", "full-gpu", ["empire"]),
                FileRow("9ba626afa44a3aa3.patch_1000.gpu_resources", "tail-gpu", ["empire"])] } };
        empireVariants.Pack.Files[1].TextureProfiles = ["full"]; empireVariants.Pack.Files[2].TextureProfiles = ["lighter"];
        var fullVariant = HellForgePack.Select(empireVariants, sha, "empire", "full");
        var lightVariant = HellForgePack.Select(empireVariants, sha, "empire", "lighter");
        var exports = Path.Combine(area, "exports"); Directory.CreateDirectory(exports);
        var interrupted = Path.Combine(exports, "empire-" + Guid.NewGuid().ToString("N"));
        var wrong = Path.Combine(area, "wrong-gpu"); File.WriteAllText(wrong, "bad-data");
        var failedPlan = new HellForgePack.Plan(fullVariant, interrupted, new() {
            [fullVariant.Files[0].Sha256] = Path.Combine(source, fullVariant.Files[0].Sha256), [fullVariant.Files[1].Sha256] = wrong });
        check(await Reject(() => HellForgePack.ExportAsync(failedPlan, false)) &&
            File.Exists(Path.Combine(interrupted, fullVariant.Files[0].Name)) && !File.Exists(Path.Combine(interrupted, HellForgePack.ReceiptName)),
            "an interrupted Empire Full export retains only verified bytes without a ready receipt");
        var tails = Path.Combine(area, "tails"); Directory.CreateDirectory(tails);
        File.Copy(Path.Combine(source, lightVariant.Files[1].Sha256), Path.Combine(tails, "tail"));
        var resumed = Path.Combine(exports, "empire-" + Guid.NewGuid().ToString("N"));
        var resumedPlan = await HellForgePack.PlanAsync(lightVariant, resumed, [tails]);
        check(resumedPlan.Missing.Count == 0 && resumedPlan.Local[lightVariant.Files[0].Sha256].StartsWith(interrupted) &&
            !resumedPlan.Local.ContainsKey(fullVariant.Files[1].Sha256),
            "Empire Lighter recovery reuses shared verified bytes while excluding Full GPU content");
        await HellForgePack.ExportAsync(resumedPlan, false);
        await HellForgePack.VerifyAsync(resumed, lightVariant);
        check(await Reject(() => HellForgePack.VerifyMetadataAsync(resumed, fullVariant)),
            "an Empire Lighter receipt cannot satisfy the Full selection");
        check(!Directory.Exists(interrupted), "a complete Empire Lighter export prunes the reused interrupted Full export");
        check(await Reject(async () => { await HellForgePack.PlanAsync(selection, output, [source]); }), "existing pack outputs are never overwritten");
        parsed.Pack!.GameBuild = "26251122";
        check(await Reject(() => { HellForgePack.Select(parsed, sha, "empire", "full"); return Task.CompletedTask; }), "current Steam-build assets are refused for the older HellForge build");

        var install = Path.Combine(area, "installation"); Directory.CreateDirectory(install);
        File.WriteAllText(Path.Combine(install, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
        Directory.CreateDirectory(Path.Combine(install, "app", "cli")); Directory.CreateDirectory(Path.Combine(install, "mods"));
        File.WriteAllText(Path.Combine(install, "app", "cli", "HellForge.Cli.exe"), "fixture, never executed");
        File.WriteAllText(Path.Combine(install, "HellForge.exe"), "fixture, never executed");
        check(HellForgeCommands.ValidateRoot(install) == install, "a separate installation is identified by marker and official entry points");
        check(await Reject(async () => { await HellForgePack.PlanAsync(selection, Path.Combine(install, "game", "data", "bad"), [source]); }),
            "exports cannot write inside HellForge, including its game copy");
        var steamRoot = Path.Combine(area, "steamapps", "common", "HellForge");
        check(await Reject(() => { HellForgeCommands.ValidateRoot(steamRoot); return Task.CompletedTask; }), "HellForge cannot target a Steam installation");

        var commands = new FakeCommands(install);
        commands.Mods.Add(new(HellForgePack.PackId("empire"), "Prior Empire", true, Path.Combine(install, "mods", "empire"), ["pack"]));
        // This fake owns no operating-system CLI; real manager polling must not
        // interfere with an isolated transaction fixture.
        var client = new HellForgeClient(install, commands) { RequireCliQuiescent = () => { } };
        var unpacked = Path.Combine(install, "mods", ".unpacked"); Directory.CreateDirectory(unpacked);
        var fingerprint = client.ModsFingerprint();
        var oldPartial = Path.Combine(unpacked, ".zip-hashes.json.0a1b2c3d.partial"); File.WriteAllText(oldPartial, "{}");
        File.SetLastWriteTimeUtc(oldPartial, DateTime.UtcNow.AddHours(-2));
        var freshPartial = Path.Combine(unpacked, ".zip-hashes.json.4e5f6a7b.partial"); File.WriteAllText(freshPartial, "{}");
        var decoy = Path.Combine(unpacked, ".zip-hashes.json.notours.partial"); File.WriteAllText(decoy, "{}");
        File.SetLastWriteTimeUtc(decoy, DateTime.UtcNow.AddHours(-2));
        var hashes = Path.Combine(unpacked, ".zip-hashes.json"); File.WriteAllText(hashes, "{}");
        File.SetLastWriteTimeUtc(hashes, DateTime.UtcNow.AddHours(-2));
        check(client.ModsFingerprint() == fingerprint, "HellForge's own .unpacked cache writes do not trigger another mod scan");
        check(client.SweepHashPartials(DateTime.UtcNow.AddMinutes(-10)) == 1 && !File.Exists(oldPartial) && File.Exists(freshPartial) && File.Exists(decoy) && File.Exists(hashes),
            "idle cleanup removes only old leaked .zip-hashes.json partials, never the live cache or other names");
        File.WriteAllText(Path.Combine(install, "mods", "hellforge-mods.json"), "{}");
        check(client.ModsFingerprint() != fingerprint, "a mod settings change triggers a fresh mod scan");
        File.Delete(Path.Combine(install, "mods", "hellforge-mods.json")); Directory.Delete(unpacked, true);
        var diagnosticRun =Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(diagnosticRun);
        commands.LastRun = diagnosticRun;
        var resultPath = Path.Combine(diagnosticRun, "result.json");
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":1}""");
        check((await client.StatusAsync()).LastFailure?.Contains("code 1") == true,
            "observed runner completion still reports a nonzero game exit");
        // A later folder can be created between the verified stop and triage.
        // Diagnose the session returned by status, even if its sibling is newer.
        var stoppedStatus = await client.StatusAsync();
        var laterRun = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(laterRun);
        File.WriteAllText(Path.Combine(laterRun, "result.json"),
            """{"status":"observed","completedUtc":"2099-01-01T00:00:00Z","exitCode":0}""");
        var firstTriage = CrashTriage.AnalyzeLastSession(install, stoppedStatus);
        check(firstTriage.SessionId == Path.GetFileName(diagnosticRun) && firstTriage.ExitCode == 1,
            "a newer completed session cannot replace the observed failure during triage");
        foreach (var missingRun in new[] {
            Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N")),
            Path.Combine(area, Guid.NewGuid().ToString("N")) })
        {
            commands.LastRun = missingRun;
            var noRecord = CrashTriage.AnalyzeLastSession(install, await client.StatusAsync());
            check(noRecord.Kind == CrashKind.NoSession && noRecord.SessionId == null,
                "unavailable or unrelated session evidence must not fall back to a sibling result");
        }
        commands.LastRun = diagnosticRun;
        File.Delete(Path.Combine(laterRun, "result.json"));
        Directory.Delete(laterRun);
        var gameLogFolder = Path.Combine(diagnosticRun, "game");
        Directory.CreateDirectory(gameLogFolder);
        var gameLog = Path.Combine(gameLogFolder, "modloader.log");
        const string quitCrash = "17:58:40.437 crash: c0000005 on thread 33084 at helldivers2.exe+0x626296 (0x7ff628df6296), reading 0x2e06ba97820\n" +
            "17:58:40.437 crash: by module: at helldivers2.exe+0x626296; stack outside the game: none\n" +
            "17:58:40.658 crash: fail-fast about to end the game (thread 33084, asked from dbgcore.DLL+0x129d2)\n";
        File.WriteAllText(gameLog, quitCrash);
        var quitStatus = await client.StatusAsync();
        check(quitStatus.LastFailure == null && quitStatus.LastNotice?.Contains("documented quit-time") == true,
            "the pinned game's documented quit fault remains visible as a notice rather than a mission failure");
        commands.Build = "26251122";
        check((await client.StatusAsync()).LastFailure != null, "known quit exception never exempts another game build");
        commands.Build = HellForgePack.SupportedBuild;
        File.WriteAllText(gameLog, quitCrash.Replace("0x626296", "0x626297"));
        check((await client.StatusAsync()).LastFailure != null, "another native crash address still warns");
        File.WriteAllText(gameLog, "17:58:39.000 crash: c0000005 on thread 1 at game.dll+0x1234 (0x0)\n" + quitCrash);
        check((await client.StatusAsync()).LastFailure != null, "a second native fault is not hidden by a known quit signature");
        File.WriteAllText(gameLog, new string('x', 70 * 1024) + "\n" + quitCrash);
        check((await client.StatusAsync()).LastNotice != null, "bounded log tail still recognizes the terminal quit fault");
        File.WriteAllText(resultPath, """{"completedUtc":"2026-11-03T17:58:43Z","exitCode":2}""");
        check((await client.StatusAsync()).LastFailure?.Contains("code 2") == true, "a different exit code remains abnormal despite a known signature");
        File.WriteAllText(resultPath, """{"completedUtc":"2026-11-03T17:58:43Z","exitCode":1}""");
        commands.Running = true;
        var activeStatus = await client.StatusAsync();
        check(activeStatus.LastFailure == null && activeStatus.LastNotice == null, "running sessions do not inherit completed-game warnings or notices");
        commands.Running = false;
        File.Delete(gameLog);
        File.WriteAllText(resultPath, """{"completedUtc":"2026-11-03T17:58:43Z","exitCode":0}""");
        check((await client.StatusAsync()).LastFailure == null, "successful game exit clears the prior warning");
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-25T16:29:36Z","exitCode":-1219362813,"gameExitCode":"0xB7520003","stuckQuitting":{"pid":18184}}""");
        var stuckStatus = await client.StatusAsync();
        check(stuckStatus.LastFailure == null && stuckStatus.LastNotice == ForgeExitEvidence.AssistedMessage,
            "HellForge job cleanup is an assisted exit, separate from a crash or unassisted quit");
        File.WriteAllText(gameLog, "16:29:00.000 crash: c0000005 on thread 1 at game.dll+0x9999 (0x0)\n");
        check((await client.StatusAsync()).LastFailure?.Contains("0xB7520003") == true,
            "0xB7520003 still reports a failure when modloader.log recorded a real crash before job stop");
        File.Delete(gameLog);
        var fallbackUserLogs = Path.Combine(diagnosticRun, "game", "userdata", "logs");
        Directory.CreateDirectory(fallbackUserLogs);
        var fallbackConsoleLog = Path.Combine(fallbackUserLogs, "console_20261125.txt");
        File.WriteAllText(fallbackConsoleLog, "Access violation (0xc0000005) in build 25480438\n");
        check((await client.StatusAsync()).LastFailure?.Contains("0xB7520003") == true,
            "0xB7520003 also reports a failure when only fallback game/userdata/logs/*console*.txt recorded an engine crash");
        Directory.Delete(fallbackUserLogs, recursive: true);
        File.WriteAllText(resultPath, """{"exitCode":1}""");
        check((await client.StatusAsync()).LastFailure == null, "unfinished result does not imply a game crash");
        File.WriteAllText(resultPath, "{partial");
        check((await client.StatusAsync()).LastFailure == null, "partially written diagnostic does not break readiness checks");
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"sandboxCopyBackError":"fixture userdata locked"}""");
        check((await client.StatusAsync()).LastFailure?.Contains("sandboxCopyBackError: fixture userdata locked") == true,
            "a 0.4 cleanup step failure is reported although HellForge keeps the status observed");
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"jobEmpty":false}""");
        check((await client.StatusAsync()).LastFailure?.Contains("jobEmpty") == true, "a game job left running at cleanup is unclean, as HellForge itself judges it");
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"jobEmpty":true,"sdkShimOriginalsRestored":true,"networkCensusError":"fixture"}""");
        check((await client.StatusAsync()).LastFailure == null, "a clean job and diagnostic-only step errors do not block the next launch");
        File.WriteAllText(resultPath, """{"completedUtc":"2026-11-03T17:58:43Z","exitCode":1}""");
        commands.LastRun = Path.Combine(area, "outside-sessions");
        Directory.CreateDirectory(commands.LastRun);
        File.Copy(resultPath, Path.Combine(commands.LastRun, "result.json"));
        check((await client.StatusAsync()).LastFailure == null, "diagnostics cannot escape the installation's session directory");
        commands.LastRun = null;
        var sentinel = Path.Combine(area, "steam-config.json"); File.WriteAllText(sentinel, "preserve this config");
        await client.InstallPackAsync(output, selection);
        check(commands.Mods.Single(m => m.Id == HellForgePack.PackId("clonedivers")).Enabled &&
            !commands.Mods.Single(m => m.Id == HellForgePack.PackId("empire")).Enabled &&
            commands.Mods.Single(m => m.Id == HellForgeClient.DifficultyId).Enabled,
            "official CLI import selects exactly one Star Wars mode and enables difficulty 11");
        check(commands.Calls.Any(c => c.SequenceEqual(new[] { "settings", "--multiplayer", "yes", "--local-playfab", "yes", "--steam-udp", "yes" })) &&
            !commands.Calls.Any(c => c.Any(a => a.Contains("sandbox", StringComparison.OrdinalIgnoreCase))),
            "co-op is enabled without changing HellForge sandbox preferences");
        check(File.ReadAllText(sentinel) == "preserve this config", "HellForge operations leave unrelated fallback state untouched");
        var beforePreset = commands.Calls.Count(c => c[0] == "play");
        check(new string?[] { null, "{}", "{\"share\":true}", "{\"share\":\"false\"}", "[]", "{partial" }
            .All(value => HellForgePreset.SharingProblem(value) != null), "missing/default/malformed sharing state cannot authorize redistribution of the private preset");
        check(HellForgePreset.SharingProblem("{\"share\":false,\"unrelated\":123}") == null,
            "an explicit official sharing-OFF setting permits the private cohort without rewriting other settings");
        var sharingFile = Path.Combine(install, "mods", "hellforge-mods.json");
        File.WriteAllText(sharingFile, "{\"format\":1,\"share\":false}");
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.Count(c => c[0] == "play") == beforePreset,
            "a cosmetic-only fresh installation cannot launch as the complete player preset");
        static HellForgeMod SeedModOnDisk(string installRoot, string id, string name, string folderLeaf, string[] tags, string version = "", HellForgeOption[]? options = null)
        {
            var folder = Path.Combine(installRoot, "mods", folderLeaf);
            Directory.CreateDirectory(folder);
            if (id.StartsWith("pack.", StringComparison.Ordinal))
            {
                File.WriteAllText(Path.Combine(folder, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = id["pack.".Length..], Name = name }));
                File.WriteAllBytes(Path.Combine(folder, "0000000000000001.patch_0"), [1, 2, 3, 4]);
            }
            else
            {
                File.WriteAllText(Path.Combine(folder, "hellforge-mod.json"), JsonSerializer.Serialize(new { id, name, version }));
            }
            return new HellForgeMod(id, name, true, folder, tags, version, options, Archive: null);
        }
        foreach (var item in HellForgePreset.Required)
        {
            var index = commands.Mods.FindIndex(m => m.Id == item.Id);
            var opts = item.Id == HellForgePreset.GuardDogs
                ? new HellForgeOption[] {
                    new("Smarter Guard Dogs and Sentries", true), new("Guard Dogs", true), new("Sentries", true),
                    new("Intelligence", true), new("Safety", true), new("Sentry Safety", false), new("SEAF Safety", false), new("Targeting Laser", false), new("Targeting Marker", false) }
                : null;
            var mod = SeedModOnDisk(install, item.Id, item.Name, item.Id, ["fixture"], item.Version, opts);
            if (index < 0) commands.Mods.Add(mod); else commands.Mods[index] = mod;
        }
        commands.Mods.Add(SeedModOnDisk(install, "skyeshade.vanilla-plus", "Vanilla Plus", "vanilla-plus", ["code"]));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.CleanExit, "Clonedivers Clean Exit", "clean-exit", ["code"], "0.3.9"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.LegoCompactLeafWriter, "LEGO Compact Leaf Writer", "lego-compact-leaf-writer", ["code"], "0.2.13"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.EmpireLegoYoda, "Empire LEGO Yoda Death & Stormtrooper Salute", "empire-lego-yoda", ["code"], "0.3.3"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.EmpireAtstWriter, "Empire AT-ST Film-Scale Leaf Writer", "empire-atst-writer", ["code"], "0.2.14") with { Enabled = false });
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.EmpireTieSwitch, "Star Wars Per-Attack Air Wing (TIE & Republic)", "empire-tie-switch", ["code"], "0.4.9"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.EmpireCameraPullback, "Empire & Clone Camera Pullback", "empire-camera-pullback", ["code"], "0.1.16"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.TitanfallWalkerHud, "AT-TE Titanfall Tactical Cockpit HUD", "titanfall-walker-hud", ["code"], "0.2.1"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.StarWarsLocalization, "Star Wars Localization Bridge", "starwars-localization", ["code"], "0.2.26"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.DedicatedMeleeSlot, "Dedicated Melee Slot", "dedicated-melee-slot", ["code"], "1.5.2-clonedivers.18"));
        commands.Mods.Add(SeedModOnDisk(install, HellForgePreset.ChaosInvasions, "Chaos Invasions", "chaos-invasions", ["gameplay", "code"], "0.5.107"));
        commands.Mods.Add(SeedModOnDisk(install, "pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91", "Reinforcement Beacons Fixed", "beacons", ["data"]));
        var conflictPlays = commands.Calls.Count(c => c[0] == "play");
        check(await Reject(() => client.PlayAsync(selection)) && conflictPlays == commands.Calls.Count(c => c[0] == "play"),
            "overlapping reinforcement fixes cannot reach the official Clone launch");
        commands.Mods.RemoveAll(m => m.Id == "pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91");
        foreach (var (conflictId, conflictName) in new[] { (HellForgePreset.SmarterSeaf, "Smarter SEAF 1.0.4"), ("chef.smarter-seaf", "Smarter SEAF") })
        {
            commands.Mods.Add(SeedModOnDisk(install, conflictId, conflictName, conflictId, ["gameplay", "data"]));
            check(await Reject(() => client.PlayAsync(selection)) && conflictPlays == commands.Calls.Count(c => c[0] == "play"),
                $"superseded standalone {conflictId} cannot run alongside Heavy SEAF 1.2.0-clonedivers.38");
            commands.Mods.RemoveAll(m => m.Id == conflictId);
        }
        commands.Mods.Sort((a, b) => HellForgeGameplayCatalog.Pinned.Order.IndexOf(a.Id).CompareTo(HellForgeGameplayCatalog.Pinned.Order.IndexOf(b.Id)));
        var heavyIndex = commands.Mods.FindIndex(m => m.Id == "local.heavy-seaf-presence");
        var heavy = commands.Mods[heavyIndex];
        commands.Mods[heavyIndex] = heavy with { Version = "1.2.0" };
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.All(c => c[0] != "play"),
            "the failing original Heavy build cannot replace the repaired preset silently");
        commands.Mods[heavyIndex] = heavy;
        var dogsIndex = commands.Mods.FindIndex(m => m.Id == HellForgePreset.GuardDogs);
        var dogs = commands.Mods[dogsIndex];
        commands.Mods[dogsIndex] = dogs with { Options = dogs.Options!.Select(o => o.Name == "Targeting Marker" ? o with { On = true } : o).ToArray() };
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.All(c => c[0] != "play"),
            "an accidentally reenabled target marker is caught before launch");
        commands.Mods[dogsIndex] = dogs with { Options = null };
        check(await Reject(() => client.PlayAsync(selection)), "unknown Guard Dogs options cannot certify the marker-off preset");
        commands.Mods[dogsIndex] = dogs;
        const string privateSharing = "{\"format\":1,\"share\":true,\"unrelated\":\"keep\"}";
        File.WriteAllText(sharingFile, privateSharing);
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.All(c => c[0] != "play") && File.ReadAllText(sharingFile) == privateSharing,
            "a fully installed private preset with sharing ON is blocked before play and its privacy settings are never rewritten");
        File.WriteAllText(sharingFile, "{\"format\":1,\"share\":false}");
        async Task CheckChaosLaunchGuard(Func<Task<JsonElement>> play, string mode)
        {
            int index = commands.Mods.FindIndex(m => m.Id == HellForgePreset.ChaosInvasions);
            var healthy = commands.Mods[index];
            int starts = commands.Calls.Count(c => c[0] == "play");
            commands.Mods[index] = healthy with { Version = "0.5.52" };
            check(await Reject(play) && commands.Calls.Count(c => c[0] == "play") == starts,
                $"{mode} refuses enabled r21 Chaos before sending play");
            commands.Mods[index] = healthy;
            commands.CorruptChaosHash = true;
            check(await Reject(play) && commands.Calls.Count(c => c[0] == "play") == starts,
                $"{mode} refuses a corrupt current Chaos install before sending play");
            commands.CorruptChaosHash = false;
            foreach (var id in new[] { HellForgePreset.CleanExit, HellForgePreset.StarWarsLocalization,
                         HellForgePreset.DedicatedMeleeSlot, HellForgePreset.TitanfallWalkerHud,
                         HellForgePreset.EmpireTieSwitch })
            {
                int slot = commands.Mods.FindIndex(m => m.Id == id);
                var original = commands.Mods[slot];
                var pin = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id);
                commands.Mods[slot] = original with { Enabled = true, Version = pin.Version };
                commands.CorruptMod = id;
                check(await Reject(play) && commands.Calls.Count(c => c[0] == "play") == starts,
                    $"{mode} refuses damaged enabled {id} before play");
                commands.CorruptMod = null;
                commands.Mods[slot] = original;
            }
            int clean = commands.Mods.FindIndex(m => m.Id == HellForgePreset.CleanExit);
            var kept = commands.Mods[clean];
            commands.Mods[clean] = kept with { Enabled = true, Version = "0.3.0" };
            check(await Reject(play) && commands.Calls.Count(c => c[0] == "play") == starts,
                $"{mode} refuses the enabled r22 shutdown guard before play");
            commands.Mods[clean] = kept;
        }
        await CheckChaosLaunchGuard(() => client.PlayAsync(selection), "Clones");
        var atstIdx = commands.Mods.FindIndex(m => m.Id == HellForgePreset.EmpireAtstWriter);
        commands.Mods[atstIdx] = commands.Mods[atstIdx] with { Enabled = true };
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.All(c => c[0] != "play"),
            "Clones refuses an enabled Empire-only AT-ST companion before sending play");
        commands.Mods[atstIdx] = commands.Mods[atstIdx] with { Enabled = false };
        var started = await client.PlayAsync(selection);
        check(started.GetProperty("event").GetString() == "started" && commands.Calls.Count(c => c[0] == "play") == 1,
            "only a ready, verified imported pack reaches the official play command");
        commands.Running = true;
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.Count(c => c[0] == "play") == 1,
            "an existing HellForge session prevents a second launch");
        commands.Running = false; commands.Ready = false;
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.Count(c => c[0] == "play") == 1,
            "incomplete official game setup prevents launching");
        commands.Ready = true; commands.Multiplayer = false;
        check(await Reject(() => client.PlayAsync(selection)), "missing Steam co-op is refused before play");
        commands.Multiplayer = true; commands.Build = "26251122";
        check(await Reject(() => client.PlayAsync(selection)), "a changed HellForge game build is refused before play");
        commands.Build = HellForgePack.SupportedBuild;
        var cloneMod = commands.Mods.Single(m => m.Id == HellForgePack.PackId("clonedivers"));
        var clonePatch = Path.Combine(cloneMod.Folder, "9ba626afa44a3aa3.patch_0");
        PackArtifactEngine.ClearReadOnlyIfPresent(clonePatch);
        File.WriteAllText(clonePatch, "cl0ne");
        check(await Reject(() => client.PlayAsync(selection)) && commands.Calls.Count(c => c[0] == "play") == 1,
            "tampering after import is detected before any game process starts");
        Game.IsRunningCheck = () => true;
        int calls = commands.Calls.Count;
        check(await Reject(() => client.InstallPackAsync(output, selection)) && commands.Calls.Count == calls,
            "a running normal game blocks every import/settings mutation before any CLI request");
        Game.IsRunningCheck = () => false;

        check(await Reject(() => client.PlayRegularAsync()), "Regular cannot launch with a Star Wars pack still enabled");
        await client.PrepareRegularAsync();
        check(commands.Mods.Where(m => HellForgePack.IsOurPack(m.Id)).All(m => !m.Enabled) &&
            commands.Mods.Single(m => m.Id == HellForgePreset.GuardDogs).Enabled,
            "Regular disables all Star Wars modes and preserves independently selected HellForge gameplay mods");
        int regularPlays = commands.Calls.Count(c => c[0] == "play");
        commands.Mods.Add(new("pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91", "Reinforcement Beacons Fixed", true, Path.Combine(install, "mods", "beacons"), ["data"]));
        check(await Reject(() => client.PlayRegularAsync()) && regularPlays == commands.Calls.Count(c => c[0] == "play"),
            "Regular cannot bypass the overlapping beacon-fix guard");
        commands.Mods.RemoveAll(m => m.Id == "pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91");
        foreach (var (conflictId, conflictName) in new[] { (HellForgePreset.SmarterSeaf, "Smarter SEAF 1.0.4"), ("chef.smarter-seaf", "Smarter SEAF") })
        {
            commands.Mods.Add(SeedModOnDisk(install, conflictId, conflictName, conflictId, ["gameplay", "data"]));
            check(await Reject(() => client.PlayRegularAsync()) && regularPlays == commands.Calls.Count(c => c[0] == "play"),
                $"Regular also blocks superseded standalone {conflictId} alongside Heavy SEAF 1.2.0-clonedivers.38");
            commands.Mods.RemoveAll(m => m.Id == conflictId);
        }
        await CheckChaosLaunchGuard(() => client.PlayRegularAsync(), "Regular");
        await client.PlayRegularAsync();
        check(commands.Calls.Count(c => c[0] == "play") == regularPlays + 1 && File.ReadAllText(sentinel) == "preserve this config",
            "Regular starts through the official HellForge CLI without exporting assets or changing Steam settings");
        int chaosIndex = commands.Mods.FindIndex(m => m.Id == HellForgePreset.ChaosInvasions);
        var healthyChaos = commands.Mods[chaosIndex];
        commands.Mods[chaosIndex] = healthyChaos with { Enabled = false, Version = "0.5.52" };
        check((await client.PlayRegularAsync()).GetProperty("event").GetString() == "started",
            "disabled retired Chaos remains an opt-out");
        commands.Mods[chaosIndex] = healthyChaos with { Version = "0.5.52-custom" };
        check((await client.PlayRegularAsync()).GetProperty("event").GetString() == "started",
            "enabled custom Chaos versions remain player-managed");
        commands.Mods[chaosIndex] = healthyChaos;
        commands.Running = true;
        int mutations = commands.Calls.Count(c => c[0] is "mod-switch" or "settings");
        check(await Reject(() => client.PrepareRegularAsync()) && mutations == commands.Calls.Count(c => c[0] is "mod-switch" or "settings"),
            "Regular mode changes refuse an active session before a mod/settings mutation");
        check(await Reject(() => client.PlayRegularAsync()), "Regular refuses a second game session");
        commands.Running = false; commands.Ready = false;
        check(await Reject(() => client.PlayRegularAsync()), "Regular cannot bypass incomplete official setup");
        commands.Ready = true; commands.Multiplayer = false;
        check(await Reject(() => client.PlayRegularAsync()), "Regular requires the same Steam co-op settings as the themed modes");
        commands.Multiplayer = true;

        var armory = await client.EnsureLoadoutAsync("armory");
        check(armory == HellForgeClient.ArmoryProfile && commands.Profiles[armory] == "unlock-all" && commands.Profiles["default"] == "starter",
            "Full armory creates a separate official unlock-all profile and preserves the progression profile");
        int createdProfiles = commands.Calls.Count(c => c[0] == "profiles" && c.Length > 1);
        await client.EnsureLoadoutAsync("armory");
        check(createdProfiles == commands.Calls.Count(c => c[0] == "profiles" && c.Length > 1),
            "an existing armory profile is reused without resetting earned inventory or progress");
        check(await client.EnsureLoadoutAsync("progression") == "default" && createdProfiles == commands.Calls.Count(c => c[0] == "profiles" && c.Length > 1),
            "Progression keeps the original local character and never creates a replacement");
        await client.PlayRegularAsync(profile: armory);
        check(commands.Calls.Last().SequenceEqual(new[] { "play", "--profile", HellForgeClient.ArmoryProfile }),
            "the selected loadout is explicit on play instead of falling back to the launcher's starter selection");
        int playCalls = commands.Calls.Count(c => c[0] == "play");
        check(await Reject(() => client.PlayRegularAsync(profile: "--sandbox")) && commands.Calls.Count(c => c[0] == "play") == playCalls,
            "an invalid profile cannot become another play option");
        commands.Profiles[armory] = "starter";
        check(await Reject(async () => { await client.EnsureLoadoutAsync("armory"); }) && createdProfiles == commands.Calls.Count(c => c[0] == "profiles" && c.Length > 1),
            "a conflicting existing profile is refused rather than overwritten into a full armory");
        commands.Profiles[armory] = "unlock-all";
        commands.Profiles.Remove("default");
        check(await Reject(async () => { await client.EnsureLoadoutAsync("progression"); }),
            "missing progression data is reported rather than silently creating a fresh level-one character");
        commands.Profiles["default"] = "starter";
        commands.Running = true;
        int profileCalls = commands.Calls.Count(c => c[0] == "profiles");
        check(await Reject(async () => { await client.EnsureLoadoutAsync("armory"); }) && profileCalls == commands.Calls.Count(c => c[0] == "profiles"),
            "loadout preparation does not touch profiles during an active session");
        commands.Running = false;

        var stops = commands.Calls.Count(c => c[0] == "stop");
        await client.EndSessionAsync();
        check(stops == commands.Calls.Count(c => c[0] == "stop"), "End session is harmless when this HellForge installation has no active session");
        commands.Running = true;
        check(await Reject(() => client.EndSessionAsync()) && commands.Running &&
              commands.Calls.Count(c => c[0] == "stop") == stops,
              "an active session with no identity never receives an unscoped stop");
        commands.LastRun = Path.Combine(area, "logs", "sessions", Guid.NewGuid().ToString("N"));
        check(await Reject(() => client.EndSessionAsync()) && commands.Running &&
              commands.Calls.Count(c => c[0] == "stop") == stops,
              "an active run outside this installation cannot be stopped");
        var originalRun = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
        var replacementRun = Path.Combine(install, "logs", "sessions", Guid.NewGuid().ToString("N"));
        foreach (var replacement in new[] { replacementRun, null })
        foreach (var failedRequest in new[] { false, true })
        {
            commands.Running = true;
            commands.LastRun = originalRun;
            commands.StopThrows = failedRequest;
            commands.AfterStop = () => commands.LastRun = replacement;
            var priorStops = commands.Calls.Count(c => c[0] == "stop");
            check(await Reject(() => client.EndSessionAsync()) &&
                  commands.Calls.Count(c => c[0] == "stop") == priorStops + 1 &&
                  commands.Calls.Last(c => c[0] == "stop").SequenceEqual(new[] { "stop", "--run", originalRun }),
                $"a different or missing completed run cannot verify the original cleanup (failed stop={failedRequest}, missing={replacement == null})");
        }
        commands.AfterStop = null;
        commands.StopThrows = false;
        commands.LastRun = originalRun;
        var beforeReplacement = commands.Calls.Count(c => c[0] == "stop");
        foreach (var active in new[] { false, true })
        {
            commands.Running = active;
            commands.LastRun = replacementRun;
            check(await Reject(() => client.EndSessionAndReadAsync(originalRun)) &&
                  commands.Calls.Count(c => c[0] == "stop") == beforeReplacement,
                $"a stale session button cannot stop or certify a replacement run (running={active})");
        }
        check(await Reject(() => client.EndSessionAndReadAsync(null)) && commands.Running &&
              commands.Calls.Count(c => c[0] == "stop") == beforeReplacement,
            "a button displayed without a session identity cannot stop a new session");
        commands.LastRun = null;
        check(await Reject(() => client.EndSessionAndReadAsync(originalRun)) && commands.Running &&
              commands.Calls.Count(c => c[0] == "stop") == beforeReplacement,
            "an active session with missing identity must be resolved before requesting a stop");
        commands.LastRun = originalRun;
        commands.Running = true; commands.Ready = false; commands.Build = "different-build";
        await client.EndSessionAsync();
        check(!commands.Running && commands.Calls.Last(c => c[0] == "stop").SequenceEqual(new[] { "stop", "--run", originalRun }),
            "End session uses official stop and works during staged-copy readiness or build mismatch");
        commands.Ready = true; commands.Build = HellForgePack.SupportedBuild;
        commands.Running = true; commands.StopCompletes = false;
        bool stopTimedOut = false;
        try { await client.EndSessionAsync(wait: TimeSpan.Zero); } catch (TimeoutException) { stopTimedOut = true; }
        check(stopTimedOut && commands.Running, "a stop acknowledgement is not reported as completed cleanup while the runner remains active");
        commands.StopCompletes = true; commands.StopRestoresCopy = false;
        check(await Reject(() => client.EndSessionAsync()), "failed copy restoration after stop remains an actionable cleanup error");
        commands.StopRestoresCopy = true; commands.Ready = true; commands.Running = false;
        commands.Running = true; commands.StopThrows = true;
        await client.EndSessionAsync();
        check(!commands.Running, "a session ending between status and stop is accepted only after cleanup is checked");
        commands.Running = true; commands.StopCompletes = false;
        check(await Reject(() => client.EndSessionAsync()) && commands.Running,
            "a failed stop with a still-active runner remains an error without a repair or forced kill");
        commands.StopThrows = false; commands.StopAcknowledgement = "unexpected";
        check(await Reject(() => client.EndSessionAsync()) && commands.Running,
            "an unexpected stop response is not mistaken for completed cleanup");
        commands.StopAcknowledgement = "stopping"; commands.StopCompletes = true; commands.LastStatus = "cleanup_failed";
        check(await Reject(() => client.EndSessionAsync()), "an explicit cleanup failure is reported even when copy readiness is true");
        commands.LastStatus = "observed"; commands.LastRun = diagnosticRun; commands.Running = true;
        File.WriteAllText(resultPath, """{"status":"observed","completedUtc":"2026-11-03T17:58:43Z","exitCode":0,"jobStopTimeout":true}""");
        check(await Reject(() => client.EndSessionAsync()), "End session is not reported complete when HellForge 0.4 recorded a failed cleanup step");
        check(await Reject(() => client.EndSessionAsync()) && !commands.Running, "a session that ended before End session still has its cleanup checked");
        commands.LastRun = null;
        commands.LastStatus = null; commands.Running = true;
        stops = commands.Calls.Count(c => c[0] == "stop");
        using (var cancelled = new CancellationTokenSource())
        {
            cancelled.Cancel(); bool wasCancelled = false;
            try { await client.EndSessionAsync(cancelled.Token); } catch (OperationCanceledException) { wasCancelled = true; }
            check(wasCancelled && commands.Running && stops == commands.Calls.Count(c => c[0] == "stop"),
                "cancelling before End session never sends a stop or touches the active game");
        }
        commands.Running = false;

        var prefsPath = Path.Combine(area, "hellforge.json");
        new HellForgePreferences { InstallRoot = install, Texture = "lighter", DeltaSquad = false }.Save(prefsPath);
        var prefs = HellForgePreferences.Load(prefsPath);
        check(prefs.Mode == "clonedivers" && prefs.Texture == "lighter" && prefs.PackMode == "clonedivers",
            "HellForge preferences round-trip independently from the Steam settings schema");
        check(prefs.Loadout == "account", "new saved settings use the imported account exclusively");
        var olderPrefsPath = Path.Combine(area, "hellforge-before-loadouts.json");
        var olderPrefs = """{"Format":1,"Mode":"clonedivers","Texture":"full"}""";
        File.WriteAllText(olderPrefsPath, olderPrefs);
        check(HellForgePreferences.Load(olderPrefsPath).Loadout == "account" && File.ReadAllText(olderPrefsPath) == olderPrefs,
            "older settings migrate to the account flow without overwriting their saved file");
        File.WriteAllText(olderPrefsPath, """{"Format":1,"Loadout":"armory"}""");
        check(HellForgePreferences.Load(olderPrefsPath).Loadout == "account", "a saved test armory is never offered as the player account");
        var appearanceKey = prefs.SelectionKey;
        prefs.Loadout = "progression";
        check(prefs.SelectionKey == appearanceKey, "changing the loadout does not require exporting the appearance pack again");
        prefs.AppliedSelection = prefs.SelectionKey;
        prefs.Droids = !prefs.Droids;
        check(prefs.AppliedSelection != prefs.SelectionKey, "changed options require preparing again before the launcher offers play");
        prefs.Mode = "regular"; prefs.Save(prefsPath);
        var regularPrefs = HellForgePreferences.Load(prefsPath);
        check(regularPrefs.IsRegular && regularPrefs.DeltaSquad == prefs.DeltaSquad && regularPrefs.Droids == prefs.Droids,
            "Regular preferences retain the user's themed-mode options for switching back");
        check(regularPrefs.Loadout == "account", "legacy progression settings migrate to the same account flow");
        check(await Reject(() => { regularPrefs.Selection(); return Task.CompletedTask; }),
            "Regular never silently resolves to a Clonedivers export");
        File.WriteAllText(prefsPath, """{"Format":99}""");
        check(await Reject(() => { HellForgePreferences.Load(prefsPath); return Task.CompletedTask; }) && File.ReadAllText(prefsPath).Contains("99"),
            "unknown preferences fail without silently overwriting recoverable state");
        var pinned = HellForgePack.PinnedSelection("commandos", "lighter");
        var pinnedClonesNoDelta = HellForgePack.PinnedSelection("clonedivers", "lighter");
        check(pinned.GameBuild == HellForgePack.SupportedBuild && pinned.Version == "2026.12.26-r55" &&
            pinned.ManifestSha256 == "6af30e225a91b7393cd966f14fa3b8085e0c6dcc8c4550d0a2a86a2f97b45fe2" && pinned.Files.Count == 180 &&
            pinned.Options["mixed-droids"] && pinned.Options["mixed-covenant"],
            "the shipped launcher carries pinned Clones r55 catalog with mixed-droids + mixed-covenant defaults independent of the live Steam feed");
        check(pinned.Options["commandos"] && !pinnedClonesNoDelta.Options["commandos"] &&
            pinned.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_32").Sha256 == "fd7488932188b2db9c60e24249d6472a3518a6d4982057de46f628a3cd84288c" &&
            pinnedClonesNoDelta.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_32").Sha256 == "c682704d250847586c1ada798010afbba208274da421b27e096d6f75ef00bb4a" &&
            new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" }.All(t =>
                HellForgePack.PinnedSelection("clonedivers", t).Files.Sum(f => f.Size) - HellForgePack.PinnedSelection("commandos", t).Files.Sum(f => f.Size) == 109204616L),
            "both Delta Squad choices retain the recovered Venator intro and their distinct voice bundles across all five texture tiers");
        var oldEmpire = new HellForgePreferences { Mode = "empire", Texture = "lighter", Droids = false, Covenant = true,
            AppliedSelection = $"r48/{HellForgePack.SupportedBuild}/empire/lighter/False/False" };
        var savedEmpire = Path.Combine(area, "empire-options.json"); oldEmpire.Save(savedEmpire);
        oldEmpire = HellForgePreferences.Load(savedEmpire);
        var newEmpire = oldEmpire.Selection();
        check(oldEmpire.SelectionKey == $"r74/{HellForgePack.SupportedBuild}/empire/lighter/False/True" &&
            !new HellForgePreferences { Mode = "empire", Texture = "lighter" }.SelectionKey.Contains("deathtrooper", StringComparison.OrdinalIgnoreCase) &&
            oldEmpire.AppliedSelection != oldEmpire.SelectionKey && newEmpire.Version == "2026.12.26-r74" &&
            newEmpire.ManifestSha256 == "45e96737b27284f7d7bcd18f3eed344fa65abbe0a0b9f19ec15b0e5ca5a7a7ce" &&
            newEmpire.Texture == "lighter" && !newEmpire.Options["droids"] && newEmpire.Options["covenant"] && !newEmpire.Options.GetValueOrDefault("deathtrooper") && newEmpire.Files.Count == 234 &&
            newEmpire.Files.Sum(f => f.Size) == 20354964259L,
            "Empire honors saved texture, droid, and Covenant choices with DeathTrooperVoice removed while requiring preparation of the r74 catalog");
        var empireFull = HellForgePack.PinnedSelection("empire", "full");
        var empireLighter = HellForgePack.PinnedSelection("empire", "lighter");
        var empireReduced1024 = HellForgePack.PinnedSelection("empire", "reduced1024");
        var empirePotato = HellForgePack.PinnedSelection("empire", "reduced512");
        var empirePotato256 = HellForgePack.PinnedSelection("empire", "potato256");
        check(empireFull.Version == "2026.12.26-r74" && empireFull.Options["droids"] && empireFull.Options["mixed-droids"] && empireFull.Options["covenant"] && empireFull.Options["mixed-covenant"] &&
            !empireFull.Options.ContainsKey("deathtrooper") &&
            empireFull.Files[0].Name == "9ba626afa44a3aa3.patch_1000" && newEmpire.Files[0].Name == empireFull.Files[0].Name,
            "Empire Full selects r72 with mixed-droids + mixed-covenant defaults, DeathTrooperVoice removed, and fixed 1000+ layer numbers");
        var r72Variants = (from texture in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" }
            from enemy in new[] { "all", "mixed", "native" }
            from covenant in new[] { false, true }
            let droids = enemy != "native"
            let mixed = enemy == "mixed"
            select (texture, enemy, covenant, selection: HellForgePack.PinnedSelection("empire", texture,
                new Dictionary<string, bool> { ["droids"] = droids, ["mixed-droids"] = mixed, ["covenant"] = covenant }))).ToList();
        check(r72Variants.Count == 30 && r72Variants.All(v => v.selection.Files.Count == (v.texture is "full" or "lighter"
            ? (v.enemy == "native" ? 228 : 249) : (v.enemy == "native" ? 231 : 255)) + (v.covenant ? 3 : 0)),
            "Empire r72 resolves all 30 5-tier x enemy-skin x Covenant combinations with exact tier-dependent file counts");
        foreach (var variant in r72Variants)
        {
            var variantFolder = Path.Combine(area, $"r72-receipt-{variant.texture}-{variant.enemy}-{variant.covenant}"); Directory.CreateDirectory(variantFolder);
            File.WriteAllText(Path.Combine(variantFolder, HellForgePack.ReceiptName),
                JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = variant.selection }, HellForgePack.Json));
            await HellForgePack.VerifyMetadataAsync(variantFolder, variant.selection);
            foreach (var other in r72Variants.Where(o => o.texture != variant.texture || o.enemy != variant.enemy || o.covenant != variant.covenant))
                check(await Reject(() => HellForgePack.VerifyMetadataAsync(variantFolder, other.selection)) &&
                    (!variant.selection.Files.Select(f => f.Name).SequenceEqual(other.selection.Files.Select(f => f.Name)) ||
                     !variant.selection.Files.Select(f => f.Sha256).SequenceEqual(other.selection.Files.Select(f => f.Sha256))),
                    $"r72 {variant.texture}/{variant.enemy}/cov={variant.covenant} receipt and file hashes reject {other.texture}/{other.enemy}/cov={other.covenant}");
        }
        static byte[] ReadTestManifest(string name)
        {
            using var stream = typeof(HellForgeTests).Assembly.GetManifestResourceStream(name)!;
            using var mem = new MemoryStream(); stream.CopyTo(mem); return mem.ToArray();
        }
        var r48Bytes = ReadTestManifest("Clonedivers.Tests.Empire.R48.Manifest.json");
        var r47FullBytes = ReadTestManifest("Clonedivers.Tests.Empire.R47.Manifest.json");
        var r47LighterBytes = ReadTestManifest("Clonedivers.Tests.Empire.R47.Lighter.Manifest.json");
        var r19Bytes = ReadTestManifest("Clonedivers.Tests.Clones.R19.Manifest.json");
        foreach (var texture in new[] { "full", "lighter" })
        {
            var resource = texture == "full" ? "Clonedivers.Tests.Empire.R45.Manifest.json" : "Clonedivers.Tests.Empire.R45.Lighter.Manifest.json";
            var bytes = ReadTestManifest(resource);
            var legacy = Manifest.Parse(System.Text.Encoding.UTF8.GetString(bytes));
            legacy.Pack!.Files = legacy.Pack.Files.Where(f => PackProfiles.Includes(f, "empire", texture)).ToList();
            var previous = HellForgePack.Select(legacy, Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant(), "empire", texture);
            var receiptFolder = Path.Combine(area, "r45-receipt-" + texture); Directory.CreateDirectory(receiptFolder);
            var receiptPath = Path.Combine(receiptFolder, HellForgePack.ReceiptName);
            var receipt = JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = previous }, HellForgePack.Json);
            File.WriteAllText(receiptPath, receipt);
            await HellForgePack.VerifyMetadataAsync(receiptFolder, previous);
            var on = HellForgePack.PinnedSelection("empire", texture, new Dictionary<string, bool> { ["droids"] = true, ["mixed-droids"] = false });
            var mixedOn = HellForgePack.PinnedSelection("empire", texture, new Dictionary<string, bool> { ["droids"] = true, ["mixed-droids"] = true });
            var off = HellForgePack.PinnedSelection("empire", texture, new Dictionary<string, bool> { ["droids"] = false });
            check(on.Files.Count == 252 && mixedOn.Files.Count == 252 && off.Files.Count == 231 &&
                on.Files.Select(f => f.Name).SequenceEqual(mixedOn.Files.Select(f => f.Name)) &&
                on.Files.Any(f => f.Sha256 != mixedOn.Files.Single(g => g.Name == f.Name).Sha256),
                $"Empire r72 {texture} enemy-skin settings select distinct complete 252/231-file compositions");
            var appliedR46 = new HellForgePreferences { Mode = "empire", Texture = texture,
                AppliedSelection = $"r46/{HellForgePack.SupportedBuild}/empire/{texture}/True/False" };
            check(appliedR46.SelectionKey != appliedR46.AppliedSelection, "the old fixed r46 receipt requires preparing the selectable catalog");
            var migrated = new HellForgePreferences { Mode = "empire", Texture = texture,
                AppliedSelection = $"r45-v4/{HellForgePack.SupportedBuild}/empire/{texture}/True/False" };
            check(previous.Version == "2026.11.08-r45-v4" && previous.Files.Count == 96 &&
                HellForgePack.IsOurPack(HellForgePack.PackId(previous.Mode)) && migrated.AppliedSelection != migrated.SelectionKey &&
                await Reject(() => HellForgePack.VerifyMetadataAsync(receiptFolder, migrated.Selection())) && File.ReadAllText(receiptPath) == receipt,
                $"r45-v4 {texture} receipts stay recognised and require r70 preparation without rewriting the old receipt");
            foreach (var droids in new[] { true, false })
            {
                var oldResource = texture == "full" ? "Clonedivers.Tests.Empire.R46.Manifest.json" : "Clonedivers.Tests.Empire.R46.Lighter.Manifest.json";
                var oldBytes = ReadTestManifest(oldResource);
                var r46 = Manifest.Parse(System.Text.Encoding.UTF8.GetString(oldBytes));
                bool Enabled(string id) => id == "droids" && droids;
                r46.Pack!.Files = r46.Pack.Files.Where(f => PackProfiles.Includes(f, "empire", texture) &&
                    (f.Option == null || Enabled(f.Option)) && (f.UnlessOption == null || !Enabled(f.UnlessOption))).ToList();
                var oldSelection = HellForgePack.Select(r46, Convert.ToHexString(SHA256.HashData(oldBytes)).ToLowerInvariant(), "empire", texture,
                    new Dictionary<string, bool> { ["droids"] = droids, ["covenant"] = false });
                var oldFolder = Path.Combine(area, $"r46-receipt-{texture}-{droids}"); Directory.CreateDirectory(oldFolder);
                var oldPath = Path.Combine(oldFolder, HellForgePack.ReceiptName);
                var oldReceipt = JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = oldSelection }, HellForgePack.Json);
                File.WriteAllText(oldPath, oldReceipt);
                await HellForgePack.VerifyMetadataAsync(oldFolder, oldSelection);
                var r47Selection = HellForgePack.ResolveSelection(r47FullBytes, r47LighterBytes, "empire", texture, new Dictionary<string, bool> { ["droids"] = droids });
                var r47Folder = Path.Combine(area, $"r47-legacy-receipt-{texture}-{droids}"); Directory.CreateDirectory(r47Folder);
                var r47Path = Path.Combine(r47Folder, HellForgePack.ReceiptName);
                var r47Receipt = JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = r47Selection }, HellForgePack.Json);
                File.WriteAllText(r47Path, r47Receipt);
                await HellForgePack.VerifyMetadataAsync(r47Folder, r47Selection);
                var r48Selection = HellForgePack.ResolveSelection(r48Bytes, null, "empire", texture, new Dictionary<string, bool> { ["droids"] = droids });
                var r48Folder = Path.Combine(area, $"r48-legacy-receipt-{texture}-{droids}"); Directory.CreateDirectory(r48Folder);
                var r48Path = Path.Combine(r48Folder, HellForgePack.ReceiptName);
                var r48Receipt = JsonSerializer.Serialize(new HellForgePack.Receipt { Selection = r48Selection }, HellForgePack.Json);
                File.WriteAllText(r48Path, r48Receipt);
                await HellForgePack.VerifyMetadataAsync(r48Folder, r48Selection);
                var current = HellForgePack.PinnedSelection("empire", texture, new Dictionary<string, bool> { ["droids"] = droids });
                var preferences = new HellForgePreferences { Mode = "empire", Texture = texture, Droids = droids,
                    AppliedSelection = $"r48/{HellForgePack.SupportedBuild}/empire/{texture}/{droids}/False" };
                check(oldSelection.Version == "2026.11.09-r46-droids" && oldSelection.Files.Count == 96 &&
                    r47Selection.Version == "2026.11.09-r47" && r47Selection.Files.Count == 96 &&
                    r48Selection.Version == "2026.11.19-r48" && r48Selection.Files.Count == (droids ? 111 : 99) &&
                    HellForgePack.IsOurPack(HellForgePack.PackId(oldSelection.Mode)) && preferences.SelectionKey != preferences.AppliedSelection &&
                    current.Version == "2026.12.26-r74" && await Reject(() => HellForgePack.VerifyMetadataAsync(oldFolder, current)) &&
                    await Reject(() => HellForgePack.VerifyMetadataAsync(r47Folder, current)) &&
                    await Reject(() => HellForgePack.VerifyMetadataAsync(r48Folder, current)) &&
                    File.ReadAllText(oldPath) == oldReceipt && File.ReadAllText(r47Path) == r47Receipt && File.ReadAllText(r48Path) == r48Receipt,
                    $"r46, r47, and r48 {texture} droids={droids} receipts stay recognised and require r56 preparation without rewriting the receipt");
                if (texture == "full" && droids) check(previous.ManifestSha256 == "4a35045a9b628e0f2b476815e7a77f00ab31a6cde957abd574e8597513c7ad36" &&
                    oldSelection.Files.Count(f => f.Sha256 != previous.Files.Single(g => g.Name == f.Name).Sha256) == 6 &&
                    r47Selection.Files.Any(f => f.Sha256 != oldSelection.Files.Single(g => g.Name == f.Name).Sha256),
                    "retained r45-v4, r46, r47, and r48 catalogs stay exact alongside r56");
            }
        }
        var fullNames = empireFull.Files.Select(f => f.Name).Order(StringComparer.Ordinal);
        var reducedNames = fullNames.Concat(from slot in new[] { 1064, 1065 }
                                            from suffix in new[] { "", ".stream", ".gpu_resources" }
                                            select $"9ba626afa44a3aa3.patch_{slot}{suffix}").Order(StringComparer.Ordinal);
        check(fullNames.SequenceEqual(empireLighter.Files.Select(f => f.Name).Order(StringComparer.Ordinal)) &&
            new[] { empireReduced1024, empirePotato, empirePotato256 }.All(tier =>
                reducedNames.SequenceEqual(tier.Files.Select(f => f.Name).Order(StringComparer.Ordinal))) &&
            empireFull.Files.Sum(f => f.Size) == 21928776980L && empireLighter.Files.Sum(f => f.Size) == 22491152180L &&
            empireReduced1024.Files.Sum(f => f.Size) == 13897705308L && empirePotato.Files.Sum(f => f.Size) == 12193404316L &&
            empirePotato256.Files.Sum(f => f.Size) == 10445624880L &&
            HellForgePack.PinnedSelection("empire", "full", new Dictionary<string, bool> { ["droids"] = true, ["mixed-droids"] = false, ["covenant"] = false }).Files.Sum(f => f.Size) == 22291538819L &&
            HellForgePack.PinnedSelection("empire", "reduced512", new Dictionary<string, bool> { ["droids"] = true, ["mixed-droids"] = true, ["covenant"] = false }).Files.Sum(f => f.Size) == 12085153067L &&
            HellForgePack.PinnedSelection("empire", "full", new Dictionary<string, bool> { ["droids"] = false, ["covenant"] = false }).Files.Sum(f => f.Size) == 19374206099L &&
            HellForgePack.PinnedSelection("empire", "lighter", new Dictionary<string, bool> { ["droids"] = false, ["covenant"] = false }).Files.Sum(f => f.Size) == 19887241331L &&
            HellForgePack.PinnedSelection("empire", "reduced512", new Dictionary<string, bool> { ["droids"] = false, ["covenant"] = false }).Files.Sum(f => f.Size) == 11322269063L &&
            empireLighter.Files.Any(f => f.Sha256 != empireFull.Files.Single(g => g.Name == f.Name).Sha256) &&
            empireLighter.Files.Any(f => f.Sha256 != empireReduced1024.Files.Single(g => g.Name == f.Name).Sha256) &&
            empirePotato.Files.Any(f => f.Sha256 != empireReduced1024.Files.Single(g => g.Name == f.Name).Sha256) &&
            empirePotato256.Files.Any(f => f.Sha256 != empirePotato.Files.Single(g => g.Name == f.Name).Sha256),
            "Empire r74 catalogs pin exact archive sizes across all 5 texture tiers (Full, Lighter, 1024px, 512px, and 256px Ultra-Potato)");
        check(empireFull.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) == 13888266168L &&
            empireLighter.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) == 4091145656L &&
            empireReduced1024.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) == 3331250248L &&
            empirePotato.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) == 3331250248L &&
            empirePotato256.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) == 2170208380L &&
            empireLighter.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) <
            empireFull.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) / 2 &&
            empirePotato256.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size) <
            empirePotato.Files.Where(f => f.Name.EndsWith(".gpu_resources")).Sum(f => f.Size),
            "Empire r72 lowers resident GPU archive bytes across streamed/reduced tiers down to 2.02 GiB on Ultra-Potato (-84.4%)");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey;
        oldEmpire.Texture = "full";
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Selection().Texture == "full",
            "switching Empire textures invalidates the applied selection");
        oldEmpire.Texture = "lighter";
        oldEmpire.Mode = "clonedivers";
        check(oldEmpire.SelectionKey == $"r55/{HellForgePack.SupportedBuild}/commandos/lighter/False/True" &&
            oldEmpire.Selection().Version == pinned.Version && oldEmpire.Selection().Files.Count == 159 && oldEmpire.Selection().Files.Sum(f => f.Size) == 10255831193L,
            "switching back to Clones selects r55 with saved textures and optional skins");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r52/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Selection().Texture == "lighter",
            "Clones r52 users must verify r55 while keeping their texture selection");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r51/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Selection().Texture == "lighter",
            "Clones r51 users must verify r55 while keeping their texture selection");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r50/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Selection().Texture == "lighter",
            "Clones r50 users must verify r55 while keeping their texture selection");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r49/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "Clones r49 preparation expires on r55 while keeping the selected tier and Delta Squad");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r48/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r48 preparation is stale after the Clones r55 pack update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r47/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r47 preparation is stale after the Clones r48 2.5 pack update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r46/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r46 preparation is stale after the bridge arrival grace update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r45/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r45 preparation is stale after the fleet cleanup update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r44/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r44 preparation is stale after the fleet travel update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r42/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r42 preparation is stale after the fleet update with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r41/", StringComparison.Ordinal);
        check(oldEmpire.AppliedSelection != oldEmpire.SelectionKey && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r41 preparation is stale after destination lifetime changes with saved choices intact");
        oldEmpire.AppliedSelection = oldEmpire.SelectionKey.Replace("r55/", "r31/", StringComparison.Ordinal);
        check(oldEmpire.SelectionKey != oldEmpire.AppliedSelection && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "an r31 preparation is stale after the Clones r48 pack change");
        oldEmpire.AppliedSelection = $"r30/{HellForgePack.SupportedBuild}/commandos/lighter/False/True";
        check(oldEmpire.SelectionKey != oldEmpire.AppliedSelection && oldEmpire.Texture == "lighter" && oldEmpire.DeltaSquad,
            "r30 requires the latest radio repair and retains the player-selected appearance and tier");
        oldEmpire.AppliedSelection = $"r27/{HellForgePack.SupportedBuild}/commandos/lighter/False/True";
        check(oldEmpire.SelectionKey != oldEmpire.AppliedSelection,
            "an applied r27 Clones selection requires r47 preparation with identical saved options");
        using (var catalog = typeof(HellForgePack).Assembly.GetManifestResourceStream("Clonedivers.HellForge.Manifest.json")!)
        using (var reader = new StreamReader(catalog))
        {
            var original = Manifest.Parse(reader.ReadToEnd());
            foreach (var mode in new[] { "clonedivers", "commandos", "empire" })
            foreach (var texture in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
            for (int mask = 0; mask < 32; mask++)
            {
                var mixed = (mask & 16) != 0;
                var droids = mixed || (mask & 1) != 0;
                var changes = new Dictionary<string, bool> { ["droids"] = droids, ["mixed-droids"] = mixed, ["covenant"] = (mask & 2) != 0,
                    ["aimpoints"] = (mask & 4) != 0, ["commandos"] = (mask & 8) != 0 };
                var selected = HellForgePack.PinnedSelection(mode, texture, changes);
                var expected = mode == "empire"
                    ? HellForgePack.PinnedSelection(mode, texture, new Dictionary<string, bool> { ["droids"] = droids, ["mixed-droids"] = mixed, ["covenant"] = changes["covenant"] })
                    : HellForgePack.Select(original, pinned.ManifestSha256, mode, texture, changes);
                check(JsonSerializer.Serialize(selected, HellForgePack.Json) == JsonSerializer.Serialize(expected, HellForgePack.Json),
                    $"Forge release selection {mode}/{texture}/{mask} preserves Clones r21 or honors Empire r70 enemy-skin/Covenant independently of hidden options");
            }
        }
        using var form = new HellForgeForm(new HellForgePreferences(), preview: true);
        form.SetPreviewState("ready");
        check(form.Text.Contains("HellForge") && !form.Visible && form.Controls.Count > 0,
            "HellForge preview constructs the real launcher without a session, settings writes or live commands");
        using var regularForm = new HellForgeForm(new HellForgePreferences { Mode = "regular" }, preview: true);
        regularForm.SetPreviewState("ready");
        IEnumerable<Control> Descendants(Control c) => c.Controls.Cast<Control>().SelectMany(child => new[] { child }.Concat(Descendants(child)));
        check(Descendants(regularForm).OfType<ModeButton>().Select(b => b.Text).SequenceEqual(new[] { "Regular", "Clones", "Empire" }) &&
            Descendants(regularForm).OfType<ModeButton>().Single(b => b.Text == "Regular").Selected,
            "the HellForge surface offers Regular, Clones and Empire with Regular selected independently");
        check(!Descendants(regularForm).OfType<ComboBox>().Any(c => c.AccessibleName == "Loadout") &&
            ((ToolStripMenuItem)typeof(HellForgeForm).GetField("accountSync", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(regularForm)!).AccessibleName == "Sync HD2 account",
            "players see only account sync, with no armory or progression selector");
        regularForm.SetPreviewState("running");
        check(Descendants(regularForm).OfType<Button>().Any(c => c.Text == "END SESSION" && c.Enabled) &&
            !((ToolStripMenuItem)typeof(HellForgeForm).GetField("prepare", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(regularForm)!).Enabled,
            "an active-session preview exposes End session while blocking pack changes");

        var selectedBefore = commands.Calls.Count(c => c[0] == "settings");
        commands.Running = true;
        check(await Reject(() => client.SelectAccountAsync()) && selectedBefore == commands.Calls.Count(c => c[0] == "settings"),
            "account setup refuses an active session before changing selection");
        commands.Running = false;
        commands.Profiles["default"] = "unlock-all";
        check(await Reject(() => client.SelectAccountAsync()), "a test template cannot silently become the imported account");
        commands.Profiles["default"] = "starter";
        await client.SelectAccountAsync();
        check(commands.Calls.Last().SequenceEqual(new[] { "settings", "--profile", "default" }), "account setup explicitly selects the preserved starter profile");
        check(await Reject(async () => { await client.EnsureAccountAsync(); }), "launch cannot proceed with an uncaptured account");
        await AccountImportTests(install, check, Reject);
        await AccountLifecycleTests(Path.Combine(area, "account-lifecycle"), check, Reject).ConfigureAwait(false);
        foreach (var scenario in new[] { "preview", "direct", "round-trip", "three-way", "obstructed", "before-commit",
            "before-move", "after-move", "restore-before-commit", "restore-before-move", "restore-after-move", "restore-after-receipt",
            "restore-rollback", "restore-rollback-retained", "restore-rollback-replaced",
            "restore-rollback-hashless-before", "restore-rollback-hashless-after",
            "restore-rollback-hashless-spent", "restore-rollback-hashless-unchanged",
            "corrupt-result", "concurrent-profile", "backup-collision", "legacy" })
            await StagedImportTests(Path.Combine(area, "journal-" + scenario), scenario, check, Reject);
        await ResyncBindsLegacyBeforeReplacement(Path.Combine(area, "legacy-resync"), check, Reject);
        await ResyncBindsLegacyBeforeReplacement(Path.Combine(area, "legacy-restore"), check, Reject, restored: true);
        await NativeAccountMigrationTests(Path.Combine(area, "native-account-migration"), check, Reject);
        await FormLifecycleTests(check).ConfigureAwait(false);
        FormLayoutTests(check);
    }

    static async Task AccountImportTests(string install, Action<bool, string> check, Func<Func<Task>, Task<bool>> reject)
    {
        var folder = Path.Combine(install, "profiles", "default"); Directory.CreateDirectory(folder);
        var snapshot = Path.Combine(install, "account-snapshot", "default"); Directory.CreateDirectory(snapshot);
        int imports = 0, verifications = 0; bool refused = false;
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct)
        {
            if (refused) throw new InvalidDataException("Snapshot belongs to a different Steam account.");
            if (args[1] == "import-preview") { verifications++; return Task.FromResult("{\"categories\":{\"level\":{\"vanilla\":\"1,000 XP\"}}}"); }
            if (args[1] != "import") throw new InvalidOperationException();
            imports++;
            File.WriteAllText(Path.Combine(args[2], "profile.json"), "{\"fixture\":true}");
            return Task.FromResult("Imported fixture");
        }
        var account = new HellForgeAccount(install, Backend);
        check(!(await account.ReadAsync()).Captured && verifications == 0, "missing capture does not infer owned gear or run the importer");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), "{\"progression\":false}");
        File.WriteAllText(Path.Combine(snapshot, "real-inventory.json"), "{\"items\":[]}");
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{\"experience\":1000}");
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), "{\"steamAccount\":\"1\",\"capturedUtc\":\"2026-11-01T00:00:00Z\"}");
        check(!(await account.ReadAsync()).Captured, "inventory-only capture cannot become an account import");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), "{\"progression\":true}");
        check((await account.ReadAsync()) is { Captured: true, Imported: false }, "a verified complete capture still needs an explicit import");
        await account.ImportAsync();
        using (var policy = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, "account-import.json"))))
        {
            var rules = policy.RootElement.GetProperty("categories");
            check(!policy.RootElement.GetProperty("autoApply").GetBoolean() && rules.GetProperty("warbondItems").GetProperty("rule").GetString() == "Merge" &&
                rules.GetProperty("level").GetProperty("rule").GetString() == "Vanilla" && rules.GetProperty("onboarding").GetProperty("include").GetBoolean(),
                "first import takes the actual account, imported onboarding and earned warbond items, never every-item unlocks");
        }
        check((await account.ReadAsync()).Imported && imports == 1, "only a successful official import records account readiness");
        using (var receipt = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, HellForgeAccount.ReceiptName))))
        {
            HellForgeAccount.VerifiedCapture verified;
            using (account.Lease())
                verified = (await account.VerifyWarbondOwnerAsync(receipt.RootElement.GetProperty("capture").GetString()!, default)).Capture;
            var reviews = verifications;
            check(account.ReviewUnchanged(verified, default)?.Imported == true && verifications == reviews,
                "immediate display review of the same profile costs zero extra preview calls");
            foreach (var file in new[] { Path.Combine(folder, "profile.json"), Path.Combine(snapshot, "snapshot.json"),
                         Path.Combine(snapshot, "progression.json") })
            {
                var bytes = File.ReadAllText(file);
                var stamp = File.GetLastWriteTimeUtc(file);
                File.WriteAllText(file, bytes.Replace("true", "null").Replace("1000", "1001"));
                File.SetLastWriteTimeUtc(file, stamp);
                check(account.ReviewUnchanged(verified, default) == null, "display review rejects same-stamp replacement of " + Path.GetFileName(file));
                File.WriteAllText(file, bytes);
            }
        }
        await account.ImportAsync();
        check(imports == 1, "the same capture cannot repeatedly refill spent Forge currencies");
        refused = true;
        check(await reject(async () => { await account.ReadAsync(); }) && imports == 1, "the official current-account seal check still runs after an import receipt exists");
        refused = false;
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{\"experience\":2000}");
        check(await reject(() => account.ImportAsync()) && imports == 1,
            "a distinct capture at the last consumed seal time cannot replay currencies");
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), """{"steamAccount":"1","capturedUtc":"2026-11-02T00:00:00Z"}""");
        check(!(await account.ReadAsync()).Imported, "a new capture needs a fresh merge rather than inheriting a stale receipt");
        await account.ImportAsync();
        using (var policy = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, "account-import.json"))))
        {
            var rules = policy.RootElement.GetProperty("categories");
            check(rules.GetProperty("level").GetProperty("rule").GetString() == "Higher" && rules.GetProperty("armory").GetProperty("rule").GetString() == "Merge" &&
                !rules.GetProperty("ship").GetProperty("include").GetBoolean(), "later captures merge forward without resetting earned Forge progress or mission location");
        }
        check(imports == 2, "one import is applied per new capture");
        var incomplete = new HellForgeAccount(install, (_, _) => Task.FromResult("{\"categories\":{\"level\":{\"vanilla\":\"not captured\"}}}"));
        check(await reject(async () => { await incomplete.ReadAsync(); }), "metadata alone cannot turn an incomplete official review into a ready account");
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{\"experience\":3000}");
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), """{"steamAccount":"1","capturedUtc":"2026-11-03T00:00:00Z"}""");
        var beforePolicy = File.ReadAllText(Path.Combine(folder, "account-import.json"));
        var failing = new HellForgeAccount(install, (args, ct) => args[1] == "import" ? throw new IOException("Import failed") : Backend(args, ct));
        check(await reject(() => failing.ImportAsync()) && File.ReadAllText(Path.Combine(folder, "account-import.json")) == beforePolicy && !(await account.ReadAsync()).Imported,
            "failed official imports restore prior choices and never record a successful receipt");
        foreach (var failure in new Exception[] { new TimeoutException("fixture review timed out"), new System.ComponentModel.Win32Exception(2, "fixture backend missing") })
        {
            var (state, reviewed) = await HellForgeForm.ReviewAccountAsync(new HellForgeAccount(install, (_, _) => throw failure), CancellationToken.None);
            check(!reviewed && !state.Captured && !state.Imported && state.Message == failure.Message,
                failure.GetType().Name + " from the account review becomes an account state instead of failing the refresh and its mods read");
        }
        using (var closing = new CancellationTokenSource())
        {
            closing.Cancel(); bool cancelled = false;
            try { await HellForgeForm.ReviewAccountAsync(account, closing.Token); } catch (OperationCanceledException) { cancelled = true; }
            check(cancelled, "closing the launcher still cancels an account review");
        }
        // #28: DisableAutoApply flips native autoApply: true -> false while preserving all category rules, and SessionShimsActive detects fresh SDK shims.
        var importPolicyPath = Path.Combine(folder, "account-import.json");
        File.Delete(importPolicyPath);
        using (File.Open(Path.Combine(folder, "profile.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
            check(await reject(() => account.PrepareForCaptureAsync(default)) && !File.Exists(importPolicyPath),
                "a held profile.lock blocks sync even while the native writer has yet to create its first policy");
        check(!account.DisableAutoApply() && !File.Exists(importPolicyPath), "an unlocked missing policy remains a no-op");
        File.WriteAllText(importPolicyPath, """{"autoApply":true,"categories":{"level":{"include":true,"rule":"Higher"},"warbondItems":{"include":true,"rule":"Merge"}}}""");
        using (File.Open(Path.Combine(folder, "profile.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
            check(await reject(() => account.PrepareForCaptureAsync(default)) && account.HasAutoApplyEnabled(),
                "a held profile.lock prevents changes to the native import policy during sync preparation");
        check(account.HasAutoApplyEnabled() && account.DisableAutoApply() && !account.HasAutoApplyEnabled() && !account.DisableAutoApply(),
            "DisableAutoApply turns off HellForge native autoApply once and becomes a no-op when already off");
        using (var afterDisable = JsonDocument.Parse(File.ReadAllText(importPolicyPath)))
            check(!afterDisable.RootElement.GetProperty("autoApply").GetBoolean() &&
                afterDisable.RootElement.GetProperty("categories").GetProperty("warbondItems").GetProperty("rule").GetString() == "Merge",
                "DisableAutoApply preserves existing HellForge import category rules");
        var shimsDir = Path.Combine(install, "temp", "sdk-shim-originals");
        check(!HellForgeAccount.SessionShimsActive(install), "SessionShimsActive is false when no SDK shim backup directory exists");
        Directory.CreateDirectory(shimsDir);
        check(!HellForgeAccount.SessionShimsActive(install), "SessionShimsActive ignores an empty sdk-shim-originals directory");
        var shimFile = Path.Combine(shimsDir, "steam_api64.dll");
        File.WriteAllText(shimFile, "original");
        check(HellForgeAccount.SessionShimsActive(install), "SessionShimsActive detects freshly backed-up game/bin DLLs during session startup");
        check(!HellForgeAccount.SessionShimsActive(install, DateTime.UtcNow.AddMinutes(5)), "SessionShimsActive ignores orphaned shim files older than 3 minutes after a crash");
        Directory.Delete(shimsDir, true);
        var probe = new HellForgeClient(install, new FakeCommands(install));
        var accountKey = probe.AccountFingerprint();
        check(probe.AccountFingerprint() == accountKey, "an unchanged capture and profile reuse the last account review");
        var progressionPath = Path.Combine(snapshot, "progression.json");
        File.WriteAllText(progressionPath, "{\"experience\":40000}");
        File.SetLastWriteTimeUtc(progressionPath, File.GetLastWriteTimeUtc(progressionPath).AddSeconds(1));
        var recaptured = probe.AccountFingerprint();
        check(recaptured != accountKey, "a new HD2 capture triggers a fresh account review");
        Directory.CreateDirectory(Path.Combine(folder, "backups"));
        File.WriteAllText(Path.Combine(folder, "backups", "20261101-000000-000-import.json"), "{}");
        check(probe.AccountFingerprint() != recaptured, "a native HellForge import backup triggers a fresh account review");
        File.Delete(Path.Combine(folder, "backups", "20261101-000000-000-import.json"));

        // #37d & Low-Space Leak: sandboxed gameExitCode hex / crash-*.dmp detection + combined single-volume capacity precheck & failed-install export reclaim.
        var sessionsDir = Path.Combine(install, "logs", "sessions");
        var sbSessionId = Guid.NewGuid().ToString("N");
        var sbSessionDir = Path.Combine(sessionsDir, sbSessionId);
        Directory.CreateDirectory(Path.Combine(sbSessionDir, "game"));
        Directory.CreateDirectory(Path.Combine(sbSessionDir, "engine-logs"));
        File.WriteAllText(Path.Combine(sbSessionDir, "result.json"),
            """{"status":"observed","sandboxed":true,"sandboxDomainState":"exited","gameExitedNaturally":true,"gameExitCode":"0xC0000005","completedUtc":"2026-11-23T04:41:01Z"}""");
        File.WriteAllText(Path.Combine(sbSessionDir, "game", "crash-336.dmp"), "dmp");
        File.WriteAllText(Path.Combine(sbSessionDir, "engine-logs", "console.txt"), "04:41:01 Access violation (c0000005) at 0x1401D95C6");
        var triage = CrashTriage.AnalyzeLastSession(install, null, "ultra");
        check(triage.Kind == CrashKind.UnexpectedCrash && triage.ExitCode == unchecked((int)0xC0000005) &&
              triage.Summary.Contains("0xC0000005", StringComparison.OrdinalIgnoreCase),
            "#37 CrashTriage detects sandboxed hex gameExitCode and engine-logs Access violation instead of reporting Clean");
        using (var sbDoc = JsonDocument.Parse(File.ReadAllText(Path.Combine(sbSessionDir, "result.json"))))
            check(HellForgeClient.ParseSessionExitCode(sbDoc.RootElement) == unchecked((int)0xC0000005) && HellForgeClient.HasSessionCrashArtifacts(sbSessionDir),
                "#37 HellForgeClient parses hex gameExitCode and detects crash-*.dmp");
        Directory.Delete(sbSessionDir, true);

        // CrashTriage + HasSessionCrashArtifacts parity when wrapper exitCode == 0, no .dmp, and engine-logs contains non-AV 'Crash report'
        var crSessionId = Guid.NewGuid().ToString("N");
        var crSessionDir = Path.Combine(sessionsDir, crSessionId);
        Directory.CreateDirectory(Path.Combine(crSessionDir, "engine-logs"));
        File.WriteAllText(Path.Combine(crSessionDir, "result.json"),
            """{"status":"observed","exitCode":0,"completedUtc":"2026-11-23T05:00:00Z"}""");
        File.WriteAllText(Path.Combine(crSessionDir, "engine-logs", "console.txt"), "05:00:00 Crash report generated by Stingray fatal handler");
        var crTriage = CrashTriage.AnalyzeLastSession(install, null, "ultra");
        check(HellForgeClient.HasSessionCrashArtifacts(crSessionDir) && crTriage.Kind == CrashKind.UnexpectedCrash,
            "CrashTriage and HasSessionCrashArtifacts agree on non-AV 'Crash report' in engine-logs even when wrapper exitCode == 0 and no .dmp exists");
        Directory.Delete(crSessionDir, true);

        var leakRoot = Path.Combine(Path.GetTempPath(), "cd-leak-test-" + Guid.NewGuid().ToString("N"));
        try
        {
            var leakExports = Path.Combine(leakRoot, "Clonedivers-HellForge-cache", "exports");
            var leakOut = Path.Combine(leakExports, "empire-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(leakExports);
            var dlBytes = System.Text.Encoding.UTF8.GetBytes("downloaded-archive");
            var dlSha = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(dlBytes)).ToLowerInvariant();
            var dlFile = new PackFile { Name = "dl.patch_0", Size = dlBytes.Length, Sha256 = dlSha };
            var localSource = Path.Combine(leakRoot, "src.bin");
            byte[] localBytes = [1, 2, 3, 4, 5];
            File.WriteAllBytes(localSource, localBytes);
            var localFile = new PackFile { Name = "local.patch_0", Size = localBytes.Length, Sha256 = Convert.ToHexString(SHA256.HashData(localBytes)).ToLowerInvariant() };
            var dlSource = Path.Combine(leakRoot, "download.bin");
            File.WriteAllBytes(dlSource, dlBytes);
            var leakSel = new HellForgePack.Selection("empire", "full", "r51", HellForgePack.SupportedBuild, new string('c', 64), [], [dlFile, localFile]);
            var leakPlan = new HellForgePack.Plan(leakSel, leakOut, new(StringComparer.OrdinalIgnoreCase) { [localFile.Sha256] = localSource });
            var sources = new Dictionary<string, string> { [dlSha] = dlSource, [localFile.Sha256] = localSource };
            void ExportFixture() => Task.Run(() => HellForgePack.ExportAsync(leakPlan with { Local = sources }, false)).GetAwaiter().GetResult();
            ExportFixture();
            var leakReceipt = Path.Combine(leakOut, HellForgePack.ReceiptName);
            var receiptBytes = File.ReadAllBytes(leakReceipt);
            File.Delete(leakReceipt);
            HellForgePack.ReclaimFailedInstallExport(leakPlan, new IOException("Not enough space for the appearance backup and replacement reserve"));
            check(File.Exists(Path.Combine(leakOut, dlFile.Name)) && File.Exists(Path.Combine(leakOut, localFile.Name)),
                "a failed install cannot reclaim a receiptless folder based on the output path alone");
            File.WriteAllBytes(leakReceipt, receiptBytes);
            var preservedDl = Path.Combine(leakRoot, "Clonedivers-HellForge-cache", "appearance-downloads", dlSha + ".partial");
            Directory.CreateDirectory(Path.GetDirectoryName(preservedDl)!);
            File.WriteAllText(preservedDl, "paused");
            HellForgePack.ReclaimFailedInstallExport(leakPlan, new IOException("Not enough space"));
            check(File.ReadAllText(preservedDl) == "paused" && File.Exists(Path.Combine(leakOut, dlFile.Name)),
                "failed install cleanup keeps the verified export when a paused download occupies the cache path");
            File.Delete(preservedDl);
            HellForgePack.ReclaimFailedInstallExport(leakPlan, new IOException("Not enough space for the appearance backup and replacement reserve"));
            check(!Directory.Exists(leakOut) && File.Exists(preservedDl) && File.ReadAllBytes(preservedDl).SequenceEqual(dlBytes),
                "ReclaimFailedInstallExport deletes orphaned export folder on low-space install failure while preserving downloaded files in appearance-downloads");
            File.Delete(preservedDl);
            ExportFixture();
            var edited = Path.Combine(leakOut, localFile.Name);
            PackArtifactEngine.ClearReadOnlyIfPresent(edited);
            File.WriteAllBytes(edited, [5, 4, 3, 2, 1]);
            HellForgePack.ReclaimFailedInstallExport(leakPlan, new IOException("Not enough space"));
            check(File.Exists(edited) && File.ReadAllBytes(edited).SequenceEqual(new byte[] { 5, 4, 3, 2, 1 }) &&
                File.Exists(Path.Combine(leakOut, dlFile.Name)) && !File.Exists(preservedDl),
                "a same-length local edit prevents failed-install cleanup before any downloaded file moves");

            var lowInstall = Path.Combine(leakRoot, "HellForge");
            Directory.CreateDirectory(Path.Combine(lowInstall, "mods"));
            var lowClient = new HellForgeClient(lowInstall, new FakeCommands(lowInstall)) { AvailablePackBytes = _ => 100L * 1024 * 1024 };
            var bigFile = new PackFile { Name = "big.patch_0", Size = 80L * 1024 * 1024, Sha256 = new string('d', 64) };
            var bigSel = new HellForgePack.Selection("empire", "full", "r51", HellForgePack.SupportedBuild, new string('e', 64), [], [bigFile]);
            var bigOut = Path.Combine(lowClient.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
            var bigPlan = new HellForgePack.Plan(bigSel, bigOut, new(StringComparer.OrdinalIgnoreCase) { [bigFile.Sha256] = Path.Combine(leakRoot, "src.bin") });
            bool caughtUpfront = false;
            try { await lowClient.EnsureExportAndInstallCapacityAsync(bigPlan); }
            catch (IOException ex) when (ex.Message.Contains("Not enough space", StringComparison.OrdinalIgnoreCase)) { caughtUpfront = true; }
            check(caughtUpfront && !Directory.Exists(bigOut),
                "EnsureExportAndInstallCapacityAsync rejects combined single-volume export+backup budget upfront before creating export folder");

            // Regression (P1): when low-space cleanup runs during EnsureExportAndInstallCapacityAsync and frees space,
            // it preserves plan.Local sources inside completed backups / abandoned exports while reclaiming unreferenced backups, so ExportAsync succeeds!
            var bkUsed = Path.Combine(lowClient.CacheRoot, "backups", "20261120-000000-" + Guid.NewGuid().ToString("N"));
            var bkFree = Path.Combine(lowClient.CacheRoot, "backups", "20261120-000000-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(bkUsed);
            Directory.CreateDirectory(bkFree);
            File.WriteAllText(Path.Combine(bkUsed, "outcome.json"), """{"outcome":"applied"}""");
            File.WriteAllText(Path.Combine(bkFree, "outcome.json"), """{"outcome":"applied"}""");
            var reusePayload = System.Text.Encoding.UTF8.GetBytes("reusable-backup-blob");
            var reuseSha = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(reusePayload)).ToLowerInvariant();
            var reuseSrc = Path.Combine(bkUsed, "reuse.patch_0");
            File.WriteAllBytes(reuseSrc, reusePayload);
            File.WriteAllBytes(Path.Combine(bkFree, "old.patch_0"), new byte[4096]);
            int freeProbeCount = 0;
            var recoverClient = new HellForgeClient(lowInstall, new FakeCommands(lowInstall))
            {
                AvailablePackBytes = _ => ++freeProbeCount == 1 ? 1024L : 10L * 1024 * 1024 * 1024
            };
            var reuseFile = new PackFile { Name = "reuse.patch_0", Size = reusePayload.Length, Sha256 = reuseSha };
            var reuseSel = new HellForgePack.Selection("empire", "full", "r51", HellForgePack.SupportedBuild, new string('f', 64), [], [reuseFile]);
            var reuseOut = Path.Combine(lowClient.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
            var reusePlan = new HellForgePack.Plan(reuseSel, reuseOut, new(StringComparer.OrdinalIgnoreCase) { [reuseSha] = reuseSrc });
            Task.Run(async () =>
            {
                await recoverClient.EnsureExportAndInstallCapacityAsync(reusePlan).ConfigureAwait(false);
                await HellForgePack.ExportAsync(reusePlan, false).ConfigureAwait(false);
            }).GetAwaiter().GetResult();
            check(!Directory.Exists(bkFree) && File.Exists(reuseSrc) && File.Exists(Path.Combine(reuseOut, "reuse.patch_0")),
                "EnsureExportAndInstallCapacityAsync cleanup reclaims unreferenced backups while preserving plan.Local sources so ExportAsync succeeds");

            // Regression (P2): a vanished plan.Local source with download=false throws IOException without invoking the downloader
            var vanishedOut = Path.Combine(lowClient.CacheRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
            var vanishedPlan = new HellForgePack.Plan(reuseSel, vanishedOut, new(StringComparer.OrdinalIgnoreCase) { [reuseSha] = Path.Combine(leakRoot, "does-not-exist.patch_0") });
            int downloaderCalls = 0;
            bool rejectedVanishedWithoutDownload = false;
            try
            {
                Task.Run(() => HellForgePack.ExportAsync(vanishedPlan, false, null, CancellationToken.None, _ => 10L * 1024 * 1024 * 1024,
                    (_, _, _) => { downloaderCalls++; return Task.CompletedTask; })).GetAwaiter().GetResult();
            }
            catch (IOException) { rejectedVanishedWithoutDownload = true; }
            check(rejectedVanishedWithoutDownload && downloaderCalls == 0 && !Directory.Exists(vanishedOut),
                "ExportAsync with download=false rejects a vanished local source without starting an unapproved download");
        }
        finally
        {
            if (Directory.Exists(leakRoot))
            {
                PackArtifactEngine.ClearReadOnlyInDirectory(leakRoot);
                Directory.Delete(leakRoot, true);
            }
        }
    }

    static async Task NativeAccountMigrationTests(string root, Action<bool, string> check, Func<Func<Task>, Task<bool>> reject)
    {
        var profile = Path.Combine(root, "profiles", "default"); var snapshot = Path.Combine(root, "account-snapshot", "default");
        Directory.CreateDirectory(Path.Combine(profile, "backups")); Directory.CreateDirectory(snapshot);
        File.WriteAllText(Path.Combine(profile, "profile.json"), "{\"existingNativeProgress\":true}");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), "{\"progression\":true}");
        File.WriteAllText(Path.Combine(snapshot, "real-inventory.json"), "{\"items\":[]}");
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{\"experience\":1000}");
        var imported = DateTimeOffset.UtcNow;
        File.WriteAllText(Path.Combine(profile, "backups", imported.ToString("yyyyMMdd-HHmmss-fff") + "-import.json"), "{}");
        void Capture(DateTimeOffset time) => File.WriteAllText(Path.Combine(snapshot, "seal.json"), JsonSerializer.Serialize(new { steamAccount = "1", capturedUtc = time }));
        int calls = 0;
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken _)
        {
            if (args[1] == "import-preview") return Task.FromResult("{\"categories\":{\"level\":{\"vanilla\":\"1,000 XP\"}}}");
            calls++;
            using var settings = JsonDocument.Parse(File.ReadAllText(Path.Combine(args[2], "account-import.json")));
            var categories = settings.RootElement.GetProperty("categories");
            check(categories.GetProperty("level").GetProperty("rule").GetString() == "Higher" && categories.GetProperty("armory").GetProperty("rule").GetString() == "Merge" &&
                categories.GetProperty("currencies").GetProperty("rule").GetString() == "Higher" && !categories.GetProperty("ship").GetProperty("include").GetBoolean(),
                "a native Forge character is linked with forward merge, retaining earned progress and ship settings");
            return Task.FromResult("fixture committed");
        }
        var account = new HellForgeAccount(root, Backend); Capture(imported.AddMinutes(-1));
        check(!(await account.ReadAsync()).Captured && await reject(() => account.ImportAsync()) && calls == 0,
            "an existing native import cannot be replayed merely because the Clonedivers receipt is missing");
        Capture(imported.AddMinutes(1)); await account.ImportAsync();
        check(calls == 1 && (await account.ReadAsync()).Imported && File.ReadAllText(Path.Combine(profile, "profile.json")).Contains("existingNativeProgress"),
            "a fresh verified capture links the native character without creating or resetting its profile");
    }

    static async Task ResyncBindsLegacyBeforeReplacement(string root, Action<bool, string> check, Func<Func<Task>, Task<bool>> reject, bool restored = false)
    {
        var profile = Directory.CreateDirectory(Path.Combine(root, "profiles", "default")).FullName;
        var snapshot = Directory.CreateDirectory(Path.Combine(root, "account-snapshot", "default")).FullName;
        File.WriteAllText(Path.Combine(profile, "profile.json"), "{}");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), """{"progression":true}""");
        File.WriteAllText(Path.Combine(snapshot, "real-inventory.json"), """{"items":[]}""");
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{}");
        var seal = Path.Combine(snapshot, "seal.json");
        const string original = """{"steamAccount":"1","capturedUtc":"2026-01-01T00:00:00Z"}""";
        File.WriteAllText(seal, original);
        int imports = 0, captures = 0;
        var account = new HellForgeAccount(root, (args, _) =>
        {
            if (args[1] == "import") imports++;
            return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
        });
        await account.ImportAsync();
        imports = 0;
        var path = Path.Combine(profile, HellForgeAccount.ReceiptName);
        var legacy = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(path))!.AsObject();
        legacy["policy"] = "one-way-v1";
        legacy.Remove("account");
        legacy.Remove("capturedUtc");
        File.WriteAllText(path, legacy.ToJsonString());
        if (!restored)
        {
            var prefs = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
            var hosts = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_HOSTS");
            var testHosts = Path.Combine(root, "fixture-hosts");
            var policy = Path.Combine(profile, "account-import.json");
            const string autoApply = """{"autoApply":true}""";
            File.WriteAllText(policy, autoApply);
            void Block() => File.WriteAllText(testHosts, "127.0.0.1 fixture # HellForge-CaptureProxy");
            bool Untouched() => File.ReadAllText(path) == legacy.ToJsonString() && !File.Exists(path + ".v1.bak") &&
                File.ReadAllText(policy) == autoApply;
            try
            {
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(root, "fixture-prefs.json"));
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_HOSTS", testHosts);
                Block();
                check(await reject(() => account.PrepareForCaptureAsync(default)) && Untouched(),
                    "pending capture cleanup blocks preparation before legacy binding and policy writes");
                check(await reject(() => account.BindLegacyReceiptAsync()) && Untouched(),
                    "legacy binding alone respects pending capture cleanup");
                File.WriteAllText(testHosts, "");
                var racing = new HellForgeAccount(root, (_, _) =>
                {
                    Block();
                    return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
                });
                check(await reject(() => racing.PrepareForCaptureAsync(default)) && Untouched(),
                    "capture starting during seal verification blocks both receipt and auto-apply writes");
            }
            finally
            {
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefs);
                Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_TEST_HOSTS", hosts);
            }
        }
        async Task Resync()
        {
            await account.PrepareForCaptureAsync(default);
            captures++;
            File.WriteAllText(seal, original.Replace("01-01", "01-02"));
            await account.ImportAsync();
        }
        if (restored)
        {
            legacy["importedUtc"] = "2026-01-01T01:00:00Z";
            File.WriteAllText(path, legacy.ToJsonString());
            var backups = Directory.CreateDirectory(Path.Combine(profile, "backups")).FullName;
            File.WriteAllText(Path.Combine(backups, "20260101-120000-000-restore.json"), "{}");
            await account.PrepareForCaptureAsync(default);
            check(File.ReadAllText(path).Contains("\"account\"") && await reject(() => account.ImportAsync()) && imports == 0,
                "a newer profile restore allows binding the original v1 identity without replaying its stale capture");
            File.WriteAllText(seal, original.Replace("01-01T00", "01-01T12"));
            check(await reject(() => account.ImportAsync()) && imports == 0, "a capture exactly at the restore boundary is stale");
            File.WriteAllText(seal, original.Replace("01-01", "01-02"));
            var busy = new HellForgeAccount(root, (args, _) => args[1] == "import"
                ? throw new IOException("fixture busy before commit")
                : Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
            check(await reject(() => busy.ImportAsync()) && !account.HasPendingJournal() &&
                await account.ReadAsync(forSync: true) is { Captured: true, Imported: false },
                "post-restore pre-commit failure leaves the fresh snapshot eligible for Retry import");
        }
        else
        {
            File.Delete(seal);
            check(await reject(Resync) && captures == 0, "missing original capture blocks legacy resync");
            File.WriteAllText(seal, original.Replace("\"1\"", "\"2\""));
            check(await reject(Resync) && captures == 0 && imports == 0, "different owner cannot replace the original legacy snapshot");
            File.WriteAllText(seal, original);
        }
        await Resync();
        check(captures == 1 && imports == 1 && (await account.ReadAsync()).Imported &&
            File.ReadAllText(path + ".v1.bak") == legacy.ToJsonString(), $"legacy receipt binds before replacement and the fresh capture merges once (restored={restored})");
        var spent = Path.Combine(profile, "profile.json");
        File.WriteAllText(spent, """{"currencies":0}""");
        var savedReceipt = File.ReadAllBytes(path);
        File.WriteAllText(seal, original);
        check(await reject(() => account.ImportAsync()) && imports == 1 && File.ReadAllText(spent) == """{"currencies":0}""" &&
            File.ReadAllBytes(path).SequenceEqual(savedReceipt) && !account.HasPendingJournal(),
            $"re-presenting the superseded seal leaves spent currencies and the newer receipt intact (restored={restored})");
        File.WriteAllText(seal, original.Replace("01-01", "01-02"));
        check((await account.ReadAsync()).Imported && imports == 1, "the current seal remains usable after a replay attempt");
        if (restored)
        {
            File.WriteAllText(seal, original.Replace("01-01T00", "01-01T23"));
            check(await reject(() => account.ImportAsync()) && imports == 1,
                "clock skew cannot move the consumed seal time backwards even after the restore boundary");
            File.WriteAllText(seal, original.Replace("01-01", "01-03"));
            var older = System.Text.Json.Nodes.JsonNode.Parse(savedReceipt)!.AsObject();
            older["capture"] = new string('b', 64);
            older["capturedUtc"] = "2026-01-01T23:00:00Z";
            File.WriteAllText(Path.Combine(profile, HellForgeAccount.PendingName),
                JsonSerializer.Serialize(new { Phase = "committed", Receipt = older }));
            check(await reject(() => account.ImportAsync()) && File.ReadAllBytes(path).SequenceEqual(savedReceipt) &&
                account.HasPendingJournal() && imports == 1, "an older committed journal cannot roll back the consumed seal time");
        }
    }

    static async Task StagedImportTests(string root, string scenario, Action<bool, string> check, Func<Func<Task>, Task<bool>> reject)
    {
        var profile = Directory.CreateDirectory(Path.Combine(root, "profiles", "default")).FullName;
        var backups = Directory.CreateDirectory(Path.Combine(profile, "backups")).FullName;
        var snapshot = Directory.CreateDirectory(Path.Combine(root, "account-snapshot", "default")).FullName;
        var journal = Path.Combine(profile, HellForgeAccount.PendingName);
        var receipt = Path.Combine(profile, HellForgeAccount.ReceiptName);
        var character = Path.Combine(profile, "profile.json");
        var seal = Path.Combine(snapshot, "seal.json");
        const string spent = """{"currencies":0}""";
        File.WriteAllText(character, spent);
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), """{"progression":true}""");
        File.WriteAllText(Path.Combine(snapshot, "real-inventory.json"), """{"items":[]}""");
        static DateTimeOffset Day(int day) => new(2099, 1, day, 0, 0, 0, TimeSpan.Zero);
        void Capture(int day, string owner = "1")
        {
            File.WriteAllText(seal, JsonSerializer.Serialize(new { steamAccount = owner, capturedUtc = Day(day) }));
            File.WriteAllText(Path.Combine(snapshot, "progression.json"), JsonSerializer.Serialize(new { credits = day == 4 ? 100 : 10 }));
        }
        int Balance() => JsonSerializer.Deserialize<JsonElement>(File.ReadAllText(character)).GetProperty("currencies").GetInt32();
        bool Clean() => new[] { "profiles", "account-snapshot" }.All(parent =>
            !Directory.EnumerateDirectories(Path.Combine(root, parent), ".clonedivers-*").Any());
        var rollback = scenario.StartsWith("restore-rollback", StringComparison.Ordinal);
        var priorRestore = Path.Combine(backups, "20990104-000000-000-restore.json");
        var hashlessRetained = scenario.StartsWith("restore-rollback-hashless-", StringComparison.Ordinal);
        var unchanged = scenario == "restore-rollback-hashless-unchanged";
        var hasBaseline = hashlessRetained || scenario is "restore-rollback-retained" or "restore-rollback-replaced";
        if (hasBaseline) File.Copy(character, priorRestore);
        if (unchanged) File.Copy(character, Path.Combine(backups, "20990101-000000-000-restore.json"));
        var initialDay = hasBaseline ? 5 : 3;
        Capture(initialDay);
        int previews = 0;
        List<int> imports = [];
        string staged = "", stagedSnapshot = "";
        byte[] dispatch = [];
        var beforeCommit = scenario is "before-commit" or "restore-before-commit";
        var beforeMove = unchanged || scenario is "before-move" or "restore-before-move" or "restore-rollback-hashless-before";
        var afterMove = (rollback && !beforeMove) || scenario is "after-move" or "restore-after-move" or "restore-after-receipt" or "corrupt-result";
        var now = scenario == "restore-before-move" ? Day(2) : Day(3);
        FileStream LockProfile() => File.Open(Path.Combine(profile, "profile.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var first = true;
        async Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct)
        {
            await Task.Yield();
            if (scenario == "before-move" && first)
            {
                bool busy = false;
                try { using var probe = LockProfile(); }
                catch (IOException) { busy = true; }
                check(busy, $"live profile.lock remains held during staged {args[1]}");
            }
            staged = args[2];
            var name = Path.GetFileName(staged);
            stagedSnapshot = Path.Combine(Path.GetDirectoryName(Path.GetDirectoryName(staged))!, "account-snapshot", name);
            var result = Path.Combine(staged, "profile.json");
            check(staged != profile && stagedSnapshot != snapshot && File.ReadAllText(result) == File.ReadAllText(character) &&
                Directory.GetFiles(stagedSnapshot).Length == 4, $"{scenario}: backend gets paired private copies");
            if (args[1] == "import-preview")
            {
                previews++;
                if (first && scenario == "preview") Capture(4, "2");
            }
            else if (first)
            {
                if (File.Exists(journal)) dispatch = File.ReadAllBytes(journal);
                if (scenario is "direct" or "round-trip" or "three-way" or "obstructed")
                    Capture(4); // B replaces A before the backend reads any input.
                if (scenario == "obstructed" || beforeCommit) Directory.CreateDirectory(journal + ".tmp");
                if (beforeMove) Directory.CreateDirectory(Path.Combine(profile, "account-import.json.tmp"));
                if (afterMove) Directory.CreateDirectory(receipt + ".tmp");
                if (scenario == "concurrent-profile") File.WriteAllText(character, """{"currencies":7}""");
            }
            var identity = JsonSerializer.Deserialize<JsonElement>(File.ReadAllText(Path.Combine(stagedSnapshot, "seal.json")));
            var day = identity.GetProperty("capturedUtc").GetDateTimeOffset().Day;
            if (args[1] == "import-preview")
            {
                if (first && scenario == "preview")
                {
                    check(day == 3 && identity.GetProperty("steamAccount").GetString() == "1", "preview A-B-A reads only A's staged identity");
                    Capture(3);
                }
                return """{"categories":{"level":{"vanilla":"1,000 XP"}}}""";
            }
            imports.Add(day);
            var credits = JsonSerializer.Deserialize<JsonElement>(File.ReadAllText(Path.Combine(stagedSnapshot, "progression.json"))).GetProperty("credits").GetInt32();
            var before = JsonSerializer.Deserialize<JsonElement>(File.ReadAllText(result)).GetProperty("currencies").GetInt32();
            check(File.Exists(Path.Combine(staged, "account-import.json")) && credits == (day == 4 ? 100 : 10),
                $"{scenario}: import uses the staged policy and matching progression");
            var folder = Directory.CreateDirectory(Path.Combine(staged, "backups")).FullName;
            File.Copy(result, Path.Combine(folder, scenario == "backup-collision" ? "20981231-010000-000-import.json" : $"209901{day:00}-010000-000-import.json"));
            File.WriteAllText(result, JsonSerializer.Serialize(new { currencies = before + credits }));
            check(Balance() == (scenario == "concurrent-profile" ? 7 : before),
                $"{scenario}: the live character is unchanged while the backend writes its result");
            if (first && scenario == "round-trip") Capture(3);
            if (first && scenario == "three-way") Capture(2);
            if (first && scenario == "legacy") throw new IOException("transient failure");
            return "fixture committed";
        }
        HellForgeAccount Open() => new(root, Backend) { UtcNow = () => now };
        var account = Open();
        if (scenario == "preview")
        {
            var release = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
            var paths = new List<string>();
            var reader = new HellForgeAccount(root, (args, _) => { paths.Add(args[2]); return release.Task; });
            var one = reader.ReadAsync();
            var two = reader.ReadAsync();
            release.SetResult("""{"categories":{"level":{"vanilla":"100 XP"}}}""");
            await Task.WhenAll(one, two);
            check(paths.Distinct().Count() == 2 && paths.All(p => Path.GetFileName(p).StartsWith(".clonedivers-preview-")) && Clean(),
                "shared reviews use independent private copies and remove both pairs");
        }
        if (scenario == "backup-collision") File.WriteAllText(Path.Combine(backups, "20981231-010000-000-import.json"), "original");
        if (scenario == "legacy")
        {
            // Existing in-place started journals have no stage and must never be discarded as abandoned copies.
            byte[] Hash(string name) => SHA256.HashData(File.ReadAllBytes(Path.Combine(snapshot, name)));
            var owner = Convert.ToHexString(SHA256.HashData(System.Text.Encoding.UTF8.GetBytes("Clonedivers account v1:1"))).ToLowerInvariant();
            var capture = HellForgeAccount.CaptureKeyFromHashes(Hash("real-inventory.json"), Hash("progression.json"), Hash("seal.json"));
            var original = JsonSerializer.SerializeToUtf8Bytes(new { Phase = "started", Receipt = new {
                policy = "one-way-v1", capture, account = owner, importedUtc = Day(3), capturedUtc = Day(3) },
                ObservedCapture = new string('a', 64), ObservedCapturedUtc = Day(4), UncertainSealFloorUtc = Day(4),
                UncertainWriteUtc = Day(3).UtcDateTime });
            File.WriteAllBytes(journal, original);
            var restore = Path.Combine(backups, "20990103-120000-000-restore.json");
            File.WriteAllText(restore, spent);
            File.SetLastWriteTimeUtc(restore, Day(3).AddHours(12).UtcDateTime);
            now = Day(6);
            Capture(4);
            File.SetLastWriteTimeUtc(seal, Day(5).UtcDateTime);
            check(await reject(() => account.ImportAsync()) && imports.Count == 0, "legacy uncertain capture B cannot replay after a backdated restore");
            Capture(6, "2");
            check(await reject(() => account.ImportAsync()) && imports.Count == 0, "legacy first-import owner survives restore");
            Capture(6);
            File.SetLastWriteTimeUtc(seal, Day(6).UtcDateTime);
            check(await reject(() => account.ImportAsync()) && imports.SequenceEqual(new[] { 6 }) && File.ReadAllBytes(journal).SequenceEqual(original) &&
                Balance() == 0 && Clean(), "failed staged retry keeps previous in-place journal byte for byte");
            first = false;
            await Open().ImportAsync();
            check(Balance() == 10 && !File.Exists(journal) && Clean(), "fresh same-owner retry resolves the legacy journal");
            return;
        }
        if (scenario == "before-move")
            using (LockProfile())
                check(await reject(() => account.ImportAsync()) && previews == 0 && imports.Count == 0 && Clean() &&
                    Balance() == 0 && !File.Exists(journal) && !File.Exists(receipt),
                    "held live profile.lock blocks fresh import before staging or dispatch");
        var failed = await reject(() => account.ImportAsync());
        first = false;
        check(imports.SequenceEqual(new[] { initialDay }), $"{scenario}: only A reached the backend during the first attempt");
        if (scenario == "backup-collision")
        {
            check(failed && Clean() && !File.Exists(receipt) && !File.Exists(journal) && Balance() == 0 &&
                File.ReadAllText(Directory.GetFiles(backups).Single()) == "original",
                "a conflicting backup aborts before commit without overwriting the original");
            return;
        }
        if (beforeMove || afterMove)
        {
            Directory.Delete(beforeMove ? Path.Combine(profile, "account-import.json.tmp") : receipt + ".tmp");
            check(failed && File.Exists(journal) && !File.Exists(receipt) && Balance() == (beforeMove ? 0 : 10) &&
                File.Exists(Path.Combine(staged, "profile.json")) == beforeMove, $"{scenario}: committed move boundary is durable");
            var committed = File.ReadAllBytes(journal);
            using (LockProfile())
                check(await reject(() => Open().ImportAsync()) && File.ReadAllBytes(journal).SequenceEqual(committed) &&
                    Balance() == (beforeMove ? 0 : 10) && !File.Exists(receipt) && File.Exists(Path.Combine(staged, "profile.json")) == beforeMove,
                    $"{scenario}: held live profile.lock blocks committed recovery without consuming the result");
            if (scenario.StartsWith("restore-", StringComparison.Ordinal))
            {
                var obsolete = staged;
                var obsoleteSnapshot = Directory.CreateDirectory(stagedSnapshot).FullName;
                if (scenario == "restore-after-receipt")
                    File.WriteAllText(receipt, System.Text.Json.Nodes.JsonNode.Parse(committed)!["Receipt"]!.ToJsonString());
                var prior = File.Exists(receipt) ? File.ReadAllText(receipt) : null;
                var restoredBalance = 7;
                bool Preserved() => Balance() == restoredBalance && File.ReadAllBytes(journal).SequenceEqual(committed) &&
                    (File.Exists(receipt) ? File.ReadAllText(receipt) : null) == prior &&
                    Directory.Exists(obsolete) && Directory.Exists(obsoleteSnapshot);
                if (hasBaseline)
                    check(await Open().ReadAsync() is { Captured: true, Imported: false },
                        $"{scenario}: the unchanged January 4 baseline still permits finishing publication");
                if (hashlessRetained || scenario == "restore-rollback-replaced")
                {
                    // Earlier staged journals saved the baseline date alone.
                    var older = System.Text.Json.Nodes.JsonNode.Parse(committed)!.AsObject();
                    check(older.Remove("RestoreSetHash"), $"{scenario}: simulate a journal without a restore set hash");
                    committed = JsonSerializer.SerializeToUtf8Bytes(older);
                    File.WriteAllBytes(journal, committed);
                    if (!hashlessRetained) File.Delete(priorRestore);
                }
                if (unchanged)
                {
                    await Open().ImportAsync();
                    check(Balance() == 10 && imports.Count == 1 && File.Exists(receipt) && !File.Exists(journal) && Clean(),
                        $"{scenario}: a matching older backup does not prevent publication when the pre-move character is unchanged");
                    return;
                }
                var restoreFile = Path.Combine(backups, beforeMove || rollback ? "20990102-120000-000-restore.json" : "20990104-120000-000-restore.json");
                if (hashlessRetained)
                {
                    var boundary = File.ReadAllBytes(character);
                    now = Day(6);
                    Capture(6);
                    File.WriteAllText(character, """{"currencies":7}""");
                    // The baseline contains the original profile. Neither it nor a
                    // different backup from the wrong side of the move proves this restore.
                    async Task RefuseUnbackedChange(string reason)
                    {
                        bool blocked = false;
                        try { await Open().ImportAsync(); }
                        catch (InvalidDataException error) { blocked = error.Message.Contains("staged import or character changed"); }
                        check(blocked && Preserved() && imports.Count == 1, $"{scenario}: {reason} cannot authorize direct profile edits");
                    }
                    await RefuseUnbackedChange("the retained baseline alone");
                    var unrelated = Path.Combine(backups, "20990101-000000-000-restore.json");
                    File.WriteAllText(unrelated, beforeMove ? """{"currencies":10}""" : spent);
                    File.SetLastWriteTimeUtc(unrelated, Day(6).UtcDateTime);
                    await RefuseUnbackedChange("a newer write time on an unrelated restore");
                    File.WriteAllBytes(character, boundary);
                    Capture(initialDay);
                }
                File.Copy(character, restoreFile);
                if (hashlessRetained) File.SetLastWriteTimeUtc(restoreFile, Day(2).AddHours(12).UtcDateTime);
                if (scenario == "restore-rollback-hashless-spent")
                {
                    File.Copy(priorRestore, character, true);
                    restoredBalance = 0;
                }
                else File.WriteAllText(character, """{"currencies":7}""");
                now = Day(6);
                check(!(await Open().ReadAsync(forSync: true)).Captured && await reject(() => Open().ImportAsync()) && Preserved(),
                    $"{scenario}: restore blocks publishing the old result or replaying its seal");
                if (beforeMove || rollback)
                {
                    File.AppendAllText(Path.Combine(snapshot, "progression.json"), " ");
                    check(await reject(() => Open().ImportAsync()) && Preserved(),
                        $"{scenario}: a distinct capture at the committed watermark cannot bypass a backdated restore");
                    if (hasBaseline)
                    {
                        Capture(4);
                        check(await reject(() => Open().ImportAsync()) && Preserved(),
                            $"{scenario}: January 2 restore cannot lower the January 4 cutoff");
                    }
                }
                Capture(6, "2");
                check(await reject(() => Open().ImportAsync()) && imports.Count == 1 && Preserved(),
                    $"{scenario}: restored character retains the pending owner");
                Capture(6);
                check(await Open().ReadAsync() is { Captured: true, Imported: false },
                    $"{scenario}: fresh same-owner capture is ready to merge");
                Directory.CreateDirectory(journal + ".tmp");
                try
                {
                    check(await reject(() => Open().ImportAsync()) && imports.SequenceEqual(new[] { initialDay, 6 }) && Preserved(),
                        $"{scenario}: failed replacement commit preserves the original journal and stage pair");
                }
                finally { Directory.Delete(journal + ".tmp"); }
                await Open().ImportAsync();
                await Open().ImportAsync();
                check(Balance() == restoredBalance + 10 && imports.SequenceEqual(new[] { initialDay, 6, 6 }) && Clean() &&
                    !File.Exists(journal) && (await Open().ReadAsync()).Imported,
                    $"{scenario}: retry credits the restored balance once and removes obsolete stages");
                return;
            }
            if (beforeMove)
            {
                var output = Path.Combine(staged, "profile.json");
                var intact = File.ReadAllBytes(output);
                File.WriteAllText(output, """{"currencies":999}""");
                check(await reject(() => Open().ImportAsync()) && Balance() == 0 && !File.Exists(receipt),
                    "a corrupted staged result cannot replace the live character");
                File.WriteAllBytes(output, intact);
                var foreign = System.Text.Json.Nodes.JsonNode.Parse(committed)!["Receipt"]!;
                foreign["account"] = new string('b', 64);
                File.WriteAllText(receipt, foreign.ToJsonString());
                check(await reject(() => Open().ImportAsync()) && Balance() == 0 && File.ReadAllBytes(journal).SequenceEqual(committed),
                    "a different owner's receipt blocks publication without consuming the committed result");
                File.Delete(receipt);
            }
            if (scenario == "corrupt-result")
            {
                File.WriteAllText(character, spent);
                check(await reject(() => Open().ImportAsync()) && !File.Exists(receipt) && imports.Count == 1,
                    "missing staged result cannot publish a receipt for a changed live profile");
                return;
            }
            await Open().ImportAsync();
            check(imports.Count == 1 && previews == 1 && Balance() == 10 && File.Exists(receipt) && !File.Exists(journal) &&
                Clean() && File.ReadAllText(Path.Combine(backups, "20990103-010000-000-import.json")) == spent,
                $"{scenario}: restart completes publication without running either backend command");
            File.WriteAllBytes(journal, committed);
            File.WriteAllText(character, spent);
            await Open().ImportAsync();
            check(imports.Count == 1 && previews == 1 && !File.Exists(journal) && Balance() == 0,
                "a lost journal deletion after receipt publication cannot replace a subsequently spent balance");
        }
        else if (scenario is "round-trip" or "preview")
        {
            check(!failed && Balance() == 10 && File.Exists(receipt) && Clean(), $"{scenario}: A-B-A publishes only A's result");
        }
        else
        {
            if (scenario == "obstructed" || beforeCommit) Directory.Delete(journal + ".tmp");
            check(failed && Balance() == (scenario == "concurrent-profile" ? 7 : 0) && Clean() &&
                !File.Exists(receipt) && !File.Exists(journal) && !Directory.EnumerateFiles(backups).Any(),
                $"{scenario}: pre-commit failure never publishes the private result or its backups");
            if (scenario == "concurrent-profile") return;
            if (beforeCommit)
            {
                // Recreate the dispatch-only disk state of a killed launcher.
                File.WriteAllBytes(journal, dispatch);
                Directory.CreateDirectory(staged);
                Directory.CreateDirectory(stagedSnapshot);
                File.WriteAllText(Path.Combine(staged, "profile.json"), """{"currencies":999}""");
                if (scenario == "restore-before-commit")
                {
                    File.Copy(character, Path.Combine(backups, "20990104-120000-000-restore.json"));
                    File.WriteAllText(character, """{"currencies":7}""");
                    now = Day(6);
                    check(await reject(() => Open().ImportAsync()) && Balance() == 7 && File.ReadAllBytes(journal).SequenceEqual(dispatch),
                        "a restore after staged dispatch keeps the pending owner and rejects stale input");
                    Capture(6);
                    await Open().ImportAsync();
                    check(imports.SequenceEqual(new[] { 3, 6 }) && Balance() == 17 && Clean() && !File.Exists(journal),
                        "a fresh capture can merge with a restore after interrupted staged dispatch");
                    return;
                }
                await Open().ImportAsync();
                check(imports.Count == 2 && Balance() == 10 && Clean(), "restart discards an uncommitted orphan and publishes only the fresh staged result");
            }
        }
        if (File.Exists(receipt))
        {
            File.WriteAllText(character, spent);
            var count = imports.Count;
            await Open().ImportAsync();
            check(imports.Count == count && Balance() == 0, $"{scenario}: A never refills spent credits");
        }
        var order = DateTime.UtcNow;
        var backdated = Path.Combine(backups, "20990103-120000-000-restore.json");
        File.WriteAllText(backdated, spent);
        File.SetLastWriteTimeUtc(backdated, order.AddMinutes(2));
        now = Day(6);
        Capture(4);
        File.SetLastWriteTimeUtc(seal, order.AddMinutes(3));
        await Open().ImportAsync();
        check(Balance() == 100 && imports.Count(d => d == 4) == 1 && Clean(), $"{scenario}: rewritten January 4 B is consumed for the first time");
        File.WriteAllText(character, spent);
        await Open().ImportAsync();
        check(Balance() == 0 && imports.Count(d => d == 4) == 1, $"{scenario}: rewritten B cannot double-credit after a backdated restore");
    }

    static async Task AccountLifecycleTests(string install, Action<bool, string> check, Func<Func<Task>, Task<bool>> reject)
    {
        var folder = Path.Combine(install, "profiles", "default"); Directory.CreateDirectory(folder);
        var snapshot = Path.Combine(install, "account-snapshot", "default"); Directory.CreateDirectory(snapshot);
        File.WriteAllText(Path.Combine(folder, "profile.json"), "{\"revision\":0}");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), "{\"progression\":true}");
        File.WriteAllText(Path.Combine(snapshot, "real-inventory.json"), "{\"items\":[]}");
        File.WriteAllText(Path.Combine(snapshot, "progression.json"), "{\"experience\":1000}");
        void Capture(int account, DateTimeOffset utc) => File.WriteAllText(Path.Combine(snapshot, "seal.json"),
            JsonSerializer.Serialize(new { steamAccount = account.ToString(), capturedUtc = utc }));
        // These are isolated launcher fixtures with an injected verifier, never snapshots accepted by the real backend.
        var captureTime = DateTimeOffset.UtcNow.AddDays(-1);
        Capture(1, captureTime);
        int imports = 0; bool failBeforeCommit = false;
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct)
        {
            if (args[1] == "import-preview") return Task.FromResult("{\"categories\":{\"level\":{\"vanilla\":\"1,000 XP\"}}}");
            if (failBeforeCommit) throw new IOException("Fixture failure before commit");
            imports++;
            File.WriteAllText(Path.Combine(args[2], "profile.json"), JsonSerializer.Serialize(new { revision = imports }));
            return Task.FromResult("fixture import committed");
        }
        var account = new HellForgeAccount(install, Backend);
        await account.ImportAsync();
        var originalProfile = File.ReadAllText(Path.Combine(folder, "profile.json"));
        Capture(2, captureTime);
        check(await reject(() => account.ImportAsync()) && imports == 1 && File.ReadAllText(Path.Combine(folder, "profile.json")) == originalProfile,
            "a valid capture for another account cannot merge into the existing account character");
        Capture(1, captureTime);

        await Task.Delay(15).ConfigureAwait(false); // official backup names have millisecond resolution
        var restored = DateTimeOffset.UtcNow;
        var backups = Directory.CreateDirectory(Path.Combine(folder, "backups")).FullName;
        File.WriteAllText(Path.Combine(backups, restored.UtcDateTime.ToString("yyyyMMdd-HHmmss-fff") + "-restore.json"), originalProfile);
        File.WriteAllText(Path.Combine(folder, "profile.json"), "{\"revision\":0}");
        check(await reject(async () => { await account.ReadAsync(); }),
            "restoring a pre-import profile cannot reuse the stale Imported receipt without a fresh capture");
        Capture(1, DateTimeOffset.UtcNow.AddSeconds(1));
        await account.ImportAsync();

        Capture(1, DateTimeOffset.UtcNow.AddSeconds(2));
        var receiptPath = Path.Combine(folder, "clonedivers-account-import.json");
        Directory.CreateDirectory(receiptPath + ".tmp"); // block bookkeeping, not the backend's profile commit
        var before = imports;
        check(await reject(() => account.ImportAsync()) && imports == before + 1, "a receipt write failure is detected after the successful official profile commit");
        Directory.Delete(receiptPath + ".tmp");
        var committedProfile = File.ReadAllText(Path.Combine(folder, "profile.json"));
        var committedSeal = File.ReadAllText(Path.Combine(snapshot, "seal.json"));
        await account.ImportAsync();
        check(imports == before + 1 && File.ReadAllText(Path.Combine(folder, "profile.json")) == committedProfile && (await account.ReadAsync()).Imported,
            "retry after a receipt write failure finishes bookkeeping without replaying the account import");
        Capture(1, DateTimeOffset.UtcNow.AddSeconds(3));
        failBeforeCommit = true;
        var settings = File.ReadAllText(Path.Combine(folder, "account-import.json"));
        check(await reject(() => account.ImportAsync()) && File.ReadAllText(Path.Combine(folder, "account-import.json")) == settings,
            "a pre-commit backend failure restores import choices and remains recoverable without changing progression");
        failBeforeCommit = false;
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), committedSeal);
        var boundReceipt = File.ReadAllText(receiptPath);
        var legacy = System.Text.Json.Nodes.JsonNode.Parse(boundReceipt)!.AsObject();
        legacy["policy"] = "one-way-v1"; legacy.Remove("account");
        var legacyText = legacy.ToJsonString();
        File.WriteAllText(receiptPath, legacyText);
        check((await account.ReadAsync()).Imported && File.ReadAllText(receiptPath) == legacyText,
            "reading a legacy receipt for its original verified capture is compatible and read-only");
        before = imports;
        await account.BindLegacyReceiptAsync();
        using (var linked = JsonDocument.Parse(File.ReadAllText(receiptPath)))
            check(linked.RootElement.GetProperty("policy").GetString() == "one-way-v1" && FileSafety.IsSha256(linked.RootElement.GetProperty("account").GetString()) &&
                File.ReadAllText(receiptPath + ".v1.bak") == legacyText && imports == before && File.ReadAllText(Path.Combine(folder, "profile.json")) == committedProfile,
                "linking the original legacy receipt preserves a backup and profile without replaying the import");
        boundReceipt = File.ReadAllText(receiptPath);
        File.WriteAllText(receiptPath, legacyText);
        Capture(2, DateTimeOffset.UtcNow);
        check(await reject(() => account.BindLegacyReceiptAsync()) && imports == before && File.ReadAllText(receiptPath) == legacyText,
            "an old receipt cannot be linked to a different newly verified capture");
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), committedSeal);
        File.WriteAllText(receiptPath, boundReceipt);
        var savedProfile = Path.Combine(folder, "profile.saved");
        File.Move(Path.Combine(folder, "profile.json"), savedProfile);
        check(await reject(() => account.ImportAsync()) && imports == before && !File.Exists(Path.Combine(folder, "profile.json")),
            "a missing imported profile is not silently replaced with a new starter during import");
        File.Move(savedProfile, Path.Combine(folder, "profile.json"));
        var pendingPath = Path.Combine(folder, "clonedivers-account-import.pending.json");
        File.WriteAllText(pendingPath, JsonSerializer.Serialize(new { Phase = "started", Receipt = JsonSerializer.Deserialize<JsonElement>(boundReceipt), BeforeProfileHash = "fixture" }));
        check(await reject(() => account.ImportAsync()) && imports == before,
            "an interrupted import with an unknown commit outcome is not replayed automatically");
        await Task.Delay(15).ConfigureAwait(false);
        var recoveryTime = DateTimeOffset.UtcNow;
        File.WriteAllText(Path.Combine(backups, recoveryTime.UtcDateTime.ToString("yyyyMMdd-HHmmss-fff") + "-restore.json"), committedProfile);
        File.WriteAllText(Path.Combine(folder, "profile.json"), "{\"revision\":0}");
        // The replacement must be later than both the restore and the consumed seal (+2s above).
        recoveryTime = recoveryTime.AddSeconds(3);
        Capture(1, recoveryTime.AddSeconds(1));
        account = new HellForgeAccount(install, Backend) { UtcNow = () => recoveryTime.AddSeconds(2) };
        File.SetLastWriteTimeUtc(Path.Combine(snapshot, "seal.json"), recoveryTime.UtcDateTime);
        await account.ImportAsync();
        check(imports == before + 1 && (await account.ReadAsync()).Imported && !File.Exists(pendingPath),
            "a reviewed official restore followed by a fresh same-account capture recovers an interrupted import without deleting bookkeeping by hand");
        var settled = File.ReadAllText(receiptPath); // a lost journal delete leaves a committed journal beside its saved receipt
        File.WriteAllText(pendingPath, JsonSerializer.Serialize(new { Phase = "committed", Receipt = JsonSerializer.Deserialize<JsonElement>(settled), BeforeProfileHash = "fixture" }));
        Capture(1, recoveryTime.AddSeconds(2)); before = imports;
        var forward = await account.ReadAsync(); await account.ImportAsync();
        check(forward.Captured && !forward.Imported && imports == before + 1 && (await account.ReadAsync()).Imported && !File.Exists(pendingPath),
            "a committed journal left beside its saved receipt does not block a later sync, which merges forward once");
        var unsaved = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(receiptPath))!.AsObject();
        unsaved["capture"] = new string('a', 64); unsaved["importedUtc"] = DateTimeOffset.UtcNow;
        unsaved["capturedUtc"] = recoveryTime.AddMilliseconds(2500);
        var unsavedText = unsaved.ToJsonString();
        File.WriteAllText(pendingPath, JsonSerializer.Serialize(new { Phase = "committed", Receipt = JsonSerializer.Deserialize<JsonElement>(unsavedText), BeforeProfileHash = "fixture" }));
        Capture(1, recoveryTime.AddSeconds(3)); before = imports;
        var unfinished = await account.ReadAsync(); await account.ImportAsync();
        using (var finished = JsonDocument.Parse(File.ReadAllText(receiptPath)))
            check(unfinished.Captured && !unfinished.Imported && imports == before && !File.Exists(pendingPath) && finished.RootElement.GetProperty("capture").GetString() == new string('a', 64),
                "a committed import whose capture changed before its receipt was saved finishes bookkeeping without replaying the import");
        await account.ImportAsync();
        check(imports == before + 1 && (await account.ReadAsync()).Imported, "the newer capture then merges forward over the finished import");

        // Fail before policy publication and before the import backend can run.
        Capture(1, recoveryTime.AddSeconds(4)); before = imports;
        var policyPath = Path.Combine(folder, "account-import.json");
        var priorPolicy = File.ReadAllBytes(policyPath);
        var priorReceipt = File.ReadAllBytes(receiptPath);
        var priorProfile = File.ReadAllBytes(Path.Combine(folder, "profile.json"));
        Directory.CreateDirectory(policyPath + ".tmp");
        bool stagingFailed;
        try { stagingFailed = await reject(() => account.ImportAsync()); }
        finally { Directory.Delete(policyPath + ".tmp"); }
        check(stagingFailed && imports == before && File.ReadAllBytes(policyPath).SequenceEqual(priorPolicy) &&
              File.ReadAllBytes(receiptPath).SequenceEqual(priorReceipt) &&
              File.ReadAllBytes(Path.Combine(folder, "profile.json")).SequenceEqual(priorProfile),
            "blocked policy staging leaves the previous policy, receipt and character intact");
        check(!account.HasPendingJournal(), "policy staging failure leaves no uncertain import journal");
        check(!await reject(() => account.ImportAsync()) && !await reject(() => account.ImportAsync()) &&
              imports == before + 1 && (await account.ReadAsync()).Imported,
            "retry after policy staging recovers without a profile restore and imports exactly once");
    }

    static async Task AccountProcessLifetimeTests(string root, Action<bool, string> check)
    {
        async Task<int> WaitForPid(string path)
        {
            for (var i = 0; i < 300; i++)
            {
                try { if (File.Exists(path) && int.TryParse(await File.ReadAllTextAsync(path), out var pid)) return pid; }
                catch (IOException) { /* The fixture is still publishing its PID. */ }
                await Task.Delay(10);
            }
            throw new IOException("Backend fixture did not start.");
        }
        bool Exited(int pid)
        {
            try { using var child = Process.GetProcessById(pid); return child.HasExited; }
            catch (ArgumentException) { return true; }
        }
        var cancelledPid = Path.Combine(root, "cancelled-preview.pid");
        var cancelStart = PipeFixtureStart("--hellforge-preview-wait");
        cancelStart.Environment["CLONEDIVERS_TEST_BACKEND_PID_FILE"] = cancelledPid;
        using var cancel = new CancellationTokenSource();
        var cancelled = HellForgeAccount.RunBackendProcessAsync(cancelStart, false, cancel.Token);
        var pid = await WaitForPid(cancelledPid);
        cancel.Cancel();
        bool cancelledCorrectly = false;
        try { await cancelled; } catch (OperationCanceledException) { cancelledCorrectly = true; }
        check(cancelledCorrectly && Exited(pid), "closing a launcher cancels its read-only account preview and leaves no owned preview process");

        var timeoutPid = Path.Combine(root, "timed-out-preview.pid");
        var timeoutStart = PipeFixtureStart("--hellforge-preview-wait");
        timeoutStart.Environment["CLONEDIVERS_TEST_BACKEND_PID_FILE"] = timeoutPid;
        bool timedOut = false;
        try { await HellForgeAccount.RunBackendProcessAsync(timeoutStart, false, CancellationToken.None, TimeSpan.FromSeconds(1)); }
        catch (TimeoutException) { timedOut = true; }
        check(timedOut && Exited(await WaitForPid(timeoutPid)), "a stalled account preview reaches its deadline and cleans up only its own process");

        var commitPid = Path.Combine(root, "finishing-import.pid");
        var commitStart = PipeFixtureStart("--hellforge-import-finish");
        commitStart.Environment["CLONEDIVERS_TEST_BACKEND_PID_FILE"] = commitPid;
        using var commitCancel = new CancellationTokenSource();
        var committing = HellForgeAccount.RunBackendProcessAsync(commitStart, true, commitCancel.Token);
        pid = await WaitForPid(commitPid);
        commitCancel.Cancel();
        check((await committing).Contains("fixture completed") && Exited(pid), "an import already committing finishes rather than being killed by launcher cancellation");
        bool diagnostic = false;
        try { await HellForgeAccount.RunBackendProcessAsync(PipeFixtureStart("--hellforge-pipe-error"), false, CancellationToken.None); }
        catch (InvalidDataException error) { diagnostic = error.Message.Contains("fixture failure"); }
        check(diagnostic, "bounded account review preserves official backend failure diagnostics");
        foreach (var mode in new[] { "output", "errors" })
        {
            var probe = Path.Combine(root, "oversized-preview-" + mode + ".pid");
            var start = PipeFixtureStart("--hellforge-preview-" + mode);
            start.Environment["CLONEDIVERS_TEST_BACKEND_PID_FILE"] = probe;
            bool oversized = false; var clock = Stopwatch.StartNew();
            try { await HellForgeAccount.RunBackendProcessAsync(start, false, CancellationToken.None); }
            catch (InvalidDataException error) { oversized = error.Message.Contains("oversized"); }
            check(oversized && Exited(await WaitForPid(probe)) && clock.Elapsed < TimeSpan.FromSeconds(8),
                "oversized read-only account " + mode + " stops its owned preview and cannot become verified input");
        }
        foreach (var mode in new[] { "output", "errors" })
        {
            var probe = Path.Combine(root, "noisy-commit-" + mode + ".pid");
            var complete = probe + ".complete";
            var start = PipeFixtureStart("--hellforge-commit-" + mode);
            start.Environment["CLONEDIVERS_TEST_BACKEND_PID_FILE"] = probe;
            start.Environment["CLONEDIVERS_TEST_BACKEND_COMMIT_FILE"] = complete;
            using var stopped = new CancellationTokenSource();
            var commit = HellForgeAccount.RunBackendProcessAsync(start, true, stopped.Token);
            int committingPid = await WaitForPid(probe); stopped.Cancel();
            var response = await commit;
            check(File.Exists(complete) && Exited(committingPid) && response.Contains("truncated after successful import"),
                "noisy committing account " + mode + " finishes naturally despite cancellation and keeps its successful exit");
            check(response.Length <= 1024 * 1024 + 128, "committing account " + mode + " retains bounded diagnostics while draining excess");
        }
        bool failedCommit = false;
        try { await HellForgeAccount.RunBackendProcessAsync(PipeFixtureStart("--hellforge-commit-failure"), true, CancellationToken.None); }
        catch (InvalidDataException error) { failedCommit = error.Message.Contains("fixture backend refused"); }
        check(failedCommit, "truncated diagnostics cannot turn a nonzero account-import exit into success");
        var heldClock = Stopwatch.StartNew();
        var held = await HellForgeAccount.RunBackendProcessAsync(PipeFixtureStart("--hellforge-pipe-parent"), true, CancellationToken.None);
        using var heldJson = JsonDocument.Parse(held.Split('\n')[0]);
        using var independent = Process.GetProcessById(heldJson.RootElement.GetProperty("pid").GetInt32());
        try
        {
            check(held.Contains("truncated after successful import") && heldClock.Elapsed < TimeSpan.FromSeconds(8),
                "an exit0 commit does not wait for inherited diagnostic pipe EOF or lose its successful outcome");
            check(!independent.HasExited, "post-commit diagnostic cleanup leaves independent descendants running");
        }
        finally { if (!independent.HasExited) { independent.Kill(); await independent.WaitForExitAsync(); } }
        await SingleWizardAndV2Tests(root, check);
    }

    static async Task SingleFileDeltaVerification(string area, Action<bool, string> check)
    {
        var folder = Path.Combine(area, "installed-delta");
        var stamp = Path.Combine(area, "delta-cache.json");
        var selection = new HellForgePack.Selection("clonedivers", "lighter", "delta", HellForgePack.SupportedBuild,
            new string('b', 64), new(), []);
        var sources = new Dictionary<string, string>();
        for (int i = 1; i <= 3; i++)
        {
            var payload = Enumerable.Repeat((byte)i, 4096).ToArray();
            var sha = Convert.ToHexString(SHA256.HashData(payload)).ToLowerInvariant();
            var source = Path.Combine(area, $"fixture-{i}");
            File.WriteAllBytes(source, payload);
            sources.Add(sha, source);
            selection.Files.Add(new PackFile { Name = $"{i:x16}.patch_0", Size = payload.Length, Sha256 = sha });
        }
        await HellForgePack.ExportAsync(new(selection, folder, sources), false);
        PackArtifactEngine.ClearReadOnlyInDirectory(folder);
        var aged = DateTime.UtcNow.AddMinutes(-10);
        var paths = selection.Files.Select(f => Path.Combine(folder, f.Name)).ToArray();
        foreach (var path in paths) { File.SetCreationTimeUtc(path, aged); File.SetLastWriteTimeUtc(path, aged); }
        int reads = 0;
        long bytes = 0;
        async Task Verify(int expected, Action? afterRead = null)
        {
            reads = 0; bytes = 0;
            await HellForgePack.VerifyInstalledAsync(folder, selection, stamp, null, default, payloadRead: (_, size) =>
            {
                Interlocked.Increment(ref reads);
                Interlocked.Add(ref bytes, size);
                afterRead?.Invoke();
            });
            check(reads == expected && bytes == expected * 4096, $"delta verification: {reads} payload reads, {bytes} bytes hashed (expected {expected} reads)");
        }
        await Verify(3);
        await Verify(0);
        var target = paths[1];
        File.Copy(sources[selection.Files[1].Sha256], target, true);
        File.SetCreationTimeUtc(target, aged.AddSeconds(10));
        File.SetLastWriteTimeUtc(target, aged.AddSeconds(10));
        await Verify(3); // external replacement invalidates the entire installed layout
        await Verify(0);
        var prior = File.ReadAllText(stamp);
        var creation = File.GetCreationTimeUtc(paths[0]);
        var modified = File.GetLastWriteTimeUtc(paths[0]);
        File.WriteAllBytes(paths[0], new byte[4096]);
        File.SetLastWriteTimeUtc(paths[0], modified);
        File.SetLastWriteTimeUtc(target, aged.AddSeconds(20));
        check(File.GetCreationTimeUtc(paths[0]) == creation && File.GetLastWriteTimeUtc(paths[0]) == modified &&
            new FileInfo(paths[0]).Length == 4096, "metadata-preserving corruption keeps the aged artifact's original stamps");
        await Reject("metadata-preserving corruption alongside a normal change to another artifact");
        File.Copy(sources[selection.Files[0].Sha256], paths[0], true);
        File.SetCreationTimeUtc(paths[0], creation);
        File.SetLastWriteTimeUtc(paths[0], modified);
        File.SetLastWriteTimeUtc(target, DateTime.UtcNow.AddMinutes(1));
        await Verify(3);
        await Verify(1); // only the racy file on a known, unchanged layout
        await Verify(1);
        prior = File.ReadAllText(stamp);
        async Task Reject(string reason, Action? change = null)
        {
            bool refused = false;
            try { await Verify(-1, change); } catch (InvalidDataException) { refused = true; }
            check(refused && File.ReadAllText(stamp) == prior, "no stamp publication after " + reason);
        }
        var extra = Path.Combine(folder, "unexpected");
        File.WriteAllText(extra, "extra");
        await Reject("unexpected file");
        File.Delete(extra);
        await Reject("concurrent replacement of a warm file", () =>
        {
            File.WriteAllBytes(paths[0], new byte[4096]);
            File.SetLastWriteTimeUtc(paths[0], aged.AddSeconds(30));
        });
        await Reject("same-length corruption");
    }

    static async Task SingleWizardAndV2Tests(string area, Action<bool, string> check)
    {
        // F2: Detect skips unsupported HellForge versions and picks supported ones; SeparateDefaultRoot avoids overwriting occupied DefaultRoot.
        var badDir = Path.Combine(area, "detect-bad");
        var goodDir = Path.Combine(area, "detect-good");
        foreach (var d in new[] { badDir, goodDir })
        {
            Directory.CreateDirectory(Path.Combine(d, "app", "cli"));
            File.WriteAllText(Path.Combine(d, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
            File.WriteAllText(Path.Combine(d, "HellForge.exe"), "fixture");
            File.WriteAllText(Path.Combine(d, "app", "cli", "HellForge.Cli.exe"), "fixture");
        }
        File.WriteAllText(Path.Combine(badDir, "app", "app-build.json"), """{"version":"0.5.0-alpha","engine":"0.2.0"}""");
        File.WriteAllText(Path.Combine(goodDir, "app", "app-build.json"), JsonSerializer.Serialize(new { version = HellForgeRelease.Version, engine = HellForgeRelease.Engine }));
        check(HellForgeClient.Detect([badDir]) == null && HellForgeClient.Detect([badDir, goodDir]) == goodDir,
            "Detect rejects unsupported HellForge versions while adopting supported installations");

        // F3 / F10 / F11 / F15: 4-step Single Wizard keeps Step 3 sync mandatory, handles F10 cleanup, and caps QR height to WorkingArea.
        Exception? uiFailure = null;
        var wizardThread = new Thread(() => {
            try
            {
                const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
                using var wiz = new HellForgeSetupForm(preview: true, preferences: new HellForgePreferences { Mode = "clonedivers", Texture = "reduced512", EnemySkin = "mixed-droids" });
                wiz.Show(); Application.DoEvents();
                var pills = (Label[])typeof(HellForgeSetupForm).GetField("stepPills", flags)!.GetValue(wiz)!;
                var nextBtn = (Button)typeof(HellForgeSetupForm).GetField("next", flags)!.GetValue(wiz)!;
                check(pills.Select(p => p.Text).SequenceEqual(["1. Preflight Check", "2. Forge & Game Copy", "3. Steam Account Sync", "4. Pack & Ready"]),
                    "Single Wizard exposes clear 4-step progress pills");
                var stepEnum = typeof(HellForgeSetupForm).GetNestedType("WizardStep", BindingFlags.NonPublic)!;
                typeof(HellForgeSetupForm).GetField("step", flags)!.SetValue(wiz, Enum.Parse(stepEnum, "AccountSync"));
                typeof(HellForgeSetupForm).GetField("captureBlock", flags)!.SetValue(wiz, "Account sync cleanup is pending");
                typeof(HellForgeSetupForm).GetMethod("UpdateView", flags)!.Invoke(wiz, null); Application.DoEvents();
                var allButtons = wiz.Controls.Cast<Control>().SelectMany(c => c.Controls.Cast<Control>().SelectMany(x => x.Controls.Cast<Control>().Prepend(x)).Prepend(c)).OfType<Button>().ToList();
                check(nextBtn.Text == "OPEN HELLFORGE TO CLEAN UP" && !allButtons.Any(b => b.Text.Contains("Skip", StringComparison.OrdinalIgnoreCase) || b.Text.Contains("Fresh", StringComparison.OrdinalIgnoreCase)),
                    "Single Wizard Step 3 stays mandatory without Skip/Fresh bypass and offers OPEN HELLFORGE TO CLEAN UP");
                var tallQr = new Bitmap(300, 1200);
                typeof(HellForgeSetupForm).GetMethod("SetApproval", flags)!.Invoke(wiz, [tallQr]); Application.DoEvents();
                check(wiz.Height <= (Screen.FromControl(wiz)?.WorkingArea.Height ?? 1080),
                    "Setup wizard QR approval caps window height to screen WorkingArea");
                wiz.Close();
            }
            catch (Exception e) { uiFailure = e; }
        });
        wizardThread.SetApartmentState(ApartmentState.STA); wizardThread.Start(); wizardThread.Join();
        if (uiFailure != null) throw new InvalidOperationException("Single Wizard UI check failed.", uiFailure);

        // F7 & F8 & v2.0 backwards compat: export progress, launch verification, cache invalidation and symlink rejection.
        var packArea = Path.Combine(area, "pack-f7-f8");
        var packOut = Path.Combine(packArea, "export");
        var srcFile = Path.Combine(packArea, "src.patch_0");
        Directory.CreateDirectory(packArea);
        using (ModeRollbackTests.SnapshotScope.Journaled())
            await SingleFileDeltaVerification(packArea, check);
        var payload = new byte[4096];
        Random.Shared.NextBytes(payload);
        File.WriteAllBytes(srcFile, payload);
        var sha = Convert.ToHexString(SHA256.HashData(payload)).ToLowerInvariant();
        var sel = new HellForgePack.Selection("clonedivers", "lighter", "test-v2", HellForgePack.SupportedBuild, new string('b', 64),
            new() { ["droids"] = true, ["covenant"] = false }, [new PackFile { Name = "aaaa0000bbbb1111.patch_0", Size = payload.Length, Sha256 = sha }]);
        var plan = new HellForgePack.Plan(sel, packOut, new() { [sha] = srcFile });
        long lastDone = 0, lastTotal = 0;
        var byteProgress = new SyncProgress<(long Done, long Total)>(p => { lastDone = p.Done; lastTotal = p.Total; });
        await HellForgePack.ExportAsync(plan, false, null, default, byteProgress);
        var verifyCache = Path.Combine(packArea, "verify-cache.json");
        var installedPatch = Path.Combine(packOut, "aaaa0000bbbb1111.patch_0");
        PackArtifactEngine.ClearReadOnlyIfPresent(installedPatch);
        File.SetLastWriteTimeUtc(installedPatch, DateTime.UtcNow.AddMinutes(-5));
        await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache);
        check(File.Exists(verifyCache), "VerifyForLaunchAsync records a verified mtime+size receipt");
        long verifyDone = 0;
        var verifyProgress = new SyncProgress<(long Done, long Total)>(p => verifyDone = p.Done);
        await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache, verifyProgress);
        check(verifyDone == payload.Length && lastDone == payload.Length && lastTotal == payload.Length,
            "ExportAsync and VerifyForLaunchAsync report the full byte count");
        // Changing file bytes without updating size, while keeping old mtime vs changing mtime should catch tampering when mtime or ctime changes.
        var corrupted = new byte[payload.Length];
        File.WriteAllBytes(installedPatch, corrupted);
        bool caughtCorruption = false;
        try { await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache); } catch (InvalidDataException) { caughtCorruption = true; }
        check(caughtCorruption, "VerifyForLaunchAsync catches modified file timestamps and rejects corrupted pack bytes");
        // Restore valid bytes and refresh verify-cache, then replace the file while forging LastWriteTimeUtc back to the cached value (CreationTimeUtc differs).
        File.WriteAllBytes(installedPatch, payload);
        var settledTime = DateTime.UtcNow.AddMinutes(-10);
        File.SetCreationTimeUtc(installedPatch, settledTime);
        File.SetLastWriteTimeUtc(installedPatch, settledTime);
        await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache);
        if (OperatingSystem.IsWindows())
        {
            using var noJournal = new ModeRollbackTests.SnapshotScope((_, file) => file with { Usn = 0 });
            await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache);
            check(!await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache), "VerifyForLaunchAsync never returns warm on a journal-free Windows volume");
        }
        using (ModeRollbackTests.SnapshotScope.Journaled())
        {
            await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache);
            check(await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache), "VerifyForLaunchAsync fast-skips when size, file times and journaled identity match");
        }
        File.Delete(installedPatch);
        File.WriteAllBytes(installedPatch, corrupted);
        File.SetCreationTimeUtc(installedPatch, settledTime.AddSeconds(5));
        File.SetLastWriteTimeUtc(installedPatch, settledTime);
        bool caughtForgedMtime = false;
        try { await HellForgePack.VerifyForLaunchAsync(packOut, sel, verifyCache); } catch (InvalidDataException) { caughtForgedMtime = true; }
        check(caughtForgedMtime, "VerifyForLaunchAsync detects CreationTimeUtc change even when LastWriteTimeUtc and size are preserved");
        var v2Reduced = HellForgePack.PinnedSelection("clonedivers", "reduced512", new Dictionary<string, bool> { ["droids"] = true, ["covenant"] = false, ["mixed-droids"] = true });
        check(v2Reduced.Version == "2026.12.26-r55" && v2Reduced.Texture == "reduced512" && v2Reduced.Options["mixed-droids"] && v2Reduced.Options["droids"] && v2Reduced.Files.Count == 183,
            "reduced512 and 80/20 mixed-droids resolve natively against Clones r55");
        var r19Compat = HellForgePack.ResolveSelection(ReadTestManifestForCompat("Clonedivers.Tests.Clones.R19.Manifest.json"), null, "clonedivers", "reduced512",
            new Dictionary<string, bool> { ["droids"] = true, ["covenant"] = false, ["mixed-droids"] = true });
        var r47Compat = HellForgePack.ResolveSelection(ReadTestManifestForCompat("Clonedivers.Tests.Empire.R47.Manifest.json"),
            ReadTestManifestForCompat("Clonedivers.Tests.Empire.R47.Lighter.Manifest.json"), "empire", "reduced512",
            new Dictionary<string, bool> { ["droids"] = true, ["covenant"] = true, ["mixed-droids"] = true });
        check(r19Compat.Version == "2026.09.27-r19" && r19Compat.Texture == "lighter" && !r19Compat.Options.ContainsKey("mixed-droids") && r19Compat.Options["droids"] &&
            r47Compat.Version == "2026.11.09-r47" && r47Compat.Texture == "lighter" && !r47Compat.Options.ContainsKey("mixed-droids") && r47Compat.Options["droids"] && !r47Compat.Options["covenant"],
            "ResolveSelection preserves backwards-compatible reduced512, mixed-droids, and Empire covenant fallback on r19 and r47 manifests");
        static byte[] ReadTestManifestForCompat(string name)
        {
            using var stream = typeof(HellForgeTests).Assembly.GetManifestResourceStream(name)!;
            using var mem = new MemoryStream(); stream.CopyTo(mem); return mem.ToArray();
        }
        await CoopFlightRecorderTests(area, check);
    }

    static async Task CoopFlightRecorderTests(string root, Action<bool, string> check)
    {
        const string completed = "\"completedUtc\":\"2026-11-29T11:21:33Z\"";
        const string shipJoinFr =
            "04:17:43.960 [clonedivers.clean-exit] clean-exit flight_recorder: trig=watchdog_freeze(3006ms,+0x624D99) ph=PSw1,J,p2 gt=4120 t=8840 g=0 bc=RL(S>J)-820ms|HS(N>R)-820ms|PR(1>2)-810ms|ST(SH>PS)-790ms|FZ(PS)-0ms@t8840";
        const string hostDropFr =
            "clean-exit flight_recorder: trig=lobby_drop ph=MN,S,p1 gt=5100 t=5100 g=sg4,po2,cl1,bk1 bc=RL(J>S)-2ms|HS(R>N)-2ms|PR(3>1)-1ms|WL(3>0)-1ms|DR(B)-0ms";
        const string hostFaultFr =
            "clean-exit flight_recorder: trig=fault(AV,+0x626296) ph=MN,S,p1 gt=5100 t=6212 g=sg4,po2,cl1,bk1 bc=RL(J>S)-412ms|HS(R>N)-412ms|PR(3>1)-411ms|DR(B)-410ms|FL(AV)-0ms@t6212";

        check(CrashTriage.IsRelevantDiagnosticLine(shipJoinFr) && CrashTriage.IsRelevantDiagnosticLine(hostDropFr),
            "flight_recorder: lines are recognized directly as high-signal diagnostic markers");

        // 1. Flight recorder alone is uploadable (not a tail fallback) and survives 12 trailing error/stack lines in chronological order.
        var noisyErrors = new List<string> { "info: routine boot", shipJoinFr };
        for (int i = 0; i < 12; i++) noisyErrors.Add($"error: teardown cascade #{i}");
        var selectedFromErrors = CrashTriage.SelectDiagnosticLines(noisyErrors, maxLines: 8, allowFallback: false);
        check(selectedFromErrors.Count == 8 && selectedFromErrors[0] == shipJoinFr &&
              selectedFromErrors[^1] == "error: teardown cascade #11",
            "SelectDiagnosticLines preserves the latest flight_recorder: line ahead of 7 newest trailing errors");

        var stackFlood = new List<string> { hostDropFr, "11:20:59.076 crash: c0000005 on thread 1 at helldivers2.exe+0x626296" };
        for (int f = 0; f < 10; f++) stackFlood.Add($"  #{f} helldivers2.exe+0x62{f:x4}");
        var selectedFromFrames = CrashTriage.SelectDiagnosticLines(stackFlood, maxLines: 8, allowFallback: false);
        check(selectedFromFrames.Count == 8 && selectedFromFrames[0] == hostDropFr &&
              selectedFromFrames[1].Contains("crash: c0000005", StringComparison.Ordinal) &&
              selectedFromFrames[2].Contains("#0 ", StringComparison.Ordinal),
            "SelectDiagnosticLines evicts the deepest stack frame rather than orphaning frames when retaining flight_recorder:");

        // 2. #49/#52 ship-join freeze recorded in per-mod mod-clonedivers.clean-exit.log reaches /crash upload payload.
        var install49 = Path.Combine(root, Guid.NewGuid().ToString("N"));
        var run49Id = Guid.NewGuid().ToString("N");
        var run49 = Path.Combine(install49, "logs", "sessions", run49Id);
        Directory.CreateDirectory(run49);
        File.WriteAllText(Path.Combine(run49, "result.json"),
            "{\"runId\":\"" + run49Id + "\",\"gamePid\":4120,\"startedUtc\":\"2026-11-29T04:10:00Z\",\"completedUtc\":\"2026-11-29T04:17:46Z\",\"exitCode\":0,\"gameExitCode\":\"0x00000001\"}");
        File.WriteAllText(Path.Combine(run49, "modloader.log"), "04:10:01.000 [hellforge] loaded 14 mods\n");
        File.WriteAllText(Path.Combine(run49, "mod-clonedivers.clean-exit.log"), shipJoinFr + "\n");
        var status49 = await new HellForgeClient(install49, new FakeCommands(install49) { LastRun = run49 }).StatusAsync();
        var triage49 = CrashTriage.AnalyzeLastSession(install49, status49);
        var sessMeta = new SquadSessionReport(Player: "Trooper", LauncherVersion: "2.6.1", ExitCode: 1, Mode: "clonedivers", PerfTier: "balanced");
        var upload49 = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(sessMeta, triage49));
        check(triage49.Kind == CrashKind.UnexpectedCrash && triage49.ShouldUploadCrash &&
              upload49.LogTail != null && upload49.LogTail.Contains("flight_recorder: trig=watchdog_freeze(3006ms,+0x624D99)", StringComparison.Ordinal) &&
              upload49.LogTail.Contains("FZ(PS)-0ms@t8840", StringComparison.Ordinal),
            "#49/#52 ship-join freeze flight_recorder: from mod-clonedivers.clean-exit.log survives untruncated into /crash logTail");

        // 3. #50/#53 host-departure crash recorded in clean-exit.journal correlates strictly by canonical PID + session window,
        // deduplicates identical mod-log + clean-exit.log summaries, and scrubs any injected PII.
        var install53 = Path.Combine(root, Guid.NewGuid().ToString("N"));
        var run53Id = Guid.NewGuid().ToString("N");
        var run53 = Path.Combine(install53, "logs", "sessions", run53Id);
        Directory.CreateDirectory(run53);
        File.WriteAllText(Path.Combine(run53, "result.json"), JsonSerializer.Serialize(new
        {
            runId = run53Id,
            gamePid = 5100,
            startedUtc = "2026-11-29T11:15:00Z",
            completedUtc = "2026-11-29T11:21:00Z",
            exitCode = 0,
            gameExitCode = "0xC0000005"
        }));
        File.WriteAllText(Path.Combine(run53, "mod-clonedivers.clean-exit.log"), "11:20:58.500 " + hostDropFr + "\n");
        var guardDir53 = Directory.CreateDirectory(Path.Combine(install53, "userdata", "environment", "Local", "Clonedivers")).FullName;
        File.WriteAllText(Path.Combine(guardDir53, "clean-exit.log"),
            "2026-11-29T11:20:58.500Z pid=5100 " + hostDropFr + "\n" +
            "2026-11-29T11:20:58.500Z pid=05100 clean-exit flight_recorder: trig=fault(NONCANONICAL_PID) ph=MN\n" +
            "2026-11-29T11:20:58.500Z pid=9999 clean-exit flight_recorder: trig=fault(OTHER_PID) ph=MN\n" +
            "2026-11-29T10:00:00.000Z pid=5100 clean-exit flight_recorder: trig=fault(STALE_WINDOW) ph=MN\n");
        File.WriteAllText(Path.Combine(guardDir53, "clean-exit.journal"),
            "2026-11-29T11:20:59.012Z pid=5100 " + hostFaultFr +
            " C:\\Users\\AliceSecret\\AppData\\Local\\Temp 192.168.1.44 76561198012345678\n");
        var status53 = await new HellForgeClient(install53, new FakeCommands(install53) { LastRun = run53 }).StatusAsync();
        var triage53 = CrashTriage.AnalyzeLastSession(install53, status53);
        var upload53 = SquadReportClient.SanitizeCrashReport(SquadReportClient.BuildCrashReportFromSession(sessMeta, triage53));
        var scrubbedTail53 = upload53.LogTail ?? "";
        check(triage53.Kind == CrashKind.UnexpectedCrash && triage53.ShouldUploadCrash &&
              triage53.RelevantLogLines.Count(l => l.Contains("trig=lobby_drop", StringComparison.Ordinal)) == 1 &&
              triage53.RelevantLogLines.Any(l => l.Contains("trig=fault(AV,+0x626296)", StringComparison.Ordinal)) &&
              !triage53.RelevantLogLines.Any(l => l.Contains("NONCANONICAL_PID", StringComparison.Ordinal) ||
                                                  l.Contains("OTHER_PID", StringComparison.Ordinal) ||
                                                  l.Contains("STALE_WINDOW", StringComparison.Ordinal)),
            "#50/#53 journal flight_recorder: matches canonical gamePid and window while deduplicating identical lobby_drop lines");
        check(!scrubbedTail53.Contains("AliceSecret", StringComparison.OrdinalIgnoreCase) &&
              !scrubbedTail53.Contains("192.168.1.44", StringComparison.Ordinal) &&
              !scrubbedTail53.Contains("76561198012345678", StringComparison.Ordinal),
            "privacy scrubbing strips any injected user path, IPv4, or Steam64 ID from flight_recorder: lines");

        // 4. Recovered lobby_drop / watchdog_freeze followed by a clean exitCode==0 never turns a clean session into a crash.
        var cleanInstall = Path.Combine(root, Guid.NewGuid().ToString("N"));
        var cleanRun = Path.Combine(cleanInstall, "logs", "sessions", Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(cleanRun);
        File.WriteAllText(Path.Combine(cleanRun, "result.json"), "{" + completed + ",\"exitCode\":0}");
        File.WriteAllText(Path.Combine(cleanRun, "modloader.log"), hostDropFr + "\n" + shipJoinFr + "\n");
        var cleanStatus = await new HellForgeClient(cleanInstall, new FakeCommands(cleanInstall) { LastRun = cleanRun }).StatusAsync();
        var cleanTriage = CrashTriage.AnalyzeLastSession(cleanInstall, cleanStatus);
        check(cleanStatus.LastFailure == null && cleanStatus.LastNotice == null &&
              cleanTriage.Kind == CrashKind.Clean && !cleanTriage.ShouldUploadCrash,
            "recovered flight_recorder lobby_drop and watchdog_freeze stay CrashKind.Clean on exit 0");
    }

    sealed class SyncProgress<T>(Action<T> report) : IProgress<T> { public void Report(T value) => report(value); }

    sealed class FakeCommands(string root) : IHellForgeCommands
    {
        public List<string[]> Calls { get; } = [];
        public List<HellForgeMod> Mods { get; } = [new(HellForgeClient.DifficultyId, "Hell Forge Difficulty", false, Path.Combine(root, "mods", "difficulty"), ["bundled", "code"])];
        public bool Ready = true, Running, Multiplayer = true;
        public bool StopCompletes = true, StopRestoresCopy = true;
        public bool StopThrows;
        public Action? AfterStop;
        public bool CorruptChaosHash;
        public string? CorruptMod;
        public string StopAcknowledgement = "stopping";
        public string? LastStatus;
        public string? LastRun;
        public Dictionary<string, string> Profiles { get; } = new() { ["default"] = "starter" };
        public string Build = HellForgePack.SupportedBuild;
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            Calls.Add(args.ToArray());
            object result;
            switch (args[0])
            {
                case "status": result = new { install = root, hellforge = "0.5.0-beta (d8a8b46)", engine = "0.1.58", modSdk = 20, networkBlock = "wfp", gameBuild = Build, ready = new { gameCopy = Ready, sessionRunner = true, linuxNamespace = false },
                    session = new { running = Running, lastStatus = LastStatus, lastFailure = (string?)null, lastRun = LastRun }, settings = new { multiplayer = Multiplayer, localPlayFab = true, sandbox = true } }; break;
                case "mods": result = new { mods = Mods.Select(m => new { id = m.Id, name = m.Name, enabled = m.Enabled, folder = m.Folder, archive = m.Archive, tags = m.Tags, version = m.Version,
                    options = m.Options?.Select(o => new { name = o.Name, on = o.On }) }), problems = Array.Empty<string>(), modlist = "fixture-code" }; break;
                case "mod-hash":
                {
                    var target = args[2];
                    string hashedId;
                    if (target.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                    {
                        using var zip = System.IO.Compression.ZipFile.OpenRead(target);
                        if (zip.GetEntry("hellforge-mod.json") is { } hfEntry)
                        {
                            using var s = hfEntry.Open();
                            using var doc = JsonDocument.Parse(s);
                            hashedId = doc.RootElement.GetProperty("id").GetString()!;
                        }
                        else if (zip.GetEntry("manifest.json") is { } packEntry)
                        {
                            using var s = packEntry.Open();
                            using var doc = JsonDocument.Parse(s);
                            hashedId = "pack." + doc.RootElement.GetProperty("Guid").GetString()!;
                        }
                        else throw new InvalidDataException("Archive holds no mod.");
                    }
                    else
                    {
                        var mf = Path.Combine(target, "hellforge-mod.json");
                        if (!File.Exists(mf)) throw new FileNotFoundException($"HellForge: Could not find file '{mf}'.");
                        using var doc = JsonDocument.Parse(File.ReadAllText(mf));
                        hashedId = doc.RootElement.GetProperty("id").GetString()!;
                    }
                    var hash = (CorruptChaosHash && hashedId == HellForgePreset.ChaosInvasions) || hashedId == CorruptMod
                        ? new string('0', 64)
                        : HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == hashedId).ContentHash;
                    result = new { hash };
                    break;
                }
                case "profiles":
                    if (args.Count > 1) Profiles.Add(args[2], args[4]);
                    result = new { profiles = Profiles.Select(p => new { name = p.Key, template = p.Value }) };
                    break;
                case "mod-add":
                    var source = Path.GetDirectoryName(args[2])!;
                    using (var manifest = JsonDocument.Parse(File.ReadAllText(args[2])))
                    {
                        var id = "pack." + manifest.RootElement.GetProperty("Guid").GetString();
                        var folder = Path.Combine(root, "mods", "selected"); Directory.CreateDirectory(folder);
                        foreach (var oldFile in Directory.GetFiles(folder)) PackArtifactEngine.DeleteFileClearingReadOnly(oldFile);
                        foreach (var path in Directory.EnumerateFiles(source)) File.Copy(path, Path.Combine(folder, Path.GetFileName(path)), true);
                        Mods.Add(new(id, "Selected pack", true, folder, ["pack"]));
                        result = new { id, installed = folder };
                    }
                    break;
                case "mod-switch":
                    int index = Mods.FindIndex(m => m.Id == args[2]); Mods[index] = Mods[index] with { Enabled = args[4] == "yes" };
                    result = new { ok = true }; break;
                case "settings": Multiplayer = true; result = new { ok = true }; break;
                case "play": result = new { @event = "started", runId = "fixture", pid = 123 }; break;
                case "stop":
                    if (StopCompletes) { Running = false; Ready = StopRestoresCopy; }
                    AfterStop?.Invoke();
                    if (StopThrows) throw new IOException("fixture stop race");
                    result = new { @event = StopAcknowledgement, run = "fixture" }; break;
                default: throw new InvalidOperationException("Unexpected fake command: " + args[0]);
            }
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
    }
}

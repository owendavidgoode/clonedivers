using System.Net;
using System.Net.Sockets;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

static class ForgeClarityTests
{
    const BindingFlags Members = BindingFlags.Instance | BindingFlags.NonPublic;
    static T Field<T>(HellForgeForm form, string name) => (T)typeof(HellForgeForm).GetField(name, Members)!.GetValue(form)!;
    static T? OptionalField<T>(HellForgeForm form, string name) => (T?)typeof(HellForgeForm).GetField(name, Members)!.GetValue(form);
    static void Set(HellForgeForm form, string name, object? value) => typeof(HellForgeForm).GetField(name, Members)!.SetValue(form, value);
    static void View(HellForgeForm form) => typeof(HellForgeForm).GetMethod("UpdateView", Members)!.Invoke(form, null);
    static Task Invoke(HellForgeForm form, string name, params object[] args) => (Task)typeof(HellForgeForm).GetMethod(name, Members)!.Invoke(form, args)!;
    static IEnumerable<Control> Children(Control parent) => parent.Controls.Cast<Control>().SelectMany(child => Children(child).Prepend(child));

    sealed class FakeCommands(string root) : IHellForgeCommands
    {
        public int PlayCalls;
        public Task<JsonElement>? PendingStatus;
        public bool Running;
        public string? LastRun;
        public int StatusReads;
        public int ProfileReads, ProfileSelections;
        public int ModReads;
        public Action? DuringModRead;
        public List<HellForgeMod> Mods { get; } = BuildReadyMods(root);
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            if (args[0] == "profiles") ProfileReads++;
            if (args[0] == "settings" && args.Contains("--profile")) ProfileSelections++;
            if (args[0] == "status")
            {
                StatusReads++;
                if (PendingStatus != null) return PendingStatus;
            }
            if (args[0] == "mods")
            {
                ModReads++;
                DuringModRead?.Invoke();
            }
            object result = args[0] switch
            {
                "status" => new
                {
                    install = root,
                    hellforge = HellForgeRelease.Version,
                    engine = HellForgeRelease.Engine,
                    modSdk = HellForgeRelease.Sdk,
                    networkBlock = "wfp",
                    gameBuild = HellForgePack.SupportedBuild,
                    ready = new { gameCopy = true, sessionRunner = true, linuxNamespace = false },
                    session = new { running = Running, lastStatus = (string?)null, lastFailure = (string?)null, lastRun = LastRun },
                    settings = new { multiplayer = true, localPlayFab = true, sandbox = true }
                },
                "mods" => new
                {
                    mods = Mods.Select(m => new { id = m.Id, name = m.Name, enabled = m.Enabled, folder = m.Folder, archive = m.Archive, tags = m.Tags, version = m.Version,
                        options = m.Options?.Select(o => new { name = o.Name, on = o.On }) }),
                    problems = Array.Empty<string>(),
                    modlist = "fixture-code"
                },
                "mod-hash" => HashTarget(args[2]),
                "profiles" => new { profiles = new[] { new { name = HellForgeAccount.Profile, template = "starter" } } },
                "mod-switch" when args[2] == HellForgeClient.DifficultyId && args[4] == "yes" => new { ok = true },
                "settings" => new { ok = true },
                "play" => RecordPlay(),
                _ => throw new InvalidOperationException("Unexpected fake command: " + args[0])
            };
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
        static object HashTarget(string target)
        {
            string id;
            if (target.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
            {
                using var zip = System.IO.Compression.ZipFile.OpenRead(target);
                if (zip.GetEntry("hellforge-mod.json") is { } hfEntry)
                {
                    using var s = hfEntry.Open();
                    using var doc = JsonDocument.Parse(s);
                    id = doc.RootElement.GetProperty("id").GetString()!;
                }
                else if (zip.GetEntry("manifest.json") is { } packEntry)
                {
                    using var s = packEntry.Open();
                    using var doc = JsonDocument.Parse(s);
                    id = "pack." + doc.RootElement.GetProperty("Guid").GetString()!;
                }
                else throw new InvalidDataException("Archive holds no mod.");
            }
            else
            {
                var mf = Path.Combine(target, "hellforge-mod.json");
                if (!File.Exists(mf)) throw new FileNotFoundException($"HellForge: Could not find file '{mf}'.");
                using var doc = JsonDocument.Parse(File.ReadAllText(mf));
                id = doc.RootElement.GetProperty("id").GetString()!;
            }
            return new { hash = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id).ContentHash };
        }
        object RecordPlay() { PlayCalls++; return new { @event = "started", runId = "fixture", pid = 123 }; }
    }

    static void SeedFakeModFolder(string folder, string id, string name, string version)
    {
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
    }

    static List<HellForgeMod> BuildReadyMods(string root)
    {
        var mods = HellForgePreset.Required.Select(item =>
        {
            var folder = Path.Combine(root, "mods", item.Id);
            SeedFakeModFolder(folder, item.Id, item.Name, item.Version);
            return new HellForgeMod(item.Id, item.Name, true, folder, [], item.Version,
                item.Id == HellForgePreset.GuardDogs ? [new("Smarter Guard Dogs and Sentries", true), new("Guard Dogs", true), new("Sentries", true), new("Intelligence", true), new("Safety", true), new("Sentry Safety", false), new("SEAF Safety", false), new("Targeting Laser", false), new("Targeting Marker", false)] : null,
                Archive: null);
        }).ToList();
        var vpFolder = Path.Combine(root, "mods", "vanilla-plus");
        SeedFakeModFolder(vpFolder, "skyeshade.vanilla-plus", "Vanilla Plus", "");
        mods.Add(new("skyeshade.vanilla-plus", "Vanilla Plus", true, vpFolder, []));
        mods.Sort((a, b) => HellForgeGameplayCatalog.Pinned.Order.IndexOf(a.Id).CompareTo(HellForgeGameplayCatalog.Pinned.Order.IndexOf(b.Id)));
        return mods;
    }

    static string CreateForgeRoot(string root)
    {
        Directory.CreateDirectory(Path.Combine(root, "app", "cli"));
        Directory.CreateDirectory(Path.Combine(root, "profiles", HellForgeAccount.Profile));
        Directory.CreateDirectory(Path.Combine(root, "mods"));
        File.WriteAllText(Path.Combine(root, "hellforge-install.json"), "{\"schemaVersion\":1,\"buildId\":\"25480438\"}");
        File.WriteAllText(Path.Combine(root, "mods", "hellforge-mods.json"), "{\"share\":false}");
        File.WriteAllText(Path.Combine(root, "app", "cli", "HellForge.Cli.exe"), "fixture, never executed");
        File.WriteAllText(Path.Combine(root, "HellForge.exe"), "fixture, never executed");
        return root;
    }

    static void SeedWarbondFixture(string root, bool createReceipt)
    {
        var profile = Path.Combine(root, "profiles", "default");
        var snapshot = Path.Combine(root, "account-snapshot", "default");
        Directory.CreateDirectory(profile); Directory.CreateDirectory(snapshot); Directory.CreateDirectory(Path.Combine(root, "app"));
        var profilePath = Path.Combine(profile, "profile.json");
        File.WriteAllText(profilePath, """{"schemaVersion":1,"progression":{"experience":1000},"customization":{"items":[]},"inventory":{"items":[]}}""");
        File.WriteAllText(Path.Combine(root, "app", "progression-data.json"),
            """{"seasonPassDetails":{"owned":{"id32":10,"premiumTokenMixIds":[202]}}}""");
        File.WriteAllText(Path.Combine(snapshot, "snapshot.json"), """{"progression":true}""");
        var inventoryBytes = System.Text.Encoding.UTF8.GetBytes("""{"items":[{"mixId":202,"amount":1,"isDiscovered":true}]}""");
        var progressionBytes = System.Text.Encoding.UTF8.GetBytes("""{"experience":1000}""");
        File.WriteAllBytes(Path.Combine(snapshot, "real-inventory.json"), inventoryBytes);
        File.WriteAllBytes(Path.Combine(snapshot, "progression.json"), progressionBytes);
        static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
        File.WriteAllText(Path.Combine(snapshot, "seal.json"), JsonSerializer.Serialize(new
        {
            steamAccount = "1",
            capturedUtc = "2026-11-01T00:00:00Z",
            inventorySha256 = Sha(inventoryBytes),
            progressionSha256 = Sha(progressionBytes)
        }));
        if (createReceipt)
        {
            using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            foreach (var file in new[] { "real-inventory.json", "progression.json", "seal.json" })
                hash.AppendData(SHA256.HashData(File.ReadAllBytes(Path.Combine(snapshot, file))));
            var captureKey = Convert.ToHexString(hash.GetHashAndReset()).ToLowerInvariant();
            var accountHash = Convert.ToHexString(SHA256.HashData(System.Text.Encoding.UTF8.GetBytes("Clonedivers account v1:1"))).ToLowerInvariant();
            File.WriteAllText(Path.Combine(profile, "clonedivers-account-import.json"),
                JsonSerializer.Serialize(new { policy = "one-way-v2", capture = captureKey, importedUtc = DateTimeOffset.UtcNow, account = accountHash }));
        }
    }

    static async Task WindowsReportTests(string area, Action<bool, string> check)
    {
        var root = Path.Combine(area, "reports", "Users", "CanaryInstall", "HellForge");
        Directory.CreateDirectory(Path.Combine(root, "mods"));
        var saved = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        try
        {
            var path = Path.Combine(area, "reports", "prefs.json");
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", path);
            var prefs = new HellForgePreferences { InstallRoot = root, DiscordRpcEnabled = false, AutoPerformanceTier = false };
            await using var host = new WindowsForgeHost(prefs) { IsGameProcessRunning = () => true };
            var sharing = (ISessionReportSettings)host;
            check(sharing.ShareSessionReports && HellForgePreferences.Load(path).ShareSessionReports,
                "Windows session sharing defaults on for new preferences");
            sharing.ShareSessionReports = false;
            // A call into the uploader fails synchronously, even before it can queue an HTTP request.
            typeof(WindowsForgeHost).GetField("squadReporter", Members)!.SetValue(host, null);
            var crash = new CrashTriageResult(CrashKind.UnexpectedCrash, 1, "Local crash advice", null, false, null, true, ["error: fixture"]);
            typeof(WindowsForgeHost).GetMethod("CompleteSessionTriage", Members)!.Invoke(host, [crash, "high", 10d]);
            check(!HellForgePreferences.Load(path).ShareSessionReports && host.GetHomeState().ToastNotice == crash.Summary,
                "Windows persists opt-out and retains crash advice without dispatching session or crash requests");
            var output = Path.Combine(area, "reports", "support.txt");
            host.AttachUiCallbacks(_ => Task.FromResult(false), _ => Task.FromResult<string?>(null), (_, _) => Task.FromResult<string?>(output));
            typeof(WindowsForgeHost).GetField("failureDetail", Members)!.SetValue(host,
                "Exception: token=CanaryToken\r\nat C:\\Users\\CanaryStack\\file.cs\nhttps://example.org/info?q=CanaryQuery\n12345678901234567");
            // Save recomputes diagnostics. Use one recorded sample so live idle memory cannot change between reads.
            var memory = (SessionMemoryTracker)typeof(WindowsForgeHost).GetField("memoryTracker", Members)!.GetValue(host)!;
            memory.Ingest(new(DateTimeOffset.UnixEpoch, new(0, 0, 0, 0, 0, 0), []));
            var report = (await host.GetDiagnosticsAsync()).RawReportText;
            check(await host.SaveSupportReportAsync() == output && await File.ReadAllTextAsync(output) == report &&
                  report.Contains("Memory Telemetry: Samples=1") &&
                  !report.Contains("Canary") && !report.Contains("12345678901234567") &&
                  report.Contains(@"Users\<user>\HellForge") && report.Contains(@"Users\<user>\file.cs") &&
                  report.Contains("https://example.org/info?[query omitted]"),
                  "Save support report scrubs installation, multiline exceptions, credentials, IDs and URL queries while keeping useful paths");

            var hostFile = HostMutatorConfig.GetFilePath(root);
            await File.WriteAllTextAsync(hostFile, "{broken");
            await host.UpdateHostMutatorsAsync("standard", "standard", true, "standard");
            check(host.GetHomeState().ToastNotice?.Contains("Invalid host options") == true &&
                  await File.ReadAllTextAsync(hostFile) == "{broken",
                  "Windows surfaces host synchronization failure without replacing corrupt JSON");
        }
        finally { Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", saved); }
    }

    internal static void Run(string area, Action<bool, string> check)
    {
        var game = Game.IsRunningCheck; var steam = HellForgeForm.SteamReadyCheck; var open = HellForgeForm.OpenManager;
        var openSteam = HellForgeForm.OpenSteamClient; var anyProc = HellForgeWarbonds.AnyProcessNamed;
        var createCmds = HellForgeForm.CreateCommands; var createAccount = HellForgeForm.CreateAccount;
        var importAction = HellForgeForm.ImportAccountAction; var selectAction = HellForgeForm.SelectAccountAction;
        var reviewUser = HellForgeForm.ReviewUser;
        var tryWarbonds = HellForgeForm.TryOpenWarbondsAction;
        var openWarbonds = HellForgeForm.OpenWarbondsAction; var ensureAccount = HellForgeForm.EnsureAccountAction;
        var showPrompt = HellForgeForm.ShowPrompt; var capture = HellForgeForm.CaptureBlockCheck;
        var context = SynchronizationContext.Current;
        Game.IsRunningCheck = () => false; HellForgeForm.SteamReadyCheck = () => true; HellForgeForm.ReviewUser = () => "fixture-a"; HellForgeForm.CaptureBlockCheck = () => null;
        try
        {
            Instructions(check);
            foreach (var error in new[] { "Not enough disk space: need 512 MB", "disk full: HTTP 503", "Access denied: HTTP 500", "Permission denied: 502" })
                check(HellForgeForm.FailureSummary(error) == (error.Contains("denied", StringComparison.OrdinalIgnoreCase)
                    ? "Review folder permissions in More options > Session details before trying again." : "Free some disk space before trying again."),
                    "local storage/permission error takes priority over server-like numbers: " + error);
            check(HellForgeForm.FailureSummary("HTTP 503 Service Unavailable").StartsWith("GitHub"), "actual server failures still offer a network retry");
            var socketError = new HttpRequestException("An attempt was made to access a socket in a way forbidden by its access permissions.", new SocketException(10013));
            check(HellForgeForm.FailureSummary(socketError.ToString()).StartsWith("GitHub"),
                "blocked socket HttpRequestException reports network rather than folder permissions");
            check(HellForgeForm.FailureSummary(new SocketException(10013).ToString()).StartsWith("GitHub") &&
                HellForgeForm.FailureSummary("System.Net.Sockets.SocketException: No such host is known. permission denied").StartsWith("GitHub"),
                "socket and host lookup failures take precedence over permission text");
            check(HellForgeForm.FailureSummary("HellForge programs are missing. Repair it with the official installer.") ==
                "Repair HellForge with the official installer, or Locate another folder",
                "missing HellForge programs map to official repair or locating another folder");
            check(HellForgeWarbonds.WindowsProcessNames.SequenceEqual(new[] { "helldivers2", "HellForge", "HellForge.Launcher" }),
                "Warbond idle checks include both Windows Forge processes and the game");
            var sweepRoot = CreateForgeRoot(Path.Combine(area, "idle-sweep"));
            var partial = Path.Combine(Directory.CreateDirectory(Path.Combine(sweepRoot, "mods", ".unpacked")).FullName,
                ".zip-hashes.json.01234567.partial");
            File.WriteAllText(partial, "stale");
            File.SetLastWriteTimeUtc(partial, DateTime.UtcNow.AddHours(-1));
            var idle = new HellForgeClient(sweepRoot, new FakeCommands(sweepRoot));
            var uiThread = Environment.CurrentManagedThreadId;
            int probeThread = 0;
            Game.IsRunningCheck = () => true;
            check(!idle.CheckIdleForReviewAsync(true, default).GetAwaiter().GetResult() && File.Exists(partial),
                "an active game prevents the idle file sweep");
            Game.IsRunningCheck = () => { probeThread = Environment.CurrentManagedThreadId; return false; };
            check(idle.CheckIdleForReviewAsync(true, default).GetAwaiter().GetResult() &&
                probeThread != 0 && probeThread != uiThread && !File.Exists(partial), "idle check and sweep run off the UI thread");
            Game.IsRunningCheck = () => false;
            WindowActivationTests(check);
            Task.Run(() => WarbondProcessTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => WindowsReportTests(area, check)).GetAwaiter().GetResult();
            States(area, check);
            Task.Run(() => ClassicResyncAfterRestore(area, check)).GetAwaiter().GetResult();
            Task.Run(() => MissingInstallEstimate(area, check)).GetAwaiter().GetResult();
            Task.Run(() => WindowsImportBudget(area, check)).GetAwaiter().GetResult();
            Task.Run(() => AsyncFlowTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => ReviewHandoffTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => SetupHandoffTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => SetupButtonIntentTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => HomeImportIntentTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => MissingSealClearsRetry(area, check)).GetAwaiter().GetResult();
            Task.Run(() => LocalCaptureUsabilityTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => SetupRetryUsabilityTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => DirectSyncTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => ClassicSetupRetryTests(area, check)).GetAwaiter().GetResult();
            Task.Run(() => RetryAfterPromotionDoesNotRecapture(area, check)).GetAwaiter().GetResult();
        }
        finally
        {
            Game.IsRunningCheck = game; HellForgeForm.SteamReadyCheck = steam; HellForgeForm.OpenManager = open;
            HellForgeForm.OpenSteamClient = openSteam; HellForgeWarbonds.AnyProcessNamed = anyProc;
            HellForgeForm.CreateCommands = createCmds; HellForgeForm.CreateAccount = createAccount;
            HellForgeForm.ImportAccountAction = importAction; HellForgeForm.SelectAccountAction = selectAction;
            HellForgeForm.ReviewUser = reviewUser;
            HellForgeForm.TryOpenWarbondsAction = tryWarbonds;
            HellForgeForm.OpenWarbondsAction = openWarbonds; HellForgeForm.EnsureAccountAction = ensureAccount;
            HellForgeForm.ShowPrompt = showPrompt; HellForgeForm.CaptureBlockCheck = capture;
            SynchronizationContext.SetSynchronizationContext(context);
        }
    }
    static void Instructions(Action<bool, string> check)
    {
        using var setup = new HellForgeSetupForm(preview: true);
        var intro = Children(setup).OfType<Label>().Single(label => label.Text.Contains("Keep Helldivers 2"));
        check(intro.Text.Contains("Keep Helldivers 2 installed in Steam") &&
            intro.Text.Contains("Steam phone app") && intro.Text.Contains("Official setup (fallback)") &&
            intro.Text.Contains("administrator approval two or three times") && intro.Text.Contains("about 70 GB"),
            "first setup screen states Steam install, QR/fallback choices, admin prompts and 70 GB space need");
        check(HellForgeForm.SyncInstructions.Contains("Keep Helldivers 2 installed and up to date in Steam") &&
            !HellForgeForm.SyncInstructions.Contains("administrator", StringComparison.OrdinalIgnoreCase) &&
            HellForgeForm.SyncInstructions.Contains("close HellForge") &&
            HellForgeForm.SyncInstructions.Contains("Apply import") &&
            HellForgeForm.SyncInstructions.Contains("auto-apply") &&
            !HellForgeForm.SyncInstructions.Contains("70 GB") &&
            !HellForgeForm.SyncInstructions.Contains("QR") &&
            !HellForgeForm.SyncInstructions.Contains("Steam phone app") &&
            !HellForgeForm.SyncInstructions.Contains("Official setup (fallback)"),
            "manager fallback explains sync without promising an administrator prompt");
    }
    static void WindowActivationTests(Action<bool, string> check)
    {
        int restored = 0, activated = 0;
        check(!HellForgeForm.RestoreAndActivateWindow(IntPtr.Zero, _ => true, (_, _) => { restored++; return true; }, _ => { activated++; return true; }) &&
            restored == 0 && activated == 0, "zero window handle falls back without calling ShowWindow or SetForegroundWindow");
        check(HellForgeForm.RestoreAndActivateWindow((IntPtr)42, _ => true, (_, cmd) => { if (cmd == 9) restored++; return true; }, _ => { activated++; return true; }) &&
            restored == 1 && activated == 1, "minimized HellForge window is restored (SW_RESTORE=9) before SetForegroundWindow");
        check(HellForgeForm.RestoreAndActivateWindow((IntPtr)43, _ => false, (_, _) => { restored++; return true; }, _ => { activated++; return true; }) &&
            restored == 1 && activated == 2, "non-minimized HellForge window calls SetForegroundWindow without extra ShowWindow");
    }
    static async Task WarbondProcessTests(string area, Action<bool, string> check)
    {
        var wbRoot = CreateForgeRoot(Path.Combine(area, "warbond-proc-hook"));
        SeedWarbondFixture(wbRoot, createReceipt: true);
        var cmds = new FakeCommands(wbRoot);
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct) => Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
        foreach (var proc in new[] { "HellForge.Launcher", "HellForge", "helldivers2" })
        {
            var probes = new List<string>();
            HellForgeWarbonds.AnyProcessNamed = name => { probes.Add(name); return name == proc; };
            check(HellForgeWarbonds.ManagerWindowOpen() == (proc != "helldivers2"), "ManagerWindowOpen detects only manager process " + proc);
            probes.Clear();
            bool refused = false;
            try { await new HellForgeWarbonds(wbRoot, cmds, new(wbRoot, Backend)).OpenAsync(); }
            catch (InvalidOperationException e) { refused = e.Message.Contains("HellForge window"); }
            check(refused, "HellForgeWarbonds AnyProcessNamed blocks opening when " + proc + " is running");
            check(probes.Count(name => name == proc) == 1 && probes[0] == "helldivers2" && cmds.StatusReads == 0,
                "Home and launch use only the idle check, without a manager-close pass for " + proc);
        }
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        check(!HellForgeWarbonds.ManagerWindowOpen() && await new HellForgeWarbonds(wbRoot, cmds, new(wbRoot, Backend)).OpenAsync() == 1,
            "closing injected process allows HellForgeWarbonds to unlock owned Warbonds");
    }
    static void States(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "forge-clarity"));
        using var form = new HellForgeForm(new HellForgePreferences { InstallRoot = root, Mode = "regular" }, migrationNotice: "Updated to the new launcher.");
        var message = Field<Label>(form, "message"); var detail = Field<Label>(form, "detail"); var state = Field<Label>(form, "state");
        // Detach this label so Visible reflects its own flag without showing the form (which starts live polling).
        message.Parent!.Controls.Remove(message);
        using var detached = message;
        using var initial = new HellForgeForm(new HellForgePreferences { InstallRoot = root, Mode = "regular" });
        check(Field<Label>(initial, "detail").Text == OperationProgress.Startup &&
            Children(initial).OfType<Button>().Any(b => b.Text.Contains("More options")) &&
            HellForgeForm.FailureSummary("fixture").Contains("More options > Session details"),
            "Classic shows immediate startup guidance and names the visible More options button");
        Set(initial, "operationFailure", "preserved");
        typeof(HellForgeForm).GetMethod("ChangeMode", Members)!.Invoke(initial, ["regular"]);
        check(OptionalField<string>(initial, "operationFailure") == "preserved", "repeat Classic mode click skips the save and redraw");
        var mods = BuildReadyMods(root);
        var ready = new HellForgeStatus(root, HellForgeRelease.Version, HellForgePack.SupportedBuild, true, true, false, true, true, null, null);
        check(state.Text == "Checking HellForge…" && detail.Text == "Updated to the new launcher.",
            "startup update notice shows during initial Checking HellForge state");
        Set(form, "lastStatus", ready); Set(form, "lastMods", new HellForgeMods(mods, [], null));
        Set(form, "lastAccount", new HellForgeAccountState(true, true, "Imported")); View(form);
        check(state.Text == "Ready to launch" && detail.Text == "Updated to the new launcher." && !message.Visible,
            "startup update notice survives transition out of Checking HellForge onto first live headline");
        Set(form, "working", true); message.Text = "Preparing your pack"; View(form);
        check(message.Visible, "operation progress remains visible while working");
        Set(form, "working", false); message.Text = "Your Star Wars pack is installed."; View(form);
        check(detail.Text == message.Text && !message.Visible, "completed operation text appears once in the detail line");
        Set(form, "lastStatus", ready with { LastStatus = "failed", LastFailure = "The last game exited unexpectedly (code 42)" }); View(form);
        check(state.Text == "Last session needs attention" && message.Text == "" && detail.Text.Contains("Session details"), "a crash replaces stale success text with crash guidance");
        Set(form, "lastStatus", ready); View(form); message.Text = "Your session ended."; View(form);
        Set(form, "launcherRelease", new AppRelease { Version = "999.0.0" }); View(form);
        check(state.Text.Contains("Update available") && message.Text == "" && detail.Text.Contains("restart"), "a launcher update offer clears stale session text");
        message.Text = "Downloaded the launcher."; Set(form, "launcherReplaced", true); View(form);
        check(state.Text == "Update installed" && message.Text == "" && detail.Text.Contains("Reopen"), "an installed launcher update keeps its restart instruction");
        Set(form, "launcherRelease", null); Set(form, "captureBlock", "Account sync cleanup is pending"); View(form);
        var primary = Field<Button>(form, "launch");
        check(primary.Text == "OPEN HELLFORGE TO CLEAN UP" && primary.Enabled && !Field<bool>(form, "detailsAction") && detail.Text.Contains("close it"),
            "blocked account capture offers HellForge and explains the close-window fallback");
        string? opened = null; int steamOpens = 0;
        HellForgeForm.OpenManager = path => opened = path; HellForgeForm.OpenSteamClient = () => steamOpens++;
        Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
        typeof(Button).GetMethod("OnClick", Members)!.Invoke(primary, [EventArgs.Empty]);
        check(opened == root, "Classic Home opens the selected manager even when the proxy appears after render");
        File.Delete(HellForgeAccountSync.ProxyPath(root));
        HellForgeForm.OpenManager = _ => throw new InvalidOperationException("Cannot activate fixture window");
        typeof(Button).GetMethod("OnClick", Members)!.Invoke(primary, [EventArgs.Empty]);
        check(detail.Text == "Close the HellForge window, then try account sync again.", "failed manager activation gives an actionable close-window instruction");

        opened = null;
        HellForgeForm.OpenManager = path => opened = path;
        HellForgeForm.SteamReadyCheck = () => false; View(form);
        check(primary.Text == "OPEN STEAM", "signed-out Steam takes precedence over captureBlock in UpdateState");
        HellForgeForm.SteamReadyCheck = () => true; View(form);

        using var detectedNoticeForm = new HellForgeForm(new HellForgePreferences { Mode = "regular" }, migrationNotice: "Forge is now the default launcher.");
        var detDetail = Field<Label>(detectedNoticeForm, "detail"); var detState = Field<Label>(detectedNoticeForm, "state");
        Field<HellForgePreferences>(detectedNoticeForm, "preferences").InstallRoot = root;
        Set(detectedNoticeForm, "lastStatus", ready); Set(detectedNoticeForm, "lastMods", new HellForgeMods(mods, [], null));
        Set(detectedNoticeForm, "lastAccount", new HellForgeAccountState(true, true, "Imported")); View(detectedNoticeForm);
        check(detState.Text == "Ready to launch" && detDetail.Text == "Forge is now the default launcher.",
            "startup notice also survives initial Detect transition from Let's get you ready to first live headline");
    }
    static async Task MissingInstallEstimate(string area, Action<bool, string> check)
    {
        await using var host = new WindowsForgeHost(new HellForgePreferences
        {
            InstallRoot = Path.Combine(area, "missing-install"), Mode = "empire",
            AutoPerformanceTier = false, DiscordRpcEnabled = false
        });
        var estimated = new TaskCompletionSource<PackSizePreview>(TaskCreationOptions.RunContinuationsAsynchronously);
        host.StateChanged += () =>
        {
            var home = host.GetHomeState();
            if (home.ShowLocateMissing && home.SizePreview.BadgeText != "Estimating size…")
                estimated.TrySetResult(home.SizePreview);
        };
        await (Task)typeof(WindowsForgeHost).GetMethod("RefreshAsync", Members)!.Invoke(host, null)!;
        var preview = await estimated.Task.WaitAsync(TimeSpan.FromSeconds(15));
        check(!preview.IsRegular && preview.TotalFiles > 0 && preview.TotalBytes > 0,
            "Modern Home resolves the catalog size on first refresh even with a missing installation");
    }

    static async Task RetryAfterPromotionDoesNotRecapture(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "retry-import"));
        Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture");
        var commands = new FakeCommands(root);
        HellForgeForm.CreateCommands = _ => commands;
        const string preview = """{"categories":{"level":{"vanilla":"1,000 XP"}}}""";
        TaskCompletionSource<string>? gate = null;
        HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) => gate?.Task ?? Task.FromResult(preview));
        await using var host = new WindowsForgeHost(new HellForgePreferences { InstallRoot = root, DiscordRpcEnabled = false })
            { IsGameProcessRunning = () => false };
        typeof(WindowsForgeHost).GetField("refreshing", Members)!.SetValue(host, true);
        int captures = 0, imports = 0;
        host.CaptureAccountAsync = (_, _, _) =>
        {
            captures++;
            SeedWarbondFixture(root, false);
            return Task.CompletedTask;
        };
        HellForgeForm.ImportAccountAction = (_, _) =>
        {
            if (++imports == 1) throw new IOException("profile busy");
            SeedWarbondFixture(root, true);
            return Task.FromResult(new WarbondOutcome(WarbondStatus.Unchanged));
        };
        await host.SyncAccountFromSettingsAsync();
        check(host.GetSetupState() is { PrimaryActionLabel: "RETRY IMPORT", Detail: "profile busy" },
            "successful promotion offers import retry without another proxy");
        check(host.GetSetupState().AccountSync.Steps.Single(step => step.Active) is { Number: 5, Title: "Import verified account" },
            "a busy profile after promotion highlights import despite stale capture status");
        gate = new(TaskCreationOptions.RunContinuationsAsynchronously);
        var poll = (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)!;
        var retry = host.TriggerSetupPrimaryActionAsync();
        check(!poll.IsCompleted && !retry.IsCompleted && imports == 1 && captures == 1,
            "foreground retry waits for the stale review lease");
        gate.SetResult(preview);
        await Task.WhenAll(poll, retry);
        check(imports == 2 && captures == 1 && host.GetHomeState().AccountImported,
            "retry after promotion imports once more without repeating Steam capture");

        var profile = Path.Combine(root, "profiles", "default");
        var receipt = File.ReadAllText(Path.Combine(profile, HellForgeAccount.ReceiptName));
        HellForgeForm.ImportAccountAction = (_, _) =>
        {
            imports++;
            SeedWarbondFixture(root, true);
            throw new IOException("reply lost after commit");
        };
        await host.SyncAccountFromSettingsAsync();
        check(host.GetSetupState().PrimaryActionLabel == "RETRY IMPORT", "lost reply offers import retry");
        await host.TriggerSetupPrimaryActionAsync();
        check(imports == 3 && captures == 2 && host.GetHomeState().AccountImported,
            "retry verifies an already committed import without replaying it");
        HellForgeForm.ImportAccountAction = (_, _) =>
        {
            imports++;
            File.WriteAllText(Path.Combine(profile, HellForgeAccount.PendingName),
                JsonSerializer.Serialize(new { Phase = "started", Receipt = JsonSerializer.Deserialize<JsonElement>(receipt) }));
            throw new IOException("unknown commit");
        };
        await host.SyncAccountFromSettingsAsync();
        check(host.GetSetupState().PrimaryActionLabel == "RETRY IMPORT", "unknown commit offers verification before retry");
        await host.TriggerSetupPrimaryActionAsync();
        check(imports == 4 && captures == 3 && host.GetSetupState().Detail.Contains("interrupted"),
            "uncertain commit requires recovery without replaying import or capture");
    }

    internal static async Task SyncProgressTests(string area, Action<bool, string> check, Func<ForgeShellWindow, ForgeShellWindow> keep)
    {
        var root = CreateForgeRoot(Path.Combine(area, "sync-progress"));
        Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture");
        var commands = new FakeCommands(root);
        var original = (HellForgeForm.CreateCommands, HellForgeForm.ImportAccountAction, HellForgeForm.CaptureBlockCheck);
        var started = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var finish = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        try
        {
            HellForgeForm.CreateCommands = _ => commands;
            HellForgeForm.CaptureBlockCheck = () => null;
            HellForgeForm.ImportAccountAction = async (_, ct) =>
            {
                started.TrySetResult();
                await finish.Task.WaitAsync(ct);
                throw new IOException("fixture import paused");
            };
            await using var host = new WindowsForgeHost(new HellForgePreferences { InstallRoot = root, Mode = "regular",
                DiscordRpcEnabled = false, AutoPerformanceTier = false }) { IsGameProcessRunning = () => false };
            typeof(WindowsForgeHost).GetField("refreshing", Members)!.SetValue(host, true);
            var shell = keep(new ForgeShellWindow(new PreviewForgeHost("customize")));
            bool Visible(string text)
            {
                var state = host.GetSetupState();
                typeof(ForgeShellWindow).GetMethod("RefreshSetup", Members)!.Invoke(shell, [state]);
                var label = (Avalonia.Controls.TextBlock)typeof(ForgeShellWindow).GetField("setupProgressStage", Members)!.GetValue(shell)!;
                return state.Progress?.SubStep?.Contains(text) == true && label.Text?.Contains(text) == true;
            }
            host.CaptureAccountAsync = async (_, report, _) =>
            {
                foreach (var running in new[] { true, false })
                {
                    var update = HellForgeAccountSync.WaitingUpdate(TimeSpan.FromSeconds(73), running, true, false);
                    report.Report(update);
                    await Task.Yield();
                    LauncherRedesignTests.FlushDispatcher();
                    check(update.Detail.Contains("1:13") && Visible(update.Detail), "sync progress substep shows " + update.Detail);
                }
            };
            var sync = host.SyncAccountFromSettingsAsync();
            await started.Task.WaitAsync(TimeSpan.FromSeconds(5));
            check(Visible("Warbonds"), "import progress substep replaces the capture timer with the Warbond step");
            finish.TrySetResult();
            await sync;
            check(host.GetSetupState().Progress == null, "failed import retires all progress before retry");
        }
        finally
        {
            finish.TrySetResult();
            (HellForgeForm.CreateCommands, HellForgeForm.ImportAccountAction, HellForgeForm.CaptureBlockCheck) = original;
        }
    }

    static async Task HomeImportIntentTests(string area, Action<bool, string> check)
    {
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        foreach (var surface in new[] { "Modern Home", "Classic Home", "Classic menu" })
        {
            var root = CreateForgeRoot(Path.Combine(area, surface));
            SeedWarbondFixture(root, createReceipt: false);
            Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
            File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
            var commands = new FakeCommands(root);
            var ready = await commands.RunAsync(["status"]);
            int captures = 0, managers = 0, imports = 0;
            Task Capture(string path, IProgress<HellForgeAccountSync.Update> progress, CancellationToken ct)
            {
                captures++;
                throw new InvalidOperationException("Unexpected retail capture");
            }
            HellForgeForm.CreateCommands = _ => commands;
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) =>
                Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
            HellForgeForm.OpenManager = _ => managers++;
            HellForgeForm.ImportAccountAction = (_, _) => { imports++; throw new IOException("Unexpected import"); };
            var prefs = new HellForgePreferences { InstallRoot = root, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false };
            await using var host = surface == "Modern Home" ? new WindowsForgeHost(prefs)
                { IsGameProcessRunning = () => false, CaptureAccountAsync = Capture } : null;
            using var form = host == null ? new HellForgeForm(prefs) { CaptureAccountAsync = Capture } : null;
            SynchronizationContext.SetSynchronizationContext(null);
            object ui = (object?)host ?? form!;
            Task Refresh() => (Task)ui.GetType().GetMethod("RefreshAsync", Members)!.Invoke(ui, null)!;
            await Refresh();
            var launch = form == null ? null : Field<Button>(form, "launch");
            var menu = form == null ? null : Field<ToolStripMenuItem>(form, "accountSync");
            check((host?.GetHomeState().PrimaryActionLabel ?? launch!.Text) == "FINISH ACCOUNT SYNC" &&
                (menu == null || menu.Text == "APPLY HD2 IMPORT"), surface + " renders import only");

            var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
            commands.PendingStatus = gate.Task;
            var poll = Refresh();
            Task click;
            if (host != null) click = host.TriggerPrimaryActionAsync();
            else
            {
                var rendered = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                launch!.TextChanged += (_, _) => {
                    if (!Field<bool>(form!, "working") && launch.Text == "SYNC HD2 ACCOUNT") rendered.TrySetResult();
                };
                if (surface == "Classic menu") menu!.PerformClick();
                else typeof(Button).GetMethod("OnClick", Members)!.Invoke(launch, [EventArgs.Empty]);
                click = rendered.Task;
            }
            check(!poll.IsCompleted && !click.IsCompleted, surface + " waits for the outstanding refresh");
            File.Delete(Path.Combine(root, "account-snapshot", "default", "seal.json"));
            gate.SetResult(ready);
            await Task.WhenAll(poll, click).WaitAsync(TimeSpan.FromSeconds(10));
            check(captures == 0 && managers == 0 && imports == 0 && commands.PlayCalls == 0 &&
                (host?.GetSetupState().PrimaryActionLabel ?? launch!.Text) == "SYNC HD2 ACCOUNT",
                surface + " losing the seal during refresh requires a separate capture click");
        }
    }

    static async Task MissingSealClearsRetry(string area, Action<bool, string> check)
    {
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        foreach (var whenMissing in new[] { "before click", "before retry", "before poll" })
        {
            var root = CreateForgeRoot(Path.Combine(area, "seal-" + whenMissing));
            SeedWarbondFixture(root, createReceipt: false);
            var seal = Path.Combine(root, "account-snapshot", "default", "seal.json");
            Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
            File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
            var commands = new FakeCommands(root);
            int imports = 0, captures = 0, managers = 0;
            bool busy = false, rejectedMissingSeal = false;
            HellForgeForm.CreateCommands = _ => commands;
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) => busy
                ? throw new IOException("Preview temporarily unavailable")
                : Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
            HellForgeForm.OpenManager = _ => managers++;
            HellForgeForm.ImportAccountAction = async (client, ct) =>
            {
                imports++;
                if (whenMissing != "before click") throw new IOException("Profile busy");
                try { await HellForgeForm.CreateAccount(client.Root).ImportAsync(ct); }
                catch (InvalidOperationException)
                {
                    rejectedMissingSeal = true;
                    throw;
                }
                return new WarbondOutcome(WarbondStatus.Unchanged);
            };
            await using var host = new WindowsForgeHost(new HellForgePreferences { InstallRoot = root,
                Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false })
            {
                IsGameProcessRunning = () => false,
                CaptureAccountAsync = (_, _, _) => { captures++; throw new IOException("Unexpected capture"); }
            };
            Task Poll() => (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)!;
            await (Task)typeof(WindowsForgeHost).GetMethod("RefreshAsync", Members)!.Invoke(host, null)!;
            check(host.GetHomeState().PrimaryActionLabel == "FINISH ACCOUNT SYNC", "Home renders verified import " + whenMissing);
            if (whenMissing == "before click") File.Delete(seal);
            await host.TriggerPrimaryActionAsync();
            if (whenMissing == "before click")
                check(rejectedMissingSeal, "the import itself detects the missing seal between Home polls");
            else
            {
                busy = true;
                await Poll();
                check(host.GetSetupState().PrimaryActionLabel == "RETRY IMPORT", "a failed preview retains the import retry " + whenMissing);
                busy = false;
                File.Delete(seal);
                if (whenMissing == "before poll") await Poll();
                else await host.TriggerSetupPrimaryActionAsync();
            }
            check(host.GetSetupState() is { Step: 3, PrimaryActionLabel: "SYNC HD2 ACCOUNT", PrimaryActionEnabled: true } &&
                typeof(WindowsForgeHost).GetField("retryImport", Members)!.GetValue(host) is false &&
                imports == 1 && captures == 0 && managers == 0 && commands.PlayCalls == 0,
                "missing seal " + whenMissing + " clears retry and requires explicit sync without recapture");
        }
    }

    static void WriteUnpairedSurrogate(string seal, string field)
    {
        var fields = JsonNode.Parse(File.ReadAllText(seal))!;
        fields[field] = "invalid-escape";
        // Write the literal JSON escape after serialization so it isn't sanitized.
        File.WriteAllText(seal, fields.ToJsonString().Replace("invalid-escape", @"\uD800"));
    }

    static async Task LocalCaptureUsabilityTests(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "local-capture-check"));
        var snapshot = Path.Combine(root, "account-snapshot", "default");
        var seal = Path.Combine(snapshot, "seal.json");
        SeedWarbondFixture(root, false);
        async Task Check(bool unusable, string reason) =>
            check((await HellForgeAccount.UnusableCaptureAfterFailureAsync(root) != null) == unusable,
                "local retry check " + reason);
        await Check(false, "keeps an intact capture");
        using (File.Open(seal, FileMode.Open, FileAccess.Read, FileShare.None))
            await Check(true, "rejects an unreadable seal");
        File.WriteAllText(seal, "");
        using (new HellForgeAccount(root).Lease())
            await Check(false, "defers to the active account operation");
        await Check(true, "rejects an empty seal");
        foreach (var field in new[] { "steamAccount", "capturedUtc", "inventorySha256", "progressionSha256" })
        {
            SeedWarbondFixture(root, false);
            var fields = JsonNode.Parse(File.ReadAllText(seal))!.AsObject();
            fields.Remove(field);
            File.WriteAllText(seal, fields.ToJsonString());
            await Check(true, "rejects a seal without " + field);
            SeedWarbondFixture(root, false);
            WriteUnpairedSurrogate(seal, field);
            await Check(true, "rejects an unpaired surrogate in " + field);
        }
        SeedWarbondFixture(root, false);
        WriteUnpairedSurrogate(seal, "steamAccount");
        var account = new HellForgeAccount(root, (_, _) =>
            Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
        bool rejected = false;
        try { await account.ReadAsync(); }
        catch (InvalidDataException) { rejected = true; }
        check(rejected, "an unpaired surrogate in the Steam identity is reported as corrupt account data");
        foreach (var (name, text, hashField) in new[]
        {
            ("snapshot.json", """{"progression":false}""", ""),
            ("real-inventory.json", """{"items":[]}""", ""),
            ("progression.json", """{"experience":999}""", ""),
            ("real-inventory.json", """{"items":{}}""", "inventorySha256"),
            ("progression.json", "[]", "progressionSha256"),
            ("progression.json", "{", "progressionSha256")
        })
        {
            SeedWarbondFixture(root, false);
            var path = Path.Combine(snapshot, name);
            File.WriteAllText(path, text);
            if (hashField != "")
            {
                var fields = JsonNode.Parse(File.ReadAllText(seal))!;
                fields[hashField] = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
                File.WriteAllText(seal, fields.ToJsonString());
            }
            await Check(true, "rejects invalid " + name + " with " + text);
        }
    }

    static async Task SetupRetryUsabilityTests(string area, Action<bool, string> check)
    {
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        foreach (var classic in new[] { false, true })
        foreach (var poll in new[] { false, true })
        foreach (var damage in new[] { "truncated JSON", "unpaired surrogate" })
        {
            var label = (classic ? "Classic" : "Modern") + (poll ? " poll " : " retry click ") + damage;
            var root = CreateForgeRoot(Path.Combine(area, label));
            SeedWarbondFixture(root, createReceipt: false);
            Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
            File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
            var commands = new FakeCommands(root);
            int imports = 0, captures = 0, managers = 0, previews = 0;
            bool timeout = false;
            HellForgeForm.CreateCommands = _ => commands;
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) =>
            {
                previews++;
                if (timeout) throw new TimeoutException("Fixture preview timed out");
                return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
            });
            HellForgeForm.ImportAccountAction = (_, _) => { imports++; throw new IOException("Profile busy"); };
            HellForgeForm.OpenManager = _ => managers++;
            var prefs = new HellForgePreferences { InstallRoot = root, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false };
            await using var host = classic ? null : new WindowsForgeHost(prefs)
            {
                IsGameProcessRunning = () => false,
                CaptureAccountAsync = (_, _, _) => { captures++; throw new IOException("Unexpected capture"); }
            };
            using var wizard = classic ? new HellForgeSetupForm(root, preferences: prefs) : null;
            SynchronizationContext.SetSynchronizationContext(null);
            string Button() => host?.GetSetupState().PrimaryActionLabel ??
                ((Control)typeof(HellForgeSetupForm).GetField("next", Members)!.GetValue(wizard)!).Text;
            Task Review() => wizard != null ? (poll ? wizard.PollAsync() : wizard.ContinueAsync()) :
                poll ? (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)! :
                host!.TriggerSetupPrimaryActionAsync();
            if (wizard != null) await wizard.PollAsync();
            else
            {
                await (Task)typeof(WindowsForgeHost).GetMethod("RefreshAsync", Members)!.Invoke(host, null)!;
                _ = host!.GetHomeState();
                await host.TriggerPrimaryActionAsync();
            }
            check(Button() == "RETRY IMPORT" && imports == 1, label + " starts with a retryable import");
            int before = previews;
            timeout = true;
            await Review();
            check(Button() == "RETRY IMPORT" && previews == before + 1 && imports == 1,
                label + " preserves retry after a transient preview timeout without another preview");
            if (host != null)
                check(host.GetSetupState().AccountSync.Steps.Single(step => step.Active).Number == 5,
                    label + " keeps the checklist on import after a transient preview timeout");
            timeout = false;
            var seal = Path.Combine(root, "account-snapshot", "default", "seal.json");
            if (damage == "truncated JSON") File.WriteAllText(seal, "{");
            else WriteUnpairedSurrogate(seal, "steamAccount");
            await Review();
            check(Button() == "SYNC HD2 ACCOUNT" && imports == 1 && captures == 0 && managers == 0 && commands.PlayCalls == 0,
                label + " requires an explicit fresh sync for a corrupt seal");
            SeedWarbondFixture(root, false);
            timeout = true;
            if (wizard != null) await wizard.ContinueAsync();
            else await host!.TriggerSetupPrimaryActionAsync();
            check(Button() == "SYNC HD2 ACCOUNT" && imports == 1 && captures == 0 && managers == 0,
                label + " a fresh-sync click cannot bypass transient verification of a replacement capture");
            timeout = false;
            if (wizard != null) await wizard.ContinueAsync();
            else await host!.TriggerSetupPrimaryActionAsync();
            check(imports == 2 && captures == 0 && managers == 0 && Button() == "RETRY IMPORT",
                label + " rechecks and imports a capture that appeared between polls without another Steam launch");
        }
    }

    static async Task SetupButtonIntentTests(string area, Action<bool, string> check)
    {
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        foreach (var unreadable in new[] { false, true })
        {
            var root = CreateForgeRoot(Path.Combine(area, unreadable ? "check-click" : "cleanup-click"));
            Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
            File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
            var commands = new FakeCommands(root);
            var ready = await commands.RunAsync(["status"]);
            HellForgeForm.CreateCommands = _ => commands;
            bool cleared = false;
            HellForgeForm.CaptureBlockCheck = () => cleared ? null : unreadable
                ? throw new IOException("hosts unreadable") : "Account sync cleanup is pending.";
            var label = unreadable ? "CHECK SYNC STATUS" : "CLEAN UP SYNC";
            int captures = 0, cleanups = 0, managers = 0;
            HellForgeForm.OpenManager = _ => managers++;
            await using var host = new WindowsForgeHost(new HellForgePreferences { InstallRoot = root, Mode = "regular",
                AutoPerformanceTier = false, DiscordRpcEnabled = false }) { IsGameProcessRunning = () => false };
            typeof(WindowsForgeHost).GetField("refreshing", Members)!.SetValue(host, true);
            typeof(WindowsForgeHost).GetField("lastStatus", Members)!.SetValue(host, await new HellForgeClient(root, commands).StatusAsync());
            host.CaptureAccountAsync = (_, _, _) => { captures++; throw new IOException("fixture stops before elevation"); };
            host.CleanupAccountAsync = (_, _) => { cleanups++; return Task.CompletedTask; };
            await host.EnterSetupAsync();
            var rendered = host.GetSetupState();
            check(rendered.PrimaryActionEnabled && rendered.PrimaryActionLabel == label, "Step 3 renders " + label);
            cleared = true;
            var gate = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
            commands.PendingStatus = gate.Task;
            var poll = (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)!;
            check(!poll.IsCompleted, label + " remains displayed while status is outstanding");
            var click = host.TriggerSetupPrimaryActionAsync();
            gate.SetResult(ready);
            await Task.WhenAll(click, poll);
            check(captures == 0 && cleanups == 0 && managers == 0 && commands.PlayCalls == 0 &&
                host.GetSetupState().PrimaryActionLabel == "SYNC HD2 ACCOUNT",
                label + " cannot start capture when the block clears during a poll");
            await host.TriggerSetupPrimaryActionAsync();
            check(captures == 1, "only a separate click on the newly rendered Sync starts capture after " + label);
            host.ExitSetup();

            // Classic Setup can also be between reading hosts and finishing import-preview.
            File.Delete(HellForgeAccountSync.ProxyPath(root));
            SeedWarbondFixture(root, createReceipt: false);
            var preview = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) => preview.Task);
            cleared = false;
            using var wizard = new HellForgeSetupForm(root, preferences: new HellForgePreferences { InstallRoot = root });
            SynchronizationContext.SetSynchronizationContext(null);
            var next = (Control)typeof(HellForgeSetupForm).GetField("next", Members)!.GetValue(wizard)!;
            await wizard.PollAsync();
            var classicLabel = unreadable ? label : "OPEN HELLFORGE TO CLEAN UP";
            if (!unreadable)
            {
                check(next.Text == classicLabel, "Classic Setup renders manager cleanup without a proxy");
                File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
                await wizard.ContinueAsync();
                check(managers == 1 && next.Text == "CLEAN UP SYNC",
                    "Classic Setup opens the manager when the proxy appears and reserves elevation for the next click");
                managers = 0;
                File.Delete(HellForgeAccountSync.ProxyPath(root));
                await wizard.PollAsync();
            }
            cleared = true;
            poll = wizard.PollAsync();
            check(!poll.IsCompleted && next.Text == classicLabel, "Classic Setup keeps " + classicLabel + " during preview");
            click = wizard.ContinueAsync();
            preview.SetException(new InvalidDataException("capture no longer valid"));
            await Task.WhenAll(click, poll);
            check(managers == 0 && next.Text == "OPEN HELLFORGE TO SYNC",
                "Classic " + classicLabel + " never starts a new sync after an unsuccessful review");
        }
    }

    static async Task ClassicSetupRetryTests(string area, Action<bool, string> check)
    {
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        foreach (var problem in new[] { "missing", "corrupt", "missing during import", "missing before poll" })
        {
            var root = CreateForgeRoot(Path.Combine(area, "classic-retry-" + problem));
            SeedWarbondFixture(root, createReceipt: false);
            var commands = new FakeCommands(root);
            int imports = 0, managers = 0;
            HellForgeForm.CreateCommands = _ => commands;
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) =>
                Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
            var seal = Path.Combine(root, "account-snapshot", "default", "seal.json");
            HellForgeForm.ImportAccountAction = (_, _) =>
            {
                imports++;
                if (problem == "missing during import") File.Delete(seal);
                throw new IOException("Fixture profile busy");
            };
            HellForgeForm.OpenManager = _ => managers++;
            using var wizard = new HellForgeSetupForm(root, preferences: new HellForgePreferences { InstallRoot = root });
            SynchronizationContext.SetSynchronizationContext(null);
            var next = (Control)typeof(HellForgeSetupForm).GetField("next", Members)!.GetValue(wizard)!;
            var detail = (Label)typeof(HellForgeSetupForm).GetField("detail", Members)!.GetValue(wizard)!;
            async Task CheckStatusAsync(int expectedImports, string expectedLabel)
            {
                HellForgeForm.CaptureBlockCheck = () => throw new IOException("hosts unreadable");
                await wizard.PollAsync();
                check(next.Text == "CHECK SYNC STATUS", "Classic Setup shows Check for unreadable hosts before " + expectedLabel);
                HellForgeForm.CaptureBlockCheck = () => null;
                await wizard.ContinueAsync();
                check(imports == expectedImports && managers == 0 && next.Text == expectedLabel,
                    "Classic Check respects " + (expectedImports == 0 ? "an open manager" : "a failed import awaiting retry"));
            }
            HellForgeWarbonds.AnyProcessNamed = name => name == "HellForge.Launcher";
            await CheckStatusAsync(0, "APPLY ACCOUNT IMPORT");
            HellForgeWarbonds.AnyProcessNamed = _ => false;
            await wizard.PollAsync();
            if (problem == "missing during import")
            {
                check(imports == 1 && managers == 0 && next.Text == "OPEN HELLFORGE TO SYNC",
                    "Classic Setup retires the retry immediately when the seal disappears during import");
                continue;
            }
            check(imports == 1 && next.Text == "RETRY IMPORT", "Classic Setup offers import retry before " + problem + " capture");
            await CheckStatusAsync(1, "RETRY IMPORT");
            if (problem == "corrupt") File.WriteAllText(seal, "{");
            else File.Delete(seal);
            if (problem == "missing before poll") await wizard.PollAsync();
            else await wizard.ContinueAsync();
            check(imports == 1 && managers == 0 && next.Text == "OPEN HELLFORGE TO SYNC" &&
                detail.Text.Contains("No verified capture"), "Classic import retry stops on a " + problem + " seal without starting capture");
        }
    }

    static async Task DirectSyncTests(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "sync-only"));
        var commands = new FakeCommands(root);
        var status = await new HellForgeClient(root, commands).StatusAsync();
        Directory.CreateDirectory(Path.Combine(root, "app", "capture"));
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
        File.WriteAllText(Path.Combine(root, "app", "catalogue-pinned.json"), "{}");
        var calls = new List<string>();
        HellForgeForm.CreateCommands = _ => commands;
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeForm.SelectAccountAction = (_, _) => { calls.Add("select"); return Task.CompletedTask; };
        HellForgeForm.ImportAccountAction = (_, _) => { calls.Add("import"); SeedWarbondFixture(root, true); return Task.FromResult(new WarbondOutcome(WarbondStatus.Unchanged)); };
        HellForgeForm.TryOpenWarbondsAction = (_, _) => { calls.Add("warbonds"); return Task.FromResult(new WarbondOutcome(WarbondStatus.Opened, 1)); };
        HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (_, _) =>
            Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""));
        var prefs = new HellForgePreferences { Mode = "regular", InstallRoot = root, PlayWithoutAccountSync = true,
            AutoPerformanceTier = false, DiscordRpcEnabled = false };
        await using var host = new WindowsForgeHost(prefs) { IsGameProcessRunning = () => false };
        void Put(string field, object? value) => typeof(WindowsForgeHost).GetField(field, Members)!.SetValue(host, value);
        Put("lastStatus", status);
        Put("refreshing", true); // No background discovery after the fixture exits.
        Task RunWork(Func<CancellationToken, Task> work) =>
            (Task)typeof(WindowsForgeHost).GetMethod("RunWorkAsync", Members)!.Invoke(host, [work])!;
        await RunWork(_ => throw new OperationCanceledException());
        check(host.GetHomeState().ToastNotice?.StartsWith("Operation cancelled") == true, "Windows reports a cancelled operation");
        await RunWork(_ => Task.CompletedTask);
        check(host.GetHomeState().ToastNotice == null, "successful Windows retry clears cancellation without a replacement toast");
        var visibility = new List<bool>();
        host.SetupVisibilityChanged += visibility.Add;
        Put("lastStatus", status with { RecoveryProblem = "Interrupted pack" });
        await host.TriggerSecondaryActionAsync();
        check(visibility.Count == 0 && calls.Count == 0 &&
            host.GetHomeState().ToastNotice == "Recover your interrupted pack change before syncing your account.",
            "Home blocks sync before entering the wizard during recovery");
        var intent = new HellForgeClient(root, commands).PackIntentPath;
        Directory.CreateDirectory(Path.GetDirectoryName(intent)!);
        File.WriteAllText(intent, "{}");
        Put("lastStatus", null);
        Put("toastNotice", null);
        var reads = commands.StatusReads;
        await host.SyncAccountFromSettingsAsync();
        check(visibility.Count == 0 && calls.Count == 0 && commands.StatusReads == reads + 1 &&
            host.GetHomeState().ToastNotice == "Recover your interrupted pack change before syncing your account.",
            "Settings checks uncached status and stops on interrupted recovery");
        File.Delete(intent);
        Put("lastStatus", null);
        host.CaptureAccountAsync = (_, _, _) =>
        {
            check(host.GetSetupState() is { SyncOnly: true, IsBusy: true, CanSkipAccountSync: false },
                "direct sync shows the live tracker without wizard navigation or the skip action");
            calls.Add("capture");
            return Task.CompletedTask;
        };
        foreach (var settings in new[] { false, true })
        {
            calls.Clear(); visibility.Clear();
            if (settings) await host.SyncAccountFromSettingsAsync();
            else await host.TriggerSecondaryActionAsync();
            check(visibility.SequenceEqual([true, false]) && calls.SequenceEqual(["capture", "import"]) &&
                host.GetSetupState().Step == 3 && !host.GetSetupState().PackReady,
                (settings ? "Settings resync" : "Home sync") + " starts on one click and returns without entering pack setup");
        }
        calls.Clear(); visibility.Clear();
        Put("lastAccount", new HellForgeAccountState(true, false, "verified"));
        await host.SyncAccountFromSettingsAsync();
        check(visibility.SequenceEqual([true, false]) && calls.SequenceEqual(["import"]),
            "a verified capture resumes import without starting another proxy");
        visibility.Clear();
        host.CaptureAccountAsync = (_, _, _) => throw new IOException("UAC declined");
        await host.SyncAccountFromSettingsAsync();
        check(visibility.SequenceEqual([true]) && host.GetSetupState() is { SyncOnly: true, IsBusy: false, Detail: "UAC declined",
            Headline: "Refresh your HD2 account snapshot", PrimaryActionLabel: "SYNC HD2 ACCOUNT", PrimaryActionEnabled: true },
            "failed resync cannot advance an old imported account to pack setup and enables retry");
        calls.Clear();
        host.CaptureAccountAsync = (_, _, _) => { calls.Add("retry"); throw new TimeoutException("Sync timed out"); };
        await host.TriggerSetupPrimaryActionAsync();
        check(calls.SequenceEqual(["retry"]) && host.CanClose(out _) && host.GetSetupState().Detail == "Sync timed out",
            "retry starts a fresh capture and a watchdog timeout releases the window");
        File.Delete(HellForgeAccountSync.ProxyPath(root));
        HellForgeForm.OpenManager = _ => calls.Add("manager");
        await host.TriggerSetupPrimaryActionAsync();
        var fallback = host.GetSetupState();
        check(calls.SequenceEqual(["retry", "manager"]) && fallback.PrimaryActionLabel.Contains("HELLFORGE") &&
            !fallback.Detail.Contains("administrator", StringComparison.OrdinalIgnoreCase),
            "missing proxy opens the manager without an elevation promise");
        HellForgeForm.CaptureBlockCheck = () => "Account sync cleanup is pending.";
        await host.TriggerSetupPrimaryActionAsync();
        check(host.GetSetupState() is { PrimaryActionLabel: "OPEN HELLFORGE TO CLEAN UP", Detail: AccountSyncTracker.ManagerCleanup }
            && calls.SequenceEqual(["retry", "manager", "manager"]), "missing proxy cleanup routes to the manager");
        calls.Clear();
        host.CleanupAccountAsync = (_, _) => { calls.Add("elevated"); return Task.CompletedTask; };
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
        await host.TriggerSetupPrimaryActionAsync();
        check(calls.SequenceEqual(["manager"]), "Step 3 manager cleanup never elevates when the proxy appears after render");
        host.ExitSetup();
        File.Delete(HellForgeAccountSync.ProxyPath(root));
        calls.Clear();
        check(host.GetHomeState().PrimaryActionLabel == "OPEN HELLFORGE TO CLEAN UP", "Home renders manager cleanup");
        File.WriteAllText(HellForgeAccountSync.ProxyPath(root), "fixture only");
        check(host.GetHomeState().PrimaryActionLabel == "OPEN HELLFORGE TO CLEAN UP", "Home click validation preserves manager cleanup");
        await host.TriggerPrimaryActionAsync();
        check(calls.SequenceEqual(["manager"]), "Home manager cleanup never elevates when the proxy appears after render");
        Put("captureBlock", null);

        var receiptPath = Path.Combine(root, "profiles", "default", HellForgeAccount.ReceiptName);
        File.Delete(receiptPath);
        calls.Clear(); visibility.Clear();
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        HellForgeForm.CaptureBlockCheck = () => "Account sync cleanup is pending.";
        host.CleanupAccountAsync = (_, _) =>
        {
            calls.Add("cleanup");
            HellForgeForm.CaptureBlockCheck = () => null;
            return Task.CompletedTask;
        };
        await host.SyncAccountFromSettingsAsync();
        check(calls.SequenceEqual(["cleanup", "import"]) && visibility.SequenceEqual([true, false]),
            "verified cleanup imports a waiting sealed account without another click or a new capture");

        var saved = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(area, "quick-setup-prefs.json"));
        try
        {
            var client = new HellForgeClient(root, commands);
            var upgrade = Path.Combine(HellForgeSetup.CacheRoot, "updates",
                Convert.ToHexString(SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(root.ToUpperInvariant()))).ToLowerInvariant() + ".json");
            Directory.CreateDirectory(Path.GetDirectoryName(upgrade)!);
            File.WriteAllText(upgrade, "{}");
            visibility.Clear();
            await host.SyncAccountFromSettingsAsync();
            check(visibility.Count == 0 && host.GetHomeState().ToastNotice?.Contains("interrupted HellForge upgrade") == true,
                "interrupted upgrades also block Settings sync");
            File.Delete(upgrade);
            // Skip is only offered before the first capture. Retire the prior sync fixture.
            File.Delete(Path.Combine(root, "profiles", "default", HellForgeAccount.ReceiptName));
            Directory.Delete(Path.Combine(root, "account-snapshot", "default"), true);
            Put("inSetup", true);
            Put("lastAccount", null);
            prefs.PlayWithoutAccountSync = false;
            var prefsPath = Path.Combine(area, "quick-setup-prefs.json");
            Directory.CreateDirectory(prefsPath + ".tmp");
            await host.SkipSetupAccountSyncAsync();
            check(!prefs.PlayWithoutAccountSync && host.GetSetupState() is { Step: 3, IsBusy: false } &&
                host.GetSetupState().Detail.StartsWith("Couldn't save preferences"), "failed skip save keeps Step 3 retryable");
            Directory.Delete(prefsPath + ".tmp");
            Directory.CreateDirectory(Path.GetDirectoryName(client.PackIntentPath)!);
            File.WriteAllText(client.PackIntentPath + ".gameplay.json", JsonSerializer.Serialize(new
            {
                Root = root, Catalog = HellForgeGameplayCatalog.Pinned.Id, State = "applied",
                Backup = Path.Combine(client.CacheRoot, "backups", "gameplay-fixture"), SnapshotSha256 = new string('a', 64)
            }));
            if ((await client.MissingGameplayAsync("regular")).Count != 0)
                throw new InvalidOperationException("Quick setup fixture requires a complete offline preset.");
            foreach (var skip in new[] { true, false })
            {
                visibility.Clear();
                Put("inSetup", true);
                Put("setupStep", 3);
                Put("setupPackReady", false);
                Put("lastAccount", skip ? null : new HellForgeAccountState(true, false, "verified"));
                prefs.PlayWithoutAccountSync = false;
                if (skip) await host.SkipSetupAccountSyncAsync();
                else
                {
                    check(host.GetSetupState().PrimaryActionLabel == "APPLY ACCOUNT IMPORT", "Step 3 offers the saved import");
                    await host.TriggerSetupPrimaryActionAsync();
                }
                var result = host.GetSetupState();
                check(visibility.SequenceEqual([false]) && result.PackReady && prefs.AppliedSelection == prefs.SelectionKey &&
                    prefs.PlayWithoutAccountSync == skip, (skip ? "Skip" : "Verified import") +
                    " applies the loadout and exits without extra setup clicks: " + result.Detail);
            }

            calls.Clear(); visibility.Clear();
            Put("lastAccount", null);
            Put("lastStatus", status);
            HellForgeForm.CaptureBlockCheck = () => "Account sync cleanup is pending.";
            await host.EnterSetupAsync();
            check(host.GetSetupState() is { Step: 3, PrimaryActionLabel: "CLEAN UP SYNC" } && calls.Count == 0,
                "full Setup waits for explicit cleanup consent");
            await host.TriggerSetupPrimaryActionAsync();
            check(calls.SequenceEqual(["cleanup"]) && visibility.SequenceEqual([true, false]) &&
                host.GetSetupState() is { Step: 4, PackReady: true } && commands.PlayCalls == 0,
                "cleanup of an already imported account finishes Step 4 without a poll, recapture or reimport");

            HellForgeForm.CaptureBlockCheck = () => "Account sync cleanup is pending.";
            await host.EnterSetupAsync();
            check(host.GetSetupState() is { Step: 3, PrimaryActionLabel: "CLEAN UP SYNC" },
                "cached import success cannot skip newly pending cleanup");
            await host.TriggerSetupPrimaryActionAsync();

            calls.Clear(); visibility.Clear();
            Put("lastAccount", new HellForgeAccountState(true, true, "Imported at last poll"));
            File.Delete(receiptPath);
            await host.SyncAccountFromSettingsAsync();
            check(calls.SequenceEqual(["import"]) && visibility.SequenceEqual([true, false]),
                "Settings uses the live import state when a receipt changed between Home polls");

            // A saved capture needs neither a new proxy nor an Import click.
            File.Delete(receiptPath);
            calls.Clear(); visibility.Clear();
            Put("lastAccount", null);
            Put("lastStatus", status);
            HellForgeWarbonds.AnyProcessNamed = name => name == "HellForge.Launcher";
            await host.EnterSetupAsync();
            check(calls.Count == 0 && host.GetSetupState().Step == 3, "Setup waits for the manager before automatic import");
            HellForgeWarbonds.AnyProcessNamed = _ => false;
            await (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)!;
            check(visibility.SequenceEqual([true, false]) && calls.SequenceEqual(["import"]) && host.GetSetupState().PackReady,
                "Setup auto-imports the sealed capture on manager close and finishes without capture or a click: " + host.GetSetupState().Detail);

            File.Delete(receiptPath);
            calls.Clear(); visibility.Clear();
            Put("lastAccount", null);
            Put("inSetup", true);
            Put("setupStep", 2);
            Put("setupGameReady", true);
            Put("setupPackReady", false);
            await host.TriggerSetupPrimaryActionAsync();
            check(calls.SequenceEqual(["import"]) && visibility.SequenceEqual([false]) && host.GetSetupState().PackReady,
                "ready Step 2 completes the sealed import and Step 4 without a Step 3 click");

            File.Delete(receiptPath);
            Directory.Delete(Path.Combine(root, "account-snapshot", "default"), true);
            calls.Clear(); visibility.Clear();
            Put("lastAccount", new HellForgeAccountState(false, false, "Not synced"));
            Put("lastStatus", status with { Multiplayer = false });
            Put("lastMods", await client.ModsAsync());
            Put("refreshing", false);
            HellForgeForm.SteamReadyCheck = () => true;
            host.CaptureAccountAsync = (_, _, _) => { calls.Add("capture"); return Task.CompletedTask; };
            check(host.GetHomeState().PrimaryActionLabel.Contains("SYNC"), "Home discloses sync before applying the loadout");
            commands.PendingStatus = Task.FromCanceled<JsonElement>(new CancellationToken(true));
            await host.TriggerPrimaryActionAsync();
            check(calls.Count == 0 && visibility.Count == 0, "cancelled loadout preparation never opens sync or requests elevation");
            commands.PendingStatus = null;
            Put("lastError", null);
            Put("lastMods", await client.ModsAsync());
            Put("lastStatus", status with { Multiplayer = false });
            await host.TriggerPrimaryActionAsync();
            check(calls.SequenceEqual(["capture", "import"]) && visibility.SequenceEqual([true, false]) && commands.PlayCalls == 0,
                "Home applies the mode and syncs in a single click without launching: " + host.GetHomeState().ToastNotice);
        }
        finally { Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", saved); }
    }

    static async Task SetupHandoffTests(string area, Action<bool, string> check)
    {
        var a = CreateForgeRoot(Path.Combine(area, "setup-owner-a"));
        var b = CreateForgeRoot(Path.Combine(area, "setup-owner-b"));
        var first = new FakeCommands(a);
        var second = new FakeCommands(b);
        var ready = await first.RunAsync(["status"]);
        var readyB = await new FakeCommands(b).RunAsync(["status"]);
        string user = "fixture-a";
        HellForgeForm.ReviewUser = () => user;
        HellForgeForm.CreateCommands = path => path == a ? first : path == b ? second : throw new InvalidOperationException();
        HellForgeForm.CaptureBlockCheck = () => null;
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        Game.IsRunningCheck = () => false;
        int imports = 0;
        HellForgeForm.ImportAccountAction = (_, _) => { imports++; throw new IOException("Fixture stops before account import."); };
        var saved = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", Path.Combine(area, "setup-owner-prefs.json"));
        try
        {
            var prefs = new HellForgePreferences { InstallRoot = a, Mode = "regular", DiscordRpcEnabled = false, AutoPerformanceTier = false };
            await using var host = new WindowsForgeHost(prefs) { IsGameProcessRunning = () => false };
            void Put(string field, object? value) => typeof(WindowsForgeHost).GetField(field, Members)!.SetValue(host, value);
            object? Read(string field) => typeof(WindowsForgeHost).GetField(field, Members)!.GetValue(host);
            Task Poll() => (Task)typeof(WindowsForgeHost).GetMethod("PollSetupAsync", Members)!.Invoke(host, null)!;
            Task Pick(Task<string?> result)
            {
                Put("pickFolderAsync", (Func<string, Task<string?>>)(_ => result));
                return host.BrowseSetupFolderAsync(existing: true);
            }
            Put("inSetup", true);
            Put("refreshing", true); // No Home refresh or file discovery on exit.
            Put("setupInstallRoot", a);
            Put("setupFolder", a);
            Put("setupGameReady", true);
            Put("setupPackReady", true);
            Put("lastAccount", new HellForgeAccountState(true, true, "prior"));
            var old = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
            first.PendingStatus = old.Task;
            var outstanding = Poll();
            var selected = Pick(Task.FromResult<string?>(b));
            check(Read("setupGameReady") is false && Read("setupPackReady") is false && Read("lastAccount") == null,
                "setup target change withdraws old readiness while the previous status is pending");
            old.SetResult(ready);
            await Task.WhenAll(outstanding, selected);
            check(second.StatusReads == 1 && Read("lastStatus") is HellForgeStatus current && current.Root == b &&
                  Read("setupGameReady") is true, "setup refreshes the newly selected installation after a skipped poll");

            var pending = new TaskCompletionSource<JsonElement>(TaskCreationOptions.RunContinuationsAsynchronously);
            second.PendingStatus = pending.Task;
            first.PendingStatus = null;
            var before = second.StatusReads;
            outstanding = Poll();
            var middle = Pick(Task.FromResult<string?>(a));
            second.PendingStatus = Task.FromException<JsonElement>(new IOException("new review unavailable"));
            selected = Pick(Task.FromResult<string?>(b));
            pending.SetResult(readyB);
            await Task.WhenAll(outstanding, middle, selected);
            check(second.StatusReads == before + 2 && Read("setupGameReady") is false && Read("lastStatus") == null,
                "setup A to B to A requires a fresh review and does not trust a stale success");
            second.PendingStatus = null;

            var late = new TaskCompletionSource<string?>(TaskCreationOptions.RunContinuationsAsynchronously);
            var picker = Pick(late.Task);
            await Pick(Task.FromResult<string?>(null));
            late.SetResult(a);
            await picker;
            check(prefs.InstallRoot == b && (string?)Read("setupInstallRoot") == b,
                "cancelling the latest picker cannot revive a superseded choice");
            await Pick(Task.FromResult<string?>(a));
            late = new(TaskCreationOptions.RunContinuationsAsynchronously);
            picker = Pick(late.Task);
            host.ExitSetup();
            late.SetResult(b);
            await picker;
            check(prefs.InstallRoot == a && (string?)Read("setupInstallRoot") == a,
                "a folder picker completing after wizard exit cannot change the saved installation");

            Put("inSetup", true);
            Put("setupPackReady", true);
            Put("setupGameReady", true);
            var drive = Path.GetPathRoot(a)!;
            var target = Path.Combine(area, "fresh-target");
            Put("setupDrives", new[] { new LocalDriveOption(drive, "fixture", 100, 200, true, target) });
            late = new(TaskCreationOptions.RunContinuationsAsynchronously);
            picker = Pick(late.Task);
            host.SelectSetupDrive(drive);
            late.SetResult(b);
            await picker;
            check((string?)Read("setupFolder") == target && Read("setupInstallRoot") == null &&
                  Read("setupPackReady") is false && Read("setupGameReady") is false && prefs.InstallRoot == a,
                "new drive retires previous readiness and an outstanding picker without replacing saved installation");

            SeedWarbondFixture(a, createReceipt: false);
            const string preview = """{"categories":{"level":{"vanilla":"1,000 XP"}}}""";
            for (int scenario = 0; scenario < 5; scenario++)
            {
                var response = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
                var previewStarted = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
                int previews = 0;
                HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (args, _) =>
                {
                    if (args[1] != "import-preview") throw new InvalidOperationException();
                    previews++;
                    previewStarted.TrySetResult();
                    return response.Task;
                });
                Put("inSetup", true);
                Put("setupStep", 3);
                Put("setupInstallRoot", a);
                prefs.InstallRoot = a;
                Put("syncRequested", true);
                Put("lastAccount", null);
                var prior = imports;
                var review = Poll();
                // Exercise ownership changes during a pending preview, after the background owner check.
                await previewStarted.Task.WaitAsync(TimeSpan.FromSeconds(5));
                if (scenario == 0) host.ExitSetup();
                if (scenario == 1) user = "fixture-b";
                var switched = scenario == 2 ? Pick(Task.FromResult<string?>(b)) : Task.CompletedTask;
                if (scenario == 3) HellForgeForm.CaptureBlockCheck = () => "Capture still active";
                response.SetResult(preview);
                await Task.WhenAll(review, switched);
                HellForgeForm.CaptureBlockCheck = () => null;
                check(previews == 1 && (scenario == 4
                    ? imports == prior + 1 && Read("lastAccount") is HellForgeAccountState { Captured: true }
                    : imports == prior && Read("lastAccount") == null),
                    "wizard account review and import ownership: " + new[] { "exit", "changed user", "different installation", "new capture block", "active request" }[scenario]);
            }
        }
        finally { Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", saved); }
    }

    static async Task ReviewHandoffTests(string area, Action<bool, string> check)
    {
        foreach (bool avalonia in new[] { true, false })
        {
            var label = avalonia ? "Avalonia" : "WinForms";
            var root = CreateForgeRoot(Path.Combine(area, "review-handoff-" + label));
            SeedWarbondFixture(root, createReceipt: true);
            var cmds = new FakeCommands(root);
            var user = "fixture-a";
            HellForgeForm.ReviewUser = () => user;
            HellForgeForm.CreateCommands = _ => cmds;
            HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (args, _) =>
                args[1] == "import-preview" ? Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""")
                : throw new InvalidOperationException("Unexpected review action."));
            var prefs = new HellForgePreferences
            {
                InstallRoot = root, Mode = "regular", AutoPerformanceTier = false, DiscordRpcEnabled = false
            };
            await using var host = avalonia ? new WindowsForgeHost(prefs) { IsGameProcessRunning = () => false } : null;
            using var form = avalonia ? null : new HellForgeForm(prefs);
            SynchronizationContext.SetSynchronizationContext(null);
            object ui = (object?)host ?? form!;
            object? Read(string name) => ui.GetType().GetField(name, Members)!.GetValue(ui);
            Task Refresh() => (Task)ui.GetType().GetMethod("RefreshAsync", Members)!.Invoke(ui, null)!;
            bool Cleared() => Read("lastAccount") == null && Read("lastAccountOwner") == null &&
                Read("lastAccountFingerprint") == null && Read("warbondsPending") is false &&
                Read("lastError")?.ToString()?.Contains("changed during review") == true;
            int attempts = 0;
            HellForgeWarbonds.AnyProcessNamed = _ => false;
            HellForgeForm.TryOpenWarbondsAction = async (_, _) =>
            {
                await Task.Yield();
                ++attempts;
                user = "fixture-b";
                return new WarbondOutcome(WarbondStatus.Opened, 1);
            };
            await Refresh();
            check(attempts == 1 && Cleared(), label + " drops the old account after a switch during owned-item review");

            foreach (var fail in new[] { false, true })
            {
                user = fail ? "fixture-c" : "fixture-d";
                HellForgeWarbonds.AnyProcessNamed = name => name == "HellForge.Launcher";
                HellForgeForm.TryOpenWarbondsAction = (_, _) => Task.FromResult(new WarbondOutcome(WarbondStatus.Deferred));
                await Refresh();
                check(Read("lastAccount") is HellForgeAccountState { Imported: true } && Read("warbondsPending") is true,
                    label + " keeps a retry after a verified same-user review");
                HellForgeWarbonds.AnyProcessNamed = _ => false;
                var retries = 0;
                HellForgeForm.OpenWarbondsAction = async (_, _) =>
                {
                    await Task.Yield();
                    ++retries;
                    user = "fixture-b";
                    if (fail) throw new IOException("Fixture retry failed");
                    return 1;
                };
                await Refresh();
                check(retries == 1 && Cleared(), label + " rejects a replaced user's pending result, failure=" + fail);
            }

            // The root can change between reading the directory and finishing
            // account review. Returning to this install must retry the lost read.
            user = "fixture-e";
            HellForgeForm.TryOpenWarbondsAction = (_, _) => Task.FromResult(new WarbondOutcome(WarbondStatus.Unchanged));
            HellForgeWarbonds.AnyProcessNamed = _ => false;
            await Refresh();
            var initial = Read("lastMods") as HellForgeMods;
            int reads = cmds.ModReads;
            check(initial?.Mods.Count == cmds.Mods.Count, label + " starts with the current mod list");
            cmds.Mods.RemoveAt(cmds.Mods.Count - 1);
            File.WriteAllText(Path.Combine(root, "mods", "pending-change.json"), "{}");
            cmds.DuringModRead = () => prefs.InstallRoot = Path.Combine(area, "other-" + label);
            await Refresh();
            check(cmds.ModReads == reads + 1 && ReferenceEquals(initial, Read("lastMods")),
                label + " drops a mod read when the installation changes");
            prefs.InstallRoot = root;
            cmds.DuringModRead = null;
            await Refresh();
            check(cmds.ModReads == reads + 2 && (Read("lastMods") as HellForgeMods)?.Mods.Count == cmds.Mods.Count,
                label + " never reuses the old mod list with a discarded read's directory stamp");
            var published = Read("lastMods");
            await Refresh();
            check(cmds.ModReads == reads + 2 && ReferenceEquals(published, Read("lastMods")),
                label + " retains a completed mod read during an unchanged idle poll");

            var client = new HellForgeClient(root, cmds);
            var cache = await client.PollModsAsync(null, running: false, CancellationToken.None);
            int start = cmds.ModReads;
            File.WriteAllText(Path.Combine(root, "mods", "second-change.json"), "{}");
            var current = await client.PollModsAsync(cache, running: true, CancellationToken.None);
            check(ReferenceEquals(current, cache) && cmds.ModReads == start,
                label + " preserves the active session list despite a pending disk change");
            var changed = await client.PollModsAsync(current, running: false, CancellationToken.None);
            check(changed.Stamp != current.Stamp && cmds.ModReads == start + 1,
                label + " checks pending changes again when the session ends");
            start++;
            var expired = await client.PollModsAsync(changed with { ReadUtc = DateTime.UtcNow.AddMinutes(-2) },
                running: false, CancellationToken.None);
            check(cmds.ModReads == start + 1 && expired.Stamp == changed.Stamp,
                label + " checks unchanged idle content after a minute");
            start++;
            var switched = await client.PollModsAsync(expired with { Root = Path.Combine(area, "other-" + label) },
                running: true, CancellationToken.None);
            check(cmds.ModReads == start + 1 && switched.Root == client.Root && switched.Stamp == null,
                label + " never reuses a different install's mod list during play");
            start++;
            var returned = await client.PollModsAsync(switched, running: false, CancellationToken.None);
            check(cmds.ModReads == start + 1 && returned.Stamp == changed.Stamp,
                label + " confirms a first mid-session read at the next idle refresh");

            if (host != null)
            {
                void WriteField(string name, object? val) => typeof(WindowsForgeHost).GetField(name, Members)!.SetValue(host, val);
                WriteField("squadReporter", new SquadReportClient(baseUrl: ""));
                foreach (int exit in new[] { 0, 1 })
                {
                    var run = Guid.NewGuid().ToString("N");
                    cmds.LastRun = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", run)).FullName;
                    var result = Path.Combine(cmds.LastRun, "result.json");
                    File.WriteAllText(result, JsonSerializer.Serialize(new { completedUtc = DateTimeOffset.UtcNow, exitCode = exit }));
                    using (File.Open(result, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                    {
                        await Refresh();
                        var pending = Read("lastTriage") as CrashTriageResult;
                        check(pending is { Kind: CrashKind.UnconfirmedExit, ExitCode: null, ShouldUploadCrash: false } &&
                            pending.SessionId == run && !SquadReportClient.ShouldReportSessionCompletion(pending),
                            $"a locked result cannot report an invented crash or completion, exit={exit}");
                        if (exit == 1)
                        {
                            File.WriteAllText(Path.Combine(cmds.LastRun, "modloader.log"), "11:20:59.076 crash: game fault");
                            var fault = CrashTriage.AnalyzeLastSession(root, await client.StatusAsync());
                            check(fault is { Kind: CrashKind.UnexpectedCrash, ShouldUploadCrash: true },
                                "a locked result cannot suppress independent crash evidence");
                        }
                    }
                    await Refresh();
                    var final = Read("lastTriage") as CrashTriageResult;
                    check(final?.SessionId == run && final.ExitCode == exit &&
                        final.Kind == (exit == 0 ? CrashKind.Clean : CrashKind.UnexpectedCrash) &&
                        Read("lastProcessedSessionKey") == null,
                        $"next idle refresh recovers the same session's exit after unlock without spurious cold-boot completion, exit={exit}");
                    await Refresh();
                    check(ReferenceEquals(final, Read("lastTriage")), $"resolved triage stays cached, exit={exit}");
                }

                // Active session ending while result.json stays locked past the 150 ms retry
                // must defer post-session completion until the next unlocked idle refresh.
                foreach (int exit in new[] { 0, 1 })
                {
                    var run = Guid.NewGuid().ToString("N");
                    cmds.LastRun = Directory.CreateDirectory(Path.Combine(root, "logs", "sessions", run)).FullName;
                    cmds.Running = true;
                    await Refresh();
                    check(Read("sessionWasActive") is true, $"active session observed before locked exit, exit={exit}");
                    cmds.Running = false;
                    var result = Path.Combine(cmds.LastRun, "result.json");
                    var completedAt = DateTimeOffset.UtcNow;
                    File.WriteAllText(result, JsonSerializer.Serialize(new { completedUtc = completedAt, exitCode = exit }));
                    WriteField("toastNotice", null);
                    WriteField("lastProcessedSessionKey", null);
                    using (File.Open(result, FileMode.Open, FileAccess.ReadWrite, FileShare.None))
                    {
                        await Refresh();
                        var pending = Read("lastTriage") as CrashTriageResult;
                        check(pending is { ResultLocked: true, Kind: CrashKind.UnconfirmedExit } &&
                            Read("pendingEndedSessionId") as string == run &&
                            Read("lastProcessedSessionKey") == null &&
                            Read("toastNotice") == null,
                            $"ended active session defers completion while result.json stays locked, exit={exit}");
                    }
                    await Refresh();
                    var final = Read("lastTriage") as CrashTriageResult;
                    var expectedKey = $"{run}|{completedAt.ToUnixTimeSeconds()}|{exit}";
                    check(final?.SessionId == run && final.ExitCode == exit &&
                        Read("pendingEndedSessionId") == null &&
                        Read("lastProcessedSessionKey") as string == expectedKey &&
                        (exit == 0 ? Read("toastNotice") == null : (Read("toastNotice") as string)?.Contains("closed unexpectedly") == true),
                        $"unlocking ended active session executes deferred completion once, exit={exit}");
                }
            }
        }
    }

    static async Task ClassicResyncAfterRestore(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "classic-restore"));
        SeedWarbondFixture(root, createReceipt: true);
        var profile = Path.Combine(root, "profiles", "default");
        var receipt = Path.Combine(profile, HellForgeAccount.ReceiptName);
        var legacy = JsonNode.Parse(File.ReadAllText(receipt))!.AsObject();
        legacy.Remove("account");
        legacy["policy"] = "one-way-v1";
        legacy["importedUtc"] = "2026-11-01T12:00:00Z";
        File.WriteAllText(receipt, legacy.ToJsonString());
        var backups = Directory.CreateDirectory(Path.Combine(profile, "backups"));
        File.WriteAllText(Path.Combine(backups.FullName, "20261102-000000-000-restore.json"), "{}");
        var seal = Path.Combine(root, "account-snapshot", "default", "seal.json");
        var stale = File.ReadAllText(seal);
        var cmds = new FakeCommands(root);
        int opened = 0, imports = 0;
        HellForgeForm.CreateCommands = _ => cmds;
        HellForgeForm.CreateAccount = path => new HellForgeAccount(path, (args, _) =>
        {
            if (args[1] == "import") imports++;
            return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
        });
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        HellForgeForm.ShowPrompt = (_, _, _, _, _) => DialogResult.OK;
        HellForgeForm.OpenManager = _ => opened++;
        using var form = new HellForgeForm(new HellForgePreferences { InstallRoot = root, Mode = "regular" });
        SynchronizationContext.SetSynchronizationContext(null);
        await Invoke(form, "SyncAccountAsync");
        check(opened == 1 && imports == 0 && Field<bool>(form, "syncRequested") &&
            File.ReadAllText(seal) == stale && File.ReadAllText(receipt + ".v1.bak") == legacy.ToJsonString() &&
            JsonNode.Parse(File.ReadAllText(receipt))!["account"] != null,
            "classic resync binds the restored v1 character and opens fresh capture without replaying the old seal");
        File.WriteAllText(seal, stale.Replace("11-01", "11-03"));
        await Invoke(form, "RefreshAsync");
        check(imports == 1 && opened == 1 && !Field<bool>(form, "syncRequested") &&
            (await HellForgeForm.CreateAccount(root).ReadAsync()).Imported,
            "classic resync imports the replacement post-restore capture exactly once");
    }

    static async Task WindowsImportBudget(string area, Action<bool, string> check)
    {
        var root = CreateForgeRoot(Path.Combine(area, "sync-budget"));
        SeedWarbondFixture(root, createReceipt: false);
        var commands = new FakeCommands(root);
        var backend = new List<string>();
        var progressLog = new List<OperationProgress>();
        var account = new HellForgeAccount(root, (args, _) =>
        {
            backend.Add(args[1]);
            return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}""");
        });
        var client = new HellForgeClient(root, commands) { CreateAccount = _ => account };
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        var seal = Path.Combine(root, "account-snapshot", "default", "seal.json");
        client.ImportProgress = new SyncProgress<OperationProgress>(progressLog.Add);
        await using var home = new WindowsForgeHost(new HellForgePreferences { InstallRoot = root, Mode = "regular",
            DiscordRpcEnabled = false, AutoPerformanceTier = false }) { IsGameProcessRunning = () => false };
        int notifications = 0;
        home.StateChanged += () => notifications++;
        await home.SelectModeAsync("regular");
        check(notifications == 0 && home.GetHomeState().Detail == OperationProgress.Startup,
            "Modern displays startup guidance and repeat mode selection schedules no estimate");
        using (File.Open(Path.Combine(root, "profiles", "default", "profile.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            string? hint = null;
            try { await account.ImportAsync(); } catch (IOException error) { hint = HellForgeForm.FailureSummary(error.ToString()); }
            check(hint == AccountSyncTracker.ImportBusy && backend.Count == 0, "profile lock gives actionable recovery for a saved capture before dispatch");
        }
        foreach (var expected in new[] { WarbondStatus.Opened, WarbondStatus.Unchanged })
        {
            bool writes = expected == WarbondStatus.Opened;
            if (!writes) File.WriteAllText(seal, File.ReadAllText(seal).Replace("11-01", "11-02"));
            commands.StatusReads = commands.ProfileReads = commands.ProfileSelections = 0;
            backend.Clear();
            progressLog.Clear();
            var outcome = await client.ImportAccountAsync(default, HellForgeForm.ReviewUser);
            check(progressLog.Where(p => p.ItemCount == 4).Select(p => p.ItemIndex).SequenceEqual(new[] { 1, 2, 3, 4 }) &&
                progressLog.Any(p => p.Stage == "Verifying account") && progressLog.Last().Stage.Contains("Warbonds"),
                "import progress covers all four sealed files, verification and Warbonds");
            var review = await client.ReviewAfterImportAsync(account, HellForgeForm.ReviewUser, default, outcome);
            check(outcome.Status == expected && review.State.Imported && review.Fingerprint != null &&
                commands.StatusReads == (writes ? 4 : 3) && commands.ProfileReads == 1 && commands.ProfileSelections == 1 &&
                backend.SequenceEqual(writes ? ["import-preview", "import", "import-preview", "import-preview"]
                    : new[] { "import-preview", "import", "import-preview" }),
                $"Windows sync budget after promotion ({outcome.Status}): {commands.StatusReads + commands.ProfileReads + commands.ProfileSelections} CLI, {backend.Count} backend");
        }
    }

    static async Task AsyncFlowTests(string area, Action<bool, string> check)
    {
        SynchronizationContext.SetSynchronizationContext(null);
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        HellForgeForm.SteamReadyCheck = () => true;
        HellForgeForm.ReviewUser = () => "fixture-a";
        HellForgeForm.CaptureBlockCheck = () => null;
        var root = CreateForgeRoot(Path.Combine(area, "forge-async-flows"));
        SeedWarbondFixture(root, createReceipt: false);
        var cmds = new FakeCommands(root);
        int previewCalls = 0;
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct)
        {
            if (args[1] == "import-preview") { previewCalls++; return Task.FromResult("""{"categories":{"level":{"vanilla":"1,000 XP"}}}"""); }
            if (args[1] == "import")
            {
                File.WriteAllText(Path.Combine(args[2], "profile.json"),
                    """{"schemaVersion":1,"progression":{"experience":1000},"customization":{"items":[]},"inventory":{"items":[]}}""");
                return Task.FromResult("fixture imported");
            }
            throw new InvalidOperationException("Unexpected backend command: " + string.Join(' ', args));
        }
        HellForgeForm.CreateCommands = _ => cmds;
        HellForgeForm.CreateAccount = r => new HellForgeAccount(r, Backend);

        using var form = new HellForgeForm(new HellForgePreferences { InstallRoot = root, Mode = "regular" });
        SynchronizationContext.SetSynchronizationContext(null);
        var message = Field<Label>(form, "message"); var detail = Field<Label>(form, "detail"); var state = Field<Label>(form, "state");
        var primary = Field<Button>(form, "launch");
        message.Parent!.Controls.Remove(message);
        using var detached = message;

        // Manager fallback keeps the instructions inline instead of blocking on a modal.
        var snapshotMeta = Path.Combine(root, "account-snapshot", "default", "snapshot.json");
        var savedSnapshotMeta = File.ReadAllText(snapshotMeta);
        File.WriteAllText(snapshotMeta, """{"progression":false}""");
        await Invoke(form, "RefreshAsync");
        check(state.Text == "Import your HD2 account", "uncaptured fixture starts in Import your HD2 account");
        var syncOrder = new List<string>();
        HellForgeForm.ShowPrompt = (_, _, _, _, _) => { syncOrder.Add("prompt"); return DialogResult.OK; };
        HellForgeForm.OpenManager = _ => syncOrder.Add("open-manager");
        await Invoke(form, "SyncAccountAsync");
        check(syncOrder.SequenceEqual(new[] { "open-manager" }) && Field<bool>(form, "syncRequested"),
            "sync opens the manager immediately and waits for a verified capture without an extra OK click");
        File.WriteAllText(snapshotMeta, savedSnapshotMeta);
        Set(form, "syncRequested", false);
        await Invoke(form, "RefreshAsync");
        check(state.Text == "Apply your account import", "restored capture enters Apply your account import");

        // 2. #6: Import while HellForge.Launcher is open defers Warbonds, reports it, blocks Launch, and retries on Refresh when window closes
        HellForgeWarbonds.AnyProcessNamed = name => name == "HellForge.Launcher";
        int selections = cmds.ProfileSelections, profiles = cmds.ProfileReads, statuses = cmds.StatusReads;
        await Invoke(form, "SyncAccountAsync");
        check(cmds.ProfileSelections == selections + 1 && cmds.ProfileReads == profiles + 1 && cmds.StatusReads == statuses + 3,
            $"classic sealed sync budget: {cmds.StatusReads - statuses} status calls including refresh, one profiles read and one selection");
        check(state.Text == "Ready to launch" && Field<bool>(form, "warbondsPending") && !message.Visible &&
            detail.Text == "Account imported. Close the HellForge window to unlock your owned Warbonds.",
            "deferred Warbonds during import preserve headline-changing message telling player to close HellForge");
        await Invoke(form, "LaunchAsync");
        check(cmds.PlayCalls == 0 && Field<bool>(form, "warbondsPending") &&
            detail.Text == "Close the HellForge window before launching to unlock your owned Warbonds.",
            "LaunchAsync refuses to start while pending Warbonds are blocked by an open HellForge window");

        // Close HellForge.Launcher and verify RefreshAsync retries Warbonds immediately without re-running backend review
        HellForgeWarbonds.AnyProcessNamed = _ => false;
        int previewsBefore = previewCalls;
        await Invoke(form, "RefreshAsync");
        // One import-preview inside OpenAsync is expected; ReviewAccountAsync must NOT also run.
        check(!Field<bool>(form, "warbondsPending") && previewCalls == previewsBefore + 1 &&
            detail.Text == "Opened 1 owned Warbonds" &&
            JsonNode.Parse(File.ReadAllText(Path.Combine(root, "profiles", "default", "profile.json")))!["inventory"]!["items"]!.AsArray().Count == 1,
            "closing HellForge window causes immediate Warbond retry on next RefreshAsync within the 5-min cache window");

        // Verify LaunchAsync also retries pending Warbonds directly when window has closed
        Set(form, "warbondsPending", true);
        int warbondRetries = 0;
        var prevOpenWarbonds = HellForgeForm.OpenWarbondsAction;
        var ensure = HellForgeForm.EnsureAccountAction;
        bool verified = false;
        HellForgeForm.EnsureAccountAction = async (client, ct) =>
        {
            var profile = await ensure(client, ct);
            verified = true;
            return profile;
        };
        HellForgeForm.OpenWarbondsAction = (client, ct) =>
        {
            check(verified, "launch validates the imported character before retrying its Warbonds");
            warbondRetries++;
            return prevOpenWarbonds(client, ct);
        };
        await Invoke(form, "LaunchAsync");
        check(warbondRetries == 1 && !Field<bool>(form, "warbondsPending") && cmds.PlayCalls == 1,
            "LaunchAsync retries pending Warbonds after account verification and before play when manager is closed");
        HellForgeForm.OpenWarbondsAction = prevOpenWarbonds;
        HellForgeForm.EnsureAccountAction = ensure;

        // 3. #9: Headline-changing operation completion message (e.g. "Ready to launch") is preserved into detail
        await Invoke(form, "OperationAsync", (Func<Task>)(() => {
            Set(form, "lastAccount", new HellForgeAccountState(false, false, "reset"));
            message.Text = "Your Star Wars pack is installed.";
            return Task.CompletedTask;
        }));
        // Seed state so headline was NOT "Ready to launch" before OperationAsync
        Set(form, "lastAccount", new HellForgeAccountState(true, false, "Captured")); View(form);
        check(state.Text == "Apply your account import", "pre-operation state changes headline to Apply your account import");
        await Invoke(form, "OperationAsync", (Func<Task>)(() => {
            message.Text = "Your HD2 account is imported for all three modes.";
            return Task.CompletedTask;
        }));
        check(state.Text == "Ready to launch" && detail.Text == "Your HD2 account is imported for all three modes." && !message.Visible,
            "headline-changing operation preserves completion message into detail on first post-op view");

        // 4. #5: Failed operation survives subsequent 5-second RefreshAsync headline transition from Needs attention
        await Invoke(form, "OperationAsync", (Func<Task>)(() => throw new HttpRequestException(
            "An attempt was made to access a socket in a way forbidden by its access permissions.", new SocketException(10013))));
        check(state.Text == "Needs attention" && primary.Text == "RETRY" &&
            detail.Text == "GitHub didn't respond. Try again in a few minutes.",
            "failed operation shows Needs attention with socket network failure summary");
        await Invoke(form, "RefreshAsync");
        check(state.Text == "Ready to launch" && primary.Text == "LAUNCH REGULAR HELLFORGE" &&
            detail.Text == "GitHub didn't respond. Try again in a few minutes.",
            "subsequent successful RefreshAsync restores Ready to launch without wiping failed operation error");
        await Invoke(form, "RefreshAsync");
        check(detail.Text == "GitHub didn't respond. Try again in a few minutes.",
            "second RefreshAsync still preserves operationFailure until next user operation");
        await Invoke(form, "OperationAsync", (Func<Task>)(() => Task.CompletedTask));
        var readyStatus = Field<HellForgeStatus>(form, "lastStatus");
        check(OptionalField<string>(form, "operationFailure") == null &&
            detail.Text == "Windows may ask for network approval on your first launch. Choose difficulty 1–11 at the war table.",
            "starting next operation clears operationFailure and shows first-launch Ready to launch notice before first run");
        Set(form, "lastStatus", readyStatus with { HasRun = true }); View(form);
        check(detail.Text == "Choose difficulty 1–11 at the war table.",
            "once a session has run, Ready to launch hides the first-launch firewall notice");

        // 4b. F6 + F12 regressions: LaunchAcceptedMessage never masks a failure even from Last session needs attention; 512/408 non-HTTP numbers don't become GitHub outages.
        Set(form, "lastStatus", readyStatus with { LastStatus = "failed", LastFailure = "Process exited 42" }); View(form);
        Set(form, "message", message);
        message.Text = "HellForge accepted the launch and session status will update here."; View(form);
        check(state.Text == "Last session needs attention" && message.Text == "" && detail.Text.Contains("Session details"),
            "LaunchAcceptedMessage never masks LastFailure even when already displaying Last session needs attention");
        check(!HellForgeForm.FailureSummary("Copied 512 files in 408 ms").StartsWith("GitHub") &&
            HellForgeForm.FailureSummary("Response status code does not indicate success: 503 (Service Unavailable)").StartsWith("GitHub"),
            "non-HTTP 5xx/408 counts stay out of GitHub outages while real HTTP status failures still match");
        check(HellForgeForm.FailureSummary("Close the official HellForge window, then continue. Your game copy and account will be kept.") == "Close the HellForge window before continuing." &&
            HellForgeForm.FailureSummary("Close the official HellForge window before upgrading.") == "Close the HellForge window before continuing." &&
            HellForgeForm.FailureSummary("End HD2/account sync before upgrading Forge.") == "Close Helldivers 2 and finish account sync before upgrading Forge." &&
            HellForgeForm.FailureSummary("Wait for the Forge session/CLI to finish before upgrading.") == "Wait for the running Forge session to finish before upgrading.",
            "upgrade idle checks produce specific actionable summaries instead of generic Session details fallback");
        Set(form, "lastStatus", readyStatus with { HasRun = true }); View(form);

        // 4c. F16 CLONEDIVERS_FORGE_PREFS env var isolation seam.
        var customPrefsPath = Path.Combine(area, "isolated-prefs", "forge.json");
        var prevPrefsEnv = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", customPrefsPath);
        try
        {
            var custom = new HellForgePreferences { InstallRoot = root, Mode = "empire", Texture = "reduced512", EnemySkin = "mixed-droids" };
            custom.Save();
            var reloaded = HellForgePreferences.Load();
            check(File.Exists(customPrefsPath) && reloaded.Mode == "empire" && reloaded.Texture == "reduced512" && reloaded.EnemySkin == "mixed-droids" &&
                HellForgeSetup.DefaultRoot != root && HellForgeSetup.CacheRoot.StartsWith(Path.GetDirectoryName(customPrefsPath)!, StringComparison.OrdinalIgnoreCase),
                "CLONEDIVERS_FORGE_PREFS isolates preferences and setup cache from real user AppData");
        }
        finally { Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prevPrefsEnv); }

        // 5. #12: Unreadable hosts file (IOException / UnauthorizedAccessException) shows Session details rather than OPEN HELLFORGE
        HellForgeForm.CaptureBlockCheck = () => throw new IOException("hosts locked by security software");
        await Invoke(form, "RefreshAsync");
        check(Field<bool>(form, "captureBlockUnreadable") && state.Text == "Review account sync cleanup" &&
            detail.Text.Contains("hosts") && detail.Text.Contains("Session details") &&
            primary.Text == "VIEW DETAILS" && Field<bool>(form, "detailsAction") &&
            !Field<ToolStripMenuItem>(form, "accountSync").Enabled && !Field<ToolStripMenuItem>(form, "prepare").Enabled,
            "unreadable hosts file shows Session details guidance instead of OPEN HELLFORGE sync cleanup");
        HellForgeForm.CaptureBlockCheck = () => null;
        await Invoke(form, "RefreshAsync");
        check(!Field<bool>(form, "captureBlockUnreadable") && state.Text == "Ready to launch",
            "clearing unreadable hosts restores normal Ready to launch state");

        // 6. #8: captureBlock + signed-out Steam click invokes OpenSteamClient instead of OpenManager
        int steamClicks = 0, managerClicks = 0;
        HellForgeForm.OpenSteamClient = () => steamClicks++;
        HellForgeForm.OpenManager = _ => managerClicks++;
        Set(form, "captureBlock", "Account sync cleanup is pending");
        Set(form, "captureBlockUnreadable", false);
        HellForgeForm.SteamReadyCheck = () => false;
        View(form);
        check(primary.Text == "OPEN STEAM", "signed-out Steam takes precedence over captureBlock in UpdateState");
        Set(form, "refreshCompletion", null);
        typeof(Button).GetMethod("OnClick", Members)!.Invoke(primary, [EventArgs.Empty]);
        while (Field<bool>(form, "working") || Field<bool>(form, "refreshing")) await Task.Delay(5);
        if (OptionalField<TaskCompletionSource>(form, "refreshCompletion") is { } pendingClick)
            await pendingClick.Task;
        check(steamClicks == 1 && managerClicks == 0, "captureBlock + signed-out Steam click invokes Steam instead of OpenManager");
        HellForgeForm.SteamReadyCheck = () => true;
        Set(form, "captureBlock", null);
    }
}

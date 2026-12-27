using System.Diagnostics;
using System.Text.Json;

namespace Clonedivers;

public sealed class HellForgePreferences
{
    string enemySkin = "mixed-droids";
    string squidSkin = "mixed-covenant";
    bool squidSkinExplicit;
    public int Format { get; set; } = 1;
    public string? InstallRoot { get; set; }
    public Dictionary<string, string> CacheLocations { get; set; } = [];
    public string Mode { get; set; } = "clonedivers";
    // Read old launcher preferences, but only the imported account is offered to players.
    public string Loadout { get; set; } = "account";
    public bool DeltaSquad { get; set; } = true;
    public string Texture { get; set; } = "full";
    public bool Droids
    {
        get => enemySkin != "native-automatons";
        set => enemySkin = value ? (enemySkin == "native-automatons" ? "all-droids" : enemySkin) : "native-automatons";
    }
    public string EnemySkin
    {
        get => enemySkin;
        set => enemySkin = value;
    }
    public bool Covenant
    {
        get => squidSkin != "native-squids";
        set => squidSkin = value ? (squidSkinExplicit && squidSkin == "mixed-covenant" ? "mixed-covenant" : "all-covenant") : "native-squids";
    }
    public string SquidSkin
    {
        get => squidSkin;
        set { squidSkin = value; squidSkinExplicit = true; }
    }
    public bool AutoPerformanceTier { get; set; } = true;
    public string PerformanceTier { get; set; } = PerformanceTierAdvisor.Auto;
    public bool SoundEffectsEnabled { get; set; } = true;
    public bool DiscordRpcEnabled { get; set; } = true;
    public bool MinimizeToTray { get; set; }
    public string? LastStepDownSuggestedTier { get; set; }
    public string? PendingStepDownReason { get; set; }
    public bool PendingStepDownIsPacing { get; set; }
    public string? SnoozedPacingTier { get; set; }
    public int VramTierAdvisoryVersion { get; set; } = 1;
    public string HostChaosIntensity { get; set; } = "total-war";
    public string HostHeavySeaf { get; set; } = "constant";
    public bool HostFasterCorpseCleanup { get; set; } = true;
    public string HostTheaterPreset { get; set; } = "clone-wars";
    public int HostTheaterDefaultVersion { get; set; } = 4;
    public bool PlayWithoutAccountSync { get; set; }
    public string? GalacticWar { get; set; }
    public string? PlayerLabel { get; set; }
    public bool ShareSessionReports { get; set; } = true;
    public bool ShareSquadPresence { get; set; }
    public string? PresenceId { get; set; }

    public string EnsurePresenceId()
    {
        if (SquadReportClient.IsValidPresenceId(PresenceId))
        {
            PresenceId = PresenceId!.Trim().ToLowerInvariant();
            return PresenceId;
        }
        PresenceId = SquadReportClient.GeneratePresenceId();
        return PresenceId;
    }
    public string? PreparedPack { get; set; }
    public string? AppliedSelection { get; set; }
    public bool IsRegular => Mode == "regular";
    public string PackMode => IsRegular ? "regular" : Mode == "empire" ? "empire" : DeltaSquad ? "commandos" : "clonedivers";
    string EnemyKeySegment => enemySkin == "mixed-droids" ? "mixed-droids" : Droids.ToString();
    string SquidKeySegment => squidSkin == "mixed-covenant" ? "mixed-covenant" : Covenant.ToString();
    public string SelectionKey => IsRegular ? $"regular/{HellForgePack.SupportedBuild}" :
        $"{HellForgePack.PinnedRevision(PackMode)}/{HellForgePack.SupportedBuild}/{PackMode}/{Texture}/{EnemyKeySegment}/{SquidKeySegment}";
    internal static string? CustomPreferencesPath()
    {
        var custom = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        return string.IsNullOrWhiteSpace(custom) ? null : Path.GetFullPath(custom.Trim());
    }
    public static string FilePath => CustomPreferencesPath() ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Clonedivers", "hellforge.json");

    public void ApplyPerformanceTier(string tierId, HardwarePerformanceRecommendation? hardware = null)
    {
        if (!PerformanceTierAdvisor.IsValidPreferenceTier(tierId))
            throw new ArgumentException($"Unsupported performance tier: {tierId}", nameof(tierId));
        PerformanceTier = tierId;
        AutoPerformanceTier = tierId == PerformanceTierAdvisor.Auto;
        Texture = PerformanceTierAdvisor.ResolvePackTexture(tierId, hardware);
    }

    public HostMutatorOptions ToHostMutatorOptions(DateTimeOffset? updatedUtc = null) =>
        HostMutatorConfig.BuildOptions(HostChaosIntensity, HostHeavySeaf, HostFasterCorpseCleanup, HostTheaterPreset, updatedUtc, activeMode: Mode);

    static bool TryGetJsonProperty(JsonElement obj, string name, out JsonElement value)
    {
        if (obj.ValueKind == JsonValueKind.Object)
        {
            foreach (var prop in obj.EnumerateObject())
            {
                if (string.Equals(prop.Name, name, StringComparison.OrdinalIgnoreCase))
                {
                    value = prop.Value;
                    return true;
                }
            }
        }
        value = default;
        return false;
    }

    public static HellForgePreferences Load(string? path = null)
    {
        path ??= FilePath;
        FileSafety.RejectLink(path);
        if (!File.Exists(path))
        {
            if (!LegacyAppearance.HasSavedConfigFor(path))
                return new();
            var legacy = LegacyAppearance.ReadFor(path);
            var legacyTexture = legacy.TextureProfile?.Trim().ToLowerInvariant() switch
            {
                "potato256" or "reduced256" or "reduced-256" => "potato256",
                "reduced512" or "reduced-512" => "reduced512",
                "reduced1024" or "reduced-1024" => "reduced1024",
                "lighter" or "skinny" => "lighter",
                "full" => "full",
                _ => null
            };
            var hasExplicitTexture = legacyTexture != null;
            return new()
            {
                Mode = legacy.Options.GetValueOrDefault("empire") ? "empire" : "clonedivers",
                DeltaSquad = legacy.Options.GetValueOrDefault("commandos", true),
                EnemySkin = legacy.Options.TryGetValue("droids", out var legacyDroids) ? (legacyDroids ? "mixed-droids" : "native-automatons") : "mixed-droids",
                SquidSkin = legacy.Options.TryGetValue("covenant", out var legacyCov) ? (legacyCov ? "all-covenant" : "mixed-covenant") : "mixed-covenant",
                Texture = legacyTexture ?? "full",
                AutoPerformanceTier = !hasExplicitTexture,
                PerformanceTier = !hasExplicitTexture ? PerformanceTierAdvisor.Auto : PerformanceTierAdvisor.TierFromPackTexture(legacyTexture),
                VramTierAdvisoryVersion = hasExplicitTexture && legacyTexture == "full" ? 0 : 1
            };
        }
        if (new FileInfo(path).Length > 64 * 1024) throw new InvalidDataException("HellForge preferences are oversized.");
        var raw = File.ReadAllText(path);
        using var doc = JsonDocument.Parse(raw);
        var preferences = JsonSerializer.Deserialize<HellForgePreferences>(raw, HellForgePack.Json)
            ?? throw new InvalidDataException("HellForge preferences are empty.");
        if (doc.RootElement.ValueKind == JsonValueKind.Object)
        {
            if (!TryGetJsonProperty(doc.RootElement, "VramTierAdvisoryVersion", out var vramVerProp) ||
                vramVerProp.ValueKind != JsonValueKind.Number ||
                !vramVerProp.TryGetInt32(out var vramVer))
            {
                preferences.VramTierAdvisoryVersion = 0;
            }
            else
            {
                preferences.VramTierAdvisoryVersion = vramVer;
            }
            // Both legacy flags and explicit skin names can be present in any order.
            // Reapply the specific choice after deserialization, as for SquidSkin.
            if (TryGetJsonProperty(doc.RootElement, "EnemySkin", out var enemyProp) && enemyProp.ValueKind == JsonValueKind.String)
            {
                preferences.EnemySkin = enemyProp.GetString()!;
            }
            else
            {
                preferences.EnemySkin = TryGetJsonProperty(doc.RootElement, "Droids", out var droidsProp) && droidsProp.ValueKind is JsonValueKind.True or JsonValueKind.False
                    ? (droidsProp.GetBoolean() ? "all-droids" : "native-automatons")
                    : "mixed-droids";
            }
            if (TryGetJsonProperty(doc.RootElement, "SquidSkin", out var squidProp) && squidProp.ValueKind == JsonValueKind.String)
            {
                preferences.SquidSkin = squidProp.GetString()!;
            }
            else
            {
                preferences.SquidSkin = TryGetJsonProperty(doc.RootElement, "Covenant", out var covProp) && covProp.ValueKind is JsonValueKind.True or JsonValueKind.False
                    ? (covProp.GetBoolean() ? "all-covenant" : "native-squids")
                    : "mixed-covenant";
            }
            if (!TryGetJsonProperty(doc.RootElement, "AutoPerformanceTier", out _))
            {
                preferences.AutoPerformanceTier = false;
                if (!TryGetJsonProperty(doc.RootElement, "PerformanceTier", out _))
                    preferences.PerformanceTier = PerformanceTierAdvisor.TierFromPackTexture(preferences.Texture);
            }
            if (!preferences.AutoPerformanceTier)
                preferences.PerformanceTier = PerformanceTierAdvisor.ReconcileManualTier(preferences.PerformanceTier, preferences.Texture);
            int thVer = 0;
            if (TryGetJsonProperty(doc.RootElement, "HostTheaterDefaultVersion", out var thVerProp) &&
                thVerProp.ValueKind == JsonValueKind.Number)
            {
                thVerProp.TryGetInt32(out thVer);
            }
            if (thVer < 2)
            {
                if (string.IsNullOrWhiteSpace(preferences.HostTheaterPreset) ||
                    string.Equals(preferences.HostTheaterPreset, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    preferences.HostTheaterPreset = "clone-wars";
                }
            }
            if (thVer < 3)
            {
                if (string.IsNullOrWhiteSpace(preferences.HostChaosIntensity) ||
                    string.Equals(preferences.HostChaosIntensity, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    preferences.HostChaosIntensity = "total-war";
                }
                if (string.IsNullOrWhiteSpace(preferences.HostHeavySeaf) ||
                    string.Equals(preferences.HostHeavySeaf, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    preferences.HostHeavySeaf = "constant";
                }
                preferences.HostTheaterDefaultVersion = 3;
            }
            if (thVer < 4)
            {
                if (string.IsNullOrWhiteSpace(preferences.EnemySkin) ||
                    string.Equals(preferences.EnemySkin, "all-droids", StringComparison.OrdinalIgnoreCase))
                {
                    preferences.EnemySkin = "mixed-droids";
                }
                if (string.IsNullOrWhiteSpace(preferences.SquidSkin) ||
                    string.Equals(preferences.SquidSkin, "native-squids", StringComparison.OrdinalIgnoreCase))
                {
                    preferences.SquidSkin = "mixed-covenant";
                }
                preferences.HostTheaterDefaultVersion = 4;
            }
        }
        preferences.Validate();
        return preferences;
    }
    public void Validate()
    {
        if (string.IsNullOrEmpty(PerformanceTier))
            PerformanceTier = AutoPerformanceTier ? PerformanceTierAdvisor.Auto : PerformanceTierAdvisor.TierFromPackTexture(Texture);
        if (string.IsNullOrEmpty(HostChaosIntensity)) HostChaosIntensity = "total-war";
        if (string.IsNullOrEmpty(HostHeavySeaf)) HostHeavySeaf = "constant";
        if (string.IsNullOrEmpty(HostTheaterPreset)) HostTheaterPreset = "clone-wars";
        if (string.IsNullOrWhiteSpace(LastStepDownSuggestedTier)) LastStepDownSuggestedTier = null;
        if (string.IsNullOrWhiteSpace(PendingStepDownReason)) { PendingStepDownReason = null; PendingStepDownIsPacing = false; }
        if (string.IsNullOrWhiteSpace(SnoozedPacingTier)) SnoozedPacingTier = null;
        else SnoozedPacingTier = SnoozedPacingTier.Trim().ToLowerInvariant();
        if (string.IsNullOrWhiteSpace(PlayerLabel)) PlayerLabel = null;
        else PlayerLabel = PlayerLabel.Trim();
        if (string.IsNullOrWhiteSpace(PresenceId)) PresenceId = null;
        else PresenceId = PresenceId.Trim().ToLowerInvariant();
        if (string.IsNullOrWhiteSpace(GalacticWar)) GalacticWar = null;

        if (Format != 1 || Mode is not ("regular" or "clonedivers" or "empire") ||
            Loadout is not ("account" or "armory" or "progression") ||
            Texture is not ("full" or "lighter" or "reduced1024" or "reduced512" or "potato256") ||
            EnemySkin is not ("all-droids" or "mixed-droids" or "native-automatons") ||
            SquidSkin is not ("all-covenant" or "mixed-covenant" or "native-squids") ||
            !PerformanceTierAdvisor.IsValidPreferenceTier(PerformanceTier) ||
            (LastStepDownSuggestedTier != null && !PerformanceTierAdvisor.IsConcreteTier(LastStepDownSuggestedTier)) ||
            (SnoozedPacingTier != null && !PerformanceTierAdvisor.IsConcreteTier(SnoozedPacingTier)) ||
            (PendingStepDownReason != null && PendingStepDownReason.Length > 512) ||
            !HostMutatorConfig.IsValidChaosIntensity(HostChaosIntensity) ||
            !HostMutatorConfig.IsValidHeavySeaf(HostHeavySeaf) ||
            !HostMutatorConfig.IsValidTheaterPreset(HostTheaterPreset) ||
            (GalacticWar != null && !HellForgeClient.IsValidWarMode(GalacticWar)) ||
            (PlayerLabel != null && PlayerLabel.Length > 40) ||
            (PresenceId != null && !SquadReportClient.IsValidPresenceId(PresenceId)))
            throw new InvalidDataException("Unsupported HellForge preferences. Restore hellforge.json from backup.");
        Loadout = "account";
    }
    public void Save(string? path = null)
    {
        Validate();
        path ??= FilePath;
        FileSafety.RejectLink(path); FileSafety.RejectLink(path + ".tmp");
        var directory = Path.GetDirectoryName(Path.GetFullPath(path))!;
        FileSafety.RejectLink(directory);
        Directory.CreateDirectory(directory);
        File.WriteAllText(path + ".tmp", JsonSerializer.Serialize(this, HellForgePack.Json));
        File.Move(path + ".tmp", path, overwrite: true);
    }
    public HellForgePack.Selection Selection()
    {
        if (IsRegular) throw new InvalidOperationException("Regular HellForge does not use a Star Wars pack.");
        var options = new Dictionary<string, bool>
        {
            ["droids"] = Droids,
            ["covenant"] = Covenant,
            ["mixed-droids"] = EnemySkin == "mixed-droids",
            ["mixed-covenant"] = SquidSkin == "mixed-covenant"
        };
        return HellForgePack.PinnedSelection(PackMode, Texture, options);
    }
}

public interface IHellForgeCommands
{
    Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default);
}

internal interface IBatchableHellForgeCommands : IHellForgeCommands
{
    IDisposable BeginBatch();
    void InvalidateStatusLease();
    bool SupportsMultiIdSwitch { get; }
}

/// <summary>The official CLI manages sessions, mods and settings; no game data, engine or networking writes.</summary>
public sealed class HellForgeCommands : IBatchableHellForgeCommands
{
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, bool> UncertainRoots = new(StringComparer.OrdinalIgnoreCase);
    static readonly System.Collections.Concurrent.ConcurrentDictionary<string, (long MarkerTicks, long ExpiresUtcTicks)> ValidatedRootsCache = new(StringComparer.OrdinalIgnoreCase);

    int batchDepth;
    JsonElement? cachedBatchStatus;
    long cachedBatchStatusExpiresTicks;

    public string Root { get; }
    public bool SupportsMultiIdSwitch => true;
    public HellForgeCommands(string root) => Root = ValidateRoot(root);

    public IDisposable BeginBatch()
    {
        Interlocked.Increment(ref batchDepth);
        return new BatchScope(this);
    }

    sealed class BatchScope(HellForgeCommands owner) : IDisposable
    {
        int disposed;
        public void Dispose()
        {
            if (Interlocked.Exchange(ref disposed, 1) != 0) return;
            if (Interlocked.Decrement(ref owner.batchDepth) <= 0)
                owner.InvalidateStatusLease();
        }
    }

    public void InvalidateStatusLease()
    {
        cachedBatchStatus = null;
        Interlocked.Exchange(ref cachedBatchStatusExpiresTicks, 0);
    }

    public static string ValidateRoot(string root) => ValidateRoot(root, refresh: false);

    internal static string ValidateRoot(string root, bool refresh)
    {
        root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        var nowTicks = DateTime.UtcNow.Ticks;
        var marker = Path.Combine(root, "hellforge-install.json");
        if (refresh) ValidatedRootsCache.TryRemove(root, out _);
        else if (ValidatedRootsCache.TryGetValue(root, out var cached) && nowTicks < cached.ExpiresUtcTicks)
        {
            try
            {
                var fi = new FileInfo(marker);
                if (fi.Exists && (fi.Attributes & FileAttributes.ReparsePoint) == 0 && fi.LastWriteTimeUtc.Ticks == cached.MarkerTicks &&
                    File.Exists(Path.Combine(root, "app", "cli", "HellForge.Cli.exe")) && File.Exists(Path.Combine(root, "HellForge.exe")))
                {
                    return root;
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }

        for (var directory = new DirectoryInfo(root); directory != null; directory = directory.Parent)
        {
            FileSafety.RejectLink(directory.FullName);
            if (directory.Name.Equals("steamapps", StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Choose the separate HellForge folder, outside Steam.");
        }
        marker = FileSafety.Child(root, "hellforge-install.json");
        if (!File.Exists(marker)) throw new InvalidDataException("Choose the HellForge installation folder containing hellforge-install.json.");
        const string damaged = "Damaged or unsupported hellforge-install.json. Repair this installation with the official installer or choose another folder.";
        if (new FileInfo(marker).Length > 64 * 1024) throw new InvalidDataException(damaged);
        try
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(marker));
            if (doc.RootElement.ValueKind != JsonValueKind.Object ||
                !doc.RootElement.TryGetProperty("schemaVersion", out var schema) ||
                schema.ValueKind != JsonValueKind.Number || !schema.TryGetInt32(out var version) || version != 1)
                throw new InvalidDataException(damaged);
        }
        catch (JsonException e) { throw new InvalidDataException(damaged, e); }
        foreach (var relative in new[] { "app", "app/cli", "app/cli/HellForge.Cli.exe", "HellForge.exe", "mods" })
            FileSafety.RejectLink(Path.Combine(root, relative));
        if (!File.Exists(Path.Combine(root, "app", "cli", "HellForge.Cli.exe")) || !File.Exists(Path.Combine(root, "HellForge.exe")))
            throw new InvalidDataException("HellForge programs are missing. Repair it with the official installer.");

        ValidatedRootsCache[root] = (new FileInfo(marker).LastWriteTimeUtc.Ticks, DateTime.UtcNow.AddSeconds(5).Ticks);
        return root;
    }

    public async Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
    {
        if (UncertainRoots.ContainsKey(Root) && !ReadAfterUncertain(args)) throw new HellForgeCommandOutcomeUnknownException("The previous CLI could not be confirmed stopped. End session and diagnostics remain available. Confirm the CLI has stopped and review the mod state, then restart this launcher before retrying changes or launch.");
        ValidateRoot(Root);
        var command = args.FirstOrDefault() ?? "";
        if (args.Count == 1 && command == "status" && Volatile.Read(ref batchDepth) > 0 && !UncertainRoots.ContainsKey(Root) &&
            cachedBatchStatus is { } leased && DateTime.UtcNow.Ticks < Interlocked.Read(ref cachedBatchStatusExpiresTicks) && !Game.IsRunning())
        {
            return leased;
        }
        if (command is "play" or "stop" or "settings")
            InvalidateStatusLease();

        var start = new ProcessStartInfo(Path.Combine(Root, "app", "cli", "HellForge.Cli.exe")) {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true,
            WorkingDirectory = Root
        };
        foreach (var arg in args) start.ArgumentList.Add(arg);
        try
        {
            var reply = await TimedAsync(command, TimeSpan.FromMinutes(command == "mod-add" ? 10 : 2), t => ReadJsonProcessAsync(start, command == "play", t), ct);
            if (args.Count == 1 && command == "status" && Volatile.Read(ref batchDepth) > 0 &&
                reply.TryGetProperty("session", out var sess) && sess.TryGetProperty("running", out var runEl) && runEl.ValueKind == JsonValueKind.False)
            {
                cachedBatchStatus = reply;
                Interlocked.Exchange(ref cachedBatchStatusExpiresTicks, DateTime.UtcNow.AddSeconds(2).Ticks);
            }
            return reply;
        }
        catch (HellForgeCommandOutcomeUnknownException) { InvalidateStatusLease(); UncertainRoots[Root] = true; throw; }
        catch { InvalidateStatusLease(); throw; }
    }
    // A deadline is not a player cancel: callers show cancellations as "Operation cancelled" or drop them silently.
    internal static async Task<JsonElement> TimedAsync(string command, TimeSpan limit, Func<CancellationToken, Task<JsonElement>> run, CancellationToken ct)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
        timeout.CancelAfter(limit);
        try { return await run(timeout.Token); }
        catch (OperationCanceledException error) when (timeout.IsCancellationRequested && !ct.IsCancellationRequested)
        { throw new TimeoutException($"HellForge CLI '{command}' did not finish within {limit.TotalMinutes:0} minutes and was stopped. Retry, or open Setup & mods to inspect HellForge.", error); }
    }

    internal static bool ReadAfterUncertain(IReadOnlyList<string> args) => args.FirstOrDefault() is "status" or "mods" or "logs" or "stop" || args.Count == 1 && args[0] == "profiles";
    internal static async Task StopOwnedCliAsync(Process process)
    {
        try
        {
            if (process.HasExited) return;
            process.Kill(); // this CLI only; its independent session/game descendants are never killed here
            using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            await process.WaitForExitAsync(limit.Token);
        }
        catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception or OperationCanceledException)
        {
            try { if (process.HasExited) return; } catch (Exception followup) when (followup is InvalidOperationException or System.ComponentModel.Win32Exception) { }
            throw new HellForgeCommandOutcomeUnknownException("The CLI request could not be confirmed stopped. Do not retry the import or restore over it; review Session details first.", error);
        }
    }

    internal static async Task<JsonElement> ReadJsonProcessAsync(ProcessStartInfo start, bool singleLine, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        using var process = Process.Start(start) ?? throw new IOException("HellForge CLI did not start.");
        using var stdout = process.StandardOutput;
        using var stderr = process.StandardError;
        using var pipes = CancellationTokenSource.CreateLinkedTokenSource(ct);
        // 'play' emits one JSON line and exits, but its runner can inherit the output
        // handles. EOF then arrives only when the game ends. Wait for the CLI and its
        // acknowledgement, never for the lifetime of that independent session.
        var output = ReadBoundedOutputAsync(new ForgeFrameReader(stdout.BaseStream), 4 * 1024 * 1024, singleLine, pipes.Token);
        var error = ReadBoundedOutputAsync(stderr, 64 * 1024, false, pipes.Token);
        var readFailure = new TaskCompletionSource<Exception>(TaskCreationOptions.RunContinuationsAsynchronously);
        async Task ObserveAsync(Task read, Stream? trailing = null)
        {
            try
            {
                await read;
                // The CLI may still write after 'started'. Keep its pipe flowing until exit,
                // without decoding runner output or waiting for inherited handles to close.
                if (trailing != null) await trailing.CopyToAsync(Stream.Null, pipes.Token);
            }
            catch (Exception failure) { readFailure.TrySetResult(failure); }
        }
        var observeOutput = ObserveAsync(output, singleLine ? stdout.BaseStream : null);
        var observeError = ObserveAsync(error);
        try
        {
            var exited = process.WaitForExitAsync(ct);
            // A reader can hit its bound while the CLI is blocked writing to the
            // full pipe. Observe that failure before waiting for process exit.
            if (await Task.WhenAny(exited, readFailure.Task) == readFailure.Task)
                System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(await readFailure.Task).Throw();
            await exited;
            // A child can exit mid-JSON while an independent runner still holds both pipes.
            pipes.CancelAfter(TimeSpan.FromSeconds(2));
            var text = await output;
            if (singleLine && process.ExitCode == 0) pipes.Cancel();
            string why;
            try { why = await error; }
            catch (OperationCanceledException) when (!ct.IsCancellationRequested && singleLine && process.ExitCode == 0) { why = ""; }
            if (process.ExitCode != 0) throw new IOException(string.IsNullOrWhiteSpace(why) ? $"HellForge failed (exit {process.ExitCode})." : why.Trim());
            if (string.IsNullOrWhiteSpace(text)) throw new InvalidDataException("HellForge CLI returned no JSON acknowledgement.");
            using var doc = JsonDocument.Parse(text);
            return doc.RootElement.Clone();
        }
        catch (OperationCanceledException e) when (!ct.IsCancellationRequested && process.HasExited)
        {
            throw new InvalidDataException("HellForge exited without closing its response. Check session status before retrying.", e);
        }
        catch
        {
            // End this CLI request only. A session started by 'play' belongs to HellForge's runner.
            await StopOwnedCliAsync(process);
            throw;
        }
        finally
        {
            pipes.Cancel();
            await Task.WhenAll(observeOutput, observeError);
        }
    }
    internal static async Task<string> ReadBoundedOutputAsync(TextReader reader, int limit, bool singleLine, CancellationToken ct)
    {
        var text = new System.Text.StringBuilder(); var buffer = new char[4096];
        int count;
        while ((count = await reader.ReadAsync(buffer.AsMemory(), ct)) != 0)
        {
            var newline = singleLine ? buffer.AsSpan(0, count).IndexOfAny('\r', '\n') : -1;
            var take = newline < 0 ? count : newline;
            if (text.Length + take > limit) throw new InvalidDataException("HellForge CLI output exceeds its supported limit.");
            text.Append(buffer, 0, take);
            if (newline >= 0) return text.ToString();
        }
        return text.ToString();
    }
}

public sealed partial class HellForgeClient(string root, IHellForgeCommands commands)
{
    public const string DifficultyId = "skyeshade.hell-forge";
    public const string ArmoryProfile = "clonedivers-armory";
    public static string ProfileForLoadout(string loadout) => loadout switch {
        "armory" => ArmoryProfile,
        "progression" => "default",
        _ => throw new ArgumentException("Choose Full armory or Progression.", nameof(loadout))
    };
    public string Root { get; } = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
    internal bool LinuxNamespace { get; init; }
    internal Func<string, HellForgeAccount> CreateAccount { get; init; } = path => new(path);
    public HellForgeClient(string root) : this(HellForgeCommands.ValidateRoot(root), new HellForgeCommands(root)) { }

    sealed class NoopDisposable : IDisposable
    {
        public static readonly NoopDisposable Instance = new();
        public void Dispose() { }
    }

    internal IDisposable BeginCliBatch() => commands is IBatchableHellForgeCommands batchable ? batchable.BeginBatch() : NoopDisposable.Instance;

    internal bool IsUltrakillHostTheaterActive()
    {
        try { return HostMutatorConfig.Read(Root).IsUltrakillTheater; }
        catch { return false; }
    }

    public async Task SyncUltrakillCompanionOptionsAsync(bool enableUltrakill, CancellationToken ct = default)
    {
        using var batch = BeginCliBatch();
        var catalog = await ModsAsync(ct);
        await UltrakillRuntimeProfile.SyncCompanionModOptionsAsync(
            (args, token) => commands.RunAsync(args, token),
            catalog,
            enableUltrakill,
            ct);
    }

    public async Task<HellForgeStatus> StatusAsync(CancellationToken ct = default) =>
        ParseStatus(await commands.RunAsync(["status"], ct));

    HellForgeStatus ParseStatus(JsonElement json)
    {
        var returned = Path.TrimEndingDirectorySeparator(Path.GetFullPath(Text(json, "install")));
        if (!returned.Equals(Root, RecoveryPathComparison)) throw new InvalidDataException("HellForge reported a different installation.");
        var ready = json.GetProperty("ready"); var session = json.GetProperty("session"); var settings = json.GetProperty("settings");
        var running = Bool(session, "running");
        bool? gameLaunched = session.TryGetProperty("gameLaunched", out var gl) && gl.ValueKind is JsonValueKind.True or JsonValueKind.False
            ? gl.GetBoolean()
            : session.TryGetProperty("gamePid", out var gpid) && gpid.ValueKind == JsonValueKind.Number && gpid.TryGetInt32(out var gp)
                ? gp > 0
                : null;
        var failure = OptionalText(session, "lastFailure");
        var lastRun = OptionalText(session, "lastRun");
        if (running) ForgeExitEvidence.Observe(Root, lastRun);
        var lastStatus = OptionalText(session, "lastStatus");
        var gameBuild = OptionalText(json, "gameBuild") ?? "";
        string? notice = null;
        if (!running && failure == null) (failure, notice) = CompletedGameDiagnostic(lastRun, gameBuild);
        return new(returned, Text(json, "hellforge"), gameBuild, Bool(ready, "gameCopy"), Bool(ready, "sessionRunner"),
            running, Bool(settings, "multiplayer"), Bool(settings, "localPlayFab"), lastStatus, failure, notice, InterruptedGameplayProblem() ?? InterruptedPackProblem(), PinnedProblem(json, LinuxNamespace),
            OptionalText(json, "engine"), json.TryGetProperty("modSdk", out var sdk) && sdk.ValueKind == JsonValueKind.Number && sdk.TryGetInt32(out var number) ? number : null,
            HasRun: !string.IsNullOrWhiteSpace(lastRun) || !string.IsNullOrWhiteSpace(lastStatus), GameLaunched: gameLaunched,
            GalacticWar: OptionalText(settings, "war"),
            SteamUdp: settings.TryGetProperty("steamUdp", out var steamUdp) && steamUdp.ValueKind is JsonValueKind.True or JsonValueKind.False
                ? steamUdp.GetBoolean() : null) { RunFolder = lastRun };
    }

    (string? Failure, string? Notice) CompletedGameDiagnostic(string? run, string build)
    {
        if (string.IsNullOrWhiteSpace(run)) return (null, null);
        try
        {
            var sessions = Path.Combine(Root, "logs", "sessions");
            var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(run));
            if (!string.Equals(Path.GetDirectoryName(folder), sessions, RecoveryPathComparison) ||
                !Guid.TryParseExact(Path.GetFileName(folder), "N", out _)) return (null, null);
            var path = Path.Combine(folder, "result.json");
            foreach (var entry in new[] { Root, Path.Combine(Root, "logs"), sessions, folder, path }) FileSafety.RejectLink(entry);
            if (!File.Exists(path) || new FileInfo(path).Length > 1024 * 1024) return (null, null);
            using var result = CrashTriage.ReadSessionResult(path);
            var json = result.RootElement;
            if (json.ValueKind == JsonValueKind.Object && ForgeExitEvidence.CleanupProblem(json) is { } cleanup)
                return ($"HellForge did not finish cleaning up the last session ({cleanup}). Check HellForge's session logs before launching again.", null);
            // "observed" describes runner completion, even when the game crashed with exit1 or sandboxed hex gameExitCode.
            if (json.ValueKind == JsonValueKind.Object && json.TryGetProperty("completedUtc", out var completed) &&
                completed.ValueKind == JsonValueKind.String) {
                var exit = CrashTriage.ParseSessionExitCode(json);
                var evidence = ForgeExitEvidence.Read(folder, json);
                if (exit is null or 0 or CrashTriage.HellForgeStopExitCode && evidence.FinalCode is not null and not 0)
                    exit = evidence.FinalCode;
                var hasCrashArtifact = evidence.Fault || HasSessionCrashArtifacts(folder) || HasAnyModloaderCrashLine(folder);
                if (!hasCrashArtifact && exit is 0 or CrashTriage.HellForgeStopExitCode)
                {
                    if (evidence.Assisted) return (null, ForgeExitEvidence.AssistedMessage);
                    if (evidence.Unconfirmed) return (null, ForgeExitEvidence.UnconfirmedMessage);
                }
                if (exit is { } nonZero && nonZero != 0)
                {
                    // The pinned upstream debugging guide documents this exact game's quit-time fault.
                    // Keep it visible, without treating it as evidence of a mission/mod failure.
                    if (nonZero == 1 && build == HellForgePack.SupportedBuild && HasDocumentedQuitCrash(folder))
                        return (null, "The last exit matches HellForge's documented quit-time crash (EXE+0x626296, code 1). This does not establish mission stability; details remain in the session logs.");
                    var label = (uint)nonZero >= 0x10000u ? $"0x{(uint)nonZero:X8}" : nonZero.ToString(System.Globalization.CultureInfo.InvariantCulture);
                    return ($"The last game exited unexpectedly (code {label}). Check HellForge's session logs before retrying.", null);
                }
                if (hasCrashArtifact && !(build == HellForgePack.SupportedBuild && HasDocumentedQuitCrash(folder)))
                    return ("The last game crashed during the session. Check HellForge's session logs before retrying.", null);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or ArgumentException or InvalidOperationException)
        {
            // Missing, pruned or partially written diagnostics must not prevent status checks.
        }
        return (null, null);
    }

    internal static int? ParseSessionExitCode(JsonElement json) => CrashTriage.ParseSessionExitCode(json);

    internal static bool HasSessionCrashArtifacts(string sessionDir)
    {
        try
        {
            FileSafety.RejectLink(sessionDir);
            foreach (var sub in new[] { sessionDir, Path.Combine(sessionDir, "game"), Path.Combine(sessionDir, "game", "userdata") })
            {
                if (!Directory.Exists(sub)) continue;
                FileSafety.RejectLink(sub);
                foreach (var dmp in Directory.EnumerateFiles(sub, "crash-*.dmp"))
                {
                    FileSafety.RejectLink(dmp);
                    return true;
                }
            }
            return CrashTriage.AnyEngineLogLine(sessionDir, CrashTriage.HasEngineCrashLine);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        return false;
    }

    static bool HasAnyModloaderCrashLine(string folder) =>
        CrashTriage.ReadBoundedModloaderEvidence(folder).Any(l => l.Contains(" crash: ", StringComparison.OrdinalIgnoreCase));

    static bool HasDocumentedQuitCrash(string folder)
    {
        try {
            if (CrashTriage.ReadBoundedEngineLogTail(folder).Any(line =>
                CrashTriage.HasEngineCrashLine(line) && !CrashTriage.HasKnownQuitFault(line))) return false;
            var found = false;
            foreach (var line in CrashTriage.ReadBoundedModloaderEvidence(folder)) {
                var marker = line.IndexOf(" crash: ", StringComparison.Ordinal);
                if (marker < 0) continue;
                var crash = line[(marker + 8)..];
                if (System.Text.RegularExpressions.Regex.IsMatch(crash,
                    @"^c0000005 on thread [0-9]+ at helldivers2\.exe\+0x626296 \(")) found = true;
                else if (!crash.StartsWith("by module: at helldivers2.exe+0x626296;", StringComparison.Ordinal) &&
                         !crash.StartsWith("fail-fast about to end the game (", StringComparison.Ordinal)) return false;
            }
            return found;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
    }

    internal sealed record ModsSnapshot(string Root, string? Stamp, DateTime ReadUtc, HellForgeMods Value);

    // A live session has a fixed mod list. Reuse it only on the same
    // installation, without enumerating its directory on each UI poll.
    internal async Task<ModsSnapshot> PollModsAsync(ModsSnapshot? previous, bool running, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (previous?.Root != Root) previous = null;
        if (running && previous != null) return previous;

        string? stamp = null;
        if (!running)
        {
            try { stamp = await Task.Run(ModsFingerprint, ct).ConfigureAwait(false); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            if (stamp != null && previous != null && stamp == previous.Stamp)
            {
                var age = DateTime.UtcNow - previous.ReadUtc;
                if (age >= TimeSpan.Zero && age < TimeSpan.FromMinutes(1)) return previous;
            }
        }
        var value = await ModsAsync(ct).ConfigureAwait(false);
        return new(Root, stamp, DateTime.UtcNow, value);
    }

    // `HellForge.Cli mods` rewrites mods/.unpacked/.zip-hashes.json through a random .partial file and
    // leaves that file behind when another process holds the target (HellForge 0.4 Mods.SaveHashes).
    // A 5-second poll left one per poll (11,405 on the owner's PC), so the launcher rescans only when the
    // mods folder changed and sweeps old leftovers while idle.
    internal string ModsFingerprint()
    {
        var folder = Path.Combine(Root, "mods");
        if (!Directory.Exists(folder)) return "";
        return string.Join("\n", new DirectoryInfo(folder).EnumerateFileSystemInfos("*", new EnumerationOptions { AttributesToSkip = 0 })
            .Where(i => !i.Name.StartsWith('.'))
            .Select(i => $"{i.Name}|{(i as FileInfo)?.Length}|{i.LastWriteTimeUtc.Ticks}")
            .OrderBy(p => p, StringComparer.Ordinal));
    }
    // Each account review starts HellForge.LocalBackend and re-hashes the capture. Its outcome depends only on the capture,
    // the profile's receipt/journal/profile.json and its restore/import backups (excluding transient .bak, .lock, .tmp, launcher.json).
    static readonly HashSet<string> RelevantProfileFiles = new(StringComparer.OrdinalIgnoreCase)
    {
        "profile.json",
        "account-import.json",
        HellForgeAccount.ReceiptName,
        HellForgeAccount.PendingName
    };
    internal string AccountFingerprint()
    {
        var snapshot = Path.Combine(Root, "account-snapshot", HellForgeAccount.Profile);
        var profile = Path.Combine(Root, "profiles", HellForgeAccount.Profile);
        var backups = Path.Combine(profile, "backups");
        var entries = new List<FileInfo>();
        if (Directory.Exists(snapshot))
            entries.AddRange(new DirectoryInfo(snapshot).EnumerateFiles("*", new EnumerationOptions { AttributesToSkip = 0 }));
        if (Directory.Exists(profile))
            entries.AddRange(new DirectoryInfo(profile).EnumerateFiles("*", new EnumerationOptions { AttributesToSkip = 0 })
                .Where(f => RelevantProfileFiles.Contains(f.Name)));
        if (Directory.Exists(backups))
            entries.AddRange(new DirectoryInfo(backups).EnumerateFiles("*.json", new EnumerationOptions { AttributesToSkip = 0 })
                .Where(f => f.Name.EndsWith("-restore.json", StringComparison.OrdinalIgnoreCase) ||
                            f.Name.EndsWith("-import.json", StringComparison.OrdinalIgnoreCase)));
        return string.Join("\n", entries
            .Select(f => $"{f.FullName}|{f.Length}|{f.LastWriteTimeUtc.Ticks}")
            .OrderBy(p => p, StringComparer.Ordinal));
    }
    static readonly System.Text.RegularExpressions.Regex HashPartial = new(@"^\.zip-hashes\.json\.[0-9a-f]{8}\.partial$");
    internal Task<string?> FindPreparedAsync(string? saved, HellForgePack.Selection selection,
        IProgress<OperationProgress> progress, CancellationToken ct) => Task.Run(async () =>
    {
        var candidates = new List<string>();
        if (saved != null && Directory.Exists(saved)) candidates.Add(saved);
        var exports = Path.Combine(CacheRoot, "exports");
        FileSafety.RejectLink(exports);
        if (Directory.Exists(exports))
            candidates.AddRange(new DirectoryInfo(exports).EnumerateDirectories().OrderByDescending(d => d.LastWriteTimeUtc).Take(32).Select(d => d.FullName));
        var folders = candidates.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        var report = new ProgressThrottler(progress.Report);
        for (int i = 0; i < folders.Length; i++)
        {
            ct.ThrowIfCancellationRequested();
            var stage = $"Checking cached pack {i + 1} of {folders.Length}";
            report.Report(new(stage, IsIndeterminate: true, CanCancel: true));
            var bytes = new SyncProgress<(long Done, long Total)>(p =>
                report.Report(new(stage, BytesDone: p.Done, BytesTotal: p.Total, CanCancel: true)));
            try { await HellForgePack.VerifyExportAsync(folders[i], selection, bytes, ct, CacheRoot); return folders[i]; }
            catch (Exception e) when (e is IOException or InvalidDataException or JsonException or KeyNotFoundException) { }
        }
        return null;
    }, ct);

    internal Task<bool> CheckIdleForReviewAsync(bool sweep, CancellationToken ct) => Task.Run(() =>
    {
        if (Game.IsRunning() || HellForgeAccount.SessionShimsActive(Root)) return false;
        if (sweep)
        {
            try { SweepHashPartials(DateTime.UtcNow.AddMinutes(-10)); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
        return true;
    }, ct);

    internal int SweepHashPartials(DateTime olderThanUtc)
    {
        var cache = Path.Combine(Root, "mods", ".unpacked");
        if (!Directory.Exists(cache)) return 0;
        FileSafety.RejectLink(cache);
        var removed = 0;
        foreach (var file in new DirectoryInfo(cache).EnumerateFiles(".zip-hashes.json.*.partial", new EnumerationOptions { AttributesToSkip = 0 }))
        {
            if (!HashPartial.IsMatch(file.Name) || file.LastWriteTimeUtc >= olderThanUtc || file.Attributes.HasFlag(FileAttributes.ReparsePoint)) continue;
            try { file.Delete(); removed++; }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
        return removed;
    }
    public async Task<HellForgeMods> ModsAsync(CancellationToken ct = default) =>
        ParseMods(await commands.RunAsync(["mods"], ct));

    HellForgeMods ParseMods(JsonElement json)
    {
        var mods = json.GetProperty("mods").EnumerateArray().Select(m => new HellForgeMod(Text(m, "id"), Text(m, "name"),
            Bool(m, "enabled"), Text(m, "folder"), m.GetProperty("tags").EnumerateArray().Select(t => t.GetString() ?? "").ToArray(),
            OptionalText(m, "version") ?? "", m.TryGetProperty("options", out var options) && options.ValueKind == JsonValueKind.Array
                ? options.EnumerateArray().Select(o => new HellForgeOption(Text(o, "name"), Bool(o, "on"))).ToArray() : null, OptionalText(m, "archive"))).ToList();
        if (mods.Select(m => m.Id).Distinct(StringComparer.Ordinal).Count() != mods.Count) throw new InvalidDataException("HellForge reported duplicate mod IDs.");
        string? hostingProblem;
        try
        {
            var folder = Path.Combine(Root, "mods");
            FileSafety.RejectLink(folder);
            var file = Path.Combine(folder, "hellforge-mods.json");
            FileSafety.RejectLink(file);
            if (!File.Exists(file)) { file = Path.Combine(folder, "bts-mods.json"); FileSafety.RejectLink(file); }
            if (File.Exists(file) && new FileInfo(file).Length > 2 * 1024 * 1024) throw new InvalidDataException("Mod settings exceed the supported size.");
            hostingProblem = HellForgePreset.SharingProblem(File.Exists(file) ? File.ReadAllText(file) : null);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        { hostingProblem = "Could not verify HellForge mod-sharing settings: " + e.Message; }
        return new(mods, json.GetProperty("problems").EnumerateArray().Select(p => p.ToString()).ToArray(), OptionalText(json, "modlist"), hostingProblem);
    }
    public static bool IsValidWarMode(string? value) => value is "hellforge" or "open" or "live" or "custom" or "frozen";

    public async Task SetGalacticWarAsync(string warMode, CancellationToken ct = default)
    {
        if (!IsValidWarMode(warMode)) throw new ArgumentException($"Unsupported Galactic War mode: {warMode}", nameof(warMode));
        await RequireIdleAsync(ct);
        await commands.RunAsync(["settings", "--war", warMode], ct);
    }

    public static string UnsupportedGameBuildMessage =>
        $"HellForge requires a separate Helldivers 2 copy on build {HellForgePack.SupportedBuild}. Check the game copy in HellForge setup. Steam can stay up to date.";

    internal static string? PinnedProblem(JsonElement json, bool linuxNamespace = false)
    {
        if (!HellForgeRelease.Supports(OptionalText(json, "hellforge")) || OptionalText(json, "engine") != HellForgeRelease.Engine ||
            !json.TryGetProperty("modSdk", out var sdk) || sdk.ValueKind != JsonValueKind.Number || !sdk.TryGetInt32(out var sdkNumber) || sdkNumber != HellForgeRelease.Sdk)
            return "This preset requires HellForge 0.5.0-beta, engine 0.1.58 and SDK 20. Use Upgrade HellForge or review the installed version in official HellForge before preparing or launching.";
        if (OptionalText(json, "gameBuild") != HellForgePack.SupportedBuild)
            return UnsupportedGameBuildMessage;
        static bool True(JsonElement parent, string key) => parent.ValueKind == JsonValueKind.Object && parent.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.True;
        if (!json.TryGetProperty("settings", out var settings) || !True(settings, "sandbox") ||
            (linuxNamespace ? OptionalText(json, "networkBlock") != "linux-netns" : OptionalText(json, "networkBlock") is not ("wfp" or "firewall")) ||
            linuxNamespace && !OperatingSystem.IsLinux() && (!json.TryGetProperty("ready", out var ready) || !True(ready, "linuxNamespace")))
            return linuxNamespace ? "Official Linux namespace and sandbox checks must pass before preparing or launching. Review official HellForge setup; isolation settings will not be changed automatically."
                : "Continue guided setup to enable the official sandbox. HellForge verifies and installs its network block at launch, with Windows approval when needed.";
        return null;
    }
    public static void RequireReady(HellForgeStatus status)
    {
        if (status.Running || Game.IsRunning()) throw new InvalidOperationException("Close the running Helldivers session before changing or launching HellForge.");
        if (status.CompatibilityProblem != null) throw new InvalidDataException(status.CompatibilityProblem);
        if (status.RecoveryProblem != null) throw new InvalidOperationException(status.RecoveryProblem);
        if (status.Build != HellForgePack.SupportedBuild) throw new InvalidDataException(UnsupportedGameBuildMessage);
        if (!status.GameCopyReady || !status.RunnerReady) throw new InvalidDataException("Finish setup in HellForge before playing.");
    }
    internal async Task<HellForgeStatus> RequireIdleAsync(CancellationToken ct, JsonElement? preflight = null)
    {
        if (InterruptedGameplayProblem() is { } gameplay) throw new InvalidOperationException(gameplay);
        if (Game.IsRunning()) throw new InvalidOperationException("Keep your game open; finish this step after you close it.");
        var status = preflight is { } raw ? ParseStatus(raw) : await StatusAsync(ct);
        if (status.Running) throw new InvalidOperationException("A HellForge session is already running.");
        if (status.CompatibilityProblem != null) throw new InvalidDataException(status.CompatibilityProblem);
        if (status.Build != HellForgePack.SupportedBuild) throw new InvalidDataException("HellForge and the pack target different game builds.");
        return status;
    }

    internal static string? StartedRun(JsonElement started) => OptionalText(started, "run");

    public Task EndSessionAsync(CancellationToken ct = default, TimeSpan? wait = null) =>
        EndSessionCoreAsync(null, ct, wait);

    // The launcher button belongs to the session in the displayed status.
    // A status refresh cannot safely supply a missing identity retroactively.
    internal Task<HellForgeStatus> EndSessionAndReadAsync(string? displayedRun, CancellationToken ct = default)
    {
        if (string.IsNullOrWhiteSpace(displayedRun))
            throw new InvalidOperationException("Refresh Session details to identify the session before ending it.");
        return EndSessionCoreAsync(displayedRun, ct, null);
    }

    async Task<HellForgeStatus> EndSessionCoreAsync(string? displayedRun, CancellationToken ct, TimeSpan? wait)
    {
        var limit = wait ?? TimeSpan.FromSeconds(45);
        if (limit < TimeSpan.Zero || limit > TimeSpan.FromMinutes(2)) throw new ArgumentOutOfRangeException(nameof(wait));
        var status = await StatusAsync(ct);
        var run = displayedRun ?? status.RunFolder;

        // Keep cleanup available through readiness or build changes. Never
        // send an unscoped stop or report a substitute session's result.
        bool StillRunning(HellForgeStatus current)
        {
            if (current.Running && string.IsNullOrWhiteSpace(current.RunFolder)) return true;
            if (!string.Equals(current.RunFolder, run, RecoveryPathComparison))
                throw new InvalidOperationException("The session changed. Check Session details before trying again.");
            return current.Running;
        }

        if (!StillRunning(status)) { RequireCompletedCleanup(status); return status; }
        if (string.IsNullOrWhiteSpace(status.RunFolder) || string.IsNullOrWhiteSpace(run))
            throw new InvalidOperationException("HellForge has not identified the active session. Refresh Session details and try again.");
        var folder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(run));
        if (!Path.IsPathFullyQualified(run) || HellForgeStatus.RunId(run) == null ||
            !string.Equals(Path.GetDirectoryName(folder), Path.Combine(Root, "logs", "sessions"), RecoveryPathComparison))
            throw new InvalidOperationException("HellForge reported a session outside this installation. Check Session details.");
        JsonElement response;
        try { response = await commands.RunAsync(["stop", "--run", run], ct); }
        catch (IOException)
        {
            // Only the same session ending between status and stop can
            // turn a transport failure into a verified cleanup.
            status = await StatusAsync(ct);
            if (StillRunning(status)) throw;
            RequireCompletedCleanup(status);
            return status;
        }
        if (OptionalText(response, "event") != "stopping") throw new InvalidDataException("HellForge did not acknowledge the stop request.");
        status = await WaitForCleanupAsync(StatusAsync, StillRunning, limit, TimeSpan.FromMilliseconds(250),
            "HellForge accepted End session. The wait timed out before the launcher could confirm whether cleanup is still running. Keep the launcher open and check Session details. Do not repair an active game.", ct);
        RequireCompletedCleanup(status);
        return status;
    }

    // The independent CLI timeout can exceed the entire cleanup budget. Cancel the status
    // command itself and await its shutdown before allowing a retry on the same transport.
    internal static async Task<T> WaitForCleanupAsync<T>(Func<CancellationToken, Task<T>> readStatus, Func<T, bool> running,
        TimeSpan limit, TimeSpan poll, string timeoutMessage, CancellationToken ct)
    {
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ct);
        var clock = Stopwatch.StartNew();
        if (limit > TimeSpan.Zero) deadline.CancelAfter(limit);
        try
        {
            do
            {
                deadline.Token.ThrowIfCancellationRequested();
                var pending = readStatus(deadline.Token);
                // A zero budget permits one immediately available result, never a wait.
                if (limit == TimeSpan.Zero && !pending.IsCompleted) deadline.Cancel();
                var status = await pending;
                deadline.Token.ThrowIfCancellationRequested();
                if (limit > TimeSpan.Zero && clock.Elapsed >= limit) break;
                if (!running(status)) return status;
                if (limit == TimeSpan.Zero) break;
                await Task.Delay(poll, deadline.Token);
            } while (clock.Elapsed < limit);
        }
        catch (OperationCanceledException error) when (deadline.IsCancellationRequested && !ct.IsCancellationRequested)
        {
            throw new TimeoutException(timeoutMessage, error);
        }
        ct.ThrowIfCancellationRequested();
        throw new TimeoutException(timeoutMessage);
    }

    static void RequireCompletedCleanup(HellForgeStatus status)
    {
        if (status.LastStatus == "cleanup_failed" || status.LastFailure != null || !status.GameCopyReady)
            throw new InvalidOperationException("The session stopped, but HellForge cleanup needs attention. " + (status.LastFailure ?? "Open Session details before launching again."));
    }

    public async Task<string> EnsureLoadoutAsync(string loadout, CancellationToken ct = default)
    {
        var name = ProfileForLoadout(loadout);
        await RequireIdleAsync(ct);
        var profiles = await commands.RunAsync(["profiles"], ct);
        var found = profiles.GetProperty("profiles").EnumerateArray().FirstOrDefault(p => Text(p, "name") == name);
        if (found.ValueKind == JsonValueKind.Undefined)
        {
            if (loadout != "armory") throw new InvalidDataException("The original progression profile is missing. Restore it in HellForge's Profile page.");
            await RequireIdleAsync(ct);
            profiles = await commands.RunAsync(["profiles", "--create", name, "--template", "unlock-all"], ct);
            found = profiles.GetProperty("profiles").EnumerateArray().FirstOrDefault(p => Text(p, "name") == name);
            if (found.ValueKind == JsonValueKind.Undefined) throw new InvalidDataException("HellForge did not create the full-armory profile.");
        }
        // Never reset an existing profile or replace its inventory/progression.
        if (loadout == "armory" && Text(found, "template") != "unlock-all")
            throw new InvalidDataException("The full-armory profile name is already used by another template. Review it in HellForge's Profile page.");
        return name;
    }

    public Task SelectAccountAsync(CancellationToken ct = default, bool reviewCapture = true) =>
        SelectAccountAsync(ct, reviewCapture, null);

    internal async Task SelectAccountAsync(CancellationToken ct, bool reviewCapture, JsonElement? preflight)
    {
        // A bridge request has just obtained pinned status. Recheck after profiles/binding before the settings write.
        await RequireIdleAsync(ct, preflight);
        RequireNoInterruptedPack();
        if (HellForgeAccount.CaptureBlock() is { } capture) throw new InvalidOperationException(capture);
        await RequireAccountProfileAsync(ct);
        var helper = CreateAccount(Root);
        if (reviewCapture) await helper.BindLegacyReceiptAsync(ct);
        else await helper.PrepareForCaptureAsync(ct);
        await RequireIdleAsync(ct);
        await commands.RunAsync(["settings", "--profile", HellForgeAccount.Profile], ct);
    }

    internal async Task RequireAccountProfileAsync(CancellationToken ct)
    {
        var profiles = await commands.RunAsync(["profiles"], ct);
        var account = profiles.GetProperty("profiles").EnumerateArray().FirstOrDefault(p => Text(p, "name") == HellForgeAccount.Profile);
        if (account.ValueKind == JsonValueKind.Undefined || !HellForgeAccount.IsSupportedAccountTemplate(Text(account, "template")))
            throw new InvalidDataException("The default account profile is missing or uses a test template. Restore it in HellForge before syncing; existing characters will not be reset.");
    }

    public async Task<string> EnsureAccountAsync(CancellationToken ct = default)
    {
        await SelectAccountAsync(ct);
        var account = await CreateAccount(Root).ReadAsync(ct);
        if (!account.Imported) throw new InvalidOperationException(account.Message);
        return HellForgeAccount.Profile;
    }

    internal async Task<(string Profile, bool Starter)> EnsureStarterOrImportedAccountAsync(CancellationToken ct = default)
    {
        if (!HellForgeAccount.CanPlayWithoutSync(Root))
            return (await EnsureAccountAsync(ct), false);
        await SelectAccountAsync(ct, reviewCapture: false);
        if (!HellForgeAccount.CanPlayWithoutSync(Root))
            throw new InvalidOperationException("Account data changed during starter setup. Review your HD2 account before launching.");
        return (HellForgeAccount.Profile, true);
    }

    public Task<int> OpenOwnedWarbondsAsync(CancellationToken ct = default) => new HellForgeWarbonds(Root, commands, CreateAccount(Root)).OpenAsync(ct);
    // Best effort after an import or an idle review: an open HellForge window or a busy profile only defers it to the next review.
    internal Task<WarbondOutcome> TryOpenOwnedWarbondsAsync(CancellationToken ct = default) =>
        WarbondOutcome.ReviewAsync(async token => await OpenOwnedWarbondsAsync(token), ct);

    internal IProgress<OperationProgress>? ImportProgress { get; set; }

    internal async Task<WarbondOutcome> ImportAccountAsync(CancellationToken ct = default, Func<string?>? user = null)
    {
        await ImportProfileAsync(ct);
        ImportProgress?.Report(new("Checking owned Warbonds", "Keep the launcher open while HellForge finishes.", IsIndeterminate: true));
        return await ReviewImportedWarbondsAsync(user, ct);
    }

    internal async Task<WarbondOutcome> ReviewImportedWarbondsAsync(Func<string?>? user, CancellationToken ct)
    {
        var account = CreateAccount(Root);
        var owner = account.TryReviewOwner(user?.Invoke());
        HellForgeAccount.VerifiedCapture? unchanged = null;
        var outcome = await WarbondOutcome.ReviewAsync(async token =>
            await new HellForgeWarbonds(Root, commands, account).OpenAsync(token, capture => unchanged = capture), ct);
        return owner != null && unchanged != null && outcome.Status == WarbondStatus.Unchanged
            ? outcome with { UnchangedReview = (owner, unchanged) } : outcome;
    }

    internal async Task ImportProfileAsync(CancellationToken ct, JsonElement? preflight = null)
    {
        await SelectAccountAsync(ct, true, preflight);
        await CreateAccount(Root).ImportAsync(ct, ImportProgress);
    }

    // Cache only a display review bracketed by the same user, sealed bytes and profile stamps.
    // Launch and every profile write still verify independently.
    internal async Task<(HellForgeAccountState State, string? Owner, string? Fingerprint)> ReviewAfterImportAsync(
        HellForgeAccount account, Func<string?> user, CancellationToken ct, WarbondOutcome? outcome = null)
    {
        var owner = account.TryReviewOwner(user());
        string? TryFingerprint()
        {
            try { return owner == null ? null : AccountFingerprint(); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return null; }
        }
        var before = TryFingerprint();
        var state = outcome?.UnchangedReview is { } review && review.Owner == owner
            ? account.ReviewUnchanged(review.Capture, ct) : null;
        state ??= await account.ReadAsync(ct);
        if (owner != account.TryReviewOwner(user()))
            throw new InvalidDataException("The active account changed during import review. Refresh to verify it.");
        return (state, owner, state.Imported && before != null && before == TryFingerprint() ? before : null);
    }

    public Task InstallPackAsync(string folder, HellForgePack.Selection selection, CancellationToken ct = default) =>
        InstallPackAsync(folder, selection, null, ct);

    public async Task InstallPackAsync(string folder, HellForgePack.Selection selection, IProgress<OperationProgress>? progress, CancellationToken ct = default)
    {
        await RequireIdleAsync(ct);
        using var operation = LockPackChange();
        RequireNoInterruptedPack();
        RequireCliQuiescent();
        using var batch = BeginCliBatch();
        var verifySpeed = new SpeedTracker();
        progress?.Report(new("Verifying prepared pack", "Checking file integrity before install…", 0, selection.Files.Count, 0, selection.Files.Sum(f => f.Size), CanCancel: true));
        await HellForgePack.VerifyExportAsync(folder, selection, progress == null ? null : new SyncProgress<(long Done, long Total)>(p =>
        {
            var (rate, eta) = verifySpeed.Update(p.Done, p.Total);
            progress.Report(new("Verifying prepared pack", null, 0, 0, p.Done, p.Total, rate, eta, CanCancel: true));
        }), ct, CacheRoot);
        var incoming = new PackImport(selection,
            await HellForgePack.HashAsync(FileSafety.Child(folder, "manifest.json"), ct),
            await HellForgePack.HashAsync(FileSafety.Child(folder, HellForgePack.ReceiptName), ct));
        var before = await ModsAsync(ct).ConfigureAwait(false);
        if (before.Problems.Length > 0) throw new InvalidDataException("Resolve HellForge's mod notices before installing: " + string.Join("; ", before.Problems));
        var beforeStatus = await StatusAsync(ct);
        // Preserve the previous selection and any pack about to be replaced, outside the installation.
        var backup = Path.Combine(CacheRoot, "backups", DateTimeOffset.UtcNow.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N"));
        for (var parent = new DirectoryInfo(backup); parent != null; parent = parent.Parent) FileSafety.RejectLink(parent.FullName);
        var settingsPath = Path.Combine(Root, "mods", "hellforge-mods.json");
        FileSafety.RejectLink(settingsPath);
        var old = before.Mods.SingleOrDefault(m => m.Id == HellForgePack.PackId(selection.Mode));
        var sources = new List<(string Source, string Relative, long Bytes)>();
        if (old != null)
        {
            ValidateModFolder(old.Folder);
            foreach (var entry in Directory.EnumerateFileSystemEntries(old.Folder, "*", SearchOption.AllDirectories)) FileSafety.RejectLink(entry);
            foreach (var file in Directory.EnumerateFiles(old.Folder, "*", SearchOption.AllDirectories))
            {
                sources.Add((file, Path.GetRelativePath(old.Folder, file), new FileInfo(file).Length));
            }
            ValidateCosmeticBackup(old.Folder, old.Id);
        }
        var replacementBytes = checked(selection.Files.Sum(f => f.Size) + new FileInfo(Path.Combine(folder, "manifest.json")).Length + new FileInfo(Path.Combine(folder, HellForgePack.ReceiptName)).Length);
        var modsRoot = Path.Combine(Root, "mods");
        bool sameVolumeBackup = !PackArtifactEngine.IsSteamAppsCommonPath(modsRoot) &&
            string.Equals(HellForgePack.VolumeKey(modsRoot), HellForgePack.VolumeKey(backup), StringComparison.Ordinal);
        long backupSourceReserveBytes = sameVolumeBackup ? 0L : sources.Sum(f => f.Bytes);
        bool cleanedPackCacheOnce = false;
        CheckPackCapacity(backup, checked(backupSourceReserveBytes + replacementBytes), folder, ref cleanedPackCacheOnce, ct);
        CheckPackCapacity(modsRoot, replacementBytes, folder, ref cleanedPackCacheOnce, ct);
        ct.ThrowIfCancellationRequested();
        var evidence = new List<PackBackupFile>();
        PackIntent intent;
        bool publishing = false;
        if (Directory.Exists(backup)) throw new IOException("The appearance backup folder already exists.");
        Directory.CreateDirectory(backup);
        try
        {
            if (File.Exists(settingsPath)) await HellForgePack.CopyLocalAsync(settingsPath, Path.Combine(backup, "hellforge-mods.json"), new FileInfo(settingsPath).Length, ct);
            var copied = PackArtifactEngine.LoadHashCache(null); // only this checkpoint may reuse the copy hashes
            var persistentHashCache = PackArtifactEngine.LoadHashCache(Path.Combine(CacheRoot, PackArtifactEngine.HashCacheFileName));
            long totalBackupBytes = sources.Sum(f => f.Bytes);
            long doneBackupBytes = 0;
            var backupSpeed = new SpeedTracker();
            for (int i = 0; i < sources.Count; i++)
            {
                var file = sources[i];
                var target = Path.Combine(backup, "previous-pack", file.Relative);
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                long baseBytes = doneBackupBytes;
                var started = DateTime.UtcNow.Ticks;
                var backupSha = await PackArtifactEngine.LinkOrCopyVerifiedAsync(
                    file.Source,
                    target,
                    file.Bytes,
                    expectedSha256: null,
                    cache: persistentHashCache,
                    ct: ct,
                    onBytes: progress == null ? null : copiedBytes =>
                    {
                        var (rate, eta) = backupSpeed.Update(baseBytes + copiedBytes, totalBackupBytes);
                        progress.Report(new("Backing up current appearance", file.Relative, i + 1, sources.Count, baseBytes + copiedBytes, totalBackupBytes, rate, eta, CanCancel: true));
                    });
                var afterLink = new FileInfo(file.Source);
                afterLink.Refresh();
                copied[file.Source] = new(file.Bytes, afterLink.LastWriteTimeUtc.Ticks, afterLink.CreationTimeUtc.Ticks, backupSha, started)
                    { Snapshot = Pack.FileSnapshot.ForCache(file.Source) };
                doneBackupBytes += file.Bytes;
                evidence.Add(new(file.Relative, file.Bytes, backupSha));
            }
            PackArtifactEngine.SaveHashCache(Path.Combine(CacheRoot, PackArtifactEngine.HashCacheFileName), persistentHashCache);
            await File.WriteAllTextAsync(Path.Combine(backup, "before.json"), JsonSerializer.Serialize(new { mods = before, status = beforeStatus, files = evidence, incoming }, HellForgePack.Json), ct);
            if (new FileInfo(Path.Combine(backup, "before.json")).Length > 4 * 1024 * 1024)
                throw new InvalidDataException("The appearance recovery snapshot is oversized. Nothing was imported.");
            await RequireIdleAsync(ct);
            var checkpoint = await StatusAsync(ct);
            if (checkpoint.Running || Game.IsRunning() || PackState(before) != PackState(await ModsAsync(ct)) || !SamePackSettings(checkpoint, beforeStatus) ||
                old != null && !await MatchesPackBackupAsync(old.Folder, evidence, ct, copied))
                throw new InvalidOperationException("The mod selection changed while its backup was being prepared. Nothing was imported; review your selection and try again.");
            publishing = true;
            intent = await BeginPackIntentAsync(backup, selection.Mode, ct);
        }
        catch (Exception error) when (!publishing || error is OperationCanceledException)
        {
            // BeginPackIntentAsync can cancel only before publication. Keep ambiguous write failures.
            try { HellForgePack.DeleteStorageFolder(CacheRoot, backup); }
            catch (Exception cleanup) when (cleanup is IOException or UnauthorizedAccessException or InvalidDataException) { }
            if (old != null && Directory.Exists(old.Folder))
                PackArtifactEngine.ClearReadOnlyInDirectory(old.Folder);
            throw;
        }
        try
        {
            progress?.Report(new("Importing pack into HellForge", "HellForge is registering your Star Wars pack — please wait…", IsIndeterminate: true, CanCancel: false));
            // Clear ReadOnly while external HellForge.Cli replaces mods/pack.<guid>, then re-seal inactive
            // backup/export blobs afterward while keeping validated installed mods/<pack> shards writable.
            if (old != null) PackArtifactEngine.ClearReadOnlyInDirectory(old.Folder);
            PackArtifactEngine.ClearReadOnlyInDirectory(folder);
            System.Text.Json.JsonElement imported;
            Exception? importBodyError = null;
            try
            {
                imported = await commands.RunAsync(["mod-add", "--file", Path.Combine(folder, "manifest.json")], ct);
            }
            catch (Exception ex)
            {
                importBodyError = ex;
                throw;
            }
            finally
            {
                RunResealAfterCli(
                    importBodyError,
                    backup,
                    activeRequiresPreviousPack: old != null,
                    verifiedModInventories: old == null ? null : [(old.Folder, ToVerifiedMap(evidence))],
                    (old?.Folder, evidence.Select(e => e.Relative)),
                    (folder, selection.Files.Select(f => f.Name)));
            }
            if (Text(imported, "id") != HellForgePack.PackId(selection.Mode)) throw new InvalidDataException("HellForge imported an unexpected pack ID.");
            progress?.Report(new("Applying pack settings", "Enabling selected universe and Steam co-op…", IsIndeterminate: true, CanCancel: false));
            await ConfigureAsync(selection, ct, ids => intent = RecordPackSwitches(intent, ids));
            var after = await ModsAsync(ct);
            var selected = RequireSelected(after, selection);
            if (!before.Mods.Where(m => m.Id != selected.Id).Select(m => m.Id)
                .SequenceEqual(after.Mods.Where(m => m.Id != selected.Id).Select(m => m.Id)))
                throw new InvalidDataException("The load order changed outside this appearance import.");
            if (HellForgePreset.InstalledModeSwitchProblem(after, selection.Mode, requireAll: false) is { } switchIssue)
                throw new InvalidDataException(switchIssue);
            ValidateModFolder(selected.Folder);
            var postVerifySpeed = new SpeedTracker();
            await HellForgePack.VerifyInstalledAsync(selected.Folder, selection, VerifyCachePath(selection), progress == null ? null : new SyncProgress<(long Done, long Total)>(p =>
            {
                var (rate, eta) = postVerifySpeed.Update(p.Done, p.Total);
                progress.Report(new("Verifying installed pack", null, 0, 0, p.Done, p.Total, rate, eta, CanCancel: false));
            }), ct, forceFull: true);
            if (PackState(after) != PackState(await ModsAsync(ct)))
                throw new InvalidDataException("The mod selection changed while the imported appearance was being verified.");
            SavePackOutcome(backup, "applied");
            WritePackIntent(intent with { State = "applied" });
            PrunePackStorage(backup, after);
        }
        catch (HellForgeCommandOutcomeUnknownException error)
        {
            SavePackOutcome(backup, "outcome-unknown");
            throw new HellForgeCommandOutcomeUnknownException("The appearance change has an unknown CLI outcome. No restore was attempted over it. Review Session details first. Backup: " + backup, error);
        }
        catch (Exception error)
        {
            try
            {
                using var recovery = new CancellationTokenSource(TimeSpan.FromMinutes(10));
                await RestorePackChangeAsync(before, beforeStatus, selection.Mode, old, backup, evidence, recovery.Token, intent.SwitchedByTx, incoming);
                SavePackOutcome(backup, "restored");
                WritePackIntent(intent with { State = "restored" });
                PrunePackStorage(backup, before);
            }
            catch (Exception recoveryError)
            {
                SavePackOutcome(backup, "recovery-needed");
                throw new IOException("The appearance change failed and recovery needs attention. No active session was modified. Backup: " + backup + ". Recovery: " + recoveryError.Message, new AggregateException(error, recoveryError));
            }
            throw new IOException("The appearance change did not finish. Your previous appearance and selection were restored through HellForge. Backup: " + backup, error);
        }
    }

    internal Func<string, long?> AvailablePackBytes { get; set; } = HellForgePack.AvailableExportBytes;
    sealed record PackBackupFile(string Relative, long Bytes, string Sha256);
    void CheckPackCapacity(string output, long bytes, string preserveFolder, ref bool cleanedOnce, CancellationToken ct)
    {
        var required = checked(bytes + HellForgePack.ExportReserve);
        if (AvailablePackBytes(output) is not long free || free >= required) return;
        if (!cleanedOnce)
        {
            cleanedOnce = true;
            try { ForgeDiskManager.CleanSafeFilesSync(Root, ct, [preserveFolder], reclaimUnpreservedExports: true, callerOwnedLockPath: PackIntentPath + ".lock"); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or InvalidOperationException) { }
            if (AvailablePackBytes(output) is not long freeAfter || freeAfter >= required) return;
            free = freeAfter;
        }
        throw new IOException($"Not enough space for the appearance backup and replacement reserve: {Pack.FormatBytes(required)} needed, {Pack.FormatBytes(Math.Max(0, free))} available.");
    }

    /// <summary>
    /// Verifies upfront that the target volume(s) have enough free space for BOTH staging <paramref name="plan"/>
    /// AND the subsequent <see cref="InstallPackAsync"/> backup + replacement reserve, reclaiming safe stale caches first
    /// so low-space drives never fail halfway after stranding a 12 GiB export folder.
    /// </summary>
    public async Task EnsureExportAndInstallCapacityAsync(HellForgePack.Plan plan, CancellationToken ct = default)
    {
        ArgumentNullException.ThrowIfNull(plan);
        ct.ThrowIfCancellationRequested();

        var before = await ModsAsync(ct).ConfigureAwait(false);
        var old = before.Mods.SingleOrDefault(m => m.Id == HellForgePack.PackId(plan.Selection.Mode));
        long oldBytes = 0;
        if (old != null && Directory.Exists(old.Folder))
        {
            ValidateModFolder(old.Folder);
            foreach (var file in Directory.EnumerateFiles(old.Folder, "*", SearchOption.AllDirectories))
            {
                FileSafety.RejectLink(file);
                oldBytes = checked(oldBytes + new FileInfo(file).Length);
            }
        }

        PackArtifactEngine.EnsureStagingAndInstallCapacity(Root, CacheRoot, plan, oldBytes, AvailablePackBytes, ct);
    }
    // CLI order is load order. A replacement import may move only its own row.
    static string PackState(HellForgeMods mods, string? exceptId = null) =>
        JsonSerializer.Serialize(mods.Mods.Where(m => m.Id != exceptId));
    static bool SamePackSettings(HellForgeStatus current, HellForgeStatus saved) =>
        current.Multiplayer == saved.Multiplayer && current.LocalBackend == saved.LocalBackend &&
        (saved.SteamUdp is null || current.SteamUdp == saved.SteamUdp);
    static void SavePackOutcome(string backup, string outcome)
    {
        try { File.WriteAllText(Path.Combine(backup, "outcome.json"), JsonSerializer.Serialize(new { outcome, utc = DateTimeOffset.UtcNow })); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }
    // Called only under the appearance lock, after the durable terminal intent.
    // Unrecorded/incomplete backups and unreceipted exports are never candidates.
    internal void PrunePackStorage(string backup, HellForgeMods current)
    {
        try
        {
            var intent = ReadPackIntent();
            if (intent == null || intent.State == "pending" || !intent.Backup.Equals(backup, RecoveryPathComparison) || InterruptedGameplayProblem() != null) return;
            using var lease = HellForgePack.TryLockDownloads(CacheRoot);
            if (lease == null) return;
            var normalizedBackup = Path.TrimEndingDirectorySeparator(Path.GetFullPath(backup));
            var currentStamp = Path.GetFileName(normalizedBackup);
            var keep = new HashSet<string>(StringComparer.FromComparison(RecoveryPathComparison)) { normalizedBackup };
            var transactions = Path.GetDirectoryName(PackIntentPath)!;
            RejectAncestors(transactions);
            foreach (var path in Directory.EnumerateFiles(transactions, "*.json"))
            {
                try
                {
                    RejectAncestors(path);
                    if (new FileInfo(path).Length > 16384) continue;
                    using var record = JsonDocument.Parse(File.ReadAllText(path));
                    if (record.RootElement.ValueKind == JsonValueKind.Object &&
                        record.RootElement.TryGetProperty("Backup", out var saved) &&
                        saved.ValueKind == JsonValueKind.String &&
                        saved.GetString() is { Length: > 0 } retained)
                    {
                        var txState = record.RootElement.TryGetProperty("State", out var stProp) && stProp.ValueKind == JsonValueKind.String
                            ? stProp.GetString()
                            : null;
                        if (txState is not ("applied" or "restored"))
                            keep.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(retained)));
                    }
                }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or KeyNotFoundException or ArgumentException or InvalidOperationException or NullReferenceException or NotSupportedException)
                {
                    // Skip unreadable, oversized, or damaged records from other roots without aborting cleanup.
                }
            }
            var backups = Path.Combine(CacheRoot, "backups"); RejectAncestors(Path.Combine(backups, "entry"));
            var exportsRoot = Path.Combine(CacheRoot, "exports"); RejectAncestors(Path.Combine(exportsRoot, "entry"));
            var completed = new List<string>();
            var deleting = new List<string>();
            if (Directory.Exists(backups))
            {
                foreach (var folder in Directory.EnumerateDirectories(backups))
                {
                    try
                    {
                        var name = HellForgePack.StorageName(Path.GetFileName(folder));
                        var normalized = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
                        if (!HellForgePack.IsPackBackup(name)) continue;
                        var outcome = Path.Combine(folder, "outcome.json"); RejectAncestors(outcome);
                        if (!File.Exists(outcome)) continue;
                        if (new FileInfo(outcome).Length > 16384) continue;
                        using var record = JsonDocument.Parse(File.ReadAllText(outcome));
                        if (record.RootElement.ValueKind != JsonValueKind.Object ||
                            !record.RootElement.TryGetProperty("outcome", out var outcomeProp) ||
                            outcomeProp.ValueKind != JsonValueKind.String ||
                            outcomeProp.GetString() is not ("applied" or "restored")) continue;
                        if (!keep.Contains(normalized) && currentStamp.Length >= 15 && string.CompareOrdinal(name[..15], currentStamp[..15]) <= 0)
                            completed.Add(folder);
                    }
                    catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or KeyNotFoundException or ArgumentException or InvalidOperationException or NullReferenceException)
                    {
                        // Non-(applied/restored) or unreadable outcome.json stays kept without aborting other cleanup.
                    }
                }
            }
            // Read all metadata before deleting anything. A damaged installed-mod record means review.
            var selections = current.Mods.Where(m => HellForgePack.IsOurPack(m.Id)).Select(m => HellForgePack.ReadStorageReceipt(m.Folder))
                .Where(s => s != null).Select(s => HellForgePack.SelectionIdentity(s!)).ToHashSet(StringComparer.Ordinal);
            var exports = HellForgePack.SupersededExports(exportsRoot, selections);
            if (Directory.Exists(exportsRoot))
            {
                foreach (var folder in Directory.EnumerateDirectories(exportsRoot))
                {
                    if (!Path.GetFileName(folder).StartsWith("deleting-", StringComparison.Ordinal)) continue;
                    try
                    {
                        FileSafety.RejectLink(folder);
                        if (!keep.Contains(Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder))) &&
                            HellForgePack.OwnedExport(new DirectoryInfo(folder)) != null) deleting.Add(folder);
                    }
                    catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
                }
            }
            foreach (var folder in completed.Concat(exports).Concat(deleting))
                try { HellForgePack.DeleteStorageFolder(CacheRoot, folder); }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
            const long LowDiskPostApplyReserveBytes = 32L * 1024 * 1024 * 1024;
            if (intent.State == "applied" && AvailablePackBytes(CacheRoot) is long freeAfter && freeAfter < LowDiskPostApplyReserveBytes)
            {
                try { if (HellForgePack.IsPackBackup(currentStamp)) HellForgePack.DeleteStorageFolder(CacheRoot, normalizedBackup); }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
                if (Directory.Exists(exportsRoot))
                {
                    foreach (var folder in Directory.EnumerateDirectories(exportsRoot))
                    {
                        try
                        {
                            if (HellForgePack.OwnedExport(new DirectoryInfo(folder)) != null)
                                HellForgePack.DeleteStorageFolder(CacheRoot, folder);
                        }
                        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or ArgumentException or InvalidOperationException or NullReferenceException or NotSupportedException) { }
                    }
                }
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or KeyNotFoundException or ArgumentException or InvalidOperationException or NullReferenceException) { }
    }
    static void ValidateCosmeticBackup(string folder, string id)
    {
        var manifest = FileSafety.Child(folder, "manifest.json");
        if (!File.Exists(manifest) || new FileInfo(manifest).Length > 4 * 1024 * 1024 || File.Exists(Path.Combine(folder, "hellforge-mod.json")) || Directory.EnumerateDirectories(folder).Any())
            throw new InvalidDataException("The existing appearance ID is not a restorable cosmetic pack. Review that ID in HellForge before replacing it.");
        using var doc = JsonDocument.Parse(File.ReadAllText(manifest));
        if ("pack." + doc.RootElement.GetProperty("Guid").GetString() != id) throw new InvalidDataException("The previous appearance manifest has a different ID; nothing was replaced.");
    }
    static async Task<bool> MatchesPackBackupAsync(string folder, List<PackBackupFile> evidence, CancellationToken ct,
        System.Collections.Concurrent.ConcurrentDictionary<string, PackArtifactEngine.CachedArtifactStamp>? copied = null)
    {
        try
        {
            FileSafety.RejectLink(folder);
            if (Directory.EnumerateDirectories(folder).Any()) return false; // our generated cosmetic packs are flat; never traverse added links/folders
            var files = Directory.GetFiles(folder);
            if (files.Length != evidence.Count) return false;
            foreach (var file in evidence.OrderBy(f => f.Relative.EndsWith(".json", StringComparison.OrdinalIgnoreCase) ? 0 : 1))
            {
                var path = Path.GetFullPath(Path.Combine(folder, file.Relative));
                if (!path.StartsWith(Path.GetFullPath(folder) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) return false;
                for (var parent = new DirectoryInfo(Path.GetDirectoryName(path)!); parent != null && parent.FullName.Length >= folder.Length; parent = parent.Parent) FileSafety.RejectLink(parent.FullName);
                FileSafety.RejectLink(path);
                if (!File.Exists(path) || new FileInfo(path).Length != file.Bytes ||
                    await PackArtifactEngine.HashWithMetadataCacheAsync(path, copied, ct, expectedSha256: file.Sha256) != file.Sha256) return false;
            }
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { return false; }
    }
    static async Task<bool> MatchesPackImportAsync(string folder, string mode, PackImport? incoming, CancellationToken ct)
    {
        if (incoming?.Selection is not { } selection || selection.Mode != mode || selection.GameBuild != HellForgePack.SupportedBuild ||
            selection.Options == null || !FileSafety.IsSha256(incoming.ManifestSha256) || !FileSafety.IsSha256(incoming.ReceiptSha256)) return false;
        try
        {
            FileSafety.ValidateTargets(selection.Files);
            if (await HellForgePack.HashAsync(FileSafety.Child(folder, "manifest.json"), ct) != incoming.ManifestSha256 ||
                await HellForgePack.HashAsync(FileSafety.Child(folder, HellForgePack.ReceiptName), ct) != incoming.ReceiptSha256) return false;
            await HellForgePack.VerifyInstalledAsync(folder, selection, null, null, ct, forceFull: true);
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or ArgumentException or InvalidOperationException or KeyNotFoundException)
        { return false; }
    }
    async Task RestorePackChangeAsync(HellForgeMods before, HellForgeStatus beforeStatus, string mode, HellForgeMod? old,
        string backup, List<PackBackupFile> evidence, CancellationToken ct, IReadOnlyCollection<string>? switchedByTx, PackImport? incoming = null)
    {
        await RequireIdleAsync(ct);
        var id = mode == "regular" ? null : HellForgePack.PackId(mode);
        var current = await ModsAsync(ct);
        var found = current.Mods.SingleOrDefault(m => m.Id == id);
        if (found != null) ValidateModFolder(found.Folder);
        bool original = old == null ? found == null : found != null && await MatchesPackBackupAsync(found.Folder, evidence, ct);
        // A mode ID is shared by all revisions. Older snapshots can prove only the original state.
        if (id != null && !original)
        {
            var conflict = "The current appearance cannot be identified as this launcher's import. No mods were changed. Review the saved backup: " + backup;
            if (found == null || incoming == null) throw new InvalidDataException(conflict);
            var source = Path.Combine(backup, "previous-pack");
            if (old != null)
            {
                ValidateCosmeticBackup(source, id);
                if (!await MatchesPackBackupAsync(source, evidence, ct)) throw new InvalidDataException("The saved appearance backup changed; it was not imported.");
                bool restoreCleanedOnce = false;
                CheckPackCapacity(Path.Combine(Root, "mods"), evidence.Sum(f => f.Bytes), backup, ref restoreCleanedOnce, ct);
            }
            // Check the live bytes after potentially lengthy backup verification and space recovery.
            if (!await MatchesPackImportAsync(found.Folder, mode, incoming, ct)) throw new InvalidDataException(conflict);
            await RequireIdleAsync(ct);
            var checkedMods = await ModsAsync(ct);
            if (checkedMods.Problems.Length != 0 || PackState(checkedMods) != PackState(current))
                throw new InvalidDataException("The mod selection changed during appearance recovery. No mods were changed.");
            if (old == null)
            {
                PackArtifactEngine.ClearReadOnlyInDirectory(found.Folder);
                Exception? removeBodyError = null;
                try
                {
                    await commands.RunAsync(["mod-remove", "--id", id], ct);
                }
                catch (Exception ex)
                {
                    removeBodyError = ex;
                    throw;
                }
                finally
                {
                    RunResealAfterCli(
                        removeBodyError,
                        backup,
                        activeRequiresPreviousPack: false,
                        verifiedModInventories: null,
                        (found.Folder, incoming.Selection.Files.Select(f => f.Name)));
                }
            }
            else
            {
                PackArtifactEngine.ClearReadOnlyInDirectory(found.Folder);
                PackArtifactEngine.ClearReadOnlyInDirectory(source);
                System.Text.Json.JsonElement imported = default;
                string? validatedImportedFolder = null;
                Exception? restoreBodyError = null;
                try
                {
                    imported = await commands.RunAsync(["mod-add", "--file", Path.Combine(source, "manifest.json")], ct);
                    if (Text(imported, "id") != id)
                        throw new InvalidDataException("The restore returned a different pack ID.");
                    if (OptionalText(imported, "folder") is { Length: > 0 } rawImportedFolder)
                    {
                        ValidateModFolder(rawImportedFolder);
                        validatedImportedFolder = rawImportedFolder;
                    }
                }
                catch (Exception ex)
                {
                    restoreBodyError = ex;
                    throw;
                }
                finally
                {
                    var backupBlobs = evidence.Select(e => e.Relative).ToArray();
                    var combinedBlobs = backupBlobs.Concat(incoming.Selection.Files.Select(f => f.Name))
                        .Distinct(PlatformPaths.Comparer)
                        .ToArray();
                    var verifiedEvidence = ToVerifiedMap(evidence);
                    RunResealAfterCli(
                        restoreBodyError,
                        backup,
                        activeRequiresPreviousPack: true,
                        verifiedModInventories:
                        [
                            (found.Folder, verifiedEvidence),
                            (old.Folder, verifiedEvidence),
                            (validatedImportedFolder, verifiedEvidence)
                        ],
                        (found.Folder, combinedBlobs),
                        (old.Folder, backupBlobs),
                        (validatedImportedFolder, backupBlobs));
                }
            }
        }
        current = await ModsAsync(ct);
        if (switchedByTx != null && id == null)
        {
            // A settings-only rollback can undo its own switches on top of the
            // player's current order. Never recreate a removed or replaced companion.
            var prior = before.Mods.Where(m => switchedByTx.Contains(m.Id)).ToDictionary(m => m.Id);
            before = current with { Mods = current.Mods.Select(m =>
                prior.TryGetValue(m.Id, out var oldMod) && oldMod.Version == m.Version &&
                string.Equals(oldMod.Folder, m.Folder, RecoveryPathComparison)
                    ? m with { Enabled = oldMod.Enabled } : m).ToList() };
        }
        foreach (var previous in before.Mods.Where(IsAppearanceSwitch))
        {
            // Re-importing the target pack can enable it even before the first mod-switch.
            if (previous.Id != id && switchedByTx != null && !switchedByTx.Contains(previous.Id)) continue;
            var now = current.Mods.SingleOrDefault(m => m.Id == previous.Id) ?? throw new InvalidDataException("A previous preset mod is missing during recovery: " + previous.Name);
            if (now.Enabled == previous.Enabled) continue;
            await RequireIdleAsync(ct);
            await commands.RunAsync(["mod-switch", "--id", previous.Id, "--on", previous.Enabled ? "yes" : "no"], ct);
        }
        var status = await StatusAsync(ct);
        if (!SamePackSettings(status, beforeStatus))
        {
            await RequireIdleAsync(ct);
            var settings = new List<string> { "settings", "--multiplayer", beforeStatus.Multiplayer ? "yes" : "no",
                "--local-playfab", beforeStatus.LocalBackend ? "yes" : "no" };
            // Older saved recovery records did not capture this setting. Do not
            // invent a preference when restoring one of those records.
            if (beforeStatus.SteamUdp is { } steamUdp) settings.AddRange(["--steam-udp", steamUdp ? "yes" : "no"]);
            await commands.RunAsync(settings, ct);
        }
        // Only a re-import can change the original row's location or archive path.
        string RestoredState(HellForgeMods catalog) => switchedByTx == null ? PackState(catalog, id) :
            ProtectedPackState(catalog, id, switchedByTx);
        bool MatchesPreviousMods(HellForgeMods live) =>
            live.Problems.Length == 0 && RestoredState(live) == RestoredState(before) &&
            (old == null || live.Mods.SingleOrDefault(m => m.Id == id) is { } restored &&
                restored.Enabled == old.Enabled && restored.Name == old.Name && restored.Version == old.Version &&
                (restored.Options ?? []).SequenceEqual(old.Options ?? []));
        bool InPreviousOrder(HellForgeMods live) => live.Mods.Select(m => m.Id).SequenceEqual(before.Mods.Select(m => m.Id));
        current = await ModsAsync(ct);
        if (!InPreviousOrder(current))
        {
            await RequireIdleAsync(ct);
            current = await ModsAsync(ct);
            if (old == null || !MatchesPreviousMods(current))
                throw new InvalidDataException("The mod order changed outside this appearance operation. Review it before continuing.");
            await commands.RunAsync(["mod-order", "--ids", string.Join(",", before.Mods.Select(m => m.Id))], ct);
        }
        current = await ModsAsync(ct);
        status = await StatusAsync(ct);
        if (!InPreviousOrder(current) || !MatchesPreviousMods(current) || !SamePackSettings(status, beforeStatus))
            throw new InvalidDataException("The previous selection/settings could not be confirmed restored.");
        if (old != null)
        {
            var restored = (await ModsAsync(ct)).Mods.Single(m => m.Id == id);
            ValidateModFolder(restored.Folder);
            if (!await MatchesPackBackupAsync(restored.Folder, evidence, ct)) throw new InvalidDataException("The restored appearance differs from its saved files.");
            ResealManagedImmutableFoldersCore(
                activeBackupDir: backup,
                requireActiveBackupValid: true,
                activeRequiresPreviousPack: true,
                verifiedModInventories: [(restored.Folder, ToVerifiedMap(evidence))],
                (restored.Folder, evidence.Select(e => e.Relative)));
            EnsureWritableInstalledShards(restored.Folder, evidence.Select(e => e.Relative), requireAllPresent: true);
        }
    }

    internal static void EnsureWritableInstalledShards(string modFolder, IEnumerable<string> relativeNames, bool requireAllPresent = false)
    {
        var fullFolder = Path.GetFullPath(modFolder);
        if (PackArtifactEngine.IsResolvedSteamAppsCommonPath(fullFolder))
            throw new InvalidDataException($"Refusing to modify files inside Steam originals: {fullFolder}");
        if (!Directory.Exists(fullFolder))
        {
            if (requireAllPresent)
                throw new DirectoryNotFoundException($"Missing required Star Wars pack folder before HellForge staging: {fullFolder}");
            return;
        }
        FileSafety.RejectLinkedAncestors(fullFolder);
        FileSafety.RejectLink(fullFolder);
        foreach (var rel in relativeNames)
        {
            if (string.IsNullOrWhiteSpace(rel) || rel.EndsWith(".json", StringComparison.OrdinalIgnoreCase)) continue;
            var shardPath = FileSafety.Child(fullFolder, rel);
            if (!File.Exists(shardPath))
            {
                if (requireAllPresent)
                    throw new FileNotFoundException($"Missing required Star Wars pack file before HellForge staging: {shardPath}", shardPath);
                continue;
            }
            FileSafety.RejectLink(shardPath);
            PackArtifactEngine.ClearReadOnlyIfPresent(shardPath);
            if ((File.GetAttributes(shardPath) & FileAttributes.ReadOnly) != 0)
                throw new IOException($"Installed Star Wars pack file remained read-only and would block HellForge staging: {shardPath}");
        }
    }

    static Dictionary<string, (long Bytes, string Sha256)> ToVerifiedMap(IEnumerable<PackBackupFile> files)
    {
        var map = new Dictionary<string, (long Bytes, string Sha256)>(PlatformPaths.Comparer);
        foreach (var f in files)
            map[f.Relative] = (f.Bytes, f.Sha256);
        return map;
    }

    void RunResealAfterCli(
        Exception? bodyError,
        string? activeBackupDir,
        bool activeRequiresPreviousPack,
        IReadOnlyList<(string? Folder, IReadOnlyDictionary<string, (long Bytes, string Sha256)>? ExpectedFiles)>? verifiedModInventories,
        params (string? Folder, IEnumerable<string>? RelativeBlobs)[] extraInventories)
    {
        if (bodyError == null)
        {
            ResealManagedImmutableFoldersCore(
                activeBackupDir,
                requireActiveBackupValid: true,
                activeRequiresPreviousPack,
                verifiedModInventories,
                extraInventories);
            return;
        }
        try
        {
            ResealManagedImmutableFoldersCore(
                activeBackupDir,
                requireActiveBackupValid: false,
                activeRequiresPreviousPack,
                verifiedModInventories,
                extraInventories);
        }
        catch (Exception sealError) when (bodyError is HellForgeCommandOutcomeUnknownException)
        {
            // Keep outcome-unknown classification for crash-safe transaction recovery while attaching seal failure detail.
            bodyError.Data["ResealFailure"] = sealError.Message;
        }
        catch (Exception sealError)
        {
            throw new AggregateException(bodyError, sealError);
        }
    }

    internal void ResealManagedImmutableFolders(params (string? Folder, IEnumerable<string>? RelativeBlobs)[] extraInventories) =>
        ResealManagedImmutableFoldersCore(
            activeBackupDir: null,
            requireActiveBackupValid: true,
            activeRequiresPreviousPack: false,
            verifiedModInventories: null,
            extraInventories);

    internal void ResealManagedImmutableFolders(
        string? activeBackupDir,
        bool requireActiveBackupValid,
        params (string? Folder, IEnumerable<string>? RelativeBlobs)[] extraInventories) =>
        ResealManagedImmutableFoldersCore(
            activeBackupDir,
            requireActiveBackupValid,
            activeRequiresPreviousPack: false,
            verifiedModInventories: null,
            extraInventories);

    internal void ResealManagedImmutableFoldersCore(
        string? activeBackupDir,
        bool requireActiveBackupValid,
        bool activeRequiresPreviousPack,
        IReadOnlyList<(string? Folder, IReadOnlyDictionary<string, (long Bytes, string Sha256)>? ExpectedFiles)>? verifiedModInventories,
        params (string? Folder, IEnumerable<string>? RelativeBlobs)[] extraInventories)
    {
        static bool IsPackBlob(string leaf) => !leaf.EndsWith(".json", StringComparison.OrdinalIgnoreCase);

        var fullRoot = Path.GetFullPath(Root);
        var fullCache = Path.GetFullPath(CacheRoot);
        var managedModsPrefix = Path.TrimEndingDirectorySeparator(Path.Combine(fullRoot, "mods")) + Path.DirectorySeparatorChar;
        var managedCachePrefix = Path.TrimEndingDirectorySeparator(fullCache) + Path.DirectorySeparatorChar;
        string? normalizedActiveBackup = string.IsNullOrWhiteSpace(activeBackupDir)
            ? null
            : Path.TrimEndingDirectorySeparator(Path.GetFullPath(activeBackupDir));

        FileSafety.RejectLinkedAncestors(fullRoot);
        if (Directory.Exists(fullRoot)) FileSafety.RejectLink(fullRoot);
        FileSafety.RejectLinkedAncestors(fullCache);
        if (Directory.Exists(fullCache)) FileSafety.RejectLink(fullCache);

        var hashCachePath = Path.Combine(fullCache, PackArtifactEngine.HashCacheFileName);
        var hashCache = PackArtifactEngine.LoadHashCache(hashCachePath);

        void SealVerifiedInventory(string folder, IEnumerable<(string Name, long Bytes, string Sha256)> verifiedItems, bool sealReadOnly = true)
        {
            var fullFolder = Path.GetFullPath(folder);
            if (!Directory.Exists(fullFolder)) return;
            FileSafety.RejectLinkedAncestors(fullFolder);
            FileSafety.RejectLink(fullFolder);
            if (PackArtifactEngine.IsResolvedSteamAppsCommonPath(fullFolder))
                throw new InvalidDataException($"Refusing to seal files inside Steam originals: {fullFolder}");

            foreach (var (rel, bytes, sha) in verifiedItems)
            {
                if (string.IsNullOrWhiteSpace(rel) || !IsPackBlob(rel)) continue;
                var target = FileSafety.Child(fullFolder, rel);
                if (!File.Exists(target)) continue;
                PackArtifactEngine.VerifyFileSha256Locked(target, bytes, sha, hashCache, sealReadOnlyWhileLocked: sealReadOnly);
            }
        }

        var installedModShardsToKeepWritable = new Dictionary<string, string[]>(StringComparer.FromComparison(RecoveryPathComparison));

        var verifiedModMap = new Dictionary<string, IReadOnlyDictionary<string, (long Bytes, string Sha256)>>(StringComparer.FromComparison(RecoveryPathComparison));
        if (verifiedModInventories != null)
        {
            foreach (var (modFolder, expectedMap) in verifiedModInventories)
            {
                if (!string.IsNullOrWhiteSpace(modFolder) && expectedMap != null)
                    verifiedModMap[Path.TrimEndingDirectorySeparator(Path.GetFullPath(modFolder))] = expectedMap;
            }
        }

        if (normalizedActiveBackup != null)
        {
            FileSafety.RejectLinkedAncestors(normalizedActiveBackup);
            if (Directory.Exists(normalizedActiveBackup) || File.Exists(normalizedActiveBackup))
                FileSafety.RejectLink(normalizedActiveBackup);

            var activeQuarantine = Path.Combine(normalizedActiveBackup, PackArtifactEngine.QuarantinedBackupMarker);
            if (File.Exists(activeQuarantine))
            {
                FileSafety.RejectLink(activeQuarantine);
                if (requireActiveBackupValid)
                    throw new InvalidDataException($"Active appearance backup is quarantined: {normalizedActiveBackup}");
            }
            else
            {
                var activePrev = Path.Combine(normalizedActiveBackup, "previous-pack");
                bool emptyInventoryAllowed =
                    !activeRequiresPreviousPack &&
                    !Directory.Exists(activePrev) &&
                    !File.Exists(activePrev) &&
                    PackArtifactEngine.IsValidEmptyBackupInventory(normalizedActiveBackup);

                if (!emptyInventoryAllowed)
                {
                    Dictionary<string, (long Bytes, string Sha256)>? activeRecorded = null;
                    bool validActive = Directory.Exists(activePrev) &&
                        PackArtifactEngine.TryValidateOwnedBackupFolder(new DirectoryInfo(normalizedActiveBackup), out activeRecorded, hashCache);
                    if (!validActive || activeRecorded == null)
                    {
                        if (requireActiveBackupValid)
                            throw new InvalidDataException($"Active appearance backup inventory or payload is missing or invalid: {normalizedActiveBackup}");
                    }
                    else
                    {
                        SealVerifiedInventory(activePrev, activeRecorded.Select(kv => (kv.Key, kv.Value.Bytes, kv.Value.Sha256)));
                    }
                }
            }
        }

        foreach (var (folder, blobs) in extraInventories)
        {
            if (string.IsNullOrWhiteSpace(folder) || blobs == null) continue;
            var fullFolder = Path.GetFullPath(folder);
            var trimmedFolder = Path.TrimEndingDirectorySeparator(fullFolder);
            bool inMods = fullFolder.StartsWith(managedModsPrefix, RecoveryPathComparison);
            bool inCache = fullFolder.StartsWith(managedCachePrefix, RecoveryPathComparison);
            HellForgePack.Selection? externalExportSel = null;
            bool validExternalExport = !inMods && !inCache && Directory.Exists(fullFolder) &&
                PackArtifactEngine.TryValidateOwnedReceiptedFolder(new DirectoryInfo(fullFolder), requireLauncherExportName: false, out externalExportSel, hashCache);
            if (!inMods && !inCache && !validExternalExport)
                throw new InvalidDataException($"Refusing to seal files outside managed installation or cache: {fullFolder}");
            if (!Directory.Exists(fullFolder)) continue;

            var dirInfo = new DirectoryInfo(fullFolder);
            if (inCache)
            {
                if (dirInfo.Name.Equals("previous-pack", StringComparison.OrdinalIgnoreCase) && dirInfo.Parent is { } bakParent)
                {
                    if (PackArtifactEngine.TryValidateOwnedBackupFolder(bakParent, out var rec, hashCache))
                        SealVerifiedInventory(fullFolder, rec.Select(kv => (kv.Key, kv.Value.Bytes, kv.Value.Sha256)));
                    continue;
                }
                if (dirInfo.Parent is { } expParent && expParent.Name.Equals("exports", StringComparison.OrdinalIgnoreCase))
                {
                    if (PackArtifactEngine.TryValidateOwnedReceiptedFolder(dirInfo, requireLauncherExportName: false, out var expSel, hashCache))
                        SealVerifiedInventory(fullFolder, expSel.Files.Select(f => (f.Name, f.Size, f.Sha256)));
                    continue;
                }
                continue;
            }

            if (inMods)
            {
                // HellForge.Session.exe deploys installed mods/<pack>/*.patch_* into game/data/ via NTFS hardlinks
                // and unstages them with File.Delete; FILE_ATTRIBUTE_READONLY is shared across NTFS hardlink inodes
                // and causes HellForge session startup/cleanup to fail with UnauthorizedAccessException.
                if (PackArtifactEngine.TryValidateOwnedInstalledModFolder(dirInfo, out var modSel, hashCache))
                {
                    SealVerifiedInventory(fullFolder, modSel.Files.Select(f => (f.Name, f.Size, f.Sha256)), sealReadOnly: false);
                    installedModShardsToKeepWritable[trimmedFolder] = modSel.Files.Select(f => f.Name).ToArray();
                }
                else if (verifiedModMap.TryGetValue(trimmedFolder, out var expectedModFiles) &&
                         PackArtifactEngine.TryValidateOwnedBackedUpModFolder(dirInfo, expectedModFiles, hashCache))
                {
                    SealVerifiedInventory(fullFolder, expectedModFiles.Select(kv => (kv.Key, kv.Value.Bytes, kv.Value.Sha256)), sealReadOnly: false);
                    installedModShardsToKeepWritable[trimmedFolder] = expectedModFiles.Keys.ToArray();
                }
                continue;
            }

            if (externalExportSel != null)
            {
                SealVerifiedInventory(fullFolder, externalExportSel.Files.Select(f => (f.Name, f.Size, f.Sha256)));
            }
        }

        var exportsDir = Path.Combine(fullCache, "exports");
        if (Directory.Exists(exportsDir))
        {
            FileSafety.RejectLinkedAncestors(exportsDir);
            FileSafety.RejectLink(exportsDir);
            foreach (var exp in Directory.EnumerateDirectories(exportsDir))
            {
                var expName = Path.GetFileName(exp);
                if (expName.StartsWith("deleting-", StringComparison.OrdinalIgnoreCase) ||
                    expName.StartsWith("quarantined-", StringComparison.OrdinalIgnoreCase))
                    continue;
                if (!HellForgePack.IsLauncherExport(expName)) continue;
                FileSafety.RejectLink(exp);
                if (PackArtifactEngine.TryValidateOwnedReceiptedFolder(new DirectoryInfo(exp), requireLauncherExportName: true, out var ownedSelection, hashCache))
                    SealVerifiedInventory(exp, ownedSelection.Files.Select(f => (f.Name, f.Size, f.Sha256)));
            }
        }

        var referencedBackups = new HashSet<string>(StringComparer.FromComparison(RecoveryPathComparison));
        if (normalizedActiveBackup != null)
            referencedBackups.Add(normalizedActiveBackup);
        var txDir = Path.GetDirectoryName(PackIntentPath);
        if (!string.IsNullOrWhiteSpace(txDir) && Directory.Exists(txDir))
        {
            try
            {
                FileSafety.RejectLinkedAncestors(txDir);
                FileSafety.RejectLink(txDir);
                foreach (var txFile in Directory.EnumerateFiles(txDir, "*.json"))
                {
                    try
                    {
                        FileSafety.RejectLink(txFile);
                        if (new FileInfo(txFile).Length > 16384) continue;
                        using var txDoc = JsonDocument.Parse(File.ReadAllText(txFile));
                        if (txDoc.RootElement.ValueKind == JsonValueKind.Object &&
                            txDoc.RootElement.TryGetProperty("Backup", out var bProp) &&
                            bProp.ValueKind == JsonValueKind.String &&
                            bProp.GetString() is { Length: > 0 } bPath)
                        {
                            referencedBackups.Add(Path.TrimEndingDirectorySeparator(Path.GetFullPath(bPath)));
                        }
                    }
                    catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or InvalidOperationException or ArgumentException or NotSupportedException) { }
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }

        var backupsDir = Path.Combine(fullCache, "backups");
        if (Directory.Exists(backupsDir))
        {
            FileSafety.RejectLinkedAncestors(backupsDir);
            FileSafety.RejectLink(backupsDir);
            foreach (var bak in Directory.EnumerateDirectories(backupsDir))
            {
                var bakName = Path.GetFileName(bak);
                if (bakName.StartsWith("deleting-", StringComparison.OrdinalIgnoreCase) ||
                    bakName.StartsWith("quarantined-", StringComparison.OrdinalIgnoreCase))
                    continue;
                if (!HellForgePack.IsPackBackup(bakName)) continue;
                FileSafety.RejectLink(bak);

                var normalizedBak = Path.TrimEndingDirectorySeparator(Path.GetFullPath(bak));
                if (normalizedActiveBackup != null &&
                    string.Equals(normalizedBak, normalizedActiveBackup, RecoveryPathComparison))
                {
                    // Active backup was already validated and sealed once above; skip duplicate pass.
                    continue;
                }

                var quarantineMarker = Path.Combine(bak, PackArtifactEngine.QuarantinedBackupMarker);
                if (File.Exists(quarantineMarker))
                {
                    FileSafety.RejectLink(quarantineMarker);
                    continue;
                }

                var prev = Path.Combine(bak, "previous-pack");
                if (!Directory.Exists(prev) && !File.Exists(prev))
                {
                    var beforeJsonPath = Path.Combine(bak, "before.json");
                    if (!referencedBackups.Contains(normalizedBak) &&
                        File.Exists(beforeJsonPath) &&
                        !PackArtifactEngine.IsValidEmptyBackupInventory(bak))
                    {
                        TryQuarantineIncompleteBackup(bak);
                    }
                    continue;
                }
                FileSafety.RejectLink(prev);

                if (PackArtifactEngine.TryValidateOwnedBackupFolder(new DirectoryInfo(bak), out var recorded, hashCache))
                {
                    SealVerifiedInventory(prev, recorded.Select(kv => (kv.Key, kv.Value.Bytes, kv.Value.Sha256)));
                }
                else if (!referencedBackups.Contains(normalizedBak))
                {
                    TryQuarantineIncompleteBackup(bak);
                }
            }
        }

        var modsRootDir = Path.Combine(fullRoot, "mods");
        if (Directory.Exists(modsRootDir) && !PackArtifactEngine.IsResolvedSteamAppsCommonPath(modsRootDir))
        {
            FileSafety.RejectLinkedAncestors(modsRootDir);
            FileSafety.RejectLink(modsRootDir);
            foreach (var modDir in Directory.EnumerateDirectories(modsRootDir))
            {
                var normalizedModDir = Path.TrimEndingDirectorySeparator(Path.GetFullPath(modDir));
                if (installedModShardsToKeepWritable.ContainsKey(normalizedModDir)) continue;
                var modInfo = new DirectoryInfo(normalizedModDir);
                if ((modInfo.Attributes & FileAttributes.ReparsePoint) != 0) continue;
                if (PackArtifactEngine.TryValidateOwnedInstalledModFolder(modInfo, out var otherModSel, hashCache))
                    installedModShardsToKeepWritable[normalizedModDir] = otherModSel.Files.Select(f => f.Name).ToArray();
            }
        }
        foreach (var (liveModDir, verifiedShards) in installedModShardsToKeepWritable)
            EnsureWritableInstalledShards(liveModDir, verifiedShards);

        if (Directory.Exists(fullCache) && !hashCache.IsEmpty)
            PackArtifactEngine.SaveHashCache(hashCachePath, hashCache);

        static void TryQuarantineIncompleteBackup(string bakPath)
        {
            try
            {
                var markerPath = Path.Combine(bakPath, PackArtifactEngine.QuarantinedBackupMarker);
                FileSafety.RejectLink(markerPath);
                if (!File.Exists(markerPath))
                {
                    using var marker = new FileStream(markerPath, FileMode.CreateNew, FileAccess.Write, FileShare.None);
                }
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
            }
        }
    }

    internal string VerifyCachePath(HellForgePack.Selection selection) =>
        Path.Combine(CacheRoot, $"verify-cache-{HellForgePack.PackId(selection.Mode)}.json");

    public async Task PrepareRegularAsync(CancellationToken ct = default) =>
        await ConfigureInstalledAsync(null, ct, null);

    public Task<bool> ActivateInstalledPackAsync(HellForgePack.Selection selection, CancellationToken ct = default,
        IProgress<(long Done, long Total)>? bytes = null) => ConfigureInstalledAsync(selection, ct, bytes);

    async Task<bool> ConfigureInstalledAsync(HellForgePack.Selection? selection, CancellationToken ct,
        IProgress<(long Done, long Total)>? bytes)
    {
        await RequireIdleAsync(ct);
        using var operation = LockPackChange();
        RequireNoInterruptedPack();
        RequireCliQuiescent();
        using var batch = BeginCliBatch();
        var before = await ModsAsync(ct).ConfigureAwait(false);
        if (before.Problems.Length > 0) throw new InvalidDataException("Resolve HellForge's mod notices before changing modes: " + string.Join("; ", before.Problems));
        HellForgeMod? installed = null;
        if (selection != null)
        {
            installed = before.Mods.SingleOrDefault(m => m.Id == HellForgePack.PackId(selection.Mode));
            if (installed == null) return false;
            ValidateModFolder(installed.Folder);
            try
            {
                await HellForgePack.VerifyForLaunchAsync(installed.Folder, selection, VerifyCachePath(selection), bytes, ct);
            }
            catch (Exception e) when (e is InvalidDataException or FileNotFoundException or DirectoryNotFoundException or JsonException or KeyNotFoundException)
            {
                return false; // Different options or damaged files need the normal verified import.
            }
        }
        var beforeStatus = await RequireIdleAsync(ct);
        var verified = await ModsAsync(ct);
        if (PackState(before) != PackState(verified))
            throw new InvalidOperationException("The mod selection changed during verification. Try again.");
        if (verified.Problems.Length > 0)
            throw new InvalidDataException("Resolve HellForge's mod notices before changing modes: " + string.Join("; ", verified.Problems));
        before = verified;
        if (!before.Mods.Any(m => m.Id == DifficultyId)) throw new InvalidDataException("Finish official HellForge setup to install its bundled difficulty mod.");
        // The regular journal represents a settings-only transaction. It never owns load order.
        var backup = Path.Combine(CacheRoot, "backups", DateTimeOffset.UtcNow.ToString("yyyyMMdd-HHmmss") + "-regular-" + Guid.NewGuid().ToString("N"));
        RejectAncestors(Path.Combine(backup, "before.json"));
        var settingsPath = Path.Combine(Root, "mods", "hellforge-mods.json");
        FileSafety.RejectLink(settingsPath);
        Directory.CreateDirectory(backup);
        if (File.Exists(settingsPath)) File.Copy(settingsPath, Path.Combine(backup, "hellforge-mods.json"));
        File.WriteAllText(Path.Combine(backup, "mods.json"), JsonSerializer.Serialize(before, HellForgePack.Json));
        await File.WriteAllTextAsync(Path.Combine(backup, "before.json"), JsonSerializer.Serialize(new { mods = before, status = beforeStatus, files = Array.Empty<PackBackupFile>() }, HellForgePack.Json), ct);
        var intent = await BeginPackIntentAsync(backup, "regular", ct);
        try
        {
            await ConfigureAsync(selection, ct, ids => intent = RecordPackSwitches(intent, ids), before);
            var after = await ModsAsync(ct);
            if (!after.Mods.Any(m => m.Id == DifficultyId && m.Enabled))
                throw new InvalidDataException("Enable HellForge's bundled difficulty mod on its Mods page.");
            if (selection == null) RequireRegular(after);
            else
            {
                var active = RequireSelected(after, selection);
                await RequirePinnedCompanionsAsync(after, selection.Mode, ct);
                ValidateModFolder(active.Folder);
                if (!string.Equals(active.Folder, installed!.Folder, RecoveryPathComparison))
                    throw new InvalidDataException("The installed pack moved during activation.");
                after = await ModsAsync(ct);
            }
            var expected = before with { Mods = before.Mods.Select(m => intent.SwitchedByTx!.Contains(m.Id)
                ? m with { Enabled = !m.Enabled } : m).ToList() };
            if (after.Problems.Length != 0 || PackState(after) != PackState(expected))
                throw new InvalidDataException("The mod selection or load order changed during activation. Try again.");
            SavePackOutcome(backup, "applied");
            WritePackIntent(intent with { State = "applied" });
            PrunePackStorage(backup, after);
            return true;
        }
        catch (HellForgeCommandOutcomeUnknownException) { SavePackOutcome(backup, "outcome-unknown"); throw; }
        catch (Exception error)
        {
            try
            {
                using var recovery = new CancellationTokenSource(TimeSpan.FromMinutes(10));
                await RestorePackChangeAsync(before, beforeStatus, "regular", null, backup, [], recovery.Token, intent.SwitchedByTx);
                SavePackOutcome(backup, "restored");
                WritePackIntent(intent with { State = "restored" });
                PrunePackStorage(backup, before);
            }
            catch (Exception recoveryError) { throw new IOException("Mode switch failed and recovery needs attention. Backup: " + backup, new AggregateException(error, recoveryError)); }
            if (error is OperationCanceledException) throw;
            throw new IOException("Mode switch did not finish. The previous appearance selection was restored through HellForge. Backup: " + backup, error);
        }
    }

    async Task RequirePinnedCompanionsAsync(HellForgeMods catalog, string mode, CancellationToken ct)
    {
        if (HellForgePreset.ModeCompanionProblem(catalog, mode) is { } issue)
            throw new InvalidDataException(issue);
        foreach (var id in HellForgePreset.RequiredCompanionsForMode(mode).Append(HellForgePreset.CleanExit))
        {
            var mod = catalog.Mods.SingleOrDefault(m => m.Id == id);
            // Clean Exit is offered once. Respect an explicit disable or removal after that offer.
            if (id == HellForgePreset.CleanExit && (mod is { Enabled: false } ||
                mod == null && AppliedOptionalDefaults(ReadGameplayIntent()).Contains(id))) continue;
            var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id);
            if (mod == null || mod.Version != artifact.Version || await InstalledGameplayHashAsync(mod, artifact, ct) != artifact.ContentHash)
                throw new InvalidDataException($"Repair {artifact.Name} before switching modes.");
        }
    }

    async Task SwitchModsBatchOrSequentialAsync(IReadOnlyList<(string Id, bool Enable)> switches, CancellationToken ct,
        Action<string[]> recordSwitches)
    {
        async Task Switch(string[] ids, bool enable)
        {
            if (ids.Length == 0) return;
            await RequireIdleAsync(ct);
            ct.ThrowIfCancellationRequested();
            recordSwitches(ids);
            await commands.RunAsync(["mod-switch", ids.Length == 1 ? "--id" : "--ids", string.Join(",", ids),
                "--on", enable ? "yes" : "no"], ct);
        }

        if (switches.Count == 0) return;
        if (commands is IBatchableHellForgeCommands { SupportsMultiIdSwitch: true } && switches.Count > 1 &&
            switches.All(s => s.Id.Length > 0 && !s.Id.StartsWith('-') && !s.Id.Contains(',') && !s.Id.Any(char.IsWhiteSpace)))
        {
            var offIds = switches.Where(s => !s.Enable).Select(s => s.Id).Distinct(StringComparer.Ordinal).ToArray();
            var onIds = switches.Where(s => s.Enable).Select(s => s.Id).Distinct(StringComparer.Ordinal).ToArray();
            await Switch(offIds, false);
            await Switch(onIds, true);
            return;
        }
        foreach (var (id, enable) in switches)
            await Switch([id], enable);
    }

    async Task ConfigureAsync(HellForgePack.Selection? selection, CancellationToken ct, Action<string[]> recordSwitches,
        HellForgeMods? preloadedCatalog = null)
    {
        var catalog = preloadedCatalog ?? await ModsAsync(ct);
        var selectedId = selection == null ? null : HellForgePack.PackId(selection.Mode);
        var mode = selection?.Mode ?? "regular";
        var neededCompanions = HellForgePreset.RequiredCompanionsForMode(mode).ToHashSet(StringComparer.Ordinal);
        bool warmOnly = preloadedCatalog != null;
        var plannedSwitches = new List<(string Id, bool Enable)>();

        foreach (var mod in catalog.Mods.Where(HellForgePack.IsStarWarsOverhaulMod))
        {
            var wantOn = mod.Id == selectedId;
            if (warmOnly && mod.Enabled == wantOn) continue;
            plannedSwitches.Add((mod.Id, wantOn));
        }
        foreach (var mod in catalog.Mods.Where(m => HellForgePreset.IsModeCompanion(m.Id)))
        {
            var wantOn = neededCompanions.Contains(mod.Id);
            if (mod.Enabled == wantOn) continue;
            plannedSwitches.Add((mod.Id, wantOn));
        }
        foreach (var mod in catalog.Mods)
        {
            if (HellForgePreset.OptionalOverlayTargetMode(mod) is not { } overlayTarget) continue;
            var wantOn = HellForgePreset.OverlayMatchesMode(overlayTarget, mode);
            if (mod.Enabled == wantOn) continue;
            plannedSwitches.Add((mod.Id, wantOn));
        }
        // The built-in difficulty adds 11 without removing 1–10. Let official setup supply it.
        if (catalog.Mods.FirstOrDefault(m => m.Id == DifficultyId) is { } diffMod && (!warmOnly || !diffMod.Enabled))
            plannedSwitches.Add((DifficultyId, true));

        await SwitchModsBatchOrSequentialAsync(plannedSwitches, ct, recordSwitches);
        if (warmOnly)
        {
            if (commands is IBatchableHellForgeCommands batchable) batchable.InvalidateStatusLease();
            var liveStatus = await RequireIdleAsync(ct);
            if (liveStatus is not { Multiplayer: true, LocalBackend: true, SteamUdp: true })
                await commands.RunAsync(["settings", "--multiplayer", "yes", "--local-playfab", "yes", "--steam-udp", "yes"], ct);
        }
        else
        {
            await RequireIdleAsync(ct);
            await commands.RunAsync(["settings", "--multiplayer", "yes", "--local-playfab", "yes", "--steam-udp", "yes"], ct);
        }
    }

    // Chaos is optional, but enabled managed releases participate in co-op.
    // Do not turn a missing default, an opt-out or a custom version into a launch requirement.
    static void RequireHealthyEnabledDefaults(HellForgeMods catalog, List<GameplayArtifact> missing)
    {
        foreach (var artifact in HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional))
        {
            var active = catalog.Mods.SingleOrDefault(m => m.Id == artifact.Id && m.Enabled);
            if (active == null) continue;
            if (IsRetiredOptionalDefault(active.Id, active.Version) ||
                (active.Version == artifact.Version && missing.Any(a => a.Id == active.Id)))
                throw new InvalidDataException($"{artifact.Name} is outdated or damaged. Use Prepare to repair it before launching.");
        }
    }

    public Task<JsonElement> PlayAsync(HellForgePack.Selection selection, CancellationToken ct = default, string? profile = null) =>
        PlayAsync(selection, ct, profile, progress: null, bytes: null, useVerifyCache: true);

    internal async Task<JsonElement> PlayAsync(HellForgePack.Selection selection, CancellationToken ct, string? profile,
        IProgress<string>? progress, IProgress<(long Done, long Total)>? bytes, bool useVerifyCache = true, bool starter = false)
    {
        using var operation = LockPackChange();
        RequireCliQuiescent();
        var status = await StatusAsync(ct);
        RequireReady(status);
        if (!status.Multiplayer || !status.LocalBackend) throw new InvalidDataException("Enable Steam co-op and the local backend in HellForge settings.");
        var catalog = await ModsAsync(ct);
        var selected = RequireSelected(catalog, selection);
        if (HellForgePreset.Problem(catalog, checkOrder: true) is { } preset) throw new InvalidDataException(preset);
        if (HellForgePreset.ModeCompanionProblem(catalog, selection.Mode) is { } companionIssue) throw new InvalidDataException(companionIssue);
        var missing = await MissingGameplayAsync(catalog, selection.Mode, ct);
        RequireHealthyEnabledDefaults(catalog, missing);
        if (missing.Any(a => !a.Optional || HellForgePreset.RequiredCompanionsForMode(selection.Mode).Contains(a.Id, StringComparer.Ordinal))) throw new InvalidDataException("Required gameplay or mode companion content changed. Use Prepare Star Wars pack to verify and repair the preset before launching.");
        if (!catalog.Mods.Any(m => m.Id == DifficultyId && m.Enabled)) throw new InvalidDataException("Open HellForge setup to install its built-in difficulty 11, then enable it on the Mods page.");
        ValidateModFolder(selected.Folder);
        progress?.Report($"Verifying {Pack.FormatBytes(selection.Files.Sum(f => f.Size))} of Star Wars files…");
        var cachePath = useVerifyCache ? VerifyCachePath(selection) : null;
        await HellForgePack.VerifyForLaunchAsync(selected.Folder, selection, cachePath, bytes, ct);
        EnsureWritableInstalledShards(selected.Folder, selection.Files.Select(f => f.Name), requireAllPresent: true);
        progress?.Report("Starting HellForge session…");
        return await StartAsync(ct, profile, starter);
    }

    public async Task<JsonElement> PlayRegularAsync(CancellationToken ct = default, string? profile = null, bool starter = false)
    {
        using var operation = LockPackChange();
        RequireCliQuiescent();
        var status = await StatusAsync(ct);
        RequireReady(status);
        if (!status.Multiplayer || !status.LocalBackend) throw new InvalidDataException("Enable Steam co-op and the local backend in HellForge settings.");
        var catalog = await ModsAsync(ct);
        RequireRegular(catalog);
        if (HellForgePreset.Problem(catalog, checkOrder: true) is { } preset) throw new InvalidDataException(preset);
        var missing = await MissingGameplayAsync(catalog, null, ct);
        RequireHealthyEnabledDefaults(catalog, missing);
        if (missing.Any(a => !a.Optional)) throw new InvalidDataException("Required gameplay content changed. Use Prepare to verify and repair the preset before launching.");
        if (!catalog.Mods.Any(m => m.Id == DifficultyId && m.Enabled)) throw new InvalidDataException("Enable HellForge's bundled difficulty mod on its Mods page.");
        return await StartAsync(ct, profile, starter);
    }

    async Task<JsonElement> StartAsync(CancellationToken ct, string? profile, bool starter)
    {
        ct.ThrowIfCancellationRequested();
        var account = CreateAccount(Root);
        using var lease = account.Lease();
        RequireNoInterruptedPack();
        if (profile != null)
        {
            FileSafety.ValidateLeaf(profile);
            if (profile.Length > 64 || profile.StartsWith('-')) throw new InvalidDataException("Invalid local profile name.");
        }
        RequireReady(await StatusAsync(ct));
        if (!starter && string.Equals(profile, HellForgeAccount.Profile, PlatformPaths.Comparison))
            await account.RequireImportedForLaunchAsync(ct);
        if (HellForgeAccount.CaptureBlock() is { } block) throw new InvalidOperationException(block);
        if (starter && !HellForgeAccount.CanPlayWithoutSync(Root))
            throw new InvalidOperationException("Account data changed while preparing to launch. Review your HD2 account before playing.");
        var started = await commands.RunAsync(profile == null ? ["play"] : ["play", "--profile", profile], ct);
        if (OptionalText(started, "event") != "started") throw new InvalidDataException("HellForge did not acknowledge starting a session. Check its logs before retrying.");
        return started;
    }

    public static void RequireRegular(HellForgeMods catalog)
    {
        if (catalog.Problems.Length > 0) throw new InvalidDataException("HellForge mod notices: " + string.Join("; ", catalog.Problems));
        if (ModConflict(catalog) is { } conflict) throw new InvalidDataException(conflict);
        if (catalog.Mods.Any(m => m.Enabled && HellForgePack.IsStarWarsOverhaulMod(m)))
            throw new InvalidDataException("Apply Regular mode to disable the Star Wars packs before playing.");
        if (HellForgePreset.ModeCompanionProblem(catalog, "regular") is { } companionIssue) throw new InvalidDataException(companionIssue);
    }

    public static HellForgeMod RequireSelected(HellForgeMods catalog, HellForgePack.Selection selection)
    {
        if (catalog.Problems.Length > 0) throw new InvalidDataException("HellForge mod notices: " + string.Join("; ", catalog.Problems));
        if (ModConflict(catalog) is { } conflict) throw new InvalidDataException(conflict);
        var active = catalog.Mods.Where(m => m.Enabled && HellForgePack.IsStarWarsOverhaulMod(m)).ToList();
        if (active.Count != 1 || active[0].Id != HellForgePack.PackId(selection.Mode)) throw new InvalidDataException("Prepare the selected Star Wars mode before playing. Enable only one Star Wars pack.");
        return active[0];
    }
    public static string? ModConflict(HellForgeMods catalog)
    {
        bool Enabled(string id) => catalog.Mods.Any(m => m.Enabled && m.Id == id);
        if (Enabled("skyeshade.vanilla-plus") && Enabled("pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91"))
            return "Vanilla Plus and Reinforcement Beacons Fixed both change beacon landing. Disable one in HellForge's Mods page before launching.";
        return null;
    }
    void ValidateModFolder(string folder)
    {
        var mods = Path.Combine(Root, "mods") + Path.DirectorySeparatorChar;
        if (!Path.GetFullPath(folder).StartsWith(mods, RecoveryPathComparison)) throw new InvalidDataException("HellForge pack folder is outside this installation.");
        for (var path = new DirectoryInfo(folder); path != null && path.FullName.Length >= Root.Length; path = path.Parent) FileSafety.RejectLink(path.FullName);
    }
    public string CacheRoot
    {
        get
        {
            return HellForgeCacheLocation.Resolve(Root);
        }
    }
    public static string? Detect() => HellForgePreferences.CustomPreferencesPath() != null ? null : Detect(null);

    internal static string? Detect(IEnumerable<string>? candidates)
    {
        var roots = candidates ?? [
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "HellForge"),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "HellForge"),
            @"D:\HellForge"
        ];
        foreach (var root in roots)
            try
            {
                var validated = HellForgeCommands.ValidateRoot(root);
                if (IsSupportedInstallMetadata(validated)) return validated;
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or KeyNotFoundException) { }
        return null;
    }

    static bool IsSupportedInstallMetadata(string root)
    {
        var marker = Path.Combine(root, "hellforge-install.json");
        FileSafety.RejectLink(marker);
        using (var doc = JsonDocument.Parse(File.ReadAllText(marker)))
        {
            if (OptionalText(doc.RootElement, "buildId") is { Length: > 0 } build && build != HellForgePack.SupportedBuild)
                return false;
        }
        var appBuild = Path.Combine(root, "app", "app-build.json");
        if (File.Exists(appBuild))
        {
            FileSafety.RejectLink(appBuild);
            if (new FileInfo(appBuild).Length > 64 * 1024) return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(appBuild));
            var version = OptionalText(doc.RootElement, "version");
            var engine = OptionalText(doc.RootElement, "engine");
            return HellForgeRelease.Supports(version) && engine == HellForgeRelease.Engine ||
                version != null && System.Text.RegularExpressions.Regex.IsMatch(version, @"^0\.4\.0-beta(?: \([0-9a-f]{7,40}\))?$") && engine == "0.1.47" ||
                version != null && (version == "0.3.0-beta" || System.Text.RegularExpressions.Regex.IsMatch(version, @"^0\.3\.0-beta \([0-9a-f]{7,40}\)$")) && engine == "0.1.41";
        }
        var engineJson = Path.Combine(root, "app", "engine.json");
        if (File.Exists(engineJson))
        {
            FileSafety.RejectLink(engineJson);
            if (new FileInfo(engineJson).Length > 1024 * 1024) return false;
            using var doc = JsonDocument.Parse(File.ReadAllText(engineJson));
            var version = OptionalText(doc.RootElement, "version");
            var build = OptionalText(doc.RootElement, "build");
            return version is HellForgeRelease.Engine or "0.1.47" or "0.1.41" && (build == null || build == HellForgePack.SupportedBuild);
        }
        return false;
    }
    static string Text(JsonElement json, string key) => OptionalText(json, key) is { Length: > 0 } value ? value : throw new InvalidDataException($"HellForge response lacks {key}.");
    static string? OptionalText(JsonElement json, string key) => json.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;
    static bool Bool(JsonElement json, string key) => json.TryGetProperty(key, out var value) && value.ValueKind is JsonValueKind.True or JsonValueKind.False
        ? value.GetBoolean() : throw new InvalidDataException($"HellForge response lacks {key}.");
}

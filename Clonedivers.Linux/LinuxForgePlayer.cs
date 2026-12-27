using System.Text.Json;

namespace Clonedivers;

internal interface IForgeConnection : IAsyncDisposable
{
    bool NativePaths => false;
    string? InstanceId => null;
    bool Faulted => false; // an unknown outcome closed the stream for good; only a fresh connection can continue
    Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default);
}
internal sealed class LinuxForgePreferences
{
    string enemySkin = "mixed-droids";
    string squidSkin = "mixed-covenant";
    bool squidSkinExplicit;
    public int Format { get; set; } = 1;
    public string? InstallRoot { get; set; }
    public string Mode { get; set; } = "clonedivers";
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

    internal string EnsurePresenceId()
    {
        if (SquadReportClient.IsValidPresenceId(PresenceId))
        {
            PresenceId = PresenceId!.Trim().ToLowerInvariant();
            return PresenceId;
        }
        PresenceId = SquadReportClient.GeneratePresenceId();
        return PresenceId;
    }
    internal static string PathName => Path.Combine(PlatformPaths.ConfigDirectory, "forge.json");

    internal void ApplyPerformanceTier(string tierId, HardwarePerformanceRecommendation? hardware = null)
    {
        if (!PerformanceTierAdvisor.IsValidPreferenceTier(tierId))
            throw new ArgumentException($"Unsupported performance tier: {tierId}", nameof(tierId));
        PerformanceTier = tierId;
        AutoPerformanceTier = tierId == PerformanceTierAdvisor.Auto;
        Texture = PerformanceTierAdvisor.ResolvePackTexture(tierId, hardware);
    }

    internal HostMutatorOptions ToHostMutatorOptions(DateTimeOffset? updatedUtc = null) =>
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

    internal void Validate()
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
            (GalacticWar != null && GalacticWar is not ("hellforge" or "open" or "live" or "custom" or "frozen")) ||
            (PlayerLabel != null && PlayerLabel.Length > 40) ||
            (PresenceId != null && !SquadReportClient.IsValidPresenceId(PresenceId)))
            throw new InvalidDataException("Unsupported Forge preferences; restore forge.json from backup.");
    }
    internal static LinuxForgePreferences Load(string? file = null)
    {
        file ??= PathName; FileSafety.RejectLink(file);
        if (!File.Exists(file))
        {
            if (!LegacyAppearance.HasSavedConfigFor(file))
                return new();
            var legacy = LegacyAppearance.ReadFor(file);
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
        if (new FileInfo(file).Length > 65536) throw new InvalidDataException("Forge preferences are oversized.");
        var raw = File.ReadAllText(file);
        using var doc = JsonDocument.Parse(raw);
        var value = JsonSerializer.Deserialize<LinuxForgePreferences>(raw, HellForgePack.Json) ?? throw new InvalidDataException("Empty Forge preferences.");
        if (doc.RootElement.ValueKind == JsonValueKind.Object)
        {
            if (!TryGetJsonProperty(doc.RootElement, "VramTierAdvisoryVersion", out var vramVerProp) ||
                vramVerProp.ValueKind != JsonValueKind.Number ||
                !vramVerProp.TryGetInt32(out var vramVer))
            {
                value.VramTierAdvisoryVersion = 0;
            }
            else
            {
                value.VramTierAdvisoryVersion = vramVer;
            }
            // Both legacy flags and explicit skin names can be present in any order.
            // Reapply the specific choice after deserialization, as for SquidSkin.
            if (TryGetJsonProperty(doc.RootElement, "EnemySkin", out var enemyProp) && enemyProp.ValueKind == JsonValueKind.String)
            {
                value.EnemySkin = enemyProp.GetString()!;
            }
            else
            {
                value.EnemySkin = TryGetJsonProperty(doc.RootElement, "Droids", out var droidsProp) && droidsProp.ValueKind is JsonValueKind.True or JsonValueKind.False
                    ? (droidsProp.GetBoolean() ? "all-droids" : "native-automatons")
                    : "mixed-droids";
            }
            if (TryGetJsonProperty(doc.RootElement, "SquidSkin", out var squidProp) && squidProp.ValueKind == JsonValueKind.String)
            {
                value.SquidSkin = squidProp.GetString()!;
            }
            else
            {
                value.SquidSkin = TryGetJsonProperty(doc.RootElement, "Covenant", out var covProp) && covProp.ValueKind is JsonValueKind.True or JsonValueKind.False
                    ? (covProp.GetBoolean() ? "all-covenant" : "native-squids")
                    : "mixed-covenant";
            }
            if (!TryGetJsonProperty(doc.RootElement, "AutoPerformanceTier", out _))
            {
                value.AutoPerformanceTier = false;
                if (!TryGetJsonProperty(doc.RootElement, "PerformanceTier", out _))
                    value.PerformanceTier = PerformanceTierAdvisor.TierFromPackTexture(value.Texture);
            }
            if (!value.AutoPerformanceTier)
                value.PerformanceTier = PerformanceTierAdvisor.ReconcileManualTier(value.PerformanceTier, value.Texture);
            int thVer = 0;
            if (TryGetJsonProperty(doc.RootElement, "HostTheaterDefaultVersion", out var thVerProp) &&
                thVerProp.ValueKind == JsonValueKind.Number)
            {
                thVerProp.TryGetInt32(out thVer);
            }
            if (thVer < 2)
            {
                if (string.IsNullOrWhiteSpace(value.HostTheaterPreset) ||
                    string.Equals(value.HostTheaterPreset, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    value.HostTheaterPreset = "clone-wars";
                }
            }
            if (thVer < 3)
            {
                if (string.IsNullOrWhiteSpace(value.HostChaosIntensity) ||
                    string.Equals(value.HostChaosIntensity, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    value.HostChaosIntensity = "total-war";
                }
                if (string.IsNullOrWhiteSpace(value.HostHeavySeaf) ||
                    string.Equals(value.HostHeavySeaf, "standard", StringComparison.OrdinalIgnoreCase))
                {
                    value.HostHeavySeaf = "constant";
                }
                value.HostTheaterDefaultVersion = 3;
            }
            if (thVer < 4)
            {
                if (string.IsNullOrWhiteSpace(value.EnemySkin) ||
                    string.Equals(value.EnemySkin, "all-droids", StringComparison.OrdinalIgnoreCase))
                {
                    value.EnemySkin = "mixed-droids";
                }
                if (string.IsNullOrWhiteSpace(value.SquidSkin) ||
                    string.Equals(value.SquidSkin, "native-squids", StringComparison.OrdinalIgnoreCase))
                {
                    value.SquidSkin = "mixed-covenant";
                }
                value.HostTheaterDefaultVersion = 4;
            }
        }
        value.Validate(); return value;
    }
    internal void Save(string? file = null)
    {
        Validate(); file ??= PathName;
        var folder = Path.GetDirectoryName(Path.GetFullPath(file))!;
        FileSafety.RejectLink(folder); FileSafety.RejectLink(file); FileSafety.RejectLink(file + ".tmp");
        Directory.CreateDirectory(folder);
        File.WriteAllText(file + ".tmp", JsonSerializer.Serialize(this, HellForgePack.Json));
        File.Move(file + ".tmp", file, true);
    }
    internal string[] SelectionCommand() =>
        ["select-mode", "--mode", Mode, "--delta", DeltaSquad ? "yes" : "no", "--texture", Texture,
            "--droids", Droids ? "yes" : "no", "--covenant", Covenant ? "yes" : "no", "--enemy-skin", EnemySkin,
            "--squid-skin", SquidSkin,
            "--theater", HostTheaterPreset == "level12-ultrakill" ? "level12-ultrakill" :
                HostMutatorConfig.IsUltrakillTheater(HostTheaterPreset, HostChaosIntensity) ? "clone-wars" : "standard",
            "--play-without-sync", PlayWithoutAccountSync ? "yes" : "no"];
    internal HellForgePack.Selection PackSelection()
    {
        var options = new Dictionary<string, bool>
        {
            ["droids"] = Droids,
            ["covenant"] = Covenant,
            ["mixed-droids"] = EnemySkin == "mixed-droids",
            ["mixed-covenant"] = SquidSkin == "mixed-covenant"
        };
        return HellForgePack.PinnedSelection(Mode == "empire" ? "empire" : DeltaSquad ? "commandos" : "clonedivers", Texture, options);
    }
}
internal sealed record ForgeAccountView(bool Captured, bool Imported, string Message)
{
    internal bool NeedsFreshCapture => !Captured && !Imported && Message.Contains("fresh HD2 capture", StringComparison.OrdinalIgnoreCase);
}
internal sealed record ForgePlayerState(HellForgeStatus Status, bool Ready, string Detail, ForgeAccountView? Account, HellForgeMods? Mods)
{
    public Guid? ActiveRunId { get; init; }
}

internal sealed class LinuxForgePlayer(IForgeConnection connection, LinuxForgePreferences preferences, string? resolvedInstallRoot = null) : IAsyncDisposable
{
    internal const string PastaGuidance = "pasta (the passt package) requires Ubuntu 24.04 or newer, Debian 13 or newer, or a distribution providing passt. This launcher requires it for both solo and co-op.";
    internal LinuxForgePreferences Preferences { get; } = preferences;
    internal string? ResolvedInstallRoot { get; } = resolvedInstallRoot ?? preferences.InstallRoot;
    internal Action<string, string>? StaleCleanupLogger { get; init; }
    internal ForgePlayerState? State { get; private set; }
    internal bool OwnsSession { get; private set; }
    Guid? ownedRunId;
    internal bool RequestedAccountSync => syncRequest != null;
    internal long CompletedImports { get; private set; }
    internal sealed record SyncRequest(bool SawAttempt, bool RefreshImported, string? Root);
    SyncRequest? syncRequest;
    internal SyncRequest? PendingAccountSync => syncRequest;
    internal void ResumeAccountSync(SyncRequest? request) =>
        syncRequest = request?.Root == ResolvedInstallRoot ? request : null;
    internal bool NeedsAccountImport => RequestedAccountSync && !Disconnected && !SessionActive && !Game.IsRunning() && State?.Account is { Captured: true, Imported: false };
    // A faulted bridge can neither confirm nor end a session; closing stdin hands cleanup to the bridge's EOF path, so it must not pin the window.
    internal bool Disconnected => connection.Faulted;
    internal bool SessionActive => !Disconnected && (OwnsSession || State?.Status.Running == true);
    internal string? Error { get; private set; }
    bool errorFromPoll;
    internal bool CanLaunch => !RequestedAccountSync && !SessionActive && !Disconnected && Error == null && State?.Ready == true;

    internal static async Task<LinuxForgePlayer> ConnectAsync(LinuxForgePreferences preferences, string resourceDirectory, CancellationToken ct = default)
    {
        if (!OperatingSystem.IsLinux()) throw new PlatformNotSupportedException("Forge sessions require Linux or the Windows launcher; previews never connect.");
        if (Game.IsRunning()) throw new InvalidOperationException("Close the running HD2 session before starting Forge's dedicated namespace.");
        var missing = LinuxForgeBootstrap.MissingTools();
        if (missing.Length != 0)
        {
            // An in-place upgrade also installs prerequisites. Don't hide it behind a Connect loop.
            if (preferences.InstallRoot is { Length: > 0 } saved) LinuxForgePlan.ValidateNativeInstall(saved);
            throw new InvalidOperationException(MissingToolsMessage(missing));
        }
        preferences.Validate();
        var root = preferences.InstallRoot ?? throw new InvalidOperationException(
            "No Forge installation selected. Read https://github.com/owendavidgoode/clonedivers/blob/main/docs/FORGE-MIGRATION.md#first-forge-setup\n" +
            "Use Set up / update Forge to obtain the verified native Linux installer.\n" +
            "For a custom existing prefix, use Locate to select the folder containing hellforge-install.json.\n" +
            "Saved selection: " + LinuxForgePreferences.PathName);
        var metadata = Path.Combine(resourceDirectory, "companion.json"); FileSafety.RejectLink(resourceDirectory); FileSafety.RejectLink(metadata);
        if (!File.Exists(metadata) || new FileInfo(metadata).Length > 65536) throw new FileNotFoundException("Forge companion resources are missing. Install the complete Clonedivers package, including its forge folder.");
        using var doc = JsonDocument.Parse(File.ReadAllText(metadata));
        if (doc.RootElement.GetProperty("format").GetInt32() != 1 || doc.RootElement.GetProperty("gameBuild").GetString() != LinuxForgePlan.GameBuild ||
            doc.RootElement.GetProperty("bridgeVersion").GetString() != LinuxForgePlan.BridgeVersion)
            throw new InvalidDataException("Forge companion targets a different client or game build. Install the complete matching Clonedivers package.");
        if (doc.RootElement.GetProperty("control").GetString() != "native-linux") throw new InvalidDataException("Install the complete native Forge companion package.");
        var plan = LinuxForgePlan.StageNative(root, Path.Combine(resourceDirectory, LinuxForgePlan.NativeBridgeName), doc.RootElement.GetProperty("bridgeSha256").GetString()!);
        return await ConnectWithPlanAsync(preferences, plan, async (p, token) => await LinuxForgeTransport.StartAsync(p, token), ct);
    }
    internal static async Task<LinuxForgePlayer> ConnectWithPlanAsync(LinuxForgePreferences preferences, LinuxForgePlan plan,
        Func<LinuxForgePlan, CancellationToken, Task<IForgeConnection>> startConnection, CancellationToken ct = default)
    {
        var transport = await startConnection(plan, ct);
        var player = new LinuxForgePlayer(transport, preferences, plan.Install);
        try { await player.ApplySelectionAsync(ct); return player; }
        catch { await player.DisposeAsync(); throw; }
    }
    internal static string MissingToolsMessage(IReadOnlyList<string> missing) => "Linux components needed: " + string.Join(", ", missing) +
        ". Use Set up / update Forge to install them with desktop approval." + (missing.Contains("pasta") ? " " + PastaGuidance : "");
    internal async Task RefreshAsync(CancellationToken ct = default, bool preserveError = false, bool allowImport = true,
        Action<OperationProgress>? progress = null)
    {
        var previousError = Error;
        var keepForegroundError = preserveError && previousError != null && !errorFromPoll;
        try
        {
            var json = await connection.RunAsync(["player-status"], ct);
            State = json.Deserialize<ForgePlayerState>(HellForgePack.Json) ?? throw new InvalidDataException("Missing player status.");
            if (State is { Ready: true, Mods: { } catalog } && HellForgePreset.Problem(catalog, checkOrder: true) is { } problem)
                State = State with { Ready = false, Detail = problem };
            // A replacement can start before we ever see an idle status.
            // Older bridges may omit the ID. The bridge still checks each stop.
            if (!State.Status.Running || (ownedRunId is { } ours && State.ActiveRunId is { } active && active != ours))
            {
                OwnsSession = false;
                ownedRunId = null;
            }
            if (!keepForegroundError) { Error = null; errorFromPoll = false; }
            var gameRunning = RequestedAccountSync && Game.IsRunning();
            if (RequestedAccountSync && syncRequest is { } request &&
                (SessionActive || gameRunning)) syncRequest = request with { SawAttempt = true };
            if (RequestedAccountSync && !SessionActive && !gameRunning)
            {
                // A resync starts with an imported receipt. Only a verified capture that
                // differs from that receipt can advance it to the import step.
                if (State.Account is { Imported: true } && syncRequest?.RefreshImported != true ||
                    State.Account is { NeedsFreshCapture: true } && syncRequest?.SawAttempt == true) ResumeAccountSync(null);
                else if (allowImport && State.Account is { Captured: true, Imported: false })
                    await ImportAsync(ct, progress);
            }
            if (keepForegroundError && Error == null) { Error = previousError; errorFromPoll = false; }
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (Exception error)
        {
            if (!preserveError || Error == null || errorFromPoll) { Error = error.Message; errorFromPoll = preserveError; }
            throw;
        }
    }
    internal async Task ApplySelectionAsync(CancellationToken ct = default)
    {
        Preferences.Validate();
        if (SessionActive) throw new InvalidOperationException("End the current Forge session before changing its selection.");
        State = null;
        // Selecting a card must not consume a capture behind the loadout progress UI.
        try { await SelectAsync(ct); await RefreshAsync(ct, allowImport: false); }
        catch (Exception error) { Error = error.Message; errorFromPoll = false; throw; }
    }
    // The bridge keeps its own selection; re-send ours so an earlier refused select-mode can never play or apply a stale mode.
    Task SelectAsync(CancellationToken ct) { Preferences.Validate(); return connection.RunAsync(Preferences.SelectionCommand(), ct); }
    internal async Task SetGalacticWarAsync(string warMode, CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before changing Galactic War mode.");
        await connection.RunAsync(["settings", "--war", warMode], ct);
        await RefreshAsync(ct);
    }

    internal async Task SyncLegoArcadeOverlaysAsync(bool enabled, CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the current Forge session before toggling LEGO Star Wars Arcade.");
        if (State?.Mods == null) await RefreshAsync(ct, allowImport: false);
        if (State?.Mods is not { Mods.Count: > 0 } mods) return;
        if (enabled && !mods.Mods.Any(HellForgePreset.IsOptionalLegoArcadeOverlay) &&
            ResolvedInstallRoot is { Length: > 0 } root && Directory.Exists(root) &&
            !SquadReportClient.SuppressDefaultUploadsForTests)
        {
            string? winZip = null;
            try
            {
                var stageDir = Path.Combine(root, "clonedivers-lego-arcade");
                winZip = WindowsPath(root, Path.Combine(stageDir, HellForgePreset.LegoArcadeArtifact.FileName));
                await HellForgeGameplayCatalog.StageAsync(stageDir, [HellForgePreset.LegoArcadeArtifact], null, ct);
            }
            catch (InvalidDataException) { winZip = null; }
            if (winZip != null)
            {
                var hashJson = await connection.RunAsync(["mod-hash", "--mod", winZip], ct);
                var contentHash = hashJson.TryGetProperty("hash", out var hEl) ? hEl.GetString() ?? "" : "";
                if (!string.Equals(contentHash, HellForgePreset.LegoArcadeArtifact.ContentHash, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("LEGO Star Wars Arcade archive failed official content-hash verification.");
                await connection.RunAsync(["mod-add", "--file", winZip], ct);
                await RefreshAsync(ct, allowImport: false);
                if (State?.Mods is not { Mods.Count: > 0 } refreshed) return;
                mods = refreshed;
            }
        }
        var overlays = mods.Mods.Where(m =>
            (HellForgePreset.IsOptionalLegoArcadeOverlay(m) && m.Enabled != enabled) ||
            (enabled && !m.Enabled && (m.Id == HellForgePreset.LegoCompactLeafWriter || m.Id == HellForgePreset.EmpireLegoYoda))).ToArray();
        if (overlays.Length == 0) return;
        foreach (var mod in overlays)
            await connection.RunAsync(["mod-switch", "--id", mod.Id, "--on", enabled ? "yes" : "no"], ct);
        await RefreshAsync(ct, allowImport: false);
    }

    internal async Task SyncOptionalMaskAsync(IReadOnlyDictionary<string, bool> desiredBits, string activePackMode, CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the current Forge session before matching host mods.");
        if (State?.Mods == null) await RefreshAsync(ct, allowImport: false);
        var mods = State?.Mods ?? throw new InvalidOperationException("Forge mod catalog is unavailable.");
        var requiredCompanions = HellForgePreset.RequiredCompanionsForMode(activePackMode);
        bool switchedAny = false;

        foreach (var (modId, hostOn) in desiredBits)
        {
            bool targetOn = HellForgePreset.AllModeCompanions.Contains(modId)
                ? requiredCompanions.Contains(modId)
                : hostOn;
            var installed = mods.Mods.FirstOrDefault(m => string.Equals(m.Id, modId, StringComparison.Ordinal));
            if (installed == null)
            {
                if (targetOn && SquadFingerprint.IsCatalogGameplayArtifact(modId))
                    throw new InvalidOperationException($"Required host gameplay mod '{modId}' is not installed. Run Verify & Repair first.");
                continue;
            }
            if (installed.Enabled != targetOn)
            {
                await connection.RunAsync(["mod-switch", "--id", modId, "--on", targetOn ? "yes" : "no"], ct);
                switchedAny = true;
            }
        }

        if (switchedAny)
            await RefreshAsync(ct, allowImport: false);

        var verifiedMods = State?.Mods ?? mods;
        foreach (var (modId, hostOn) in desiredBits)
        {
            if (HellForgePreset.AllModeCompanions.Contains(modId) || !SquadFingerprint.IsCatalogGameplayArtifact(modId))
                continue;
            var verified = verifiedMods.Mods.FirstOrDefault(m => string.Equals(m.Id, modId, StringComparison.Ordinal));
            if (verified == null || verified.Enabled != hostOn)
                throw new InvalidOperationException($"Forge did not confirm optional gameplay mod '{modId}' = {(hostOn ? "enabled" : "disabled")}.");
        }
    }
    internal async Task LaunchAsync(CancellationToken ct = default)
    {
        try
        {
        await SelectAsync(ct);
        await RefreshAsync(ct);
        if (OperatingSystem.IsLinux() && State?.Status.Running == false && !Game.IsRunning() && !string.IsNullOrWhiteSpace(ResolvedInstallRoot))
        {
            var cleaned = LinuxStaleSessionGuard.CleanupStaleOrphans(ResolvedInstallRoot);
            if (cleaned.Count > 0)
            {
                StaleCleanupLogger?.Invoke("stale-session-cleanup", $"Cleaned {cleaned.Count} post-crash orphaned session wrapper(s) before launch: {string.Join(", ", cleaned)}");
                await RefreshAsync(ct);
            }
        }
        if (CanLaunch && Preferences.GalacticWar is { } war && State?.Status.GalacticWar != war)
        {
            await SetGalacticWarAsync(war, ct);
            if (State?.Status.GalacticWar != war)
                throw new InvalidOperationException("HellForge did not confirm the selected Galactic War mode.");
        }
        if (!CanLaunch) throw new InvalidOperationException(State?.Detail ?? Error ?? "Finish Forge setup before launching.");
        var result = await connection.RunAsync(["play", "--profile", "default"], ct);
        if (result.GetProperty("event").GetString() != "started") throw new InvalidDataException("Forge did not acknowledge starting a session.");
        OwnsSession = true; // keep End session available if the following refresh fails
        ownedRunId = result.TryGetProperty("run", out var run) && run.ValueKind == JsonValueKind.String
            ? HellForgeStatus.RunId(run.GetString()) : null;
        if (OperatingSystem.IsLinux() && ResolvedInstallRoot is { Length: > 0 } install &&
            connection.InstanceId is { Length: > 0 } instance && result.TryGetProperty("run", out var launched) &&
            launched.ValueKind == JsonValueKind.String &&
            !LinuxStaleSessionGuard.RecordOwnership(install, launched.GetString()!, instance))
            StaleCleanupLogger?.Invoke("session-ownership", "Could not bind the session wrappers. Automatic orphan cleanup is unavailable for this run.");
        await RefreshAsync(ct);
        }
        catch (Exception error) { Error = error.Message; errorFromPoll = false; throw; }
    }
    internal async Task EndSessionAsync(CancellationToken ct = default)
    {
        try
        {
        if (!OwnsSession) throw new InvalidOperationException("End this session using the launcher that started it.");
        await connection.RunAsync(["stop"], ct);
        OwnsSession = false; ownedRunId = null; State = null;
        await RefreshAsync(ct);
        }
        catch (Exception error)
        {
            // A definitive cleanup failure can arrive after the game has stopped. Refresh ownership so closing stays available.
            if (!Disconnected)
                try { await RefreshAsync(ct); } catch { }
            Error = error.Message; errorFromPoll = false; throw;
        }
    }
    internal async Task ImportAsync(CancellationToken ct = default, Action<OperationProgress>? progress = null)
    {
        try
        {
            if (SessionActive) throw new InvalidOperationException("End the current session before importing your account.");
            ResumeAccountSync(null);
            progress?.Invoke(new("Importing HD2 account", "Verifying the capture and checking owned Warbonds…", 1, 2, IsIndeterminate: true));
            await connection.RunAsync(["account-import"], ct);
            progress?.Invoke(new("Checking saved progress", "Confirming the imported account…", 2, 2, IsIndeterminate: true));
            await RefreshAsync(ct);
            if (State?.Account?.Imported == true) CompletedImports++;
        }
        catch (Exception error) { Error = error.Message; errorFromPoll = false; throw; }
    }
    internal async Task RecoverAppearanceAsync(CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before recovering the appearance.");
        await connection.RunAsync(["recover-pack"], ct);
        await RefreshAsync(ct);
    }
    internal async Task InstallGameplayAsync(IProgress<string>? progress = null, CancellationToken ct = default, IProgress<OperationProgress>? richProgress = null)
    {
        if (SessionActive || Game.IsRunning()) throw new InvalidOperationException("End HD2 before installing the required gameplay preset.");
        await SelectAsync(ct);
        var presetTag = SquadFingerprint.ExtractCatalogPrefix();
        richProgress?.Report(new("Checking required gameplay mods", $"Verifying installed {HellForgeGameplayCatalog.Pinned.Artifacts.Count}-mod {presetTag} preset…", IsIndeterminate: true, CanCancel: true));
        var missing = (await connection.RunAsync(["gameplay-status"], ct)).Deserialize<List<GameplayArtifact>>(HellForgePack.Json)
            ?? throw new InvalidDataException("Forge returned no gameplay installation plan.");
        var pinned = HellForgeGameplayCatalog.Pinned;
        foreach (var requested in missing)
            if (!pinned.Artifacts.Contains(requested)) throw new InvalidDataException("Bridge requested an artifact outside the pinned preset.");
        var root = ResolvedInstallRoot ?? throw new InvalidOperationException("Choose the Forge installation first.");
        var cache = Path.Combine(Path.GetDirectoryName(root)!, "Clonedivers-HellForge-cache", "gameplay", pinned.Id);
        var windows = connection.NativePaths ? cache : WindowsPath(root, cache);
        // HTTPS runs here in the native frontend, never in the isolated Wine bridge.
        await HellForgeGameplayCatalog.StageAsync(cache, missing, progress, ct, richProgress: richProgress);
        if (SessionActive || Game.IsRunning()) throw new InvalidOperationException("HD2 started while downloading; keep the verified files and retry after closing it.");
        richProgress?.Report(new("Installing gameplay mods", $"Configuring pinned {presetTag} load order and sharing…", IsIndeterminate: true, CanCancel: false));
        await connection.RunAsync(["install-gameplay", "--file", windows], ct);
        await RefreshAsync(ct);
    }
    internal async Task RecoverGameplayAsync(CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the session before recovering gameplay mods.");
        await connection.RunAsync(["recover-gameplay"], ct); await RefreshAsync(ct);
    }
    internal async Task OpenManagerAsync(CancellationToken ct = default)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before changing setup or mods.");
        await connection.RunAsync(["open-manager"], ct);
        await RefreshAsync(ct);
    }
    readonly AccountSyncRequests syncRequests = new();

    // A player owns one bridge connection. Reconnecting creates a new player and request scope.
    internal Task BeginAccountSyncAsync(CancellationToken ct = default) =>
        syncRequests.RunAsync("select-account", BeginAccountSyncCoreAsync, ct);

    async Task BeginAccountSyncCoreAsync(CancellationToken ct)
    {
        if (SessionActive) throw new InvalidOperationException("End the session before syncing your account.");
        if (RequestedAccountSync) return;
        var request = new SyncRequest(false, State?.Account?.Imported == true, ResolvedInstallRoot);
        await connection.RunAsync(["select-account"], ct);
        ct.ThrowIfCancellationRequested();
        await connection.RunAsync(["open-manager"], ct);
        Error = null;
        errorFromPoll = false;
        ResumeAccountSync(request);
    }
    internal async Task<bool> ActivateInstalledAsync(CancellationToken ct, Action<OperationProgress>? progress = null)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before applying this mode.");
        var clock = System.Diagnostics.Stopwatch.StartNew();
        progress?.Invoke(new("Checking installed pack", "Verifying the selected loadout…", IsIndeterminate: true, CanCancel: false));
        await SelectAsync(ct);
        var activation = connection.RunAsync(["activate-pack"], ct);
        // The bridge returns a final verdict only. Keep awaiting it even during cancellation.
        while (progress != null && !activation.IsCompleted && !ct.IsCancellationRequested)
        {
            if (await Task.WhenAny(activation, Task.Delay(1000)) == activation) break;
            progress(new("Checking installed pack", $"Verifying files · {clock.Elapsed:m\\:ss} elapsed",
                IsIndeterminate: true, CanCancel: false));
        }
        var result = await activation;
        if (!result.GetProperty("activated").GetBoolean()) return false;
        // Confirm the commit within the transport timeout. Leave import to the cancellable account step.
        await RefreshAsync(CancellationToken.None, allowImport: false);
        return true;
    }

    internal async Task<HellForgePack.Plan> PlanAppearanceAsync(IProgress<string>? progress = null, CancellationToken ct = default, IProgress<OperationProgress>? richProgress = null)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before preparing this mode.");
        if (Preferences.Mode == "regular") throw new InvalidOperationException("Regular needs no appearance download.");
        var root = ResolvedInstallRoot ?? throw new InvalidOperationException("Choose a Forge installation.");
        var cache = Path.Combine(Path.GetDirectoryName(root)!, "Clonedivers-HellForge-cache", "exports");
        var mods = Path.Combine(root, "mods");
        var selection = Preferences.PackSelection();
        return await Task.Run(async () =>
        {
            FileSafety.RejectLink(cache);
            var exports = Directory.Exists(cache) ? new DirectoryInfo(cache).EnumerateDirectories().OrderByDescending(d => d.LastWriteTimeUtc).Take(32).Select(d => d.FullName).ToList() : [];
            if (await FindExportAsync(exports, selection, progress, ct, richProgress) is { } prepared) return prepared;
            FileSafety.RejectLink(mods);
            IEnumerable<string> sources = Directory.Exists(mods) ? exports.Prepend(mods) : exports;
            return await HellForgePack.PlanAsync(selection, Path.Combine(cache, "linux-" + Guid.NewGuid().ToString("N")), sources, progress, ct, richProgress: richProgress);
        }, ct);
    }
    /// <summary>Like Windows, reuse a verified earlier export instead of writing another full copy; its plan needs no download or export.</summary>
    internal static async Task<HellForgePack.Plan?> FindExportAsync(IEnumerable<string> exports, HellForgePack.Selection selection, IProgress<string>? progress = null, CancellationToken ct = default, IProgress<OperationProgress>? richProgress = null)
    {
        foreach (var export in exports)
            try
            {
                progress?.Report("Checking previously prepared pack files…");
                var speed = new SpeedTracker();
                var byteProgress = richProgress == null
                    ? null
                    : new SyncProgress<(long Done, long Total)>(p =>
                    {
                        var (rate, eta) = speed.Update(p.Done, p.Total);
                        richProgress.Report(new("Checking cached pack exports", Path.GetFileName(export), 0, 0, p.Done, p.Total, rate, eta, CanCancel: true));
                    });
                await HellForgePack.VerifyExportAsync(export, selection, byteProgress, ct, new DirectoryInfo(export).Parent?.Parent?.FullName);
                Directory.SetLastWriteTimeUtc(export, DateTime.UtcNow); // most recent, so pruning keeps it
                return new(selection, export, selection.Files.Where(f => f.Size > 0).DistinctBy(f => f.Sha256)
                    .ToDictionary(f => f.Sha256, f => FileSafety.Child(export, f.Name), StringComparer.OrdinalIgnoreCase));
            }
            catch (Exception e) when (e is IOException or InvalidDataException or JsonException or KeyNotFoundException or UnauthorizedAccessException) { }
        return null;
    }
    /// <summary>After an applied import, keep that export and the two newest others as copy sources; older Linux copies are only disk weight.</summary>
    internal static void PruneExports(string cache, string keep, int others = 2)
    {
        keep = Path.TrimEndingDirectorySeparator(Path.GetFullPath(keep));
        foreach (var stale in new DirectoryInfo(cache).EnumerateDirectories("linux-*").Where(d => d.FullName != keep).OrderByDescending(d => d.LastWriteTimeUtc).Skip(others))
            try { FileSafety.RejectLink(stale.FullName); PackArtifactEngine.ClearReadOnlyInDirectory(stale.FullName); Directory.Delete(stale.FullName, true); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { } // pruning never fails an applied pack
    }
    internal async Task PrepareAppearanceAsync(HellForgePack.Plan? plan, bool allowDownloads, IProgress<string>? progress = null, CancellationToken ct = default, IProgress<OperationProgress>? richProgress = null)
    {
        if (SessionActive) throw new InvalidOperationException("End the current session before applying this mode.");
        if (Preferences.Mode == "regular")
        {
            richProgress?.Report(new("Applying Regular mode", "Disabling Star Wars packs while keeping gameplay mods…", IsIndeterminate: true, CanCancel: false));
            await SelectAsync(ct);
            await connection.RunAsync(["prepare-regular"], ct);
        }
        else
        {
            ArgumentNullException.ThrowIfNull(plan);
            var expected = Preferences.PackSelection();
            if (plan.Selection.Mode != expected.Mode || plan.Selection.Texture != expected.Texture || plan.Selection.ManifestSha256 != expected.ManifestSha256 ||
                plan.Selection.Options.Count != expected.Options.Count || expected.Options.Any(pair => !plan.Selection.Options.TryGetValue(pair.Key, out var on) || on != pair.Value))
                throw new InvalidDataException("The selected mode/options changed after planning. Prepare the selection again.");
            var path = connection.NativePaths ? plan.Output : WindowsPath(ResolvedInstallRoot!, plan.Output);
            bool createdFreshExport = !Directory.Exists(plan.Output);
            // Pure disk verification/export runs off-thread without touching LinuxForgePlayer state; bridge commands & RefreshAsync run on host context.
            await Task.Run(async () =>
            {
                if (!createdFreshExport)
                {
                    richProgress?.Report(new("Verifying cached pack", "Checking prepared export metadata…", IsIndeterminate: true, CanCancel: true));
                    await HellForgePack.VerifyMetadataAsync(plan.Output, expected, ct); // reused export; the bridge re-hashes before import
                }
                else
                {
                    await EnsureHostExportAndInstallCapacityAsync(ResolvedInstallRoot, plan, ct);
                    await HellForgePack.ExportAsync(plan, allowDownloads, progress, ct, richProgress: richProgress);
                }
            }, ct);
            try
            {
                await SelectAsync(ct);
                richProgress?.Report(new("Installing Star Wars pack", "Importing verified pack into HellForge…", IsIndeterminate: true, CanCancel: false));
                await connection.RunAsync(["prepare-pack", "--file", path], ct);
            }
            catch (Exception ex)
            {
                if (createdFreshExport)
                    HellForgePack.ReclaimFailedInstallExport(plan, ex);
                throw;
            }
            var pruneDir = Path.GetDirectoryName(Path.GetFullPath(plan.Output))!;
            var pruneKeep = plan.Output;
            await Task.Run(() => PruneExports(pruneDir, pruneKeep), CancellationToken.None);
        }
        await RefreshAsync(ct);
    }
    static Task EnsureHostExportAndInstallCapacityAsync(string? installRoot, HellForgePack.Plan plan, CancellationToken ct)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || !Directory.Exists(installRoot)) return Task.CompletedTask;
        long oldBytes = 0;
        var modsRoot = Path.Combine(installRoot, "mods");
        if (Directory.Exists(modsRoot))
        {
            var expectedGuid = HellForgePack.PackId(plan.Selection.Mode)["pack.".Length..];
            var prefix = plan.Selection.Mode + "-";
            foreach (var dir in Directory.EnumerateDirectories(modsRoot))
            {
                bool matchesInstalledPack = Path.GetFileName(dir).StartsWith(prefix, StringComparison.OrdinalIgnoreCase);
                if (!matchesInstalledPack)
                {
                    var manifestPath = Path.Combine(dir, "manifest.json");
                    try
                    {
                        if (File.Exists(manifestPath) && new FileInfo(manifestPath).Length <= 65536)
                        {
                            FileSafety.RejectLink(manifestPath);
                            using var doc = JsonDocument.Parse(File.ReadAllText(manifestPath));
                            if (doc.RootElement.ValueKind == JsonValueKind.Object &&
                                doc.RootElement.TryGetProperty("Guid", out var gEl) &&
                                string.Equals(gEl.GetString(), expectedGuid, StringComparison.OrdinalIgnoreCase))
                                matchesInstalledPack = true;
                        }
                    }
                    catch { }
                }
                if (!matchesInstalledPack) continue;
                try
                {
                    foreach (var f in Directory.EnumerateFiles(dir, "*", SearchOption.AllDirectories))
                    {
                        FileSafety.RejectLink(f);
                        oldBytes = checked(oldBytes + new FileInfo(f).Length);
                    }
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException) { }
            }
        }
        var cacheRoot = Path.Combine(Path.GetDirectoryName(Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot)))!, "Clonedivers-HellForge-cache");
        PackArtifactEngine.EnsureStagingAndInstallCapacity(installRoot, cacheRoot, plan, oldBytes, HellForgePack.AvailableExportBytes, ct);
        return Task.CompletedTask;
    }

    internal static string WindowsPath(string install, string file)
    {
        for (var directory = new DirectoryInfo(Path.GetFullPath(install)); directory != null; directory = directory.Parent)
            if (directory.Name == "drive_c" && directory.Parent?.Name == "pfx")
            {
                var relative = Path.GetRelativePath(directory.FullName, Path.GetFullPath(file));
                if (relative == ".." || relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal) || Path.IsPathRooted(relative))
                    throw new InvalidDataException("Prepared assets must be inside this prefix's C: drive.");
                return "C:\\" + relative.Replace(Path.DirectorySeparatorChar, '\\');
            }
        throw new InvalidDataException("Dedicated prefix C: drive not found.");
    }
    public async ValueTask DisposeAsync()
    {
        if (Disconnected) { try { await connection.DisposeAsync(); } catch (IOException) { } return; } // fault already reported; an abnormal wrapper exit is expected
        try { if (OwnsSession) await EndSessionAsync(); }
        finally { await connection.DisposeAsync(); }
    }
}

/// <summary>
/// Detects and cleans up stale orphaned hf-inner.sh / hellforge-offline.sh / steam-bridge inner processes
/// left behind after a crashed incomplete Linux session (#44) ONLY when status is not running, the latest
/// session record lacks completedUtc, and no live game/session/CLI/Proton launch process is running.
/// Never touches steam-bridge host, active or starting launches, HellForge.Session, or ClonediversBridge.
/// </summary>
internal static class LinuxStaleSessionGuard
{
    internal const string InstanceVariable = "CLONEDIVERS_FORGE_INSTANCE";
    const string ReceiptName = "clonedivers-owner.json";
    internal sealed record OrphanProcess(int Pid, string Name, string? StartTimeTicks = null);
    sealed record SessionOwner(string Run, string Instance, int Launcher, string StartTime, OrphanProcess[] Wrappers);

    internal static (bool LiveSessionProcessFound, IReadOnlyList<OrphanProcess> Orphans) ScanOrphans(
        string installRoot,
        string procRoot = "/proc",
        int? selfPid = null,
        string? captureInstance = null)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || !Directory.Exists(procRoot))
            return (false, []);

        var roots = ResolveInstallRoots(installRoot);
        var ignored = new HashSet<int>();
        int startPid = selfPid ?? Environment.ProcessId;
        int? walk = startPid;
        while (walk is int p && p > 1 && ignored.Add(p))
            walk = ReadParentPid(procRoot, p);

        var orphans = new List<OrphanProcess>();
        try
        {
            foreach (var entry in Directory.EnumerateDirectories(procRoot))
            {
                if (!int.TryParse(Path.GetFileName(entry), System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out var pid) ||
                    pid <= 1 || ignored.Contains(pid))
                    continue;

                var cmdline = ReadNullSeparated(Path.Combine(entry, "cmdline"), 8192);
                var environ = ReadNullSeparated(Path.Combine(entry, "environ"), 16384);
                if (captureInstance != null && !environ.Contains(InstanceVariable + "=" + captureInstance, StringComparer.Ordinal))
                    continue;
                var comm = ReadTextSafe(Path.Combine(entry, "comm"), 128).Trim();
                if (comm.Length == 0 && cmdline.Count == 0) continue;

                var cwd = ReadLinkSafe(Path.Combine(entry, "cwd"));
                var exe = ReadLinkSafe(Path.Combine(entry, "exe"));

                if (!BelongsToInstall(roots, cmdline, environ, cwd, exe))
                    continue;

                if (IsPersistentSteamBridgeHost(roots, cmdline, exe) || IsClonediversBridge(cmdline, exe))
                    continue;

                if (IsOrphanWrapperOrInnerBridge(comm, cmdline, exe) is { } label)
                {
                    orphans.Add(new(pid, label, ReadProcStartTime(procRoot, pid)));
                    continue;
                }

                if (captureInstance == null && IsLiveGameOrController(comm, cmdline, exe))
                    return (true, []);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return (true, []); }

        orphans.Sort((a, b) => a.Pid.CompareTo(b.Pid));
        return (false, orphans);
    }

    static string? RunDirectory(string installRoot, string run)
    {
        if (string.IsNullOrWhiteSpace(installRoot) || !Guid.TryParseExact(run, "N", out _)) return null;
        var folder = Path.GetFullPath(installRoot);
        foreach (var part in new[] { "logs", "sessions", run })
        {
            folder = Path.Combine(folder, part);
            if (!Directory.Exists(folder) || (File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0)
                return null;
        }
        return folder;
    }

    // The tag is local process provenance. A shared install path alone never authorizes cleanup.
    internal static bool RecordOwnership(string installRoot, string run, string instance,
        string procRoot = "/proc", int? selfPid = null)
    {
        try
        {
            if (!Guid.TryParseExact(instance, "N", out _) || RunDirectory(installRoot, run) is not { } folder)
                return false;
            int pid = selfPid ?? Environment.ProcessId;
            if (pid <= 1 || ReadProcStartTime(procRoot, pid) is not { } started) return false;
            var wrappers = ScanOrphans(installRoot, procRoot, pid, instance).Orphans
                .Where(p => p.StartTimeTicks != null).ToArray();
            if (wrappers.Length is 0 or > 64) return false;
            using var stream = new FileStream(Path.Combine(folder, ReceiptName), FileMode.CreateNew, FileAccess.Write, FileShare.None);
            JsonSerializer.Serialize(stream, new SessionOwner(run, instance, pid, started, wrappers));
            stream.Flush(true);
            return true;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { return false; }
    }

    internal static bool HasCrashedIncompleteSession(string installRoot) => IncompleteSession(installRoot) != null;

    static string? IncompleteSession(string installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return null;
        try
        {
            var sessionsDir = Path.Combine(Path.GetFullPath(installRoot), "logs", "sessions");
            if (!Directory.Exists(sessionsDir)) return null;
            var latest = new DirectoryInfo(sessionsDir)
                .EnumerateDirectories()
                .Where(d => Guid.TryParseExact(d.Name, "N", out _))
                .OrderByDescending(d => d.LastWriteTimeUtc)
                .FirstOrDefault();
            if (latest == null || RunDirectory(installRoot, latest.Name) is not { } folder) return null;
            var resultFile = Path.Combine(latest.FullName, "result.json");
            if (!File.Exists(resultFile))
                return File.Exists(Path.Combine(latest.FullName, "play-session.json")) ? folder : null;
            if (new FileInfo(resultFile).Length > 1024 * 1024 || File.GetAttributes(resultFile).HasFlag(FileAttributes.ReparsePoint)) return null;
            using var doc = JsonDocument.Parse(File.ReadAllText(resultFile));
            if (doc.RootElement.ValueKind != JsonValueKind.Object) return null;
            if (doc.RootElement.TryGetProperty("runId", out var id) &&
                (id.ValueKind != JsonValueKind.String || !string.Equals(id.GetString(), latest.Name, StringComparison.OrdinalIgnoreCase))) return null;
            return !doc.RootElement.TryGetProperty("completedUtc", out var completed) ||
                   completed.ValueKind == JsonValueKind.Null ||
                   string.IsNullOrWhiteSpace(completed.ToString()) ? folder : null;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException)
        {
            return null;
        }
    }

    static SessionOwner? RecoverOwner(string folder, string procRoot)
    {
        try
        {
            var receipt = new FileInfo(Path.Combine(folder, ReceiptName));
            if (!receipt.Exists || receipt.Length > 16384 || receipt.Attributes.HasFlag(FileAttributes.ReparsePoint)) return null;
            var data = JsonSerializer.Deserialize<SessionOwner>(File.ReadAllBytes(receipt.FullName));
            if (data == null || data.Run != Path.GetFileName(folder) || !Guid.TryParseExact(data.Instance, "N", out _) ||
                data.Launcher <= 1 || data.Wrappers is not { Length: > 0 and <= 64 } ||
                data.Wrappers.Any(p => p == null || p.StartTimeTicks == null || p.Pid <= 1)) return null;
            // A launcher can be waiting between requests. An incomplete result during that time is normal.
            if (Directory.Exists(Path.Combine(procRoot, data.Launcher.ToString(System.Globalization.CultureInfo.InvariantCulture))) &&
                (ReadProcStartTime(procRoot, data.Launcher) is not { } now || now == data.StartTime)) return null;
            return data;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { return null; }
    }

    internal static string? ReadProcStartTime(string procRoot, int pid)
    {
        var stat = ReadTextSafe(Path.Combine(procRoot, pid.ToString(System.Globalization.CultureInfo.InvariantCulture), "stat"), 4096);
        if (string.IsNullOrEmpty(stat)) return null;
        int closeParen = stat.LastIndexOf(')');
        if (closeParen < 0 || closeParen + 2 >= stat.Length) return null;
        var fields = stat[(closeParen + 2)..].Split(' ', StringSplitOptions.RemoveEmptyEntries);
        // /proc/<pid>/stat field 3 is state (index 0 after ") "), so field 22 (starttime) is index 19.
        return fields.Length > 19 && ulong.TryParse(fields[19], out var time) && time > 0 ? fields[19] : null;
    }

    internal static IReadOnlyList<string> CleanupStaleOrphans(
        string installRoot,
        string procRoot = "/proc",
        int? selfPid = null,
        Action<int>? killOverride = null)
    {
        if (IncompleteSession(installRoot) is not { } folder || RecoverOwner(folder, procRoot) is not { } owner)
            return [];

        var (liveFound, orphans) = ScanOrphans(installRoot, procRoot, selfPid);
        if (liveFound || orphans.Count == 0)
            return [];

        var ended = new List<string>();
        foreach (var orphan in orphans)
        {
            try
            {
                if (!owner.Wrappers.Contains(orphan) || IncompleteSession(installRoot) != folder ||
                    ReadProcStartTime(procRoot, orphan.Pid) != orphan.StartTimeTicks ||
                    !ReadNullSeparated(Path.Combine(procRoot, orphan.Pid.ToString(System.Globalization.CultureInfo.InvariantCulture), "environ"), 16384)
                        .Contains(InstanceVariable + "=" + owner.Instance, StringComparer.Ordinal))
                    continue;

                if (killOverride != null)
                {
                    killOverride(orphan.Pid);
                }
                else
                {
                    using var proc = System.Diagnostics.Process.GetProcessById(orphan.Pid);
                    if (!string.Equals(ReadProcStartTime(procRoot, orphan.Pid), orphan.StartTimeTicks, StringComparison.Ordinal))
                        continue;
                    proc.Kill(entireProcessTree: false);
                    if (!proc.WaitForExit(2000)) continue;
                }
                ended.Add($"{orphan.Name}({orphan.Pid})");
            }
            catch (Exception e) when (e is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception or NotSupportedException) { }
        }
        return ended;
    }

    internal static IReadOnlyList<string> ResolveInstallRoots(string installRoot)
    {
        var comp = OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
        var normalized = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
        var roots = new List<string> { normalized };
        var resolved = ResolvePathThroughLinks(normalized);
        if (!string.IsNullOrEmpty(resolved) && !roots.Contains(resolved, comp == StringComparison.OrdinalIgnoreCase ? StringComparer.OrdinalIgnoreCase : StringComparer.Ordinal))
            roots.Add(resolved);
        return roots;
    }

    static string? ResolvePathThroughLinks(string fullPath)
    {
        try
        {
            var root = Path.GetPathRoot(fullPath);
            if (string.IsNullOrEmpty(root)) return null;
            var current = root;
            int hops = 0;
            foreach (var part in fullPath[root.Length..].Split([Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar], StringSplitOptions.RemoveEmptyEntries))
            {
                current = Path.Combine(current, part);
                var info = new DirectoryInfo(current);
                if (info.Exists && info.LinkTarget != null)
                {
                    if (++hops > 64) return null;
                    if (info.ResolveLinkTarget(returnFinalTarget: true) is { } target)
                        current = target.FullName;
                }
            }
            return Path.TrimEndingDirectorySeparator(Path.GetFullPath(current));
        }
        catch { return null; }
    }

    static bool BelongsToInstall(IReadOnlyList<string> roots, IReadOnlyList<string> cmdline, IReadOnlyList<string> environ, string? cwd, string? exe)
    {
        foreach (var root in roots)
        {
            if (environ.Any(kv => kv.Equals("INSTALL=" + root, StringComparison.Ordinal)))
                return true;
            if (IsUnder(exe, root) || IsUnder(cwd, root))
                return true;
            foreach (var arg in cmdline)
            {
                if (IsUnder(arg, root)) return true;
            }
        }
        return false;
    }

    static bool IsPersistentSteamBridgeHost(IReadOnlyList<string> roots, IReadOnlyList<string> cmdline, string? exe)
    {
        foreach (var root in roots)
        {
            if (cmdline is [var prog, "steam-bridge", "host"] &&
                IsUnder(prog, root))
                return true;
            var bridgeHostScript = Path.Combine(root, "app", "linux", "hf-bridge-host.sh");
            if (!IsUnder(exe, root) && cmdline.Any(a => PathEquals(a, bridgeHostScript)))
                return true;
        }
        return false;
    }

    static bool IsClonediversBridge(IReadOnlyList<string> cmdline, string? exe)
    {
        static string Leaf(string? p) => string.IsNullOrEmpty(p) ? "" : p[(p.LastIndexOfAny(['/', '\\']) + 1)..];
        var exeLeaf = Leaf(exe);
        if (exeLeaf.Equals(LinuxForgePlan.NativeBridgeName, StringComparison.OrdinalIgnoreCase) ||
            exeLeaf.Equals(LinuxForgePlan.BridgeName, StringComparison.OrdinalIgnoreCase))
            return true;
        foreach (var arg in cmdline)
        {
            var leaf = Leaf(arg);
            if (leaf.Equals(LinuxForgePlan.NativeBridgeName, StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals(LinuxForgePlan.BridgeName, StringComparison.OrdinalIgnoreCase))
                return true;
        }
        return false;
    }

    static bool IsLiveGameOrController(string comm, IReadOnlyList<string> cmdline, string? exe)
    {
        static string Leaf(string? p) => string.IsNullOrEmpty(p) ? "" : p[(p.LastIndexOfAny(['/', '\\']) + 1)..];
        var exeLeaf = Leaf(exe);
        bool isCli = exeLeaf.Equals("HellForge.Cli", StringComparison.OrdinalIgnoreCase) ||
                     exeLeaf.Equals("HellForge.Cli.exe", StringComparison.OrdinalIgnoreCase) ||
                     comm.Equals("HellForge.Cli", StringComparison.OrdinalIgnoreCase) ||
                     cmdline.Any(a => Leaf(a).Equals("HellForge.Cli", StringComparison.OrdinalIgnoreCase) ||
                                      Leaf(a).Equals("HellForge.Cli.exe", StringComparison.OrdinalIgnoreCase));
        if (isCli && cmdline.Any(a => a is "play" or "run"))
            return true;

        var candidates = cmdline.Select(Leaf).Append(exeLeaf).Append(comm);
        foreach (var leaf in candidates)
        {
            if (string.IsNullOrEmpty(leaf)) continue;
            if (leaf.Equals("helldivers2.exe", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("helldivers2", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("HellForge.Session.exe", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("HellForge.Session", StringComparison.OrdinalIgnoreCase) ||
                leaf.StartsWith("HellForge.Sessi", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("HellForge.Launcher", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("HellForge.exe", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("proton", StringComparison.OrdinalIgnoreCase) ||
                leaf.StartsWith("pressure-vessel", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("pv-adverb", StringComparison.OrdinalIgnoreCase) ||
                leaf.Equals("steam-runtime-launch-client", StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }
        return false;
    }

    static string? IsOrphanWrapperOrInnerBridge(string comm, IReadOnlyList<string> cmdline, string? exe)
    {
        static string Leaf(string? p) => string.IsNullOrEmpty(p) ? "" : p[(p.LastIndexOfAny(['/', '\\']) + 1)..];
        var firstLeaf = cmdline.Count > 0 ? Leaf(cmdline[0]) : "";
        var exeLeaf = Leaf(exe);
        foreach (var candidate in new[] { comm, exeLeaf, firstLeaf })
        {
            if (!string.IsNullOrEmpty(candidate) &&
                (candidate.Equals("proton", StringComparison.OrdinalIgnoreCase) ||
                 candidate.StartsWith("pressure-vessel", StringComparison.OrdinalIgnoreCase) ||
                 candidate.Equals("pv-adverb", StringComparison.OrdinalIgnoreCase) ||
                 candidate.Equals("steam-runtime-launch-client", StringComparison.OrdinalIgnoreCase)))
            {
                return null;
            }
        }
        foreach (var arg in cmdline)
        {
            var leaf = Leaf(arg);
            if (leaf is "hf-inner.sh" or "hellforge-offline.sh" or "hellforge-linux.sh")
                return leaf;
        }
        if (comm is "hf-inner.sh" or "hellforge-offli" or "hellforge-linux")
            return comm;
        if ((exeLeaf.Equals("HellForge.Cli", StringComparison.OrdinalIgnoreCase) ||
             cmdline.Any(a => Leaf(a).Equals("HellForge.Cli", StringComparison.OrdinalIgnoreCase))) &&
            cmdline.Contains("steam-bridge", StringComparer.Ordinal) &&
            cmdline.Contains("inner", StringComparer.Ordinal))
        {
            return "steam-bridge-inner";
        }
        return null;
    }

    static bool IsUnder(string? candidate, string root)
    {
        if (string.IsNullOrEmpty(candidate) || !Path.IsPathRooted(candidate)) return false;
        try
        {
            var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(candidate));
            var comp = OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
            return full.Equals(root, comp) || full.StartsWith(root + Path.DirectorySeparatorChar, comp);
        }
        catch { return false; }
    }

    static bool PathEquals(string? a, string expected)
    {
        if (string.IsNullOrEmpty(a) || !Path.IsPathRooted(a)) return false;
        try
        {
            var comp = OperatingSystem.IsWindows() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;
            return Path.GetFullPath(a).Equals(Path.GetFullPath(expected), comp);
        }
        catch { return false; }
    }

    static int? ReadParentPid(string procRoot, int pid)
    {
        var status = ReadTextSafe(Path.Combine(procRoot, pid.ToString(System.Globalization.CultureInfo.InvariantCulture), "status"), 4096);
        var m = System.Text.RegularExpressions.Regex.Match(status, @"^PPid:\s*(\d+)", System.Text.RegularExpressions.RegexOptions.Multiline);
        return m.Success && int.TryParse(m.Groups[1].Value, System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out var ppid)
            ? ppid
            : null;
    }

    static string ReadTextSafe(string path, int maxBytes)
    {
        try
        {
            if (!File.Exists(path)) return "";
            using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            var buf = new byte[maxBytes];
            int n = fs.Read(buf, 0, buf.Length);
            return n <= 0 ? "" : System.Text.Encoding.UTF8.GetString(buf, 0, n);
        }
        catch { return ""; }
    }

    static IReadOnlyList<string> ReadNullSeparated(string path, int maxBytes)
    {
        var text = ReadTextSafe(path, maxBytes);
        return string.IsNullOrEmpty(text) ? [] : text.Split('\0', StringSplitOptions.RemoveEmptyEntries);
    }

    static string? ReadLinkSafe(string path)
    {
        try { return new FileInfo(path).ResolveLinkTarget(returnFinalTarget: true)?.FullName; }
        catch { return null; }
    }
}

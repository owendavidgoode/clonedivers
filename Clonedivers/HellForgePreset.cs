namespace Clonedivers;

/// <summary>Player preset presence checks. These do not certify artifact hashes or multiplayer.</summary>
public static class HellForgePreset
{
    public static bool IsConflictingAlternative(HellForgeMod mod) =>
        mod.Id is "local.clonedivers-mine-boundary" or "pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91" or "pack.95ef276a-6287-465f-ac5b-8512d2227b74" or "chef.smarter-seaf" or SmarterSeaf ||
        System.Text.RegularExpressions.Regex.IsMatch(mod.Name, @"(?i)SEAF[ -]?Companion|Pick\s*Your\s*(Bots|Bugs|Squids|Enemies)|Gameplay Reforged|Supreme Command|SEAF Commander|Armored Overhaul|Scope Framing|Captain of the S\.E\.A\.F\.|Chaos Divers|Cyberstan Rising") ||
        mod.Name.Contains("Smarter SEAF", StringComparison.OrdinalIgnoreCase);
    public const string BingusSharedLoader = "pack.612eaf70-d682-43c7-9efd-16dcc695f977";
    public const string SmarterSeaf = "pack.f7c3abbe-902c-41a7-8183-057a6ab15768";
    public const string GuardDogs = "pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21";
    public const string CleanExit = "clonedivers.clean-exit";
    public const string LegoCompactLeafWriter = "clonedivers.lego-compact-leaf-writer";
    public const string EmpireLegoYoda = "clonedivers.empire-lego-yoda";
    public const string EmpireAtstWriter = "clonedivers.empire-atst-writer";
    public const string EmpireTieSwitch = "clonedivers.empire-tie-switch";
    public const string EmpireCameraPullback = "clonedivers.empire-camera-pullback";
    public const string TitanfallWalkerHud = "clonedivers.titanfall-walker-hud";
    public const string StarWarsLocalization = "clonedivers.starwars-localization";
    public const string DedicatedMeleeSlot = "vibeslacker.dedicated-melee-slot";
    public const string FasterCorpseCleanup = "local.faster-corpse-cleanup";
    public const string ChaosInvasions = "clonedivers.chaos-invasions";
    public const string DoubledStratagems = "clonedivers.doubled-stratagems";
    public const string LegoArcadeStudBlaster = "clonedivers.lego-arcade-stud-blaster";
    public static readonly GameplayArtifact LegoArcadeArtifact = new(
        LegoArcadeStudBlaster,
        "LEGO Star Wars Arcade - Classic Megaphone Stud Blaster",
        "0.2.0",
        "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-25-r32/lego-arcade-stud-blaster-0.2.0.zip",
        26970,
        "662ea2a7151f34c23c80ed1fa2c5acab6fb1e8c7d82356dd851433e316454385",
        "228a85faf7f30b462baf174456e55ff24d472bd212e8dfc36f70d49cf2c04e16",
        "Opt-in LEGO Star Wars Classic Megaphone Stud Blaster overlay (0.2.0, gameplay false, per-player)",
        Optional: true);
    public static readonly string[] Optional = [CleanExit, LegoCompactLeafWriter, EmpireLegoYoda, EmpireAtstWriter, EmpireTieSwitch, EmpireCameraPullback, TitanfallWalkerHud, StarWarsLocalization, DedicatedMeleeSlot, ChaosInvasions, DoubledStratagems];
    public static readonly string[] AllModeCompanions = [LegoCompactLeafWriter, EmpireLegoYoda, EmpireAtstWriter, EmpireTieSwitch, EmpireCameraPullback, TitanfallWalkerHud, StarWarsLocalization];
    public static string[] RequiredCompanionsForMode(string mode) => mode switch
    {
        "empire" => [LegoCompactLeafWriter, EmpireLegoYoda, EmpireAtstWriter, EmpireTieSwitch, EmpireCameraPullback, TitanfallWalkerHud, StarWarsLocalization],
        "clonedivers" or "commandos" => [LegoCompactLeafWriter, EmpireLegoYoda, EmpireTieSwitch, EmpireCameraPullback, TitanfallWalkerHud, StarWarsLocalization],
        "regular" => [],
        _ => []
    };
    public static bool IsModeCompanion(string id) => AllModeCompanions.Contains(id, StringComparer.Ordinal);

    /// <summary>
    /// Classifies optional mode-scoped local cosmetic <c>pack.*</c> overlays (for example <c>imperial-command-voice-local</c>)
    /// so warm mode switches automatically toggle them on for their matching universe and off for other modes
    /// without altering public preset requirements or Squad Match Codes.
    /// </summary>
    public static string? OptionalOverlayTargetMode(HellForgeMod mod)
    {
        ArgumentNullException.ThrowIfNull(mod);
        if (HellForgePack.IsStarWarsOverhaulMod(mod) || !mod.Id.StartsWith("pack.", StringComparison.OrdinalIgnoreCase))
            return null;
        if (mod.Id is BingusSharedLoader or GuardDogs || IsConflictingAlternative(mod))
            return null;
        if (Required.Any(r => r.Id == mod.Id) || HellForgeGameplayCatalog.Current.Artifacts.Any(a => a.Id == mod.Id))
            return null;
        if (mod.Tags is { Length: > 0 } && mod.Tags.Any(t => t.Equals("gameplay", StringComparison.OrdinalIgnoreCase)))
            return null;
        if (string.IsNullOrWhiteSpace(mod.Folder) || !Path.IsPathFullyQualified(mod.Folder))
            return null;

        bool hasCosmeticTag = mod.Tags is { Length: > 0 } && mod.Tags.Any(t =>
            t.Equals("data", StringComparison.OrdinalIgnoreCase) ||
            t.Equals("cosmetic", StringComparison.OrdinalIgnoreCase) ||
            t.Equals("visual", StringComparison.OrdinalIgnoreCase) ||
            t.Equals("client", StringComparison.OrdinalIgnoreCase) ||
            t.Equals("client-only", StringComparison.OrdinalIgnoreCase));
        bool hasCosmeticManifest;
        string fullFolder;
        try
        {
            fullFolder = Path.TrimEndingDirectorySeparator(Path.GetFullPath(mod.Folder));
            if (!Directory.Exists(fullFolder)) return null;
            FileSafety.RejectLinkedAncestors(fullFolder);
            var hfModJson = Path.Combine(fullFolder, "hellforge-mod.json");
            FileSafety.RejectLink(hfModJson);
            if (File.Exists(hfModJson)) return null;
            var manifestJson = Path.Combine(fullFolder, "manifest.json");
            FileSafety.RejectLink(manifestJson);
            hasCosmeticManifest = File.Exists(manifestJson);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
            return null;
        }
        if (!hasCosmeticTag && !hasCosmeticManifest) return null;

        var leaf = Path.GetFileName(fullFolder);
        var name = mod.Name ?? "";
        bool isLocalOverlay = leaf.EndsWith("-local", StringComparison.OrdinalIgnoreCase) ||
                              leaf.EndsWith("_local", StringComparison.OrdinalIgnoreCase) ||
                              System.Text.RegularExpressions.Regex.IsMatch(
                                  name,
                                  @"(?i)(?:\(\s*local(?:\s+(?:use|only|overlay))?\s*\)|\[\s*local(?:\s+(?:use|only|overlay))?\s*\]|\blocal\s+(?:use|only|overlay)\b)");
        if (!isLocalOverlay) return null;
        bool mentionsEmpire = leaf.Contains("imperial", StringComparison.OrdinalIgnoreCase) ||
                              leaf.Contains("empire", StringComparison.OrdinalIgnoreCase) ||
                              name.Contains("imperial", StringComparison.OrdinalIgnoreCase) ||
                              name.Contains("empire", StringComparison.OrdinalIgnoreCase);
        bool mentionsClones = leaf.Contains("clone", StringComparison.OrdinalIgnoreCase) ||
                              leaf.Contains("republic", StringComparison.OrdinalIgnoreCase) ||
                              leaf.Contains("commando", StringComparison.OrdinalIgnoreCase) ||
                              name.Contains("clone", StringComparison.OrdinalIgnoreCase) ||
                              name.Contains("republic", StringComparison.OrdinalIgnoreCase) ||
                              name.Contains("commando", StringComparison.OrdinalIgnoreCase);
        if (mentionsEmpire && !mentionsClones) return "empire";
        if (mentionsClones && !mentionsEmpire) return "clones";
        return null;
    }

    public static bool IsOptionalModeOverlay(HellForgeMod mod) => OptionalOverlayTargetMode(mod) != null;

    public static bool IsOptionalLegoArcadeOverlay(HellForgeMod mod)
    {
        ArgumentNullException.ThrowIfNull(mod);
        if (HellForgePack.IsStarWarsOverhaulMod(mod) || AllModeCompanions.Contains(mod.Id, StringComparer.Ordinal))
            return false;
        if (Required.Any(r => string.Equals(r.Id, mod.Id, StringComparison.Ordinal)))
            return false;
        var id = mod.Id ?? "";
        if (string.Equals(id, LegoArcadeStudBlaster, StringComparison.Ordinal))
            return true;
        var name = mod.Name ?? "";
        return id.Contains("lego-arcade", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("lego_arcade", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("lego-stud", StringComparison.OrdinalIgnoreCase) ||
               id.Contains("stud-blaster", StringComparison.OrdinalIgnoreCase) ||
               name.Contains("LEGO Arcade", StringComparison.OrdinalIgnoreCase) ||
               name.Contains("LEGO Star Wars Arcade", StringComparison.OrdinalIgnoreCase);
    }

    public static bool OverlayMatchesMode(string overlayTarget, string mode) => overlayTarget switch
    {
        "empire" => string.Equals(mode, "empire", StringComparison.OrdinalIgnoreCase),
        "clones" => mode.Equals("clonedivers", StringComparison.OrdinalIgnoreCase) ||
                    mode.Equals("commandos", StringComparison.OrdinalIgnoreCase),
        _ => false
    };

    public static string? ModeCompanionProblem(HellForgeMods catalog, string mode) =>
        InstalledModeSwitchProblem(catalog, mode);

    // Standalone appearance imports can precede gameplay setup. Warm activation
    // and launch must both have the complete, pinned set for the selected mode.
    public static string? InstalledModeSwitchProblem(HellForgeMods catalog, string mode, bool requireAll = true)
    {
        ArgumentNullException.ThrowIfNull(catalog);
        var issues = new List<string>();
        var needed = RequiredCompanionsForMode(mode);
        var neededSet = needed.ToHashSet(StringComparer.Ordinal);
        foreach (var mod in catalog.Mods.Where(m => m.Enabled && IsModeCompanion(m.Id) && !neededSet.Contains(m.Id)))
            issues.Add("Disable " + mod.Name);
        foreach (var id in needed)
        {
            var mod = catalog.Mods.SingleOrDefault(m => m.Id == id);
            if (mod == null && !requireAll) continue;
            var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.SingleOrDefault(a => a.Id == id);
            if (mod == null) issues.Add("Install " + (artifact?.Name ?? id));
            else if (artifact != null && artifact.Version.Length > 0 && mod.Version != artifact.Version)
                issues.Add($"{artifact.Name} needs version {artifact.Version} (found {mod.Version.DefaultIfEmptyVersion()})");
            else if (!mod.Enabled) issues.Add("Enable " + mod.Name);
        }
        AppendOptionalOverlayIssues(catalog, mode, issues);
        return FormatModeCompanionIssues(issues);
    }

    static void AppendOptionalOverlayIssues(HellForgeMods catalog, string mode, List<string> issues)
    {
        foreach (var mod in catalog.Mods)
        {
            if (OptionalOverlayTargetMode(mod) is not { } overlayTarget) continue;
            bool shouldEnable = OverlayMatchesMode(overlayTarget, mode);
            if (mod.Enabled && !shouldEnable) issues.Add("Disable " + mod.Name);
            else if (!mod.Enabled && shouldEnable) issues.Add("Enable " + mod.Name);
        }
    }

    static string? FormatModeCompanionIssues(List<string> issues) =>
        issues.Count == 0 ? null : "Mode companion setup: " + string.Join("; ", issues) + ". Use Set up selected mode to sync required runtime mods.";
    public static readonly (string Id, string Name, string Version)[] Required = [
        ("hellforge.editor", "HellForge Editor", "0.4.2"),
        ("skyeshade.hell-forge", "Hell Forge Difficulty", "0.16.1"),
        ("local.hf-shared-dispatcher", "Shared Callback Manager", "0.1.0"),
        ("local.operation-reroller", "Operation Reroller", "0.1.6"),
        (FasterCorpseCleanup, "Faster Corpse Cleanup", "1.0.6-clonedivers.22"),
        ("cowboybingus.vanilla-plus-megapack", "Vanilla Plus Megapack", "0.2.1-clonedivers.5"),
        ("local.heavy-seaf-presence", "Heavy SEAF Presence Everywhere", "1.2.0-clonedivers.48"),
        ("local.mod-9fd7880666f6", "SEAF Squad Stratagems", "0.1.4-clonedivers.3"),
        (BingusSharedLoader, "Bingus Shared Loader - v20", ""),
        (GuardDogs, "Smarter Guard Dogs & Sentries 5.2.0", "")
    ];

    public static readonly string[] GuardDogsRequiredOnOptions =
        ["Smarter Guard Dogs and Sentries", "Guard Dogs", "Sentries", "Intelligence", "Safety"];

    public static readonly string[] GuardDogsRequiredOffOptions =
        ["Sentry Safety", "SEAF Safety", "Targeting Laser", "Targeting Marker"];

    public static readonly string[] GuardDogsAuxiliaryOffOptions =
        ["Laser Color", "Laser Brightness", "Marker Opacity", "Marker Size"];

    public static string? Problem(HellForgeMods catalog, bool checkOrder = false)
    {
        if (catalog.HostingProblem != null) return catalog.HostingProblem;
        var issues = new List<string>();
        foreach (var conflict in catalog.Mods.Where(m => m.Enabled && IsConflictingAlternative(m))) issues.Add("Disable conflicting " + conflict.Name);
        foreach (var required in Required)
        {
            var mod = catalog.Mods.SingleOrDefault(m => m.Id == required.Id);
            if (mod == null) issues.Add("Install " + required.Name);
            else if (!mod.Enabled) issues.Add("Enable " + required.Name);
            else if (required.Version.Length > 0 && mod.Version != required.Version)
                issues.Add($"{required.Name} needs preset version {required.Version} (found {mod.Version.DefaultIfEmptyVersion()})");
            else if (required.Version.Length == 0 && mod.Name != required.Name)
                issues.Add("Check the author artifact/version for " + required.Name);
        }
        bool Enabled(string id) => catalog.Mods.Any(m => m.Enabled && m.Id == id);
        if (!Enabled("skyeshade.vanilla-plus") && !Enabled("cowboybingus.vanilla-plus-megapack") && !Enabled("pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91"))
            issues.Add("Enable Vanilla Plus or Vanilla Plus Megapack");
        // HellForge lists client-only mods after every gameplay mod whatever order it stores, and
        // optional mods may be disabled or reordered by the player, so optional artifacts have no checkable position.
        var order = HellForgeGameplayCatalog.Pinned.Order.Where(id => catalog.Mods.Any(m => m.Id == id) &&
            !HellForgeGameplayCatalog.Pinned.Artifacts.Any(a => a.Id == id && a.Optional)).ToArray();
        if (checkOrder && !catalog.Mods.Where(m => order.Contains(m.Id)).Select(m => m.Id).SequenceEqual(order))
            issues.Add("Restore the pinned mod order");
        var dogs = catalog.Mods.SingleOrDefault(m => m.Id == GuardDogs && m.Enabled);
        if (dogs != null)
        {
            foreach (var name in GuardDogsRequiredOffOptions)
                if (dogs.Options?.SingleOrDefault(o => o.Name == name) is not { On: false })
                    issues.Add("Turn off Guard Dogs option: " + name);
            foreach (var aux in GuardDogsAuxiliaryOffOptions)
                if (dogs.Options?.SingleOrDefault(o => o.Name == aux) is { On: true })
                    issues.Add("Turn off Guard Dogs option: " + aux);
            foreach (var name in GuardDogsRequiredOnOptions)
                if (dogs.Options?.SingleOrDefault(o => o.Name == name) is not { On: true })
                    issues.Add("Enable Guard Dogs option: " + name);
        }
        return issues.Count == 0 ? null : "Required gameplay setup: " + string.Join("; ", issues) + ". Use Install required mods to download and configure the pinned preset.";
    }

    public static string? SharingProblem(string? settingsJson)
    {
        const string instruction = "Use Set up selected mode to turn OFF automatic gameplay-mod sharing. Every player gets the verified author artifacts through setup; this preserves their separate redistribution terms.";
        if (settingsJson == null) return instruction; // the official default is sharing ON
        try
        {
            using var document = System.Text.Json.JsonDocument.Parse(settingsJson);
            return document.RootElement.ValueKind == System.Text.Json.JsonValueKind.Object &&
                document.RootElement.TryGetProperty("share", out var share) && share.ValueKind == System.Text.Json.JsonValueKind.False
                ? null : instruction;
        }
        catch (System.Text.Json.JsonException) { return "HellForge mod-sharing settings could not be read. Review them in Setup & mods before launching the private preset."; }
    }

    static string DefaultIfEmptyVersion(this string value) => string.IsNullOrEmpty(value) ? "unknown" : value;
}

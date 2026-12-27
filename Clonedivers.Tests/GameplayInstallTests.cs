using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Clonedivers;

namespace Clonedivers.Tests;

internal static class GameplayInstallTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        var catalog = HellForgeGameplayCatalog.Pinned;
        catalog.Validate();
        check(catalog.Artifacts.Where(a => !a.Optional).All(a =>
                HellForgePreset.Required.Any(required => required.Id == a.Id && required.Version == a.Version)),
            "every required downloadable artifact matches the launcher's required preset version");
        check(catalog.Id == "build25480438-r34" && catalog.Artifacts.Count == 19 && catalog.Artifacts.Sum(a => a.Bytes) == 9038348 &&
            SquadFingerprint.Compute(catalog) == "r34-dc5a",
            "the r34 preset pairs eleven optional SDK-20/16 mods with eight required gameplay and author archives and computes match code r34-dc5a");
        const string release = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/";
        var uploads = catalog.Artifacts.Where(a => a.Url.StartsWith(release, StringComparison.Ordinal)).ToList();
        check(uploads.Count == 13 && uploads.Sum(a => a.Bytes) == 2_090_485,
            "only the thirteen r34 uploads count toward the tag download size");
        check(catalog.Artifacts.Single(a => a.Id == HellForgePreset.GuardDogs).Url ==
                "https://github.com/Th3chef/Smarter-Guard-Dogs-and-Sentries/releases/download/v5.2.0/Smarter-Guard-Dogs-and-Sentries-5.2.0.zip" &&
            catalog.Artifacts.Single(a => a.Id == HellForgePreset.BingusSharedLoader).Url ==
                "https://github.com/CowboyBingus/BingusSharedLoader/releases/download/v20/Bingus-Shared-Loader-v20.zip",
            "Guard Dogs and Bingus Shared Loader must come directly from their authors");
        check(catalog.Artifacts.All(a => !a.Url.Contains("hf-mod.com", StringComparison.OrdinalIgnoreCase)) &&
            catalog.Artifacts.All(a => !a.FileName.Contains("clear-skies", StringComparison.OrdinalIgnoreCase)) &&
            catalog.Artifacts.All(a => a.Id != HellForgePreset.SmarterSeaf) &&
            catalog.Artifacts.Any(a => a.Id == "local.mod-9fd7880666f6" && !a.Optional) &&
            HellForgePreset.IsConflictingAlternative(new(HellForgePreset.SmarterSeaf, "Smarter SEAF 1.0.4", true, "f", ["gameplay"])) &&
            HellForgePreset.IsConflictingAlternative(new("chef.smarter-seaf", "Smarter SEAF", true, "f", ["gameplay"])) &&
            !HellForgePreset.IsConflictingAlternative(new("local.mod-9fd7880666f6", "SEAF Squad Stratagems", true, "f", ["gameplay"], "0.1.4-clonedivers.3")),
            "r31 retires standalone Smarter SEAF and keeps SEAF Squad Stratagems required");
        check(catalog.Artifacts.All(a => FileSafety.IsSha256(a.ContentHash) && FileSafety.IsSha256(a.Sha256)), "every gameplay dependency has independent archive and official content-hash pins");
        var cleanExit = catalog.Artifacts.Single(a => a.Id == HellForgePreset.CleanExit);
        var leafWriter = catalog.Artifacts.Single(a => a.Id == HellForgePreset.LegoCompactLeafWriter);
        var yoda = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireLegoYoda);
        var atst = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireAtstWriter);
        var tieSwitch = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireTieSwitch);
        var cameraPullback = catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireCameraPullback);
        var walkerHud = catalog.Artifacts.Single(a => a.Id == HellForgePreset.TitanfallWalkerHud);
        var swLoc = catalog.Artifacts.Single(a => a.Id == HellForgePreset.StarWarsLocalization);
        var dedicatedMelee = catalog.Artifacts.Single(a => a.Id == HellForgePreset.DedicatedMeleeSlot);
        var chaos = catalog.Artifacts.Single(a => a.Id == HellForgePreset.ChaosInvasions);
        var doubled = catalog.Artifacts.Single(a => a.Id == HellForgePreset.DoubledStratagems);
        var corpseCleanup = catalog.Artifacts.Single(a => a.Id == HellForgePreset.FasterCorpseCleanup);
        var vpm = catalog.Artifacts.Single(a => a.Id == "cowboybingus.vanilla-plus-megapack");
        var heavySeaf = catalog.Artifacts.Single(a => a.Id == "local.heavy-seaf-presence");
        check(catalog.Artifacts.Where(a => a.Optional).Select(a => a.Id).ToHashSet(StringComparer.Ordinal).SetEquals(HellForgePreset.Optional) &&
            HellForgePreset.Required.All(r => !HellForgePreset.Optional.Contains(r.Id)) &&
            cleanExit.Version == "0.3.10" && cleanExit.Bytes == 60525 && cleanExit.Sha256 == "396ba048c644e781a4575bb53762fb405ed4c971c0c239e00a054a9e2ccf6960" &&
            cleanExit.ContentHash == "24c083e31566890587ad159bc345574c646e5cdd228486ba357266207520e932" &&
            cleanExit.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/clean-exit-0.3.10.zip",
            "Clean Exit stays optional with the exact 0.3.10 ship-join worker wake, compact D1 flight recorder, VirtualQuery cache filter, cloth pool and teardown guard pins");
        check(leafWriter.Name == "LEGO Compact Leaf Writer" && leafWriter.Version == "0.2.13" && leafWriter.Bytes == 300128 &&
            leafWriter.Sha256 == "a06572dcaeebd31394060a31a487a0903e2886338415f952f09e45f3336eb7fe" &&
            leafWriter.ContentHash == "c7f2da3a539eaca8d429d34e8eb0eaef84dcaea3527e2c6dfa643465885de7d8" &&
            leafWriter.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/lego-compact-leaf-writer-0.2.13.zip",
            "LEGO Compact Leaf Writer is optional with the exact 0.2.13 local mixed-armor and existing grip pins");
        check(yoda.Name == "Empire LEGO Yoda Death & Stormtrooper Salute" && yoda.Version == "0.3.3" && yoda.Bytes == 116673 &&
            yoda.Sha256 == "a2b52267122dbab956e33933eac10ab96fe5e0d2c3ab2f4f3232aa158c966669" &&
            yoda.ContentHash == "8d823cd60a81048d62b16af12bb28b83b2a5d5353931adfb340b41df559c20e4" &&
            yoda.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/empire-lego-yoda-0.3.3.zip" &&
            !yoda.Source.Contains("Private 2.5 candidate", StringComparison.Ordinal),
            "Empire LEGO Yoda Death & Stormtrooper Salute is optional with the exact 0.3.3 potato256 salute and retry back-off pins");
        check(atst.Name == "Empire AT-ST Film-Scale Leaf Writer" && atst.Version == "0.2.14" && atst.Bytes == 82064 &&
            atst.Sha256 == "418ed9dd9fd7ddeb92c90ca23127d95f6b506fa7d7da844431ffd236048af6bc" &&
            atst.ContentHash == "c598bba9d9d2686e5678bb7364ceab61e08ec7b67213469ee6cf10a1e80038c6" &&
            atst.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/empire-atst-writer-0.2.14.zip",
            "Empire AT-ST Film-Scale Leaf Writer is optional with the exact 0.2.14 softer stomp, grounded feet, and 3D wreck collapse pins");
        check(tieSwitch.Name == "Star Wars Per-Attack Air Wing (TIE & Republic)" && tieSwitch.Version == "0.4.9" && tieSwitch.Bytes == 62033 &&
            tieSwitch.Sha256 == "aaed0217d03fa8c6a72f86f8b5713d15dd73da48418b0b3bd71a552dec1bf53b" &&
            tieSwitch.ContentHash == "2eb4e15d535cc0f5280ec4764a56e654df775560f0265a71d5c405adf4032949" &&
            tieSwitch.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/empire-tie-switch-0.4.9.zip" &&
            HellForgePreset.RequiredCompanionsForMode("clonedivers").Contains(HellForgePreset.EmpireTieSwitch) &&
            HellForgePreset.RequiredCompanionsForMode("empire").Contains(HellForgePreset.EmpireTieSwitch),
            "Star Wars Per-Attack Air Wing 0.4.9 is optional and enabled across both Empire and Clonedivers mode presets");
        check(cameraPullback.Name == "Empire & Clone Camera Pullback" && cameraPullback.Version == "0.1.16" && cameraPullback.Bytes == 59823 &&
            cameraPullback.Sha256 == "85152f28b9ec340b32b0850efcb3a739d737d88c9ba282b2be142ff8ebc792e9" &&
            cameraPullback.ContentHash == "6e9c5c00651d61b6549876eece16f7cdbad1c9828dd5d436837257050e2c93e9" &&
            cameraPullback.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/empire-camera-pullback-0.1.16.zip",
            "Empire & Clone Camera Pullback is optional with the exact 0.1.16 AT-TE zoom, weapon mount, and thread-CPU watchdog pins");
        check(walkerHud.Name == "AT-TE Titanfall Tactical Cockpit HUD" && walkerHud.Version == "0.2.2" && walkerHud.Bytes == 55623 &&
            walkerHud.Sha256 == "7fd8a9ed723aca863b8bbe43e5bfb263dd812a4314032640ed768461c6400e5f" &&
            walkerHud.ContentHash == "2fd763f2ab9bd37356137d486aae98c4194897620f561f414bf6cd2bea34f579" &&
            walkerHud.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/titanfall-walker-hud-0.2.2.zip" &&
            HellForgePreset.RequiredCompanionsForMode("clonedivers").Contains(HellForgePreset.TitanfallWalkerHud) &&
            HellForgePreset.RequiredCompanionsForMode("empire").Contains(HellForgePreset.TitanfallWalkerHud),
            "AT-TE Titanfall Tactical Cockpit HUD 0.2.2 is registered and enabled across Clonedivers and Empire presets");
        check(dedicatedMelee.Name == "Dedicated Melee Slot" && dedicatedMelee.Version == "1.5.2-clonedivers.18" && dedicatedMelee.Bytes == 102661 &&
            dedicatedMelee.Sha256 == "4fb619ade4115a010b55dec292211eeb7708c2f2c2ab841a3502e5537e71e51b" &&
            dedicatedMelee.ContentHash == "0331ca02ccff2e5a9aa6149cabcebc764a2c9eb97e7654506c6777e99315bade" &&
            dedicatedMelee.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/dedicated-melee-slot-1.5.2-clonedivers.18.zip",
            "Dedicated Melee Slot is optional with the exact 1.5.2-clonedivers.18 F6 Drop Prep picker and SDK-20 release pins");
        check(swLoc.Name == "Star Wars Localization Bridge" && swLoc.Version == "0.2.26" && swLoc.Bytes == 507395 &&
            swLoc.Sha256 == "7bb26c27032662f103d978b50edda670f1ce705ba5e82c32da104f5b27e96227" &&
            swLoc.ContentHash == "7c185a80957513c90828e5ef78f50d845487cbd65df09cb667738602b954e026" &&
            swLoc.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/starwars-localization-0.2.26.zip" &&
            !swLoc.Source.Contains("Private 2.5 candidate", StringComparison.Ordinal),
            "Star Wars Localization Bridge is optional with the exact 0.2.26 enemy, outpost, ship and Empire r72 Armory label pins");
        check(chaos.Name == "Chaos Invasions" && chaos.Version == "0.5.108" && chaos.Bytes == 356388 &&
            chaos.Sha256 == "7d3fc3466fc97e90fd7fac8bf6abb6ccabfaf07c874cb6a15e94e2ee1815ab1f" &&
            chaos.ContentHash == "b3ad5e8c289d1f01de1c8dc7fa37a4ae10d27b97fbd8af620b696e14015d9941" &&
            chaos.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/chaos-invasions-0.5.108.zip",
            "Chaos Invasions is optional with the exact 0.5.108 co-op migration, ship-return teardown, Tactical Radio volume and D12 patrol pins");
        check(doubled.Name == "Doubled Stratagems" && doubled.Optional && doubled.Version == "0.2.1" && doubled.Bytes == 43542 &&
            doubled.Sha256 == "b9c6c5d2e313cf651105d74461593388defbb094f3fa281eb6561742d1f214e7" &&
            doubled.ContentHash == "b8dc94dff86aee4e972c9579032460ff2bbcc61bd2187706b270bf785fd98a41" &&
            doubled.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/doubled-stratagems-0.2.1.zip" &&
            !doubled.Source.Contains("Private 2.5 candidate", StringComparison.Ordinal),
            "Doubled Stratagems 0.2.1 is optional and default-enabled in r34 with exact archive and content-hash pins");
        check(!corpseCleanup.Optional && corpseCleanup.Version == "1.0.6-clonedivers.22" && corpseCleanup.Bytes == 108003 &&
            corpseCleanup.Sha256 == "51ef6c807aabe60a2a2384c9c7055da37fb8c7d2baa00dd6c4fc57b0e3f8c756" &&
            corpseCleanup.ContentHash == "266aadc1a0543a8afc969434e1b05b34d08228562e8e0d6544c89fb53cc1ad99" &&
            corpseCleanup.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/faster-corpse-cleanup-1.0.6-clonedivers.22.zip" &&
            !vpm.Optional && vpm.Version == "0.2.1-clonedivers.5" && vpm.Bytes == 847473 &&
            vpm.Sha256 == "6a45bda5218560d0b528d96f22340fb210fd6ecfb806ad354cc9b684e3aa1c2a" &&
            vpm.ContentHash == "ff2b3de37d5b096005a6b2d86f19bffb76dbf72a69bf2dcc4254dc71caaabacd" &&
            vpm.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-12/vpm-compat-0.2.1-clonedivers.5.zip" &&
            !heavySeaf.Optional && heavySeaf.Version == "1.2.0-clonedivers.49" && heavySeaf.Bytes == 235627 &&
            heavySeaf.Sha256 == "d7a2139a4d49d531e96aff2f938771e6d87577f3a92be4231536d9740eb14fab" &&
            heavySeaf.ContentHash == "b2953913eadcb5953c5d925b4baf04186ab6736ff69cacb40418518812b95d20" &&
            heavySeaf.Url == "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/Clonedivers-Heavy-SEAF-1.2.0-clonedivers.49.zip" &&
            !heavySeaf.Source.Contains("Private 2.5 candidate", StringComparison.Ordinal) &&
            !heavySeaf.Source.Contains("Distribution held", StringComparison.Ordinal),
            "Faster Corpse Cleanup (1.0.6-clonedivers.22), VPM Compat (0.2.1-clonedivers.5), and Heavy SEAF Presence (1.2.0-clonedivers.49) are required in r34");
        using (var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.CleanExit.json")!)
        using (var manifest = JsonDocument.Parse(stream))
            check(manifest.RootElement.GetProperty("id").GetString() == cleanExit.Id && manifest.RootElement.GetProperty("version").GetString() == "0.3.10" && cleanExit.Version == "0.3.10" &&
                !manifest.RootElement.GetProperty("gameplay").GetBoolean(), "Clean Exit declares gameplay false so the official runtime excludes it from co-op matching");
        using (var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.LegoCompactLeafWriter.json")!)
        using (var manifest = JsonDocument.Parse(stream))
            check(manifest.RootElement.GetProperty("id").GetString() == leafWriter.Id && manifest.RootElement.GetProperty("version").GetString() == "0.2.13" && leafWriter.Version == "0.2.13" &&
                !manifest.RootElement.GetProperty("gameplay").GetBoolean() && manifest.RootElement.GetProperty("coop").GetString() == "per-player",
                "LEGO Compact Leaf Writer declares 0.2.13, gameplay false and per-player co-op scope");
        using (var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.EmpireLegoYoda.json")!)
        using (var manifest = JsonDocument.Parse(stream))
            check(manifest.RootElement.GetProperty("id").GetString() == yoda.Id && manifest.RootElement.GetProperty("version").GetString() == "0.3.3" && yoda.Version == "0.3.3" &&
                !manifest.RootElement.GetProperty("gameplay").GetBoolean() && manifest.RootElement.GetProperty("coop").GetString() == "per-player",
                "Empire LEGO Yoda Death declares 0.3.3, gameplay false and per-player co-op scope");
        using (var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.EmpireTieSwitch.json")!)
        using (var manifest = JsonDocument.Parse(stream))
            check(manifest.RootElement.GetProperty("id").GetString() == tieSwitch.Id && manifest.RootElement.GetProperty("version").GetString() == "0.4.9" && tieSwitch.Version == "0.4.9" &&
                !manifest.RootElement.GetProperty("gameplay").GetBoolean() && manifest.RootElement.GetProperty("coop").GetString() == "per-player",
                "Empire per-attack TIE switch declares 0.4.9, gameplay false and per-player co-op scope");
        using (var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.DoubledStratagems.json")!)
        using (var manifest = JsonDocument.Parse(stream))
            check(manifest.RootElement.GetProperty("id").GetString() == doubled.Id && manifest.RootElement.GetProperty("version").GetString() == "0.2.1" && doubled.Version == "0.2.1" &&
                manifest.RootElement.GetProperty("gameplay").GetBoolean() &&
                manifest.RootElement.GetProperty("code").GetProperty("sdk").GetInt32() == 20,
                "Doubled Stratagems source 0.2.1 matches r31, gameplay true and SDK 20");
        using (var r8Stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Forge.Gameplay.json")!)
        {
            var r8Catalog = JsonSerializer.Deserialize<HellForgeGameplayCatalog>(r8Stream, HellForgePack.Json)!;
            var r8Atst = r8Catalog.Artifacts.Single(a => a.Id == HellForgePreset.EmpireAtstWriter);
            using (var atstStream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.EmpireAtstWriter.json")!)
            using (var atstManifest = JsonDocument.Parse(atstStream))
            {
                check(atstManifest.RootElement.GetProperty("id").GetString() == atst.Id &&
                    r8Atst.Version == "0.2.14" && atstManifest.RootElement.GetProperty("version").GetString() == "0.2.14" &&
                    !atstManifest.RootElement.GetProperty("gameplay").GetBoolean() &&
                    atstManifest.RootElement.GetProperty("coop").GetString() == "per-player",
                    "Empire AT-ST Writer source 0.2.14 matches r31, gameplay false and per-player co-op scope");
            }
            var r8Chaos = r8Catalog.Artifacts.Single(a => a.Id == HellForgePreset.ChaosInvasions);
            using var stream = typeof(GameplayInstallTests).Assembly.GetManifestResourceStream("Clonedivers.Tests.ChaosInvasions.json")!;
            using var manifest = JsonDocument.Parse(stream);
            check(manifest.RootElement.GetProperty("id").GetString() == chaos.Id &&
                r8Chaos.Version == "0.5.108" && manifest.RootElement.GetProperty("version").GetString() == "0.5.108" &&
                manifest.RootElement.GetProperty("gameplay").GetBoolean(),
                "Chaos Invasions source 0.5.108 matches r34 and declares gameplay true as a host-driven optional gameplay mod");
        }
        var clone = JsonSerializer.Deserialize<HellForgeGameplayCatalog>(JsonSerializer.Serialize(catalog, HellForgePack.Json), HellForgePack.Json)!;
        clone.Artifacts[clone.Artifacts.FindIndex(a => a.Id == yoda.Id)] = yoda with { Optional = false };
        try { clone.Validate(); check(false, "catalog validation must reject required-flagged optional mod"); }
        catch (InvalidDataException) { check(true, "catalog validation enforces HellForgePreset.Optional membership"); }
        foreach (var entry in new[] { "../escape.dll", "C:/escape.dll", "safe/../../escape.dll", "safe/entry.dll" })
        {
            var file = Path.Combine(root, Guid.NewGuid().ToString("N") + ".zip");
            using (var zip = ZipFile.Open(file, ZipArchiveMode.Create)) { using var writer = new StreamWriter(zip.CreateEntry(entry).Open()); writer.Write("fixture"); }
            var artifact = new GameplayArtifact("fixture", "fixture", "1", "https://example.invalid/fixture", new FileInfo(file).Length,
                Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(file))).ToLowerInvariant(), new string('a', 64), "fixture");
            var unsafePath = entry != "safe/entry.dll";
            try { await HellForgeGameplayCatalog.VerifyArchiveAsync(file, artifact); check(!unsafePath, "archive path is confined: " + entry); }
            catch (InvalidDataException) { check(unsafePath, "unsafe archive cannot reach the official importer: " + entry); }
            if (!unsafePath)
            {
                try { await HellForgeGameplayCatalog.VerifyArchiveAsync(file, artifact with { Sha256 = new string('b', 64) }); check(false, "wrong gameplay hash must fail"); }
                catch (InvalidDataException) { check(true, "size-correct wrong-hash gameplay artifacts fail before import"); }
            }
        }
        await RecordTests(root, check);
    }

    static async Task RecordTests(string root, Action<bool, string> check)
    {
        var install = Path.Combine(root, "gameplay-records", "HellForge"); Directory.CreateDirectory(Path.Combine(install, "mods"));
        var commands = new RecordingCommands(install);
        var client = new HellForgeClient(install, commands) { RequireCliQuiescent = () => { } };
        var record = client.PackIntentPath + ".gameplay.json"; Directory.CreateDirectory(Path.GetDirectoryName(record)!);
        var backup = Path.Combine(client.CacheRoot, "backups", "gameplay-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(backup);
        void Write(string catalog, string state, string? owner = null) => File.WriteAllText(record, JsonSerializer.Serialize(new {
            Root = owner ?? client.Root, Catalog = catalog, Backup = backup, SnapshotSha256 = new string('a', 64), State = state }));
        foreach (var revision in new[] { "build25480438-r1", "build25480438-r2", "build25480438-r3", "build25480438-r4", "build25480438-r5", "build25480438-r6", "build25480438-r7" })
        foreach (var state in new[] { "applied", "restored" })
        {
            Write(revision, state);
            var problem = client.InterruptedGameplayProblem(); await client.RecoverGameplayAsync();
            check(problem == null && File.Exists(record), "a completed " + state + " record from " + revision + " stays readable without blocking setup or recovery");
        }
        Write(HellForgeGameplayCatalog.Pinned.Id, "pending");
        check(client.InterruptedGameplayProblem()?.StartsWith("Gameplay setup was interrupted", StringComparison.Ordinal) == true, "a pending record from the pinned catalog still requires recovery");
        var unowned = File.ReadAllText(record);
        bool archived = false;
        try { await client.RecoverGameplayAsync(); }
        catch (InvalidOperationException e) { archived = e.Message.Contains(backup); }
        check(archived && client.InterruptedGameplayProblem() == null && commands.Calls.Count == 0 &&
              Directory.Exists(backup) && Directory.EnumerateFiles(Path.GetDirectoryName(record)!, "*.gameplay.json.retired-*")
                  .Any(path => File.ReadAllText(path) == unowned),
              "Recover preserves a same-catalog journal without ownership data for review and makes no CLI changes");
        Write(HellForgeGameplayCatalog.Pinned.Id, "applied", Path.Combine(root, "other"));
        check(client.InterruptedGameplayProblem()?.Contains("needs review") == true, "a record for another installation still needs review");
        foreach (var revision in new[] { "build25480438-r1", "build25480438-r2", "build25480438-r3", "build25480438-r4", "build25480438-r5", "build25480438-r6", "build25480438-r7" })
        {
            Write(revision, "pending");
            check(client.InterruptedGameplayProblem()?.StartsWith("Gameplay setup from an earlier launcher", StringComparison.Ordinal) == true, "a pending " + revision + " record names its own recovery path");
            try { await client.RecoverGameplayAsync(); check(false, "an earlier catalog's pending record must not report a restore"); }
            catch (InvalidOperationException error)
            {
                check(error.Message.Contains(backup) && !File.Exists(record) && Directory.Exists(backup) && Directory.EnumerateFiles(Path.GetDirectoryName(record)!, "*.gameplay.json.retired-*").Any() &&
                    client.InterruptedGameplayProblem() == null && commands.Calls.Count == 0, "recovering an earlier catalog's pending record retires it, keeps its backup and unblocks setup");
            }
        }
        // An interrupted upgrade carries the last successfully offered optional defaults.
        // Retiring its journal must neither re-offer removed mods nor hide newly added ones.
        var fake = new Fake050CliCommands(install);
        foreach (var legacy in new[] { false, true })
        {
            var original = JsonSerializer.Serialize(new
            {
                Root = client.Root, Catalog = legacy ? "build25480438-r16" : "build25480438-r22",
                Backup = backup, SnapshotSha256 = new string('a', 64), State = "pending",
                OptionalDefaultsApplied = legacy, OptionalDefaults = legacy ? null : new[] { HellForgePreset.CleanExit },
                PriorCatalog = legacy ? null : "build25480438-r3"
            });
            File.WriteAllText(record, original);
            try { await client.RecoverGameplayAsync(); check(false, "retiring an interrupted upgrade cannot claim a restore"); }
            catch (InvalidOperationException error) { check(error.Message.Contains(backup), "retirement identifies the preserved backup"); }
            var restarted = new HellForgeClient(install, fake) { RequireCliQuiescent = () => { } };
            var offered = (await restarted.MissingGameplayAsync()).Where(a => a.Optional).Select(a => a.Id).ToHashSet();
            var expected = HellForgeGameplayCatalog.Pinned.Artifacts.Where(a => a.Optional &&
                (legacy ? a.Id is HellForgePreset.TitanfallWalkerHud or HellForgePreset.DoubledStratagems : a.Id != HellForgePreset.CleanExit)).Select(a => a.Id);
            check(offered.SetEquals(expected), $"retired upgrade preserves removed defaults and offers new ones on restart (legacy={legacy})");
            check(restarted.InterruptedGameplayProblem() == null && Directory.Exists(backup) &&
                Directory.EnumerateFiles(Path.GetDirectoryName(record)!, "*.gameplay.json.retired-*").Any(path => File.ReadAllText(path) == original),
                "retiring an upgrade keeps its exact pending record and backup without blocking setup");
        }
        // Restrict upgrades to versions that were actually selected in a prior r23
        // catalog. Other private builds and disabled opt-outs belong to the player.
        var repair = new HellForgeClient(install, fake) { RequireCliQuiescent = () => { } };
        foreach (var (id, retired, privateVersion) in new[]
        {
            (HellForgePreset.LegoCompactLeafWriter, new[] { "0.2.5", "0.2.10", "0.2.11" }, "0.2.9"),
            (HellForgePreset.EmpireCameraPullback, new[] { "0.1.10" }, "0.1.99"),
            (HellForgePreset.EmpireTieSwitch, new[] { "0.4.3", "0.4.4" }, "0.4.99"),
            (HellForgePreset.TitanfallWalkerHud, new[] { "0.1.9", "0.1.10" }, "0.1.99"),
            (HellForgePreset.EmpireAtstWriter, new[] { "0.2.8", "0.2.9", "0.2.10" }, "0.2.99"),
            (HellForgePreset.StarWarsLocalization, new[] { "0.2.9", "0.2.11", "0.2.12", "0.2.13", "0.2.14", "0.2.15", "0.2.16", "0.2.17", "0.2.18" }, "0.2.10"),
            (HellForgePreset.EmpireLegoYoda, new[] { "0.2.4", "0.2.5", "0.2.6", "0.2.7", "0.2.8", "0.3.0" }, "0.2.99"),
            (HellForgePreset.DoubledStratagems, new[] { "0.1.0", "0.1.1", "0.1.2" }, "0.1.99"),
            (HellForgePreset.DedicatedMeleeSlot, new[] { "1.5.2-clonedivers.11", "1.5.2-clonedivers.12", "1.5.2-clonedivers.13", "1.5.2-clonedivers.14" }, "1.5.2-clonedivers.99"),
            (HellForgePreset.ChaosInvasions, new[] { "0.5.66", "0.5.74", "0.5.75", "0.5.76", "0.5.77", "0.5.78", "0.5.79", "0.5.80", "0.5.81", "0.5.82", "0.5.83", "0.5.84", "0.5.85", "0.5.86", "0.5.87", "0.5.88", "0.5.89", "0.5.90", "0.5.91" }, "0.5.73")
        })
        {
            var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(item => item.Id == id);
            foreach (var version in retired.Append(privateVersion))
            foreach (var enabled in new[] { false, true })
            {
                Write(HellForgeGameplayCatalog.Pinned.Id, "applied");
                var dir = Path.Combine(install, "mods", id + "-" + version);
                Directory.CreateDirectory(dir);
                File.WriteAllText(Path.Combine(dir, "hellforge-mod.json"), JsonSerializer.Serialize(new { id, name = artifact.Name, version }));
                fake.Mods.Add(new(id, artifact.Name, enabled, dir, ["code"], version));
                var upgrades = (await repair.MissingGameplayAsync()).Where(mod => mod.Optional).Select(mod => mod.Id);
                check(upgrades.SequenceEqual(enabled && version != privateVersion ? new[] { id } : Array.Empty<string>()),
                    $"r24 honors the recorded default and opt-out for {id} {version} (enabled={enabled})");
                fake.Mods.RemoveAll(mod => mod.Id == id);
            }
        }
        // A compact legacy journal can fit while its indented replacement does not.
        var compact = JsonSerializer.Serialize(new
        {
            Root = client.Root, Catalog = "build25480438-r22", Backup = backup,
            SnapshotSha256 = new string('a', 64), State = "pending",
            OptionalDefaults = Enumerable.Range(0, 1100).Select(i => $"mod-{i:0000}").ToArray()
        });
        File.WriteAllText(record, compact);
        check(client.InterruptedGameplayProblem()?.StartsWith("Gameplay setup from an earlier launcher", StringComparison.Ordinal) == true,
            "compact recovery record fits the reader's limit");
        try { await client.RecoverGameplayAsync(); check(false, "oversized retirement must stop before replacing the pending record"); }
        catch (InvalidDataException error)
        {
            check(error.Message.Contains("oversized") && File.ReadAllText(record) == compact && Directory.Exists(backup),
                "an oversized rewrite leaves the readable pending journal and backup intact");
        }
        var zip = Path.Combine(backup, new string('b', 64) + ".zip");
        check(HellForgeClient.BackupHashSource(new(HellForgePreset.GuardDogs, "Smarter Guard Dogs", true, Path.Combine(install, "mods", "guard-dogs"), ["pack"]), zip) == zip &&
            HellForgeClient.BackupHashSource(new("local.operation-reroller", "Operation Reroller", true, Path.Combine(install, "mods", "reroller"), ["code"]), zip) == Path.Combine(install, "mods", "reroller"),
            "a folder-installed cosmetic pack's backup is attested by its ZIP, not by the CLI's unhashable pack folder");
        await PackArchiveNullRegressionTests(root, check);
    }

    internal static async Task PackArchiveNullRegressionTests(string root, Action<bool, string> check, bool retainArchives = false)
    {
        var catalog = HellForgeGameplayCatalog.Pinned;
        var originalArtifacts = catalog.Artifacts.ToList();
        var install = Path.Combine(root, "pack-archive-null-050", "HellForge");
        Directory.CreateDirectory(Path.Combine(install, "mods"));
        try
        {
            var cli = new Fake050CliCommands(install);
            var client = new HellForgeClient(install, cli) { RequireCliQuiescent = () => { } };
            Directory.CreateDirectory(client.GameplayCache);

            // Build deterministic fixture .zip archives for all 19 r18 artifacts, matching real 0.5.0-beta structure:
            // - pack.* archives hold manifest.json + option patch subfolders (no hellforge-mod.json)
            // - code/data mods hold hellforge-mod.json + payload
            for (int i = 0; i < catalog.Artifacts.Count; i++)
            {
                var orig = catalog.Artifacts[i];
                var tempPath = Path.Combine(client.GameplayCache, $"fixture-{i}.zip");
                using (var archive = ZipFile.Open(tempPath, ZipArchiveMode.Create))
                {
                    if (orig.Id.StartsWith("pack.", StringComparison.Ordinal))
                    {
                        var guid = orig.Id["pack.".Length..];
                        object[] opts = orig.Id == HellForgePreset.GuardDogs
                            ? [
                                new { Name = "Smarter Guard Dogs and Sentries", Include = new[] { "core" } },
                                new { Name = "Guard Dogs", Include = new[] { "core" } },
                                new { Name = "Sentries", Include = new[] { "core" } },
                                new { Name = "Intelligence", Include = new[] { "core" } },
                                new { Name = "Safety", Include = new[] { "core" } },
                                new { Name = "Sentry Safety", Include = new[] { "core" } },
                                new { Name = "SEAF Safety", Include = new[] { "core" } },
                                new { Name = "Targeting Laser", Include = new[] { "core" } },
                                new { Name = "Targeting Marker", Include = new[] { "core" } }
                            ]
                            : [new { Name = orig.Name, Include = new[] { "core" } }];
                        using (var w = new StreamWriter(archive.CreateEntry("manifest.json").Open()))
                            w.Write(JsonSerializer.Serialize(new { Version = 1, Guid = guid, Name = orig.Name, Options = opts }));
                        using (var w = new StreamWriter(archive.CreateEntry("core/0000000000000001.patch_0").Open()))
                            w.Write("clean-pack-payload:" + orig.Id);
                    }
                    else
                    {
                        using (var w = new StreamWriter(archive.CreateEntry("hellforge-mod.json").Open()))
                            w.Write(JsonSerializer.Serialize(new { id = orig.Id, name = orig.Name, version = orig.Version, gameplay = orig.Id is HellForgePreset.ChaosInvasions or HellForgePreset.DoubledStratagems }));
                        using (var w = new StreamWriter(archive.CreateEntry("payload.bin").Open()))
                            w.Write("clean-mod-payload:" + orig.Id + ":" + orig.Version);
                    }
                }
                var bytes = File.ReadAllBytes(tempPath);
                var sha = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
                var contentHashJson = await cli.RunAsync(["mod-hash", "--mod", tempPath]);
                var contentHash = contentHashJson.GetProperty("hash").GetString()!;
                var updated = orig with { Bytes = bytes.Length, Sha256 = sha, ContentHash = contentHash };
                File.Move(tempPath, Path.Combine(client.GameplayCache, updated.FileName), overwrite: true);
                catalog.Artifacts[i] = updated;
            }

            // Sibling installations share the staged fixtures but have independent journals.
            if (!retainArchives)
            {
                await LostModAddAckAsync(client, check);
                foreach (bool legacy in new[] { false, true })
                {
                    await InterruptedImportAsync(client, legacy, check);
                    await LostLoaderSwitchAckAsync(Path.GetDirectoryName(install)!, legacy, check);
                }
            }

            cli.FailNextModPack = true;
            bool freshRestored = false;
            try { await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
            catch (IOException e) { freshRestored = e.Message.Contains("previous mod selection was restored"); }
            var removals = cli.Calls.Where(c => c[0] == "mod-remove").ToList();
            check(freshRestored && cli.Mods.Count == 3 && client.InterruptedGameplayProblem() == null &&
                removals.Count == catalog.Artifacts.Count && removals[^1][2] == HellForgePreset.BingusSharedLoader,
                "Fresh rollback keeps Bingus installed until all dependent Lua mods have been removed");

            // 1. Fresh InstallGameplayAsync on 0.5.0-beta where pack.* imports unpack to folders with archive: null
            await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire");
            var installedMods = await client.ModsAsync();
            var packMods = installedMods.Mods.Where(m => m.Id.StartsWith("pack.", StringComparison.Ordinal)).ToList();
            bool directFolderHashThrows = false;
            try { await cli.RunAsync(["mod-hash", "--mod", packMods[0].Folder]); }
            catch (IOException) { directFolderHashThrows = true; }

            var tempHashDir = Path.Combine(client.CacheRoot, "temp");
            bool noTempZipLeak = !Directory.Exists(tempHashDir) || !Directory.EnumerateFiles(tempHashDir, "*.zip").Any();
            var missingAfterInstall = await client.MissingGameplayAsync("empire");
            check(packMods.Count == 2 && packMods.All(m => m.Archive == null) && directFolderHashThrows &&
                missingAfterInstall.Count == 0 && noTempZipLeak,
                "InstallGameplayAsync and MissingGameplayAsync verify both archive:null pack.* folders via ephemeral temp zips with 0 leaked temp files while non-zip pack.* mod-hash throws IOException (#47)");

            await CandidateUpgradeAsync(client, cli, check);

            if (retainArchives)
                foreach (var pack in packMods)
                {
                    var artifact = catalog.Artifacts.Single(a => a.Id == pack.Id);
                    var retained = Path.Combine(install, "mods", artifact.FileName);
                    File.Copy(Path.Combine(client.GameplayCache, artifact.FileName), retained);
                    cli.Mods[cli.Mods.FindIndex(m => m.Id == pack.Id)] = pack with { Archive = retained };
                }

            // 2. Unpacked pack.* corruption is detected when archive is null and Rollback (RestoreGameplayAsync) succeeds when snapshot.Backups holds pack.* mods!
            var guardDogsMod = installedMods.Mods.Single(m => m.Id == HellForgePreset.GuardDogs);
            var seafPatch = Path.Combine(guardDogsMod.Folder, "core", "0000000000000001.patch_0");
            File.WriteAllText(seafPatch, "drifted-pack-payload-before-upgrade");
            var missingDrifted = await client.MissingGameplayAsync("empire");
            check(missingDrifted.Count == 1 && missingDrifted[0].Id == HellForgePreset.GuardDogs,
                "MissingGameplayAsync detects changed files inside an archive:null pack.* folder");

            // A second Mods window can change the order, an option or unpacked
            // bytes while our own launcher lock is held. Stop before the first import.
            var existingIntent = client.PackIntentPath + ".gameplay.json";
            var priorReceipt = File.ReadAllBytes(existingIntent);
            var settings = Path.Combine(install, "mods", "hellforge-mods.json");
            var originalSettings = File.ReadAllBytes(settings);
            var originalMods = cli.Mods.ToArray();
            var originalPatch = File.ReadAllBytes(seafPatch);
            foreach (var edit in new[] { "order", "enabled", "share", "payload", "backup" })
            {
                var imports = cli.Imports;
                var changed = false;
                cli.AfterBackupHash = archive =>
                {
                    changed = true;
                    if (edit == "order") cli.Mods.Reverse();
                    if (edit == "enabled") cli.Mods[0] = cli.Mods[0] with { Enabled = !cli.Mods[0].Enabled };
                    if (edit == "share") File.WriteAllText(settings, "{\"format\":1,\"share\":true}");
                    if (edit == "payload")
                    {
                        var stamp = File.GetLastWriteTimeUtc(seafPatch);
                        var replacement = originalPatch.ToArray();
                        replacement[0] ^= 1;
                        File.WriteAllBytes(seafPatch, replacement);
                        File.SetLastWriteTimeUtc(seafPatch, stamp);
                    }
                    if (edit == "backup") File.AppendAllText(archive, "changed");
                };
                var refused = false;
                try { await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
                catch (InvalidOperationException ex) when (ex.Message.Contains("changed while", StringComparison.Ordinal)) { refused = true; }
                check(changed && refused && cli.Imports == imports && client.InterruptedGameplayProblem() == null &&
                    File.ReadAllBytes(existingIntent).SequenceEqual(priorReceipt) &&
                    (edit != "order" || cli.Mods.SequenceEqual(originalMods.Reverse())) &&
                    (edit != "enabled" || cli.Mods[0].Enabled != originalMods[0].Enabled) &&
                    (edit != "share" || File.ReadAllText(settings).Contains("\"share\":true", StringComparison.Ordinal)) &&
                    (edit != "payload" || !File.ReadAllBytes(seafPatch).SequenceEqual(originalPatch)),
                    $"gameplay preflight preserves concurrent {edit} changes before import (retained archives={retainArchives})");
                cli.Mods.Clear();
                cli.Mods.AddRange(originalMods);
                File.WriteAllBytes(settings, originalSettings);
                File.WriteAllBytes(seafPatch, originalPatch);
            }

            cli.FailNextModPack = true;
            bool rolledBackCleanly = false;
            try { await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
            catch (IOException ex) when (ex.Message.Contains("previous mod selection was restored", StringComparison.Ordinal)) { rolledBackCleanly = true; }
            check(rolledBackCleanly && client.InterruptedGameplayProblem() == null &&
                File.ReadAllText(seafPatch) == "drifted-pack-payload-before-upgrade",
                "RestoreGameplayAsync preserves prior unpacked bytes after failed repair (retained archives=" + retainArchives + ")");

            // 3. Wedged State = "pending" recovery (RecoverGameplayAsync) when snapshot.Backups holds archive:null pack.* mods!
            bool lostAck = false;
            try { await InterruptAfterImports(install, cli).InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
            catch (HellForgeCommandOutcomeUnknownException) { lostAck = true; }
            check(lostAck && client.InterruptedGameplayProblem() != null,
                "interrupted pack.* repair leaves State = pending for RecoverGameplayAsync");

            var freshRecoveryClient = new HellForgeClient(install, cli) { RequireCliQuiescent = () => { } };
            await freshRecoveryClient.RecoverGameplayAsync();
            check(freshRecoveryClient.InterruptedGameplayProblem() == null &&
                File.ReadAllText(seafPatch) == "drifted-pack-payload-before-upgrade",
                "RecoverGameplayAsync cleanly recovers an installation wedged in State = pending with archive:null pack.* backups (#47)");

            // 4. Subsequent retry repairs Guard Dogs back to clean pinned hash with 0 missing artifacts
            await freshRecoveryClient.InstallGameplayAsync(freshRecoveryClient.GameplayCache, activeMode: "empire");
            check((await freshRecoveryClient.MissingGameplayAsync("empire")).Count == 0 &&
                File.ReadAllText(seafPatch) == "clean-pack-payload:" + HellForgePreset.GuardDogs,
                "subsequent InstallGameplayAsync after RecoverGameplayAsync repairs archive:null pack.* content cleanly");

            // 5. Upgrading a 2.4.0 (build25480438-r23) installation with legacy OptionalDefaults == null and State == "applied"
            // still reports clonedivers.doubled-stratagems in MissingGameplayAsync, installs and enables 0.1.3 once, and preserves prior r23 opt-outs.
            cli.Mods.RemoveAll(m => m.Id is HellForgePreset.DoubledStratagems or HellForgePreset.CleanExit);
            var r23Backup = Path.Combine(freshRecoveryClient.CacheRoot, "backups", "gameplay-r23-applied");
            Directory.CreateDirectory(r23Backup);
            File.WriteAllText(freshRecoveryClient.PackIntentPath + ".gameplay.json", JsonSerializer.Serialize(new
            {
                Root = freshRecoveryClient.Root,
                Catalog = "build25480438-r23",
                Backup = r23Backup,
                SnapshotSha256 = new string('a', 64),
                State = "applied",
                OptionalDefaultsApplied = true,
                OptionalDefaults = (string[]?)null
            }));
            var r23UpgradeMissing = await freshRecoveryClient.MissingGameplayAsync("empire");
            check(r23UpgradeMissing.Select(a => a.Id).SequenceEqual([HellForgePreset.DoubledStratagems]),
                "an applied build25480438-r23 intent with OptionalDefaults == null still reports clonedivers.doubled-stratagems in MissingGameplayAsync while preserving prior r23 opt-outs");
            await freshRecoveryClient.InstallGameplayAsync(freshRecoveryClient.GameplayCache, activeMode: "empire");
            check(cli.Mods.Single(m => m.Id == HellForgePreset.DoubledStratagems) is { Enabled: true, Version: "0.2.1" } &&
                cli.Mods.All(m => m.Id != HellForgePreset.CleanExit) &&
                (await freshRecoveryClient.MissingGameplayAsync("empire")).Count == 0,
                "r23 -> r31 upgrade installs and enables Doubled Stratagems 0.2.1 once while keeping removed r23 Clean Exit opted out");
            cli.Mods.RemoveAll(m => m.Id == HellForgePreset.DoubledStratagems);
            check((await freshRecoveryClient.MissingGameplayAsync("empire")).Count == 0,
                "once offered on r31, removing Doubled Stratagems 0.2.1 is respected as an opt-out without reinstalling");

            // Legacy receipts recorded the offer without listing each optional default.
            var chaos = cli.Mods.FindIndex(m => m.Id == HellForgePreset.ChaosInvasions);
            cli.Mods[chaos] = cli.Mods[chaos] with { Enabled = false };
            foreach (var revision in new[] { "r25", "r26", "r27", "r28", "r29", "r30" })
            {
                File.WriteAllText(existingIntent, JsonSerializer.Serialize(new
                {
                    Root = freshRecoveryClient.Root,
                    Catalog = $"build25480438-{revision}",
                    Backup = r23Backup,
                    SnapshotSha256 = new string('a', 64),
                    State = "applied",
                    OptionalDefaults = (string[]?)null
                }));
                var missing = await freshRecoveryClient.MissingGameplayAsync("empire");
                await freshRecoveryClient.InstallGameplayAsync(freshRecoveryClient.GameplayCache, activeMode: "empire");
                check(missing.Count == 0 &&
                    cli.Mods.All(m => m.Id is not (HellForgePreset.DoubledStratagems or HellForgePreset.CleanExit)) &&
                    !cli.Mods.Single(m => m.Id == HellForgePreset.ChaosInvasions).Enabled &&
                    cli.Mods.Single(m => m.Id == HellForgePreset.DedicatedMeleeSlot).Enabled,
                    $"legacy applied {revision} preserves removed Doubled Stratagems and Clean Exit, disabled Chaos and enabled Melee");
            }

            // 6. InstallGameplayAsync automatically disables enabled standalone Smarter SEAF 1.0.4 via mod-switch --on no,
            // and RestoreGameplayAsync rollback re-enables it if configuration fails mid-transaction.
            var smarterDir = Path.Combine(install, "mods", HellForgePreset.SmarterSeaf);
            Directory.CreateDirectory(Path.Combine(smarterDir, "core"));
            File.WriteAllText(Path.Combine(smarterDir, "manifest.json"),
                JsonSerializer.Serialize(new { Version = 1, Guid = HellForgePreset.SmarterSeaf["pack.".Length..], Name = "Smarter SEAF 1.0.4", Options = new[] { new { Name = "Smarter SEAF", Include = new[] { "core" } } } }));
            File.WriteAllText(Path.Combine(smarterDir, "core", "0000000000000002.patch_0"), "smarter-seaf-1.0.4");
            cli.Mods.Add(new(HellForgePreset.SmarterSeaf, "Smarter SEAF 1.0.4", true, smarterDir, ["pack"], "", [new HellForgeOption("Smarter SEAF", true)], Archive: null));

            cli.Calls.Clear();
            cli.FailNextModPack = true;
            bool smarterRolledBack = false;
            try { await freshRecoveryClient.InstallGameplayAsync(freshRecoveryClient.GameplayCache, activeMode: "empire"); }
            catch (IOException ex) when (ex.Message.Contains("previous mod selection was restored", StringComparison.Ordinal)) { smarterRolledBack = true; }
            check(smarterRolledBack &&
                cli.Calls.Any(c => c.SequenceEqual(["mod-switch", "--id", HellForgePreset.SmarterSeaf, "--on", "no"])) &&
                cli.Mods.Single(m => m.Id == HellForgePreset.SmarterSeaf).Enabled,
                "failed InstallGameplayAsync disables Smarter SEAF 1.0.4 during configuration and rollback re-enables it");

            cli.Calls.Clear();
            await freshRecoveryClient.InstallGameplayAsync(freshRecoveryClient.GameplayCache, activeMode: "empire");
            check(cli.Calls.Any(c => c.SequenceEqual(["mod-switch", "--id", HellForgePreset.SmarterSeaf, "--on", "no"])) &&
                !cli.Mods.Single(m => m.Id == HellForgePreset.SmarterSeaf).Enabled &&
                HellForgePreset.Problem(await freshRecoveryClient.ModsAsync(), checkOrder: true) == null,
                "InstallGameplayAsync automatically disables superseded Smarter SEAF 1.0.4 via mod-switch --on no");

            await GameplayOrderRollbackAsync(freshRecoveryClient, cli, check);
            await LostConfigurationAckAsync(freshRecoveryClient, cli, check);
            await ConcurrentCompanionRepairAsync(freshRecoveryClient, cli,
                installedMods.Mods.Single(m => m.Id == HellForgePreset.CleanExit), check);
            await DivergedGameplayImportAsync(freshRecoveryClient, cli, check);
        }
        finally
        {
            catalog.Artifacts.Clear();
            catalog.Artifacts.AddRange(originalArtifacts);
        }
    }

    static async Task CandidateUpgradeAsync(HellForgeClient client, Fake050CliCommands cli, Action<bool, string> check)
    {
        var path = client.PackIntentPath + ".gameplay.json";
        var receipt = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(path))!;
        var selection = HellForgePack.PinnedSelection("empire", "full");
        var packId = HellForgePack.PackId(selection.Mode);
        cli.Mods.Add(new(packId, "EmpireDivers", true, Path.Combine(client.Root, "mods", packId), ["pack"]));
        var index = cli.Mods.FindIndex(m => m.Id == HellForgePreset.ChaosInvasions);
        var chaos = cli.Mods[index];
        foreach (var (revision, version) in new[]
        {
            ("build25480438-r28", "0.5.101"), ("build25480438-r29", "0.5.102"),
            ("build25480438-r30", "0.5.102"), ("build25480438-r30", "0.5.103"),
            ("build25480438-r30", "0.5.104"), (HellForgeGameplayCatalog.Pinned.Id, "0.5.102")
        })
        {
            receipt["Catalog"] = revision;
            File.WriteAllText(path, receipt.ToJsonString());
            cli.Mods[index] = chaos with { Version = version, Enabled = false };
            check((await client.MissingGameplayAsync()).Count == 0, $"{revision} preserves disabled Chaos {version}");
            cli.Mods.RemoveAt(index);
            check((await client.MissingGameplayAsync()).Count == 0, $"{revision} preserves removed Chaos");
            cli.Mods.Insert(index, chaos with { Version = version, Enabled = true });
            check(await client.MissingGameplayAsync() is [{ Id: HellForgePreset.ChaosInvasions, Version: "0.5.108" }],
                $"{revision} selects only the enabled Chaos {version} upgrade with every other artifact at r34");
            cli.Calls.Clear();
            bool refused = false;
            try { await client.PlayAsync(selection); }
            catch (InvalidDataException e) { refused = e.Message.Contains("Chaos Invasions is outdated or damaged"); }
            check(refused && cli.Calls.All(c => c[0] != "play"), $"{revision} blocks Chaos {version} before launching");
        }
        cli.Mods.RemoveAll(m => m.Id == packId);
        var imports = cli.Imports;
        await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire");
        check(cli.Imports == imports + 1 && cli.Mods.Single(m => m.Id == chaos.Id) is { Enabled: true, Version: "0.5.108" } &&
            (await client.MissingGameplayAsync()).Count == 0, "r34 setup upgrades only Chaos to 0.5.108 and verifies the result");

        // Two different r30 archives advertised Clean Exit 0.3.8. Check the installed bytes as well.
        receipt["Catalog"] = "build25480438-r30";
        File.WriteAllText(path, receipt.ToJsonString());
        var clean = cli.Mods.Single(m => m.Id == HellForgePreset.CleanExit);
        File.AppendAllText(Path.Combine(clean.Folder, "payload.bin"), "earlier build");
        check(await client.MissingGameplayAsync() is [{ Id: HellForgePreset.CleanExit, Version: "0.3.10" }],
            "r30 detects a stale Clean Exit build and selects 0.3.10");
        await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire");
        check(cli.Imports == imports + 2 && (await client.MissingGameplayAsync()).Count == 0,
            "r31 replaces the stale Clean Exit build and verifies the result");
    }

    static async Task GameplayOrderRollbackAsync(HellForgeClient client, Fake050CliCommands cli, Action<bool, string> check)
    {
        var original = cli.Mods.ToArray();
        foreach (bool externalEdit in new[] { false, true })
        {
            cli.Calls.Clear();
            var mods = cli.Mods;
            (mods[0], mods[1]) = (mods[1], mods[0]);
            int index = mods.FindIndex(m => m.Id == HellForgePreset.StarWarsLocalization);
            mods[index] = mods[index] with { Enabled = false };
            mods.Add(new("unrelated.one", "One", true, "one", []));
            mods.Add(new("unrelated.two", "Two", true, "two", []));
            mods.Add(new("zz.local.stats", "Local Stats", true, "stats", ["local-stats"]));
            cli.ApplyOrder(mods.Select(m => m.Id));
            var expected = mods.Select(m => m.Id).ToArray();
            cli.AfterOrderOnce = () =>
            {
                var journal = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(client.PackIntentPath + ".gameplay.json"))!;
                check(journal["Changes"]!["ReorderedByTx"]!.Deserialize<string[]>()!.SequenceEqual(mods.Select(m => m.Id)) &&
                    mods[0].Id == "zz.local.stats" && !mods.Select(m => m.Id).SequenceEqual(expected),
                    "Gameplay journal owns the effective grouped order before the CLI acknowledges mod-order");
                if (externalEdit)
                {
                    int a = mods.FindIndex(m => m.Id == "unrelated.one"), b = mods.FindIndex(m => m.Id == "unrelated.two");
                    (mods[a], mods[b]) = (mods[b], mods[a]);
                    expected = mods.Select(m => m.Id).ToArray();
                }
                throw new IOException("Simulated error after applying load order.");
            };
            bool restored = false;
            try { await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
            catch (IOException ex) { restored = ex.Message.Contains("previous mod selection was restored"); }
            check(restored && client.InterruptedGameplayProblem() == null &&
                !mods.Single(m => m.Id == HellForgePreset.StarWarsLocalization).Enabled &&
                mods.Select(m => m.Id).SequenceEqual(expected) &&
                cli.Calls.Count(c => c[0] == "mod-order") == (externalEdit ? 1 : 2) &&
                (externalEdit || cli.Calls.Last(c => c[0] == "mod-order")[2] == string.Join(",", expected)),
                externalEdit ? "Gameplay rollback preserves a later swap of two unrelated mods" :
                    "Gameplay rollback reverses its own order change when the applied sequence still matches");
            mods.Clear();
            mods.AddRange(original);
        }
    }

    static async Task LostModAddAckAsync(HellForgeClient fixture, Action<bool, string> check)
    {
        const string id = HellForgePreset.CleanExit;
        var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id);
        foreach (bool repair in new[] { true, false })
        {
            var root = Path.Combine(Path.GetDirectoryName(fixture.Root)!, $"lost-add-{repair}");
            var cli = new Fake050CliCommands(root);
            var file = Path.Combine(root, "mods", id, "payload.bin");
            if (repair)
            {
                await cli.RunAsync(["mod-add", "--file", Path.Combine(fixture.GameplayCache, artifact.FileName)]);
                File.WriteAllText(file, "previous same-version payload");
            }

            // After Bingus, either the old Clean Exit survives or a matching install appears before readback.
            int imports = cli.Imports;
            var fault = new LoseAcknowledgement(cli, args => args[0] == "mod-add" && cli.Imports == imports + 1, apply: !repair);
            var setup = new HellForgeClient(root, fault) { RequireCliQuiescent = () => { } };
            bool interrupted = false;
            try { await setup.InstallGameplayAsync(setup.GameplayCache); }
            catch (HellForgeCommandOutcomeUnknownException) { interrupted = true; }
            var journal = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(setup.PackIntentPath + ".gameplay.json"))!;
            var changes = journal["Changes"]!;
            check(interrupted && changes["PendingImport"]?.GetValue<string>() == id && changes["InstalledByTx"]![id] == null &&
                changes["InstalledByTx"]![HellForgePreset.BingusSharedLoader]?.GetValue<string>().Length == 64,
                $"Lost mod-add acknowledgement leaves Clean Exit unconfirmed (repair={repair})");

            if (repair) await cli.RunAsync(["mod-switch", "--id", id, "--on", "no"]);
            cli.Calls.Clear();
            var restart = new HellForgeClient(root, cli) { RequireCliQuiescent = () => { } };
            string? message = null;
            try { await restart.RecoverGameplayAsync(); } catch (InvalidOperationException e) { message = e.Message; }
            check(message?.Contains(journal["Backup"]!.GetValue<string>()) == true && message.Contains("Prepare again") &&
                restart.InterruptedGameplayProblem() == null && cli.Calls.All(c => c[0] is "status" or "mods" or "mod-hash") &&
                cli.Mods.SingleOrDefault(m => m.Id == id)?.Enabled == !repair &&
                File.ReadAllText(file) == (repair ? "previous same-version payload" : $"clean-mod-payload:{id}:{artifact.Version}") &&
                !(await restart.MissingGameplayAsync()).Contains(artifact),
                repair ? "Lost mod-add acknowledgement preserves a later opt-out of the same-version original" :
                    "Lost mod-add acknowledgement never authorizes removal of a matching pinned mod");
        }
    }

    static async Task InterruptedImportAsync(HellForgeClient fixture, bool legacy, Action<bool, string> check)
    {
        const string id = HellForgePreset.CleanExit;
        var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id);
        foreach (var state in new[] { "absent", "original", "exact", "changed", "switched", "removed", "unreadable" })
        {
            var root = Path.Combine(Path.GetDirectoryName(fixture.Root)!, $"interrupted-{state}-{legacy}");
            var cli = new Fake050CliCommands(root);
            var folder = Path.Combine(root, "mods", id);
            var file = Path.Combine(folder, "payload.bin");
            bool replacement = state is "original" or "changed" or "switched" or "removed";
            if (replacement)
            {
                await cli.RunAsync(["mod-add", "--file", Path.Combine(fixture.GameplayCache, artifact.FileName)]);
                File.WriteAllText(file, "previous payload");
            }

            // Bingus is confirmed first. Stop before the first catalog read after Clean Exit's successful mod-add.
            int imports = cli.Imports;
            var stop = new LoseAcknowledgement(cli, args => args[0] == "mods" && cli.Imports == imports + 2, apply: false);
            var setup = new HellForgeClient(root, stop) { RequireCliQuiescent = () => { } };
            bool interrupted = false;
            try { await setup.InstallGameplayAsync(setup.GameplayCache); }
            catch (HellForgeCommandOutcomeUnknownException) { interrupted = true; }
            var path = setup.PackIntentPath + ".gameplay.json";
            var journal = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(path))!;
            var changes = journal["Changes"]!;
            var installed = changes["InstalledByTx"]!;
            var backup = journal["Backup"]!.GetValue<string>();
            var archive = Path.Combine(backup, artifact.FileName);
            var saved = replacement ? File.ReadAllBytes(archive) : null;
            check(interrupted && cli.Calls[^1][0] == "mod-add" && File.ReadAllText(file).StartsWith("clean-mod-payload:") &&
                installed[HellForgePreset.BingusSharedLoader]?.GetValue<string>().Length == 64 &&
                changes["PendingImport"]?.GetValue<string>() == id && installed[id] == null,
                $"A successful mod-add without readback stays separate from confirmed imports ({state}, legacy={legacy})");
            if (legacy)
            {
                changes.AsObject().Remove("PendingImport");
                installed[id] = "";
                // An interrupted upgrade must keep previous opt-outs even when the journal is retired.
                journal["PriorCatalog"] = HellForgeGameplayCatalog.Pinned.Id;
                journal["OptionalDefaults"] = new System.Text.Json.Nodes.JsonArray(HellForgePreset.DoubledStratagems);
                File.WriteAllText(path, journal.ToJsonString());
            }
            var pending = File.ReadAllText(path);
            if (state is "absent" or "removed") await cli.RunAsync(["mod-remove", "--id", id]);
            if (state is "original" or "switched") File.WriteAllText(file, "previous payload");
            if (state == "switched") await cli.RunAsync(["mod-switch", "--id", id, "--on", "no"]);
            if (state == "changed") File.WriteAllText(file, "another window's payload");
            if (state == "unreadable") File.Delete(Path.Combine(folder, "hellforge-mod.json"));
            var payload = File.Exists(file) ? File.ReadAllText(file) : null;
            cli.Calls.Clear();
            var recovery = new HellForgeClient(root, cli) { RequireCliQuiescent = () => { } };
            string? message = null;
            try { await recovery.RecoverGameplayAsync(); }
            catch (Exception e) when (e is InvalidOperationException or InvalidDataException) { message = e.Message; }
            bool unchanged = (File.Exists(file) ? File.ReadAllText(file) : null) == payload &&
                (saved == null || File.ReadAllBytes(archive).SequenceEqual(saved));
            if (state is "absent" or "original")
                check(message == null && unchanged && recovery.InterruptedGameplayProblem() == null &&
                    cli.Calls.Where(c => c[0] is "mod-remove" or "mod-add").Single()
                        .SequenceEqual(["mod-remove", "--id", HellForgePreset.BingusSharedLoader]),
                    $"Restart leaves the {state} target alone and undoes only confirmed imports (legacy={legacy})");
            else
                check(message?.Contains(backup) == true && message.Contains("Prepare again") && unchanged &&
                    message.Contains("matches the preset") == (state == "exact") &&
                    (payload == null || cli.Calls.Any(c => c.SequenceEqual(["mod-hash", "--mod", folder]))) &&
                    recovery.InterruptedGameplayProblem() == null && cli.Calls.All(c => c[0] is "status" or "mods" or "mod-hash") &&
                    File.Exists(Path.Combine(backup, "before.json")) && !File.Exists(Path.Combine(backup, "outcome.json")) &&
                    Directory.EnumerateFiles(Path.GetDirectoryName(path)!, Path.GetFileName(path) + ".retired-*")
                        .Any(p => File.ReadAllText(p) == pending),
                    $"Restart preserves the {state} target, exact journal and backup for a safe replan (legacy={legacy})");
            var retry = new HellForgeClient(root, cli) { RequireCliQuiescent = () => { } };
            var missing = await retry.MissingGameplayAsync();
            check(retry.InterruptedGameplayProblem() == null && missing.Contains(artifact) == (state is not ("exact" or "switched")) &&
                missing.Any(a => a.Id == HellForgePreset.DoubledStratagems) == !legacy,
                $"Prepare replans from live content after a no-readback import ({state}, legacy={legacy})");
            if (state == "exact")
            {
                int before = cli.Imports;
                await retry.InstallGameplayAsync(retry.GameplayCache);
                check(cli.Imports == before + missing.Count && (await retry.MissingGameplayAsync()).Count == 0 &&
                    File.Exists(Path.Combine(backup, "before.json")),
                    $"Retry reuses the unconfirmed pinned import and completes setup with its backup intact (legacy={legacy})");
            }
        }
    }

    static async Task LostLoaderSwitchAckAsync(string parent, bool legacy, Action<bool, string> check)
    {
        const string id = HellForgePreset.BingusSharedLoader;
        var artifact = HellForgeGameplayCatalog.Pinned.Artifacts.Single(a => a.Id == id);
        foreach (bool applied in new[] { false, true })
        {
            var root = Path.Combine(parent, $"loader-switch-{applied}-{legacy}");
            var cli = new Fake050CliCommands(root);
            var fault = new LoseAcknowledgement(cli, args => args[0] == "mod-switch" && args[2] == id, applied);
            var setup = new HellForgeClient(root, fault) { RequireCliQuiescent = () => { } };
            await cli.RunAsync(["mod-add", "--file", Path.Combine(setup.GameplayCache, artifact.FileName)]);
            await cli.RunAsync(["mod-switch", "--id", id, "--on", "no"]);
            var file = Path.Combine(root, "mods", id, "core", "0000000000000001.patch_0");
            File.WriteAllText(file, "previous loader");
            bool interrupted = false;
            try { await setup.InstallGameplayAsync(setup.GameplayCache); }
            catch (HellForgeCommandOutcomeUnknownException) { interrupted = true; }
            var path = setup.PackIntentPath + ".gameplay.json";
            var journal = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(path))!;
            var changes = journal["Changes"]!;
            var index = cli.Mods.FindIndex(m => m.Id == id);
            var imported = cli.Mods[index];
            check(interrupted && imported.Enabled == applied && File.ReadAllText(file) == "clean-pack-payload:" + id &&
                changes["PendingInstalled"]?["Id"]?.GetValue<string>() == id && changes["SwitchedByTx"]![id]?.GetValue<bool>() == false,
                $"Replacement loader records its disabled state before switching (applied={applied}, legacy={legacy})");
            if (legacy)
            {
                changes.AsObject().Remove("PendingImport");
                changes["SwitchedByTx"]!.AsObject().Remove(id);
                File.WriteAllText(path, journal.ToJsonString());
            }
            cli.Calls.Clear();
            var recovery = new HellForgeClient(root, cli) { RequireCliQuiescent = () => { } };
            cli.Mods[index] = imported with { Name = "Edited elsewhere" };
            bool refused = false;
            try { await recovery.RecoverGameplayAsync(); } catch (InvalidDataException) { refused = true; }
            check(refused && recovery.InterruptedGameplayProblem() != null && cli.Calls.All(c => c[0] is "status" or "mods" or "mod-hash"),
                $"Interrupted loader switch refuses a third state (applied={applied}, legacy={legacy})");
            cli.Mods[index] = imported;
            if (legacy)
            {
                // Keep the live stamp valid but break the other half of the disabled-to-enabled pair.
                var broken = journal.DeepClone();
                if (applied) broken["Changes"]!["InstalledByTx"]![id] = new string('a', 64);
                else broken["Changes"]!["PendingInstalled"]!["Stamp"] = new string('a', 64);
                File.WriteAllText(path, broken.ToJsonString());
                // Even if someone has put the old payload back, the journal must not authorize a switch.
                if (applied) File.WriteAllText(file, "previous loader");
                refused = false;
                try { await recovery.RecoverGameplayAsync(); } catch (InvalidDataException) { refused = true; }
                check(refused && recovery.InterruptedGameplayProblem() != null && cli.Calls.All(c => c[0] is "status" or "mods" or "mod-hash"),
                    $"Legacy loader recovery requires both switch stamps (applied={applied})");
                if (applied) File.WriteAllText(file, "clean-pack-payload:" + id);
                File.WriteAllText(path, journal.ToJsonString());
            }
            if (legacy && applied)
            {
                var retry = new HellForgeClient(root, new LoseAcknowledgement(cli)) { RequireCliQuiescent = () => { } };
                bool lost = false;
                try { await retry.RecoverGameplayAsync(); } catch (HellForgeCommandOutcomeUnknownException) { lost = true; }
                var repaired = System.Text.Json.Nodes.JsonNode.Parse(File.ReadAllText(path))!;
                check(lost && repaired["Changes"]!["SwitchedByTx"]![id]?.GetValue<bool>() == false &&
                    File.ReadAllText(file) == "previous loader" && recovery.InterruptedGameplayProblem() != null,
                    "Legacy loader switch evidence survives a second interruption while restoring the old archive");
            }
            await new HellForgeClient(root, cli) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
            check(recovery.InterruptedGameplayProblem() == null && File.ReadAllText(file) == "previous loader" &&
                !cli.Mods.Single(m => m.Id == id).Enabled && cli.Calls.Count(c => c[0] == "mod-add") == 1 &&
                cli.Calls.All(c => c[0] != "mod-remove"),
                $"Restart restores the disabled replacement loader across a lost switch acknowledgement (applied={applied}, legacy={legacy})");
        }
    }

    static async Task LostConfigurationAckAsync(HellForgeClient client, Fake050CliCommands cli, Action<bool, string> check)
    {
        foreach (var (id, command) in new[] { (HellForgePreset.StarWarsLocalization, "mod-switch"), (HellForgePreset.GuardDogs, "mod-pack") })
        {
            cli.Mods.RemoveAll(m => m.Id == id);
            foreach (var applied in new[] { false, true })
            {
                cli.Calls.Clear();
                cli.DisableNewImport = command == "mod-switch";
                var fault = new LoseAcknowledgement(cli,
                    args => args[0] == command && args[2] == id && (command == "mod-switch" || args[4] == "Sentry Safety"), applied);
                var setup = new HellForgeClient(client.Root, fault) { RequireCliQuiescent = () => { } };
                bool interrupted = false;
                try { await setup.InstallGameplayAsync(setup.GameplayCache, activeMode: "empire"); }
                catch (HellForgeCommandOutcomeUnknownException) { interrupted = true; }
                cli.DisableNewImport = false;
                var recovery = new HellForgeClient(client.Root, cli) { RequireCliQuiescent = () => { } };
                var index = cli.Mods.FindIndex(m => m.Id == id);
                var imported = cli.Mods[index];
                check(interrupted && recovery.InterruptedGameplayProblem() != null &&
                    (command == "mod-switch" ? imported.Enabled : !imported.Options!.Single(o => o.Name == "Sentry Safety").On) == applied,
                    $"Interrupted {command} leaves an imported mod in the expected state (applied={applied})");
                cli.Mods[index] = imported with { Name = "Edited elsewhere" };
                bool refused = false;
                try { await recovery.RecoverGameplayAsync(); } catch (InvalidDataException) { refused = true; }
                check(refused && recovery.InterruptedGameplayProblem() != null && cli.Calls.All(c => c[0] != "mod-remove"),
                    $"Interrupted {command} refuses a third state (applied={applied})");
                cli.Mods[index] = imported;
                await recovery.RecoverGameplayAsync();
                check(recovery.InterruptedGameplayProblem() == null && cli.Mods.All(m => m.Id != id) &&
                    cli.Calls.Single(c => c[0] == "mod-remove")[2] == id,
                    $"Restart undoes only the owned import across lost {command} acknowledgement (applied={applied})");
            }
            await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire");
        }
    }

    static async Task ConcurrentCompanionRepairAsync(HellForgeClient client, Fake050CliCommands cli,
        HellForgeMod cleanExit, Action<bool, string> check)
    {
        int localization = cli.Mods.FindIndex(m => m.Id == HellForgePreset.StarWarsLocalization);
        int melee = cli.Mods.FindIndex(m => m.Id == HellForgePreset.DedicatedMeleeSlot);
        cli.Mods[localization] = cli.Mods[localization] with { Enabled = false };
        var settings = Path.Combine(client.Root, "mods", "hellforge-mods.json");
        cli.Calls.Clear();
        cli.FailNextModPack = true;
        cli.BeforePackFailure = () =>
        {
            cli.Mods[melee] = cli.Mods[melee] with { Enabled = false };
            cli.Mods.Insert(0, cleanExit);
            File.WriteAllText(settings, """{"format":1,"share":true,"external":true}""");
        };
        bool restored = false;
        try { await client.InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
        catch (IOException ex) { restored = ex.Message.Contains("previous mod selection was restored"); }
        check(restored && client.InterruptedGameplayProblem() == null &&
            cli.Calls.Any(c => c.SequenceEqual(["mod-switch", "--id", HellForgePreset.StarWarsLocalization, "--on", "yes"])) &&
            !cli.Mods.Single(m => m.Id == HellForgePreset.StarWarsLocalization).Enabled,
            "Failed companion repair reverses its own localization switch");
        check(cli.Mods[0] == cleanExit && Directory.Exists(cleanExit.Folder) &&
            cli.Calls.All(c => c[0] is not ("mod-remove" or "mod-order")),
            "Companion rollback keeps another window's Clean Exit installation and load order");
        check(!cli.Mods.Single(m => m.Id == HellForgePreset.DedicatedMeleeSlot).Enabled &&
            cli.Calls.All(c => c[0] != "mod-switch" || c[2] != HellForgePreset.DedicatedMeleeSlot) &&
            File.ReadAllText(settings) == """{"format":1,"share":true,"external":true}""",
            "Companion rollback preserves an unrelated disable and sharing edit");
    }

    static async Task DivergedGameplayImportAsync(HellForgeClient client, Fake050CliCommands cli, Action<bool, string> check)
    {
        const string id = HellForgePreset.StarWarsLocalization;
        cli.Mods.RemoveAll(m => m.Id == id);
        cli.ApplyOrder(cli.Mods.Select(m => m.Id)); // Regroup the previous fixture's externally inserted Clean Exit before import.
        cli.Calls.Clear();
        try { await InterruptAfterImports(client.Root, cli).InstallGameplayAsync(client.GameplayCache, activeMode: "empire"); }
        catch (HellForgeCommandOutcomeUnknownException) { }
        var installed = cli.Mods.Single(m => m.Id == id);
        var restarted = new HellForgeClient(client.Root, cli) { RequireCliQuiescent = () => { } };
        int index = cli.Mods.IndexOf(installed);
        cli.Mods[index] = installed with { Enabled = !installed.Enabled };
        bool changed = false;
        try { await restarted.RecoverGameplayAsync(); } catch (InvalidDataException) { changed = true; }
        check(changed && restarted.InterruptedGameplayProblem() != null && cli.Calls.All(c => c[0] != "mod-remove") &&
            cli.Mods[index].Enabled != installed.Enabled, "Restart recovery refuses to remove an import switched by another window");
        cli.Mods[index] = installed;
        var file = Path.Combine(installed.Folder, "payload.bin");
        var original = File.ReadAllBytes(file);
        File.WriteAllText(file, "external change");
        bool refused = false;
        try { await restarted.RecoverGameplayAsync(); } catch (InvalidDataException) { refused = true; }
        check(refused && restarted.InterruptedGameplayProblem() != null && cli.Calls.All(c => c[0] != "mod-remove") &&
            File.ReadAllText(file) == "external change", "Restart recovery refuses to remove a newly imported mod with changed bytes");
        if (!refused) return;
        File.WriteAllBytes(file, original);
        await restarted.RecoverGameplayAsync();
        check(restarted.InterruptedGameplayProblem() == null && cli.Mods.All(m => m.Id != id) &&
            cli.Calls.Where(c => c[0] == "mod-remove").Single().SequenceEqual(["mod-remove", "--id", id]),
            "Restart recovery removes only its own confirmed import after the conflict is resolved");

        using var cancel = new CancellationTokenSource();
        cli.Calls.Clear();
        cli.CancelAfterAdd = cancel;
        bool cancelled = false;
        try { await restarted.InstallGameplayAsync(restarted.GameplayCache, ct: cancel.Token, activeMode: "empire"); }
        catch (IOException e) { cancelled = e.InnerException is OperationCanceledException; }
        check(cancelled && restarted.InterruptedGameplayProblem() == null && cli.Mods.All(m => m.Id != id) &&
            cli.Calls.Where(c => c[0] == "mod-remove").Single().SequenceEqual(["mod-remove", "--id", id]),
            "Cancellation immediately after import preserves enough ownership evidence to undo only that import");
    }

    sealed class Fake050CliCommands : IHellForgeCommands
    {
        readonly string root;
        public List<HellForgeMod> Mods { get; } = [];
        public List<string[]> Calls { get; } = [];
        public bool FailNextModPack;
        public Action? BeforePackFailure;
        public Action? AfterOrderOnce;
        public CancellationTokenSource? CancelAfterAdd;
        public bool DisableNewImport;
        public int Imports;
        public Action<string>? AfterBackupHash;
        string? backupToCheck;

        public Fake050CliCommands(string root)
        {
            this.root = root;
            foreach (var (id, name, ver) in new[]
            {
                ("hellforge.editor", "HellForge Editor", "0.4.2"),
                (HellForgeClient.DifficultyId, "Hell Forge Difficulty", "0.16.1"),
                ("skyeshade.vanilla-plus", "Vanilla Plus", "")
            })
            {
                var dir = Path.Combine(root, "mods", id);
                Directory.CreateDirectory(dir);
                File.WriteAllText(Path.Combine(dir, "hellforge-mod.json"), JsonSerializer.Serialize(new { id, name, version = ver }));
                Mods.Add(new(id, name, true, dir, ["bundled", "code"], ver, Archive: null));
            }
        }

        static bool Cosmetic(string id) => id.StartsWith("pack.", StringComparison.Ordinal) ||
            HellForgePreset.IsModeCompanion(id) || id is HellForgePreset.CleanExit or HellForgePreset.DedicatedMeleeSlot;

        // HellForge.Core ModCatalog.Ordered places new rows first within each group.
        public void ApplyOrder(IEnumerable<string> ids)
        {
            var rank = ids.Select((id, i) => (id, i)).ToDictionary(x => x.id, x => x.i, StringComparer.Ordinal);
            var effective = Mods.OrderBy(m => Cosmetic(m.Id)).ThenBy(m => m.Id != "zz.local.stats")
                .ThenBy(m => rank.ContainsKey(m.Id)).ThenBy(m => rank.GetValueOrDefault(m.Id))
                .ThenBy(m => m.Id, StringComparer.Ordinal).ToArray();
            Mods.Clear();
            Mods.AddRange(effective);
        }

        static string ComputeModHashFromFolder(string folder, string id, string version)
        {
            var sb = new StringBuilder();
            sb.Append(id).Append('|').Append(version).Append('\n');
            foreach (var file in Directory.GetFiles(folder, "*", SearchOption.AllDirectories)
                .Select(f => (Full: f, Rel: Path.GetRelativePath(folder, f).Replace('\\', '/')))
                .Where(x => !x.Rel.Split('/').Any(p => p.StartsWith('.')))
                .OrderBy(x => x.Rel, StringComparer.Ordinal))
            {
                var fileSha = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(file.Full)));
                sb.Append(file.Rel).Append('|').Append(fileSha).Append('\n');
            }
            return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(sb.ToString()))).ToLowerInvariant();
        }

        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            Calls.Add(args.ToArray());
            object result;
            switch (args[0])
            {
                case "status":
                    if (backupToCheck != null && AfterBackupHash != null)
                    {
                        var invoke = AfterBackupHash;
                        AfterBackupHash = null;
                        invoke(backupToCheck);
                        backupToCheck = null;
                    }
                    result = new
                    {
                        install = root,
                        hellforge = HellForgeRelease.Version,
                        engine = HellForgeRelease.Engine,
                        modSdk = HellForgeRelease.Sdk,
                        gameBuild = HellForgePack.SupportedBuild,
                        networkBlock = "wfp",
                        ready = new { gameCopy = true, sessionRunner = true, linuxNamespace = false },
                        session = new { running = false, lastStatus = (string?)null, lastFailure = (string?)null, lastRun = (string?)null },
                        settings = new { multiplayer = true, localPlayFab = true, sandbox = true }
                    };
                    break;
                case "mods":
                    result = new
                    {
                        mods = Mods.Select(m => new
                        {
                            id = m.Id,
                            name = m.Name,
                            enabled = m.Enabled,
                            group = Cosmetic(m.Id) ? "cosmetic" : "gameplay",
                            folder = m.Folder,
                            archive = m.Archive,
                            tags = m.Tags,
                            version = m.Version,
                            options = m.Options?.Select(o => new { name = o.Name, on = o.On })
                        }),
                        problems = Mods.Any(m => m.Enabled && m.Tags.Contains("lua")) &&
                            !Mods.Any(m => m.Enabled && m.Id == HellForgePreset.BingusSharedLoader)
                            ? new[] { "Dedicated Melee Slot needs Bingus Shared Loader" } : Array.Empty<string>(),
                        modlist = "fixture"
                    };
                    break;
                case "mod-hash":
                {
                    var target = args[2];
                    if (AfterBackupHash != null && Path.GetFileName(Path.GetDirectoryName(target))?.StartsWith("gameplay-", StringComparison.Ordinal) == true)
                        backupToCheck = target;
                    if (!target.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                    {
                        var mf = Path.Combine(target, "hellforge-mod.json");
                        if (!File.Exists(mf)) throw new FileNotFoundException($"HellForge: Could not find file '{mf}'.");
                        using var doc = JsonDocument.Parse(File.ReadAllText(mf));
                        var id = doc.RootElement.GetProperty("id").GetString()!;
                        var ver = doc.RootElement.TryGetProperty("version", out var v) ? v.GetString() ?? "" : "";
                        result = new { hash = ComputeModHashFromFolder(target, id, ver) };
                        break;
                    }
                    var tempExtract = Path.Combine(Path.GetTempPath(), "fake050-mod-hash-" + Guid.NewGuid().ToString("N"));
                    try
                    {
                        ZipFile.ExtractToDirectory(target, tempExtract);
                        var mf = Path.Combine(tempExtract, "hellforge-mod.json");
                        if (File.Exists(mf))
                        {
                            using var doc = JsonDocument.Parse(File.ReadAllText(mf));
                            var id = doc.RootElement.GetProperty("id").GetString()!;
                            var ver = doc.RootElement.TryGetProperty("version", out var v) ? v.GetString() ?? "" : "";
                            result = new { hash = ComputeModHashFromFolder(tempExtract, id, ver) };
                        }
                        else
                        {
                            var packMf = Path.Combine(tempExtract, "manifest.json");
                            if (!File.Exists(packMf)) throw new InvalidDataException("Archive holds no mod.");
                            using var doc = JsonDocument.Parse(File.ReadAllText(packMf));
                            var id = "pack." + doc.RootElement.GetProperty("Guid").GetString()!;
                            result = new { hash = ComputeModHashFromFolder(tempExtract, id, "") };
                        }
                    }
                    finally { if (Directory.Exists(tempExtract)) Directory.Delete(tempExtract, true); }
                    break;
                }
                case "mod-add":
                {
                    Imports++;
                    var priorOrder = Mods.Select(m => m.Id).ToArray();
                    var zipPath = args[2];
                    var tempExtract = Path.Combine(Path.GetTempPath(), "fake050-mod-add-" + Guid.NewGuid().ToString("N"));
                    try
                    {
                        ZipFile.ExtractToDirectory(zipPath, tempExtract);
                        var mf = Path.Combine(tempExtract, "hellforge-mod.json");
                        if (File.Exists(mf))
                        {
                            using var doc = JsonDocument.Parse(File.ReadAllText(mf));
                            var id = doc.RootElement.GetProperty("id").GetString()!;
                            var name = doc.RootElement.GetProperty("name").GetString()!;
                            var ver = doc.RootElement.TryGetProperty("version", out var v) ? v.GetString() ?? "" : "";
                            var dest = Path.Combine(root, "mods", id);
                            if (Directory.Exists(dest)) Directory.Delete(dest, true);
                            ZipFile.ExtractToDirectory(zipPath, dest);
                            var prev = Mods.FirstOrDefault(m => m.Id == id);
                            var enabled = prev?.Enabled ?? !DisableNewImport;
                            Mods.RemoveAll(m => m.Id == id);
                            Mods.Add(new(id, name, enabled, dest, id == HellForgePreset.DedicatedMeleeSlot ? ["code", "lua"] : ["code"], ver, Archive: null));
                            result = new { id, installed = dest };
                        }
                        else
                        {
                            var packMf = Path.Combine(tempExtract, "manifest.json");
                            using var doc = JsonDocument.Parse(File.ReadAllText(packMf));
                            var id = "pack." + doc.RootElement.GetProperty("Guid").GetString()!;
                            var name = doc.RootElement.GetProperty("Name").GetString()!;
                            var opts = doc.RootElement.TryGetProperty("Options", out var optArr) && optArr.ValueKind == JsonValueKind.Array
                                ? optArr.EnumerateArray().Select(o => new HellForgeOption(o.GetProperty("Name").GetString()!, true)).ToArray()
                                : null;
                            var dest = Path.Combine(root, "mods", id);
                            if (Directory.Exists(dest)) Directory.Delete(dest, true);
                            ZipFile.ExtractToDirectory(zipPath, dest);
                            var prev = Mods.FirstOrDefault(m => m.Id == id);
                            var enabled = prev?.Enabled ?? true;
                            if (prev?.Options != null && opts != null)
                            {
                                var prevMap = prev.Options.ToDictionary(o => o.Name, o => o.On, StringComparer.Ordinal);
                                opts = opts.Select(o => prevMap.TryGetValue(o.Name, out var on) ? o with { On = on } : o).ToArray();
                            }
                            // Real 0.5.0-beta: pack.* zip is extracted to folder and deleted -> archive is null!
                            Mods.RemoveAll(m => m.Id == id);
                            Mods.Add(new(id, name, enabled, dest, ["pack"], "", opts, Archive: null));
                            result = new { id, installed = dest };
                        }
                    }
                    finally { if (Directory.Exists(tempExtract)) Directory.Delete(tempExtract, true); }
                    ApplyOrder(priorOrder);
                    CancelAfterAdd?.Cancel();
                    CancelAfterAdd = null;
                    break;
                }
                case "mod-remove":
                {
                    var rem = Mods.SingleOrDefault(m => m.Id == args[2]);
                    if (rem != null)
                    {
                        if (Directory.Exists(rem.Folder)) Directory.Delete(rem.Folder, true);
                        Mods.Remove(rem);
                    }
                    result = new { ok = true };
                    break;
                }
                case "mod-switch":
                {
                    var idx = Mods.FindIndex(m => m.Id == args[2]);
                    if (idx >= 0) Mods[idx] = Mods[idx] with { Enabled = args[4] == "yes" };
                    result = new { ok = true };
                    break;
                }
                case "mod-pack":
                {
                    if (FailNextModPack)
                    {
                        FailNextModPack = false;
                        BeforePackFailure?.Invoke();
                        BeforePackFailure = null;
                        throw new IOException("Simulated mod-pack configuration failure.");
                    }
                    var idx = Mods.FindIndex(m => m.Id == args[2]);
                    if (idx >= 0 && Mods[idx].Options is { } cur)
                    {
                        if (args[3] == "--all")
                            Mods[idx] = Mods[idx] with { Options = cur.Select(o => o with { On = args[4] == "yes" }).ToArray() };
                        else if (args[3] == "--option")
                            Mods[idx] = Mods[idx] with { Options = cur.Select(o => o.Name == args[4] ? o with { On = args[6] == "yes" } : o).ToArray() };
                    }
                    result = new { ok = true };
                    break;
                }
                case "mod-order":
                {
                    var order = args[2].Split(',', StringSplitOptions.RemoveEmptyEntries);
                    ApplyOrder(order);
                    var settings = Path.Combine(root, "mods", "hellforge-mods.json");
                    if (!File.Exists(settings)) File.WriteAllText(settings, """{"format":1,"share":true}""");
                    var afterOrder = AfterOrderOnce;
                    AfterOrderOnce = null;
                    afterOrder?.Invoke();
                    result = new { order = Mods.Select(m => m.Id) };
                    break;
                }
                default:
                    throw new InvalidOperationException("Unexpected Fake050CliCommands call: " + args[0]);
            }
            return Task.FromResult(JsonSerializer.SerializeToElement(result));
        }
    }

    sealed class RecordingCommands(string root) : IHellForgeCommands
    {
        public List<string[]> Calls { get; } = [];
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            Calls.Add(args.ToArray());
            throw new IOException("Fixture CLI cannot run " + args[0] + " for " + root);
        }
    }

    internal static void RequireIsolated(string root)
    {
        var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        var local = @"D:\CodexScratch\hellforge\windows-onboarding-20261104\real-bootstrap";
        var temporary = full.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetTempPath()) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)
            && Path.GetFileName(full).StartsWith("forge-gameplay-install-test-", StringComparison.Ordinal);
        if (!temporary && !(full.Equals(local, StringComparison.OrdinalIgnoreCase)
            || full.Equals(@"D:\CodexScratch\hellforge\forge-upgrade-20261105\probe-0.4.0", StringComparison.OrdinalIgnoreCase)
            || full.Equals(@"D:\ClaudeWork\hellforge-0.5-probe\gameplay-install-rehearsal-v23", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidOperationException("Real recovery trials require an explicitly isolated test installation.");
    }
    internal static async Task RealRecovery(string root)
    {
        RequireIsolated(root);
        Game.IsRunningCheck = () => false;
        var full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root));
        var official = new HellForgeCommands(full);
        var client = new HellForgeClient(full, official) { RequireCliQuiescent = () => { } };
        if (client.InterruptedGameplayProblem() != null) await client.RecoverGameplayAsync();
        var catalog = HellForgeGameplayCatalog.Pinned;
        var before = await client.ModsAsync();
        if (before.Mods.Any(m => !catalog.Order.Contains(m.Id))) throw new InvalidOperationException("Test root contains unrelated mods; no trial changes were made.");
        foreach (var artifact in catalog.Artifacts)
            await HellForgeGameplayCatalog.VerifyArchiveAsync(Path.Combine(client.GameplayCache, artifact.FileName), artifact);
        var profiles = Path.Combine(full, "profiles");
        if (!Directory.EnumerateFiles(profiles, "*", SearchOption.AllDirectories).Any())
            await File.WriteAllTextAsync(Path.Combine(profiles, "preset-test-sentinel.txt"), "Isolated preservation fixture; no account or rewards.");
        var profileFiles = Directory.EnumerateFiles(profiles, "*", SearchOption.AllDirectories)
            .ToDictionary(p => p, p => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))));
        // Only the known throwaway installation's catalog artifacts are removed.
        foreach (var mod in before.Mods.Where(m => catalog.Artifacts.Any(a => a.Id == m.Id)))
            await official.RunAsync(["mod-remove", "--id", mod.Id]);
        // Reset the isolated fixture's one-time defaults before testing a fresh install.
        var resetIntent = client.PackIntentPath + ".gameplay.json";
        if (File.Exists(resetIntent)) File.Delete(resetIntent);
        var clean = await client.ModsAsync();
        if (clean.Mods.Count != 3) throw new InvalidDataException("Clean fixture must contain exactly three official bundled mods.");
        var fault = new FailOnce(official);
        try { await new HellForgeClient(full, fault) { RequireCliQuiescent = () => { } }.InstallGameplayAsync(client.GameplayCache); throw new Exception("Injected failure did not happen."); }
        catch (IOException error) when (error.Message.Contains("previous mod selection was restored", StringComparison.Ordinal)) { }
        var restored = await client.ModsAsync();
        if (restored.Mods.Count != 3 || client.InterruptedGameplayProblem() != null || (await client.MissingGameplayAsync()).Count != catalog.Artifacts.Count)
            throw new InvalidDataException("Fresh-import rollback failed.");
        Console.WriteLine("PASS: actual failed preset installation restored all three bundled mods and cleared recovery");
        try { await InterruptAfterImports(full, official).InstallGameplayAsync(client.GameplayCache); throw new Exception("Lost acknowledgement was not injected."); }
        catch (HellForgeCommandOutcomeUnknownException) { }
        if (client.InterruptedGameplayProblem() == null) throw new InvalidDataException("An unknown configuration outcome did not preserve recovery intent.");
        var intentFile = client.PackIntentPath + ".gameplay.json";
        using (var intent = JsonDocument.Parse(File.ReadAllText(intentFile)))
        {
            var snapshotFile = Path.Combine(intent.RootElement.GetProperty("Backup").GetString()!, "before.json");
            var snapshotBytes = File.ReadAllBytes(snapshotFile);
            await File.WriteAllTextAsync(snapshotFile, "corrupted snapshot");
            try { await client.RecoverGameplayAsync(); throw new Exception("Corrupt recovery metadata was accepted."); }
            catch (InvalidDataException) { }
            if (client.InterruptedGameplayProblem() == null) throw new InvalidDataException("Invalid recovery metadata lost its pending state.");
            await File.WriteAllBytesAsync(snapshotFile, snapshotBytes);
        }
        await new HellForgeClient(full, official) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
        if ((await client.ModsAsync()).Mods.Count != 3 || client.InterruptedGameplayProblem() != null) throw new InvalidDataException("Restart recovery did not restore the clean fixture.");
        Console.WriteLine("PASS: actual lost configuration acknowledgement stays pending, rejects damaged backup metadata and recovers through a fresh client");

        var lostSwitch = new LoseAcknowledgement(official, args => args[0] == "mod-switch" && HellForgePreset.IsModeCompanion(args[2]));
        try
        {
            await new HellForgeClient(full, lostSwitch) { RequireCliQuiescent = () => { } }
                .InstallGameplayAsync(client.GameplayCache, activeMode: "regular");
            throw new InvalidDataException("Lost switch acknowledgement was not injected.");
        }
        catch (HellForgeCommandOutcomeUnknownException) { }
        if (client.InterruptedGameplayProblem() == null || !(await client.ModsAsync()).Mods.Any(m => HellForgePreset.IsModeCompanion(m.Id) && !m.Enabled))
            throw new InvalidDataException("The interrupted setup did not switch an imported companion.");
        await new HellForgeClient(full, official) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
        if (client.InterruptedGameplayProblem() != null || !(await client.ModsAsync()).Mods.Select(m => m.Id).SequenceEqual(clean.Mods.Select(m => m.Id)))
            throw new InvalidDataException("Lost switch acknowledgement stranded imported mods.");
        Console.WriteLine("PASS: actual lost mod-switch acknowledgement on a new companion recovers to the three bundled mods");

        await client.InstallGameplayAsync(client.GameplayCache);
        var postInstallMods = await client.ModsAsync();
        var expectedPacks = catalog.Artifacts.Count(a => a.Id.StartsWith("pack.", StringComparison.Ordinal));
        var installedPacks = postInstallMods.Mods.Where(m => m.Id.StartsWith("pack.", StringComparison.Ordinal)).ToList();
        if (expectedPacks != 2 || installedPacks.Count != expectedPacks || installedPacks.Any(m => m.Archive != null))
            throw new InvalidDataException($"Expected {expectedPacks} installed pack.* mods with archive: null on 0.5.0-beta (found {installedPacks.Count}).");
        if ((await client.MissingGameplayAsync()).Count != 0) throw new InvalidDataException("Actual retry left missing dependencies.");
        Console.WriteLine($"PASS: actual retry installed and verified all {catalog.Artifacts.Count} preset mods (including {expectedPacks} archive:null pack.* folders)");
        var settings = Path.Combine(full, "mods", "hellforge-mods.json"); var originalSettings = File.ReadAllBytes(settings);
        await client.InstallGameplayAsync(client.GameplayCache);
        if (!File.ReadAllBytes(settings).SequenceEqual(originalSettings)) throw new InvalidDataException("An already complete preset was rewritten.");
        Console.WriteLine("PASS: actual repeated setup is a no-op with byte-identical mod settings");

        var appliedOrder = postInstallMods.Mods.Select(m => m.Id).ToArray();
        var customOrder = appliedOrder.ToArray();
        int editor = Array.IndexOf(customOrder, "hellforge.editor"), difficulty = Array.IndexOf(customOrder, HellForgeClient.DifficultyId);
        (customOrder[editor], customOrder[difficulty]) = (customOrder[difficulty], customOrder[editor]);
        await official.RunAsync(["mod-order", "--ids", string.Join(",", customOrder)]);
        if (!(await client.ModsAsync()).Mods.Select(m => m.Id).SequenceEqual(customOrder))
            throw new InvalidDataException("The official CLI did not apply the custom order.");
        var lostOrder = new LoseAcknowledgement(official, args => args[0] == "mod-order");
        try
        {
            await new HellForgeClient(full, lostOrder) { RequireCliQuiescent = () => { } }.InstallGameplayAsync(client.GameplayCache);
            throw new InvalidDataException("Lost order acknowledgement was not injected.");
        }
        catch (HellForgeCommandOutcomeUnknownException) { }
        if (client.InterruptedGameplayProblem() == null || !(await client.ModsAsync()).Mods.Select(m => m.Id).SequenceEqual(appliedOrder))
            throw new InvalidDataException("The interrupted setup did not apply the grouped order.");
        await new HellForgeClient(full, official) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
        if (client.InterruptedGameplayProblem() != null || !(await client.ModsAsync()).Mods.Select(m => m.Id).SequenceEqual(customOrder))
            throw new InvalidDataException("Recovery did not restore the original grouped order.");
        Console.WriteLine("PASS: actual lost mod-order acknowledgement restores the previous order across gameplay and cosmetic groups");
        await client.InstallGameplayAsync(client.GameplayCache);

        // Prove #47 exact scenario on real 0.5.0-beta HellForge.Cli.exe:
        // When an existing pack.* mod (Smarter Guard Dogs & Sentries 5.2.0, archive: null) is backed up into snapshot.Backups,
        // BOTH RestoreGameplayAsync rollback AND wedged State="pending" RecoverGameplayAsync succeed!
        var guardDogs = postInstallMods.Mods.Single(m => m.Id == HellForgePreset.GuardDogs);
        var seafPayload = Directory.EnumerateFiles(guardDogs.Folder, "*", SearchOption.AllDirectories)
            .First(p => Path.GetFileName(p) != "manifest.json" && new FileInfo(p).Length > 0);
        if (!Path.GetFullPath(seafPayload).StartsWith(full + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Guard Dogs payload escaped isolated root.");
        var originalSeafBytes = await File.ReadAllBytesAsync(seafPayload);
        using (var output = new FileStream(seafPayload, FileMode.Append, FileAccess.Write)) output.WriteByte(0xfe);
        var driftedSeafBytes = await File.ReadAllBytesAsync(seafPayload);
        if ((await client.MissingGameplayAsync()).Count != 1) throw new InvalidDataException("Drifted Guard Dogs pack.* folder was not detected.");
        try { await new HellForgeClient(full, new FailOnce(official)) { RequireCliQuiescent = () => { } }.InstallGameplayAsync(client.GameplayCache); throw new Exception("Pack backup rollback failure did not happen."); }
        catch (IOException error) when (error.Message.Contains("previous mod selection was restored", StringComparison.Ordinal)) { }
        var restoredSeaf = (await client.ModsAsync()).Mods.Single(m => m.Id == HellForgePreset.GuardDogs);
        var restoredSeafPayload = Path.Combine(restoredSeaf.Folder, Path.GetRelativePath(guardDogs.Folder, seafPayload));
        if (client.InterruptedGameplayProblem() != null || !(await File.ReadAllBytesAsync(restoredSeafPayload)).SequenceEqual(driftedSeafBytes))
            throw new InvalidDataException("RestoreGameplayAsync failed to restore archive:null Guard Dogs backup.");
        Console.WriteLine("PASS: actual RestoreGameplayAsync rollback restored archive:null Guard Dogs 5.2.0 backup on 0.5.0-beta");

        try { await InterruptAfterImports(full, official).InstallGameplayAsync(client.GameplayCache); throw new Exception("Pack pending recovery injection did not happen."); }
        catch (HellForgeCommandOutcomeUnknownException) { }
        if (client.InterruptedGameplayProblem() == null) throw new InvalidDataException("Wedged State=pending was not recorded for Guard Dogs.");
        await new HellForgeClient(full, official) { RequireCliQuiescent = () => { } }.RecoverGameplayAsync();
        var recoveredSeaf = (await client.ModsAsync()).Mods.Single(m => m.Id == HellForgePreset.GuardDogs);
        var recoveredSeafPayload = Path.Combine(recoveredSeaf.Folder, Path.GetRelativePath(guardDogs.Folder, seafPayload));
        if (client.InterruptedGameplayProblem() != null || !(await File.ReadAllBytesAsync(recoveredSeafPayload)).SequenceEqual(driftedSeafBytes))
            throw new InvalidDataException("RecoverGameplayAsync failed from wedged State=pending with Guard Dogs in snapshot.Backups.");
        Console.WriteLine("PASS: actual RecoverGameplayAsync recovered wedged State=pending with archive:null Guard Dogs 5.2.0 in snapshot.Backups");

        await client.InstallGameplayAsync(client.GameplayCache);
        var repairedSeaf = (await client.ModsAsync()).Mods.Single(m => m.Id == HellForgePreset.GuardDogs);
        var repairedSeafPayload = Path.Combine(repairedSeaf.Folder, Path.GetRelativePath(guardDogs.Folder, seafPayload));
        if ((await client.MissingGameplayAsync()).Count != 0 || !(await File.ReadAllBytesAsync(repairedSeafPayload)).SequenceEqual(originalSeafBytes))
            throw new InvalidDataException("Guard Dogs repair after RecoverGameplayAsync did not restore clean bytes.");
        Console.WriteLine("PASS: actual InstallGameplayAsync after RecoverGameplayAsync repaired Guard Dogs 5.2.0 and verified 0 missing mods");

        var installed = (await client.ModsAsync()).Mods.Single(m => m.Id == "pack.612eaf70-d682-43c7-9efd-16dcc695f977");
        var payload = Directory.EnumerateFiles(installed.Folder, "*", SearchOption.AllDirectories).First(p => Path.GetFileName(p) != "manifest.json" && new FileInfo(p).Length > 0);
        if (!Path.GetFullPath(payload).StartsWith(full + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Test payload escaped isolated root.");
        using (var output = new FileStream(payload, FileMode.Append, FileAccess.Write)) output.WriteByte(0xff);
        if ((await client.MissingGameplayAsync()).Count != 1) throw new InvalidDataException("Changed unpacked data was not detected.");
        await client.InstallGameplayAsync(client.GameplayCache);
        if ((await client.MissingGameplayAsync()).Count != 0) throw new InvalidDataException("Official reimport reused the corrupt data cache.");
        Console.WriteLine("PASS: actual data-cache corruption is detected and repaired through official import into a fresh cache");
        foreach (var file in profileFiles)
            if (!File.Exists(file.Key) || Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(file.Key))) != file.Value) throw new InvalidDataException("Gameplay setup changed a profile file.");
        Console.WriteLine("PASS: actual profile file bytes survived failure, retry and repair");
    }

    sealed class FailOnce(IHellForgeCommands inner) : IHellForgeCommands
    {
        bool failed;
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            if (!failed && args[0] == "mod-pack") { failed = true; throw new IOException("Deliberate fixture configuration failure after imports."); }
            return inner.RunAsync(args, ct);
        }
    }
    // Rollback tests need acknowledged imports. Interrupt the first pack command after their readbacks.
    static HellForgeClient InterruptAfterImports(string root, IHellForgeCommands commands) =>
        new(root, new LoseAcknowledgement(commands, args => args[0] == "mod-pack")) { RequireCliQuiescent = () => { } };

    sealed class LoseAcknowledgement(IHellForgeCommands inner, Func<IReadOnlyList<string>, bool>? interrupt = null,
        bool apply = true) : IHellForgeCommands
    {
        bool failed;
        public async Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            if (!failed && (interrupt?.Invoke(args) ?? args[0] == "mod-add"))
            {
                failed = true;
                if (apply) await inner.RunAsync(args, ct);
                throw new HellForgeCommandOutcomeUnknownException("Fixture lost acknowledgement of " + args[0]);
            }
            return await inner.RunAsync(args, ct);
        }
    }
}

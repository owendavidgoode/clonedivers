using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Clonedivers.Tests;

static class WarbondTests
{
    const string Profile = """
        {"schemaVersion":1,"progression":{"experience":12345},"customization":{"items":[]},"inventory":{"items":[
        {"mixId":301,"amount":5,"isDiscovered":false},{"mixId":401,"amount":0,"isDiscovered":false},
        {"mixId":701,"amount":0,"isDiscovered":true},{"mixId":777,"amount":90,"isDiscovered":true}]}}
        """;
    const string Inventory = """
        {"items":[{"mixId":100,"amount":1,"isDiscovered":true},{"mixId":202,"amount":1,"isDiscovered":false},
        {"mixId":302,"amount":1,"isDiscovered":true},{"mixId":401,"amount":1,"isDiscovered":true},
        {"mixId":601,"amount":0,"isDiscovered":true},{"mixId":701,"amount":1,"isDiscovered":true}]}
        """;
    const string Data = """
        {"seasonPassDetails":{"free":{"id32":1929468580,"premiumTokenMixIds":[100]},
        "owned":{"id32":10,"premiumTokenMixIds":[201,202]},"held":{"id32":11,"premiumTokenMixIds":[301,302]},
        "zero":{"id32":12,"premiumTokenMixIds":[401]},"unowned":{"id32":13,"premiumTokenMixIds":[501]},
        "zeroOwned":{"id32":14,"premiumTokenMixIds":[601]},"zeroHeld":{"id32":15,"premiumTokenMixIds":[701]}}}
        """;
    static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));
    sealed class Fixture
    {
        public string Root { get; }
        public string ProfilePath => Path.Combine(Root, "profiles", "default", "profile.json");
        public string ReceiptPath => Path.Combine(Root, "profiles", "default", HellForgeAccount.ReceiptName);
        public string Snapshot => Path.Combine(Root, "account-snapshot", "default");
        public string Backups => Path.Combine(Root, "profiles", "default", "backups");
        public Commands Cli { get; }
        public bool ProcessesRunning, RefuseSeal, ChangeSnapshot, ChangeProfile, Cancel, StartSession;
        public int Verifications;
        public CancellationTokenSource Cancellation { get; } = new();
        public Fixture(string root, string inventory = Inventory)
        {
            Root = root; Cli = new(root);
            Directory.CreateDirectory(Path.GetDirectoryName(ProfilePath)!); Directory.CreateDirectory(Snapshot); Directory.CreateDirectory(Path.Combine(root, "app"));
            File.WriteAllText(ProfilePath, Profile);
            File.WriteAllText(Path.Combine(root, "app", "progression-data.json"), Data);
            File.WriteAllText(Path.Combine(Snapshot, "snapshot.json"), "{\"progression\":true}");
            File.WriteAllText(Path.Combine(Snapshot, "real-inventory.json"), inventory);
            File.WriteAllText(Path.Combine(Snapshot, "progression.json"), "{\"experience\":12345}");
            File.WriteAllText(Path.Combine(Snapshot, "seal.json"), JsonSerializer.Serialize(new {
                steamAccount = "1", capturedUtc = "2026-11-01T00:00:00Z",
                inventorySha256 = Hash(File.ReadAllBytes(Path.Combine(Snapshot, "real-inventory.json"))),
                progressionSha256 = Hash(File.ReadAllBytes(Path.Combine(Snapshot, "progression.json"))) }));
            using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            foreach (var file in new[] { "real-inventory.json", "progression.json", "seal.json" })
                hash.AppendData(SHA256.HashData(File.ReadAllBytes(Path.Combine(Snapshot, file))));
            File.WriteAllText(ReceiptPath, JsonSerializer.Serialize(new {
                policy = "one-way-v2", capture = Convert.ToHexString(hash.GetHashAndReset()).ToLowerInvariant(),
                importedUtc = "2026-11-02T00:00:00Z", account = Hash("Clonedivers account v1:1"u8.ToArray()).ToLowerInvariant() }));
        }
        Task<string> Backend(IReadOnlyList<string> args, CancellationToken ct)
        {
            if (args[1] != "import-preview") throw new InvalidOperationException("Warbonds must use only read-only verification.");
            Verifications++;
            if (RefuseSeal) throw new InvalidDataException("Fixture account seal rejected.");
            if (ChangeSnapshot) File.AppendAllText(Path.Combine(Snapshot, "real-inventory.json"), " ");
            if (ChangeProfile) File.AppendAllText(ProfilePath, " ");
            if (Cancel) Cancellation.Cancel();
            if (StartSession) Cli.Running = true;
            return Task.FromResult("{\"categories\":{\"level\":{\"vanilla\":\"12,345 XP\"}}}");
        }
        public Task<int> Open() => new HellForgeWarbonds(Root, Cli, new(Root, Backend), () => ProcessesRunning).OpenAsync(Cancellation.Token);
    }
    sealed class Commands(string root) : IHellForgeCommands
    {
        public bool Running;
        public Action? BeforeSecondStatus;
        int statusCount;
        public string Install = root;
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested();
            if (!args.SequenceEqual(new[] { "status" })) throw new InvalidOperationException("Unexpected Warbond command.");
            if (++statusCount == 2) BeforeSecondStatus?.Invoke();
            return Task.FromResult(JsonSerializer.SerializeToElement(new { install = Install, session = new { running = Running } }));
        }
    }
    // Synthetic page shapes from 25480438 catalogue-pinned and catalogue-default.
    // One token count, then the three page sizes per premium pass. No real account IDs,
    // prices or reward data. A pass token is page eligibility, never a grant of its items.
    internal static async Task PremiumPages(string root, Action<bool, string> check)
    {
        int[][] shape =
        [
            [2,8,9,8], [2,8,8,8], [2,8,8,8], [2,8,8,8], [2,8,8,7], [2,8,8,7],
            [2,8,7,7], [2,5,7,9], [2,8,8,6], [2,6,6,5], [2,6,6,6], [2,6,6,6],
            [2,8,9,7], [2,7,6,5], [1,6,6,5], [2,7,8,7], [2,8,7,6], [1,6,6,4],
            [2,7,6,6], [2,8,7,7], [2,8,8,7], [2,8,8,6], [2,6,7,4], [2,8,8,7]
        ];
        uint reward = 0xe0000000;
        var passes = shape.Select((row, i) => new
        {
            id32 = 0xa0000000 + (uint)i,
            premiumTokenMixIds = Enumerable.Range(0, row[0]).Select(j => 0xb0000000 + (uint)(i * 4 + j)).ToArray(),
            seasonPassPages = row.Skip(1).Select(count => new
            {
                seasonPassItems = Enumerable.Range(0, count).Select(_ => new { itemMixId = reward++ }).ToArray()
            }).ToArray()
        }).ToArray();
        check(passes.Length == 24 && passes.Sum(p => p.premiumTokenMixIds.Length) == 46 &&
            passes.SelectMany(p => p.seasonPassPages).Count() == 72 && reward == 0xe0000000 + 505,
            "catalogue fixture covers all premium page shapes and alternative token counts");
        var data = JsonSerializer.SerializeToUtf8Bytes(new { seasonPassDetails = passes.ToDictionary(p => p.id32.ToString()) });
        foreach (var layout in new[] { "catalogue-default", "catalogue-pinned" })
        foreach (var half in new[] { 0, 1 })
        {
            var variation = layout == "catalogue-pinned" ? 1 : 0;
            var expected = passes.Where((_, i) => i % 2 == half)
                .Select(p => p.premiumTokenMixIds[variation % p.premiumTokenMixIds.Length]).ToHashSet();
            var inventory = JsonSerializer.Serialize(new
            {
                items = passes.SelectMany(p => p.premiumTokenMixIds)
                    .Select(mixId => new { mixId, amount = expected.Contains(mixId) ? 1 : 0, isDiscovered = true })
            });
            var f = new Fixture(Path.Combine(root, layout + "-half-" + half), inventory);
            var app = Path.Combine(f.Root, "app");
            File.Delete(Path.Combine(app, "progression-data.json"));
            var path = variation == 1 ? Path.Combine(app, "catalogue-pinned.json") :
                Path.Combine(app, "catalogue-default", "progression-data.json");
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllBytes(path, data);
            var prefs = Path.Combine(f.Root, "preferences.json");
            var modes = new[] { "clonedivers", "empire", "regular", "clonedivers" };
            byte[]? opened = null;
            foreach (var mode in modes)
            {
                new HellForgePreferences { Mode = mode, SoundEffectsEnabled = false }.Save(prefs);
                var reloaded = HellForgePreferences.Load(prefs);
                check(reloaded.Mode == mode && !reloaded.SoundEffectsEnabled,
                    $"saved {layout} fixture preferences reopen in {mode} with mute retained");
                var first = opened == null;
                check(await f.Open() == (first ? expected.Count : 0), $"{layout} {half} {mode} opens only newly eligible passes");
                var bytes = File.ReadAllBytes(f.ProfilePath);
                opened ??= bytes;
                var profile = JsonNode.Parse(bytes)!.AsObject();
                var held = profile["inventory"]!["items"]!.AsArray().Select(x => x!.AsObject())
                    .Where(x => x["amount"]!.GetValue<int>() > 0).Select(x => x["mixId"]!.GetValue<uint>())
                    .Where(id => id >= 0xb0000000).ToHashSet();
                check(held.SetEquals(expected) && passes.Select((p, i) =>
                    p.premiumTokenMixIds.Count(held.Contains) == (i % 2 == half ? 1 : 0)).All(ok => ok),
                    $"{layout} {half} {mode} preserves only the fixture's verified alias per pass and no rewards");
                check(bytes.SequenceEqual(opened) && File.ReadAllBytes(path).SequenceEqual(data) &&
                    Directory.GetFiles(f.Backups, "*-warbonds.json").Length == 1,
                    $"{layout} {half} {mode} leaves saved profile and page catalogue intact after reopening");
            }
            check(f.Verifications == modes.Length, $"{layout} {half} every reopen revalidates the mock snapshot");
        }
    }


    internal static async Task MixedLayouts(string root, Action<bool, string> check)
    {
        foreach (var layout in new[] { "catalogue-default", "catalogue-pinned" })
        {
            var f = new Fixture(Path.Combine(root, "modern-" + layout));
            var app = Path.Combine(f.Root, "app");
            var legacy = Path.Combine(app, "progression-data.json");
            const string stale = """{"seasonPassDetails":{"oldPass":{"id32":700,"premiumTokenMixIds":[999]}}}""";
            File.WriteAllText(legacy, stale);
            var current = layout == "catalogue-default"
                ? Path.Combine(app, "catalogue-default", "progression-data.json")
                : Path.Combine(app, "catalogue-pinned.json");
            Directory.CreateDirectory(Path.GetDirectoryName(current)!);
            File.WriteAllText(current, Data);
            int added = await f.Open();
            check(added == 3 && f.Verifications == 1, $"{layout} takes precedence over an obsolete legacy list");
            var items = JsonNode.Parse(File.ReadAllBytes(f.ProfilePath))!["inventory"]!["items"]!.AsArray();
            var held = items.Where(i => i!["amount"]!.GetValue<int>() > 0).Select(i => i!["mixId"]!.GetValue<uint>()).ToHashSet();
            check(held.SetEquals([202, 301, 401, 701, 777]) && File.ReadAllText(legacy) == stale && File.ReadAllText(current) == Data,
                $"{layout} preserves both catalogues and applies only the verified missing pass tokens");
        }
    }


    internal static async Task Run(string root, Action<bool, string> check)
    {
        var area = Path.Combine(root, "warbonds");
        await PremiumPages(area, check);
        await MixedLayouts(area, check);
        var fixture = new Fixture(Path.Combine(area, "success"));
        var before = File.ReadAllBytes(fixture.ProfilePath);
        check(await fixture.Open() == 3, "owned Warbonds open with exactly one snapshot-held token per missing Warbond");
        var updated = JsonNode.Parse(File.ReadAllBytes(fixture.ProfilePath))!.AsObject();
        var items = updated["inventory"]!["items"]!.AsArray().ToDictionary(i => i!["mixId"]!.GetValue<uint>());
        check(items.ContainsKey(202) && !items.ContainsKey(201), "only the snapshot-owned alternative token is added");
        check(!items.ContainsKey(100) && !items.ContainsKey(501) && !items.ContainsKey(601), "free, unowned and zero-amount snapshot tokens are ignored");
        check(items[301]!["amount"]!.GetValue<int>() == 5 && !items[301]!["isDiscovered"]!.GetValue<bool>() && !items.ContainsKey(302), "an already-open Warbond keeps its held variant, amount and discovery state");
        check(items[401]!["amount"]!.GetValue<int>() == 1 && !items[401]!["isDiscovered"]!.GetValue<bool>(), "zero-amount entries are incremented without changing discovery as ProfileStore.AddItem does");
        check(items[202]!["amount"]!.GetValue<int>() == 1 && items[202]!["isDiscovered"]!.GetValue<bool>(), "new tokens have amount one and are discovered");
        check(items[777]!["amount"]!.GetValue<int>() == 90 && updated["progression"]!["experience"]!.GetValue<int>() == 12345, "Warbond opening preserves currencies and progression");
        var backup = Directory.GetFiles(fixture.Backups, "*-warbonds.json").Single();
        check(File.ReadAllBytes(backup).SequenceEqual(before) && File.ReadAllText(backup + ".sha256").StartsWith(Hash(before), StringComparison.OrdinalIgnoreCase), "the timestamped backup and SHA-256 match the original profile");
        check(File.ReadAllBytes(fixture.ProfilePath + ".bak").SequenceEqual(before), "atomic replacement retains the backend-compatible profile.json.bak");
        var saved = File.ReadAllBytes(fixture.ProfilePath);
        check(await fixture.Open() == 0 && File.ReadAllBytes(fixture.ProfilePath).SequenceEqual(saved) && Directory.GetFiles(fixture.Backups, "*-warbonds.json").Length == 1, "repeated opening is byte-identical and creates no extra backup");

        // HellForge 0.5 live-like profile skips Warbond token writes natively via OwnershipFilter (zero backend calls, zero writes)
        var liveLike = new Fixture(Path.Combine(area, "live-like-skip"));
        File.WriteAllText(Path.Combine(Path.GetDirectoryName(liveLike.ProfilePath)!, "launcher.json"), """{"template":"live-like"}""");
        var liveLikeBefore = File.ReadAllBytes(liveLike.ProfilePath);
        check(await liveLike.Open() == 0 && liveLike.Verifications == 0 &&
              File.ReadAllBytes(liveLike.ProfilePath).SequenceEqual(liveLikeBefore) && !Directory.Exists(liveLike.Backups),
            "live-like profile template skips OpenAsync with zero backend calls and zero profile writes");

        // HellForge 0.5 app/catalogue-default/progression-data.json layout (without legacy app/progression-data.json) opens owned Warbonds
        var cat05 = new Fixture(Path.Combine(area, "catalogue-default-05"));
        File.Delete(Path.Combine(cat05.Root, "app", "progression-data.json"));
        Directory.CreateDirectory(Path.Combine(cat05.Root, "app", "catalogue-default"));
        File.WriteAllText(Path.Combine(cat05.Root, "app", "catalogue-default", "progression-data.json"), Data);
        check(await cat05.Open() == 3, "HellForge 0.5 app/catalogue-default/progression-data.json layout opens owned Warbonds on starter profiles");

        async Task Refuses(string name, Action<Fixture> prepare, bool verified = false)
        {
            var blocked = new Fixture(Path.Combine(area, name)); prepare(blocked);
            var original = File.ReadAllBytes(blocked.ProfilePath);
            bool refused = false;
            try { await blocked.Open(); }
            catch (Exception error) when (error is IOException or InvalidDataException or InvalidOperationException or JsonException or OperationCanceledException) { refused = true; }
            check(refused && File.ReadAllBytes(blocked.ProfilePath).SequenceEqual(original) && !Directory.Exists(blocked.Backups), name + " refuses without changing the profile or creating a backup");
            check((blocked.Verifications > 0) == verified, name + " reaches only the expected verification stage");
        }
        await Refuses("running-session", f => f.Cli.Running = true);
        await Refuses("running-game-or-manager", f => f.ProcessesRunning = true);
        await Refuses("session-started-during-verification", f => f.StartSession = true, true);
        await Refuses("different-installation", f => f.Cli.Install = f.Root + "-other");
        if (!OperatingSystem.IsWindows())
            await Refuses("different-case-installation", f => f.Cli.Install = f.Root.ToUpperInvariant());
        await Refuses("corrupt-snapshot", f => File.AppendAllText(Path.Combine(f.Snapshot, "real-inventory.json"), " "));
        await Refuses("missing-snapshot", f => File.Delete(Path.Combine(f.Snapshot, "seal.json")));
        await Refuses("untrusted-seal-or-account", f => f.RefuseSeal = true, true);
        await Refuses("missing-character-receipt", f => File.Delete(f.ReceiptPath));
        await Refuses("cross-user-snapshot-swap-on-retry", f =>
        {
            var seal = Path.Combine(f.Snapshot, "seal.json");
            var replacement = JsonNode.Parse(File.ReadAllText(seal))!;
            replacement["steamAccount"] = "2";
            File.WriteAllText(seal, replacement.ToJsonString());
        }, true);
        await Refuses("same-user-unimported-snapshot", f =>
        {
            var seal = Path.Combine(f.Snapshot, "seal.json");
            File.WriteAllText(seal, File.ReadAllText(seal).Replace("11-01", "11-03"));
        }, true);
        await Refuses("receipt-removed-after-verification", f =>
            f.Cli.BeforeSecondStatus = () => File.Delete(f.ReceiptPath), true);
        await Refuses("snapshot-changed-during-verification", f => f.ChangeSnapshot = true, true);
        static string Metadata(Fixture f) => Path.Combine(Path.GetDirectoryName(f.ProfilePath)!, "launcher.json");
        await Refuses("template-changed-before-commit", f =>
        {
            File.WriteAllText(Metadata(f), """{"template":"starter"}""");
            f.Cli.BeforeSecondStatus = () => File.WriteAllText(Metadata(f), """{"template":"live-like"}""");
        }, true);
        await Refuses("catalogue-superseded-before-commit", f => f.Cli.BeforeSecondStatus = () =>
        {
            var newer = Directory.CreateDirectory(Path.Combine(f.Root, "app", "catalogue-default"));
            File.WriteAllText(Path.Combine(newer.FullName, "progression-data.json"), Data.Replace("202", "208"));
        }, true);
        await Refuses("template-deleted-before-commit", f =>
        {
            File.WriteAllText(Metadata(f), """{"template":"starter"}""");
            f.Cli.BeforeSecondStatus = () => File.Delete(Metadata(f));
        }, true);
        await Refuses("invalid-template", f => File.WriteAllText(Metadata(f), """{"template":"unlock-all"}"""));
        var resumed = new Fixture(Path.Combine(area, "template-retry"));
        File.WriteAllText(Metadata(resumed), """{"template":"starter"}""");
        resumed.Cli.BeforeSecondStatus = () => File.WriteAllText(Metadata(resumed), """{"template":"live-like"}""");
        try { await resumed.Open(); } catch (InvalidDataException) { }
        check(await resumed.Open() == 0 && resumed.Verifications == 1 && File.ReadAllText(resumed.ProfilePath) == Profile &&
              !Directory.Exists(resumed.Backups), "retry after template transition uses native ownership without stale writes");
        File.WriteAllText(Metadata(resumed), """{"template":"starter"}""");
        check(await resumed.Open() == 3 && await resumed.Open() == 0 && Directory.GetFiles(resumed.Backups, "*-warbonds.json").Length == 1,
            "later valid starter retries open exactly the original eligible pages once");
        await Refuses("cancelled-before-write", f => f.Cancel = true, true);
        await Refuses("malformed-inventory", f => File.WriteAllText(f.ProfilePath, "{\"schemaVersion\":1,\"inventory\":{\"items\":[null]}}"), true);
        await Refuses("malformed-catalogue", f => File.WriteAllText(Path.Combine(f.Root, "app", "progression-data.json"), "{\"seasonPassDetails\":{}}"), true);
        var locked = new Fixture(Path.Combine(area, "profile-locked"));
        using (var held = new FileStream(Path.Combine(Path.GetDirectoryName(locked.ProfilePath)!, "profile.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            bool refused = false;
            try { await locked.Open(); } catch (IOException) { refused = true; }
            check(refused && locked.Verifications == 0 && File.ReadAllText(locked.ProfilePath) == Profile, "a held profile.lock refuses before verification or profile writes");
        }
        var accountLocked = new Fixture(Path.Combine(area, "account-locked"));
        using (var held = new HellForgeAccount(accountLocked.Root).Lease())
        {
            bool refused = false;
            try { await accountLocked.Open(); } catch (IOException) { refused = true; }
            check(refused && accountLocked.Verifications == 0, "an import or launch account lease excludes Warbond opening");
        }
        var changed = new Fixture(Path.Combine(area, "profile-changed")) { ChangeProfile = true };
        bool changedRefused = false;
        try { await changed.Open(); } catch (InvalidDataException) { changedRefused = true; }
        check(changedRefused && File.ReadAllText(changed.ProfilePath) == Profile + " " && !Directory.Exists(changed.Backups), "a concurrent profile edit is preserved and refuses the stale write");
        try
        {
            foreach (var name in new[] { "profile", "snapshot", "lock", "backup", "fallback", "ancestor" })
            {
                var linked = new Fixture(Path.Combine(area, "linked-" + name, "HellForge"));
                var original = File.ReadAllBytes(linked.ProfilePath);
                var target = Path.Combine(area, "target-" + name);
                string link;
                if (name is "profile" or "fallback" or "lock")
                {
                    link = name == "profile" ? linked.ProfilePath : Path.Combine(Path.GetDirectoryName(linked.ProfilePath)!, name == "lock" ? "profile.lock" : "profile.json.bak");
                    File.WriteAllText(target, "untouched target");
                    File.Delete(link); File.CreateSymbolicLink(link, target);
                }
                else
                {
                    link = name switch { "snapshot" => linked.Snapshot, "backup" => linked.Backups, _ => Path.GetDirectoryName(linked.Root)! };
                    if (Directory.Exists(link)) Directory.Move(link, target); else Directory.CreateDirectory(target);
                    Directory.CreateSymbolicLink(link, target);
                }
                bool refused = false;
                try { await linked.Open(); } catch (InvalidDataException) { refused = true; }
                check(refused && (name == "profile" ? File.ReadAllText(target) == "untouched target" : File.ReadAllBytes(linked.ProfilePath).SequenceEqual(original)),
                    "linked " + name + " is refused without following it for a Warbond write");
            }
        }
        catch (UnauthorizedAccessException) when (OperatingSystem.IsWindows()) { Console.WriteLine("SKIP: Warbond symlink fixtures require Windows privileges; run on Linux."); }
        catch (IOException error) when (OperatingSystem.IsWindows() && (error.HResult & 0xffff) == 1314) { Console.WriteLine("SKIP: Warbond symlink fixtures require Windows privileges; run on Linux."); }
    }
}

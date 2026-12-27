using System.Security.Cryptography;
using System.Text;
using Clonedivers;

namespace Clonedivers.Tests;

internal static class AppearanceCatalogTests
{
    internal static void Run(Action<bool, string> check)
    {
        static byte[] Read(string name)
        {
            using var stream = typeof(HellForgePack).Assembly.GetManifestResourceStream(name)
                ?? throw new InvalidDataException("Missing appearance resource: " + name);
            using var output = new MemoryStream(); stream.CopyTo(output); return output.ToArray();
        }
        // Keep the previous releases' exact delta checks as historical regressions, plus verify pinned r54/r72.
        CandidateSelections(check, Read("Clonedivers.Tests.Clones.R31.Manifest.json"), Read("Clonedivers.Tests.Empire.R60.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R47.Manifest.json"), Read("Clonedivers.Tests.Empire.R65.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R48.Manifest.json"), Read("Clonedivers.Tests.Empire.R66.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R49.Manifest.json"), Read("Clonedivers.Tests.Empire.R67.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R50.Manifest.json"), Read("Clonedivers.Tests.Empire.R68.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R51.Manifest.json"), Read("Clonedivers.Tests.Empire.R69.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R52.Manifest.json"), Read("Clonedivers.Tests.Empire.R70.Manifest.json"),
            Read("Clonedivers.Tests.Clones.R54.Manifest.json"), Read("Clonedivers.Tests.Empire.R72.Manifest.json"),
            Read("Clonedivers.Tests.Empire.R73.Manifest.json"), Read("Clonedivers.Tests.Clones.R55.Manifest.json"),
            Read("Clonedivers.Tests.Empire.R74.Manifest.json"));
        var currentBytes = Read("Clonedivers.Tests.Clones.R28.Manifest.json");
        var r27Bytes = Read("Clonedivers.Tests.Clones.R27.Manifest.json");
        var oldBytes = Read("Clonedivers.Tests.Clones.R26.Manifest.json");
        var acceptedBytes = Read("Clonedivers.Tests.Clones.R27.Armored07.Manifest.json");
        var current = Manifest.Parse(Encoding.UTF8.GetString(currentBytes));
        var r27 = Manifest.Parse(Encoding.UTF8.GetString(r27Bytes));
        var old = Manifest.Parse(Encoding.UTF8.GetString(oldBytes));
        var accepted = Manifest.Parse(Encoding.UTF8.GetString(acceptedBytes));
        var currentSha = Convert.ToHexString(SHA256.HashData(currentBytes)).ToLowerInvariant();
        var r27Sha = Convert.ToHexString(SHA256.HashData(r27Bytes)).ToLowerInvariant();
        var oldSha = Convert.ToHexString(SHA256.HashData(oldBytes)).ToLowerInvariant();
        var acceptedSha = Convert.ToHexString(SHA256.HashData(acceptedBytes)).ToLowerInvariant();
        check(currentSha == "25428857be1ebfff1c01ffdc967b5eec1cf69211756004194fdf2d6d507f1ba9" &&
            r27Sha == "87fa56dc270d94487e346943bbd00a9955a03a18312246f8e5a78ad850679dc5" &&
            acceptedSha == "50be8936ea11f6ff3638e4f31d704a24a4767a2c9cba36fef7865f52760f8240",
            "r28 embeds opaque AT-TE patch_16, cis_fleet.lua 0.3.3 patch_35, fighter LOD vmax=100 patch_40, 102-bank Wwise HIRC repair and HMG blaster patch_27 while preserving exact r27 and Armored07 comparison bytes");
        var r28InPlaceMainSlots = new HashSet<int> {
            0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
            17, 18, 19, 20, 21, 22, 24, 25, 26, 28, 29, 30, 31, 40
        };
        var correctedClones = new Dictionary<string, (string Before, string After, string Url)> {
            ["full"] = ("fbc1bf6dd540c70e35077b191912c6d73fcf6f9e4be821d64462287ff59f64a2", "77a33f1cf22aed0c49aec031784111feeadf11a1dfc024d17fb8c902b0c543ea", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r27-files/77a33f1cf22aed0c49aec031784111feeadf11a1dfc024d17fb8c902b0c543ea"),
            ["lighter"] = ("d50fba07ed6c27e83a610a7efb193404568dee57411efeab71b2b1f94cda03bc", "c760c7e8ea27c34cb21f4928c8fbb7c4136ebaf8050312db5db67ae66737807a", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r27-files/c760c7e8ea27c34cb21f4928c8fbb7c4136ebaf8050312db5db67ae66737807a"),
            ["reduced1024"] = ("4775dfd84187591599d3fc993e53d2200093872dc4bb5d3a6fc702fbb75c1640", "e63b9e2b22dcd39852f16aa0f07f1867661f717f93102f506d4bfe5209ca7f63", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r27-files/e63b9e2b22dcd39852f16aa0f07f1867661f717f93102f506d4bfe5209ca7f63"),
            ["reduced512"] = ("f1f124ec053dfcd1fa61b17b947ddf08012ec9ea33ba19de8b8c2ed357e79d73", "1a5603510fe57f70cd475b473cbeee820a7b3d5fd960388b74a45a2b64f11733", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r27-files/1a5603510fe57f70cd475b473cbeee820a7b3d5fd960388b74a45a2b64f11733"),
            ["potato256"] = ("309c4f11bc11da0f87d853085eaf8ac1998c480da9504001e140cad0fedf3c1d", "42ac8661911bf83cbfaf056cf3aa2da7fdc53b81ea3709050b04b091512ef66c", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r27-files/42ac8661911bf83cbfaf056cf3aa2da7fdc53b81ea3709050b04b091512ef66c"),
        };
        bool CorrectedClonesMain(PackFile before, PackFile after, string tier)
        {
            var expected = correctedClones[tier];
            return before.Name == "9ba626afa44a3aa3.patch_22" && after.Name == before.Name &&
                before.Sha256 == expected.Before && after.Sha256 == expected.After &&
                after.Size == before.Size && after.Url == expected.Url;
        }
        int combinations = 0;
        foreach (var mode in new[] { "clonedivers", "commandos" })
        foreach (var tier in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
        foreach (var enemy in new[] { "native", "all", "mixed" })
        foreach (var squid in new[] { "native", "all", "mixed" })
        foreach (var aimpoints in new[] { false, true })
        {
            var options = new Dictionary<string, bool> {
                ["droids"] = enemy != "native", ["mixed-droids"] = enemy == "mixed",
                ["covenant"] = squid != "native", ["mixed-covenant"] = squid == "mixed",
                ["aimpoints"] = aimpoints, ["commandos"] = mode == "commandos"
            };
            var selected = HellForgePack.ResolveSelection(currentBytes, null, mode, tier, options);
            var r27Selection = HellForgePack.Select(r27, r27Sha, mode, tier, options);
            var previous = HellForgePack.Select(old, oldSha, mode, tier, options);
            var acceptedSelection = HellForgePack.Select(accepted, acceptedSha, mode, tier, options);
            var count = enemy == "native" ? 43 : 48;
            var names = selected.Files.Select(f => f.Name).ToHashSet(StringComparer.Ordinal);
            var expected = Enumerable.Range(0, count).SelectMany(slot => new[] { "", ".stream", ".gpu_resources" }
                .Select(suffix => $"9ba626afa44a3aa3.patch_{slot}{suffix}")).ToHashSet(StringComparer.Ordinal);
            bool IsR28UpdatedMain(string name, out int expectedDeltaVsR27)
            {
                expectedDeltaVsR27 = 0;
                if (name.Count(c => c == '.') != 1) return false; // .stream and .gpu_resources sidecars never change in r28
                var slotNum = int.Parse(name.Split(".patch_")[1], System.Globalization.CultureInfo.InvariantCulture);
                if (slotNum == 16) { expectedDeltaVsR27 = -2672; return true; }
                if (slotNum == 27) { expectedDeltaVsR27 = 449968; return true; }
                if (slotNum == 35 && enemy != "native") { expectedDeltaVsR27 = -480; return true; }
                if (slotNum == 39 && squid == "mixed") { expectedDeltaVsR27 = 0; return true; }
                return r28InPlaceMainSlots.Contains(slotNum);
            }
            var unchanged = previous.Files.All(before => {
                var slot = before.Name.Split(".patch_")[1].Split('.')[0];
                if (slot == "16" || (slot == "35" && enemy != "native") || IsR28UpdatedMain(before.Name, out _)) return true;
                var after = selected.Files.Single(f => f.Name == before.Name);
                return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
            });
            var r28DeltaOnly = r27Selection.Files.All(before => {
                var after = selected.Files.Single(f => f.Name == before.Name);
                if (IsR28UpdatedMain(before.Name, out var expectedDelta))
                    return after.Size - before.Size == expectedDelta && after.Sha256 != before.Sha256 &&
                        after.Url.Contains("/pack-2026.12.06-r28-files/", StringComparison.Ordinal);
                return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
            });
            var lifecycleOnly = acceptedSelection.Files.All(before => {
                var after = selected.Files.Single(f => f.Name == before.Name);
                if (before.Name == "9ba626afa44a3aa3.patch_35" && enemy != "native")
                    return after.Size - before.Size == 9264 && after.Sha256 != before.Sha256;
                if (IsR28UpdatedMain(before.Name, out var expectedDelta))
                    return after.Size - before.Size == expectedDelta && after.Sha256 != before.Sha256;
                return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
            });
            check(CorrectedClonesMain(
                    previous.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_22"),
                    r27Selection.Files.Single(f => f.Name == "9ba626afa44a3aa3.patch_22"), tier) &&
                selected.Version == "2026.12.06-r28" && selected.ManifestSha256 == currentSha &&
                selected.Files.Count == count * 3 && names.SetEquals(expected) && unchanged && r28DeltaOnly && lifecycleOnly &&
                selected.Files.All(f => !f.Name.Contains("patch_110", StringComparison.Ordinal)),
                $"r28 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints}: contiguous/trial-free, exact 33-slot main-only delta vs r27 with 100% sidecar reuse");
            combinations++;
        }
        check(combinations == 180, "all180 r28 selections compared with r27, accepted Armored07 r27, and historical r26");
        var empireOldBytes = Read("Clonedivers.Tests.Empire.R55.Manifest.json");
        var empireOldSha = Convert.ToHexString(SHA256.HashData(empireOldBytes)).ToLowerInvariant();
        var empireOld = Manifest.Parse(Encoding.UTF8.GetString(empireOldBytes));
        check(empireOldSha == "c39cde4845eab07be5c0c952ed080bba0b601e8780efe2f6d7290c81815483ae",
            "historical Empire r55 comparison bytes preserved exactly");
        var correctedEmpire = new Dictionary<string, (string Before, string After, string Url)> {
            ["lighter"] = ("dc75bdc8f60ed9ba400f37135d3a53e816183898fd892ed34cefe0443e80d59e", "eb044eff46361e5d2a91de8cd998f49e149bee8573af2cf290a1f135c2c9ef73", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r56-files/eb044eff46361e5d2a91de8cd998f49e149bee8573af2cf290a1f135c2c9ef73"),
            ["full"] = ("700ebeccfad54e7c89f64e8276dbf9d55f02b7c378beaec2f8180a57f26174f1", "c3d71a70326b6ef474d9e687e9a7f2f91e0e99c1e22d2db807888ba180893b15", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r56-files/c3d71a70326b6ef474d9e687e9a7f2f91e0e99c1e22d2db807888ba180893b15"),
            ["reduced1024"] = ("dc7868c4f3f0027d51eb4537b2d2ee7a05e9d60ea0163e5c229815511b11de86", "5640025b3df1ebe81448c92901aaae2dca6dfb6ba719cf5da16c8ada5c731f73", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r56-files/5640025b3df1ebe81448c92901aaae2dca6dfb6ba719cf5da16c8ada5c731f73"),
            ["reduced512"] = ("7362eaf0307919685e74c653930c64ac57b7d1d008d09231927da9b17daf3f13", "2107d3dd2bb732d33edc5544f1c5b4cb85ead0c8d477fe05160782a5fe6eef15", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r56-files/2107d3dd2bb732d33edc5544f1c5b4cb85ead0c8d477fe05160782a5fe6eef15"),
            ["potato256"] = ("7e88ae8687d7ba0e4f4d250757f20f77ed54d341642b0defb4a79dc4860931ac", "5006d973bf4bcffb44fe707aa768a1898b47584df86f2252c0c9b67f4eddef53", "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.04-r56-files/5006d973bf4bcffb44fe707aa768a1898b47584df86f2252c0c9b67f4eddef53"),
        };
        var upgradedEmpire = new HellForgePreferences { Mode = "empire", Texture = "lighter",
            AppliedSelection = $"r55/{HellForgePack.SupportedBuild}/empire/lighter/True/True" };
        check(upgradedEmpire.SelectionKey.StartsWith($"r75/{HellForgePack.SupportedBuild}/empire/", StringComparison.Ordinal) &&
            upgradedEmpire.SelectionKey != upgradedEmpire.AppliedSelection,
            "Empire r75 selection identity invalidates an applied r55 preparation without rewriting historical receipts");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r59/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r59 users must verify r75 while their selected tier is retained");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r60/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r60 preparation expires on r75");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r64/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r64 preparation expires when the relay shell is added and keeps the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r65/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r65 preparation expires on r75 while keeping the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r66/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r66 preparation expires on r75 while keeping the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r67/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r67 preparation expires on r75 while keeping the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r68/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r68 preparation expires on r75 while keeping the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r69/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r69 preparation expires on r75 while keeping the selected tier");
        upgradedEmpire.AppliedSelection = upgradedEmpire.SelectionKey.Replace("r75/", "r70/", StringComparison.Ordinal);
        check(upgradedEmpire.AppliedSelection != upgradedEmpire.SelectionKey && upgradedEmpire.Texture == "lighter",
            "Empire r70 preparation expires on r75 while keeping the selected tier");
        int empireCombinations = 0;
        foreach (var tier in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
        foreach (var enemy in new[] { "native", "all", "mixed" })
        foreach (var squid in new[] { "native", "all", "mixed" })
        foreach (var aimpoints in new[] { false, true })
        {
            var options = new Dictionary<string, bool> {
                ["droids"] = enemy != "native", ["mixed-droids"] = enemy == "mixed",
                ["covenant"] = squid != "native", ["mixed-covenant"] = squid == "mixed", ["aimpoints"] = aimpoints
            };
            var before = HellForgePack.ResolveSelection(empireOldBytes, null, "empire", tier, options);
            var after = HellForgePack.ResolveSelection(Read("Clonedivers.Tests.Empire.R56.Manifest.json"), null, "empire", tier, options);
            var expected = correctedEmpire[tier];
            int changed = 0;
            bool exact = before.Files.Count == after.Files.Count && before.Files.All(file => {
                var next = after.Files.SingleOrDefault(f => f.Name == file.Name);
                if (next is null) return false;
                if (file.Sha256 == expected.Before) {
                    changed++;
                    return !file.Name.EndsWith(".stream", StringComparison.Ordinal) &&
                        !file.Name.EndsWith(".gpu_resources", StringComparison.Ordinal) &&
                        next.Sha256 == expected.After && next.Size == file.Size && next.Url == expected.Url;
                }
                return file.Sha256 == next.Sha256 && file.Size == next.Size && file.Url == next.Url;
            });
            check(after.Version == "2026.12.04-r56" &&
                after.ManifestSha256 == "86c555126f1da3526c0937f87778fc22e0802a8b5f28082121b9eb09cbf1c5df" && exact && changed == 1,
                $"r56 Empire/{tier}/{enemy}/{squid}/aim={aimpoints}: only exact FX12 MAIN differs; every sidecar/unrelated file preserved");
            empireCombinations++;
        }
        check(empireCombinations == 90, "all90 Empire r56 selections compared with exact preserved r55");
    }

    static void CandidateSelections(Action<bool, string> check, byte[] clones31, byte[] empire60, byte[] clones47, byte[] empire65, byte[] clones48, byte[] empire66,
        byte[] clones49, byte[] empire67, byte[] clones50, byte[] empire68, byte[] clones51, byte[] empire69, byte[] clones52, byte[] empire70,
        byte[] clones54, byte[] empire72, byte[] empire73, byte[] clones55, byte[] empire74)
    {
        int combinations = 0;
        foreach (var mode in new[] { "clonedivers", "commandos", "empire" })
        foreach (var tier in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
        foreach (var enemy in new[] { "native", "all", "mixed" })
        foreach (var squid in new[] { "native", "all", "mixed" })
        foreach (var aimpoints in new[] { false, true })
        {
            var options = new Dictionary<string, bool> {
                ["droids"] = enemy != "native", ["mixed-droids"] = enemy == "mixed",
                ["covenant"] = squid != "native", ["mixed-covenant"] = squid == "mixed",
                ["aimpoints"] = aimpoints, ["commandos"] = mode == "commandos"
            };
            var empire = mode == "empire";
            // Keep the earlier r30 -> r31 -> r47 -> r48 and r59 -> r60 -> r65 -> r66 checks independent of the latest r49/r67 cutover.
            var selected = HellForgePack.ResolveSelection(empire ? empire60 : clones31, null, mode, tier, options);
            var candidate = HellForgePack.ResolveSelection(empire ? empire65 : clones47, null, mode, tier, options);
            var prev25 = HellForgePack.ResolveSelection(empire ? empire66 : clones48, null, mode, tier, options);
            var pinned = HellForgePack.ResolveSelection(empire ? empire67 : clones49, null, mode, tier, options);
            var current = HellForgePack.ResolveSelection(empire ? empire68 : clones50, null, mode, tier, options);
            var reduced = tier is "reduced1024" or "reduced512" or "potato256";
            var extra = empire ? 2 : 0;
            if (reduced)
            {
                extra++;
                if (enemy != "native") extra++;
                if (!empire && enemy == "all") extra++;
                if (!empire && squid == "all") extra++;
            }
            var digest = empire ? "fb04fcdec6034460e5189a56fc55cc95810ff915a6980adb50fcbed1cb54213e" :
                "0e4cf663d3849a0298a09197a2900714bec5b93a70de6fa6fa1e3c056848fcf5";
            check(current.Version == (empire ? "2026.12.20-r68" : "2026.12.20-r50") &&
                current.ManifestSha256 == digest && current.Files.Count == pinned.Files.Count + extra * 3 &&
                pinned.Files.All(before => {
                    var after = current.Files.Single(f => f.Name == before.Name);
                    return !empire && enemy != "native" && before.Name == "9ba626afa44a3aa3.patch_35"
                        ? after.Sha256 != before.Sha256
                        : after.Sha256 == before.Sha256 && after.Size == before.Size;
                }), $"2.5.3 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} checks overlays and droid fleet replacement");
            var audio = HellForgePack.ResolveSelection(empire ? empire69 : clones51, null, mode, tier, options);
            var v253Revision = empire ? "2026.12.20-r69" : "2026.12.20-r51";
            var audioDigest = empire ? "5572508444ccaad8630ef9e9854b2ca7373c68a7bf2fd6a6511753af0bd208d4" :
                "ac1acee4ff40e03b5bcf5e93fddb59d5cea85ee9d64fb4eec9d473e0d233fca7";
            var audioMain = empire ? "78e16144c4ff800d110d0aeb3e16efd00165d546e8c35c22f773a34f932d062e" :
                "0bf8410ecca502b364da7532930b1a90b46edb645b946aa64f3156f1deb909be";
            var audioStream = empire ? PackFile.EmptySha : "ceb5fac56653bd18dfdda8b7dbf46cbdc9ef4fb1c6b66f54d9dab889e583b85f";
            var audioUrl = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v253Revision}-files/";
            var audioSlot = $"9ba626afa44a3aa3.patch_{(empire ? 1067 : current.Files.Count / 3)}";
            var added = audio.Files.Where(f => f.Name.StartsWith(audioSlot, StringComparison.Ordinal)).ToArray();
            check(audio.Version == v253Revision && audio.ManifestSha256 == audioDigest &&
                audio.Files.Count == current.Files.Count + 3 && added.Length == 3 &&
                added.Any(f => f.Name == audioSlot && f.Size == (empire ? 45459312L : 45751280L) && f.Sha256 == audioMain) &&
                added.Any(f => f.Name == audioSlot + ".stream" && f.Size == (empire ? 0L : 300228448L) && f.Sha256 == audioStream) &&
                added.Any(f => f.Name == audioSlot + ".gpu_resources" && f.Size == 0 && f.Sha256 == PackFile.EmptySha) &&
                added.All(f => f.Size == 0 ? string.IsNullOrEmpty(f.Url) : f.Url == audioUrl + f.Sha256) &&
                current.Files.All(before => {
                    var after = audio.Files.Single(f => f.Name == before.Name);
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                }), $"2.5.3 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} adds only the exact audio trio and retains all old URLs");
            var v254 = HellForgePack.ResolveSelection(empire ? empire70 : clones52, null, mode, tier, options);
            var v254Revision = empire ? "2026.12.20-r70" : "2026.12.20-r52";
            var v254Digest = empire ? "c1c5c7430bd2fb617c59571e0fb3be71e7cd37f792620c6d556e4b22670633b7" :
                "ec30d350a7ab12c9346169ec3feb6d338f98c4e8b403ff5f7930fe4fc31511cb";
            var v254AddedFiles = (empire ? 18 : 3) + (squid != "native" ? 3 : 0) + (squid == "all" ? 3 : 0);
            var v254Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v254Revision}-files/";
            check(v254.Version == v254Revision && v254.ManifestSha256 == v254Digest &&
                v254.Files.Count == audio.Files.Count + v254AddedFiles &&
                audio.Files.All(before => {
                    var after = v254.Files.Single(f => f.Name == before.Name);
                    if (empire && (before.Name == "9ba626afa44a3aa3.patch_1036" || before.Name == "9ba626afa44a3aa3.patch_1038" || before.Name == "9ba626afa44a3aa3.patch_1038.gpu_resources" || before.Name == "9ba626afa44a3aa3.patch_1063"))
                        return after.Sha256 != before.Sha256 && after.Url == v254Url + after.Sha256;
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                }), $"2.5.4 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} verifies exact r70/r52 deltas and preserves unchanged archive URLs");
            var v255 = HellForgePack.ResolveSelection(empire ? empire72 : clones54, null, mode, tier, options);
            var v255Revision = empire ? "2026.12.20-r72" : "2026.12.20-r54";
            var v255Digest = empire ? "d3ecc5ff560961390ed107a8ca1089347f5134c22cdd564b7449903e79e012f3" :
                "4f76f7cedb15fdc6af10842969441ecd3fece3d5a429a8964cb0c5644669bf08";
            var v255AddedFiles = empire ? (enemy == "native" ? 27 : 33) : (enemy == "native" ? 6 : 12);
            var v255Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v255Revision}-files/";
            check(v255.Version == v255Revision && v255.ManifestSha256 == v255Digest &&
                v255.Files.Count == v254.Files.Count + v255AddedFiles &&
                v254.Files.All(before => {
                    var after = v255.Files.Single(f => f.Name == before.Name);
                    if (empire && (before.Name.StartsWith("9ba626afa44a3aa3.patch_1072", StringComparison.Ordinal) ||
                                   before.Name.StartsWith("9ba626afa44a3aa3.patch_1073", StringComparison.Ordinal) ||
                                   before.Name.StartsWith("9ba626afa44a3aa3.patch_1074", StringComparison.Ordinal) ||
                                   before.Name.StartsWith("9ba626afa44a3aa3.patch_1075", StringComparison.Ordinal)) &&
                        after.Sha256 != before.Sha256)
                        return after.Url == v255Url + after.Sha256;
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                }), $"2.6.0 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} verifies exact r72/r54 deltas and preserves unchanged archive URLs");
            var v270 = HellForgePack.ResolveSelection(empire ? empire73 : clones54, null, mode, tier, options);
            var v270Revision = empire ? "2026.12.25-r73" : "2026.12.20-r54";
            var v270Digest = empire ? "499d4259dd36db2a81fbcb8437c0e868797dc44b60451a2a84e08e0be7cdbe95" :
                "4f76f7cedb15fdc6af10842969441ecd3fece3d5a429a8964cb0c5644669bf08";
            var v270Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v270Revision}-files/";
            check(v270.Version == v270Revision && v270.ManifestSha256 == v270Digest &&
                v270.Files.Count == v255.Files.Count &&
                v255.Files.All(before => {
                    var after = v270.Files.Single(f => f.Name == before.Name);
                    if (empire && before.Name.StartsWith("9ba626afa44a3aa3.patch_1074", StringComparison.Ordinal) &&
                        after.Sha256 != before.Sha256)
                        return after.Url == v270Url + after.Sha256 && after.Deltas is { Count: 1 } && after.Deltas[0].BaseSha256 == before.Sha256;
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                }), $"2.7.0 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} verifies exact r73 GCW skybox fleet + CDELTA1 patch_1074 deltas and preserves unchanged archive URLs");
            var v280 = HellForgePack.ResolveSelection(empire ? empire74 : clones55, null, mode, tier, options);
            var v280Revision = empire ? "2026.12.26-r74" : "2026.12.26-r55";
            var v280Digest = empire ? "45e96737b27284f7d7bcd18f3eed344fa65abbe0a0b9f19ec15b0e5ca5a7a7ce" :
                "6af30e225a91b7393cd966f14fa3b8085e0c6dcc8c4550d0a2a86a2f97b45fe2";
            var v280Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v280Revision}-files/";
            check(v280.Version == v280Revision && v280.ManifestSha256 == v280Digest &&
                v280.Files.Count == v270.Files.Count &&
                v270.Files.All(before => {
                    var after = v280.Files.Single(f => f.Name == before.Name);
                    bool expectedChange = empire
                        ? (before.Name == "9ba626afa44a3aa3.patch_1074" || before.Name == "9ba626afa44a3aa3.patch_1053")
                        : ((enemy != "native" && before.Name == "9ba626afa44a3aa3.patch_35") ||
                           before.Sha256 == "93709ae1b5538c0ed9ef0449d5b89ce20cb7037a8c9db7303ff2953b12bc4e5b");
                    if (expectedChange)
                        return after.Sha256 != before.Sha256 && after.Url == v280Url + after.Sha256 &&
                               after.Deltas is { Count: >= 1 } && after.Deltas.Any(d => d.BaseSha256 == before.Sha256);
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                }), $"2.8.0 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} verifies exact r74/r55 skybox takedowns + FRV repulsor audio + CDELTA1 deltas");
            var v290 = HellForgePack.PinnedSelection(mode, tier, options);
            var v290Revision = empire ? "2026.12.27-r75" : "2026.12.27-r56";
            var v290Digest = empire ? "9b5032fddd2d6ff6703edd2595f5b09b059e6e483d58246993f7548ac23cea9e" :
                "2f0de982d8cfa31633acce7f2280d75c6fe7585f5a830a6293de297e560a2fe4";
            var v290Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{v290Revision}-files/";
            check(v290.Version == v290Revision && v290.ManifestSha256 == v290Digest &&
                v290.Files.Count == v280.Files.Count &&
                v290.Files.Sum(f => f.Size) < v280.Files.Sum(f => f.Size) &&
                v280.Files.All(before => {
                    var after = v290.Files.Single(f => f.Name == before.Name);
                    if (after.Sha256 == before.Sha256)
                        return after.Size == before.Size && after.Url == before.Url;
                    if (after.Size == 0)
                        return after.Sha256 == PackFile.EmptySha && string.IsNullOrEmpty(after.Url);
                    return after.Url == v290Url + after.Sha256 &&
                           after.Deltas is { Count: >= 1 } &&
                           after.Deltas.Any(d => d.BaseSha256 == before.Sha256 && d.Size <= 100_000);
                }), $"2.9.0 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} verifies compacted r75/r56 shards + <100 KB CDELTA1 upgrade deltas from 2.8.0");
            var expectedRevision = empire ? "2026.12.13-r65" : "2026.12.13-r47";
            var expectedHash = empire ? "2f3ba1d2bf3f4ebb287607762c3e354f590a62f48939181f4ccf3194a5aff913" : "f5d08504b75e554f154c6a63e28176dc0a70df5f2b016a01ecc7470a91e203e1";
            var pinnedRevision = empire ? "2026.12.20-r67" : "2026.12.20-r49";
            var pinnedHash = empire ? "29d7c80307621ee6d0e8f700e34735048b674636b5932fb91e30145f6c9ec537" : "93ca249f950413a59ab7761adac42386530817ff8ca690cf0e12bf314c17e21e";
            const string prefix = "9ba626afa44a3aa3.patch_";
            var changes = new Dictionary<string, (string Release, long Growth)>(StringComparer.Ordinal);
            if (empire)
            {
                changes.Add(prefix + "1033", ("2026.12.12-r64", 0));
                changes.Add(prefix + "1033.stream", ("2026.12.12-r64", 0));
            }
            else
            {
                changes.Add(prefix + "13", ("2026.12.12-r40", 0));
                changes.Add(prefix + "21", ("2026.12.12-r40", 0));
                if (enemy != "native") changes.Add(prefix + "35", (expectedRevision, 4768));
            }
            const string relay = prefix + "1051";
            var shell = candidate.Files.Where(f => f.Name.StartsWith(relay, StringComparison.Ordinal)).ToArray();
            if (empire)
            {
                bool low = tier is "reduced512" or "potato256";
                var material = low ? "173d923cfd5db7ce72c7ea510a2454f13eee93dc34a4dbccda3c72925a67fe04" :
                    "0cafb01c1ec2bdf18129a17891e2239228ba66c5bad98cf53c37b3d615116080";
                const string geometry = "08385919db7c498de4b162a74ac3fb14f4d15e237bf31132460d1a9e6beb9db2";
                const string empty = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
                var root = $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{expectedRevision}-files/";
                check(shell.Length == 3 &&
                    shell.Any(f => f.Name == relay && f.Size == (low ? 58512 : 58448) && f.Sha256 == material && f.Url == root + material) &&
                    shell.Any(f => f.Name == relay + ".gpu_resources" && f.Size == 317056 && f.Sha256 == geometry && f.Url == root + geometry) &&
                    shell.Any(f => f.Name == relay + ".stream" && f.Size == 0 && f.Sha256 == empty && string.IsNullOrEmpty(f.Url)),
                    $"Empire r65 {tier}/{enemy}/{squid}/aim={aimpoints} carries exactly the selected relay shell");
                bool pinnedPotato = tier == "potato256";
                var pinnedMaterial = pinnedPotato ? "173d923cfd5db7ce72c7ea510a2454f13eee93dc34a4dbccda3c72925a67fe04" :
                    "0cafb01c1ec2bdf18129a17891e2239228ba66c5bad98cf53c37b3d615116080";
                var pinnedShell = pinned.Files.Where(f => f.Name.StartsWith(relay, StringComparison.Ordinal)).ToArray();
                var overlays = Enumerable.Range(1052, 11).Where(s => enemy != "native" || s != 1060)
                    .SelectMany(s => new[] { "", ".stream", ".gpu_resources" }.Select(sfx => prefix + s + sfx));
                var r66Preserved = prev25.Files.All(before =>
                {
                    var after = pinned.Files.Single(f => f.Name == before.Name);
                    if (before.Name == prefix + "1052")
                        return after.Sha256 != before.Sha256 && after.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{pinnedRevision}-files/{after.Sha256}";
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                });
                check(pinned.Version == pinnedRevision && pinned.ManifestSha256 == pinnedHash &&
                    pinned.Files.Count == (enemy == "native" ? 174 : 189) &&
                    r66Preserved &&
                    pinnedShell.Length == 3 &&
                    pinnedShell.Any(f => f.Name == relay && f.Size == (pinnedPotato ? 58512 : 58448) && f.Sha256 == pinnedMaterial && f.Url == root + pinnedMaterial) &&
                    pinnedShell.Any(f => f.Name == relay + ".gpu_resources" && f.Size == 317056 && f.Sha256 == geometry && f.Url == root + geometry) &&
                    pinnedShell.Any(f => f.Name == relay + ".stream" && f.Size == 0 && f.Sha256 == empty && string.IsNullOrEmpty(f.Url)) &&
                    overlays.All(name => pinned.Files.Any(f => f.Name == name)),
                    $"Empire r67 {tier}/{enemy}/{squid}/aim={aimpoints} preserves r66 base slots, pins relay shell 1051, and appends overlays 1058..1062");
            }
            else
            {
                var r49Count = enemy == "native" ? 47 : 53;
                var expectedR49Names = Enumerable.Range(0, r49Count)
                    .SelectMany(s => new[] { "", ".stream", ".gpu_resources" }.Select(sfx => prefix + s + sfx)).ToHashSet(StringComparer.Ordinal);
                var basePreserved = prev25.Files.All(before =>
                {
                    var after = pinned.Files.Single(f => f.Name == before.Name);
                    if (before.Name == prefix + "34")
                        return after.Sha256 != before.Sha256 && after.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{pinnedRevision}-files/{after.Sha256}";
                    return after.Sha256 == before.Sha256 && after.Size == before.Size && after.Url == before.Url;
                });
                check(pinned.Version == pinnedRevision && pinned.ManifestSha256 == pinnedHash &&
                    pinned.Files.Count == r49Count * 3 &&
                    pinned.Files.Select(f => f.Name).ToHashSet(StringComparer.Ordinal).SetEquals(expectedR49Names) &&
                    basePreserved,
                    $"Clones r49 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} preserves r48 base slots, repairs walker/CIS/potato256 slots, and appends patch_51..52");
            }
            var original = candidate.Files.Where(f => !f.Name.StartsWith(relay, StringComparison.Ordinal)).ToArray();
            bool onlyExpected = shell.Length == (empire ? 3 : 0) && original.Length == selected.Files.Count &&
                selected.Files.Zip(original).All(pair => {
                    var (before, after) = pair;
                    if (before.Name != after.Name) return false;
                    if (!changes.Remove(before.Name, out var delta))
                        return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
                    return before.Sha256 != after.Sha256 && after.Size == before.Size + delta.Growth &&
                        after.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{delta.Release}-files/{after.Sha256}";
                });
            check(candidate.Version == expectedRevision && candidate.ManifestSha256 == expectedHash &&
                onlyExpected && changes.Count == 0,
                $"{expectedRevision} {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} changes only the approved files, sizes and URLs");
            var resource = empire ? "Clonedivers.Tests.Empire.R58.Manifest.json" : "Clonedivers.Tests.Clones.R29.Manifest.json";
            using var stream = typeof(HellForgePack).Assembly.GetManifestResourceStream(resource)!;
            using var memory = new MemoryStream(); stream.CopyTo(memory);
            var previous = HellForgePack.ResolveSelection(memory.ToArray(), null, mode, tier, options);
            var prior = previous.Files.ToDictionary(f => f.Name, StringComparer.Ordinal);
            // Only the remixed voice and foley streams can change alongside the audio banks.
            var streams = empire ? new[] { 1034 } : mode == "commandos" ? new[] { 42 } : new[] { 38, 42 };
            var revision = empire ? "2026.12.12-r60" : "2026.12.12-r31";
            var audioRevision = empire ? "2026.12.10-r59" : "2026.12.10-r30";
            var audioSelection = selected;
            if (empire)
            {
                using var baseline = typeof(HellForgePack).Assembly.GetManifestResourceStream("Clonedivers.Tests.Empire.R59.Manifest.json")!;
                using var bytes = new MemoryStream(); baseline.CopyTo(bytes);
                audioSelection = HellForgePack.ResolveSelection(bytes.ToArray(), null, mode, tier, options);
                const string slot = "9ba626afa44a3aa3.patch_1050";
                const string effect = "4fa3d9832a2ca6309630dd1326319d34b52a161d74eb82b7f1112a4efde94e3e";
                const string empty = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
                var additions = selected.Files.Where(f => f.Name.StartsWith(slot, StringComparison.Ordinal)).ToList();
                var others = selected.Files.Where(f => !f.Name.StartsWith(slot, StringComparison.Ordinal))
                    .Select(f => (f.Name, f.Size, f.Sha256, f.Url));
                check(audioSelection.ManifestSha256 == "3a44b513682512ba3e8ee4d4a476eb05ac5f1eaceaabff5307e2a50f5f9b629d" &&
                    others.SequenceEqual(audioSelection.Files.Select(f => (f.Name, f.Size, f.Sha256, f.Url))) &&
                    additions.Count == 3 && additions.Any(f => f.Name == slot && f.Size == 5504 && f.Sha256 == effect &&
                        f.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{revision}-files/{effect}") &&
                    new[] { ".stream", ".gpu_resources" }.All(suffix => additions.Any(f =>
                        f.Name == slot + suffix && f.Size == 0 && f.Sha256 == empty && string.IsNullOrEmpty(f.Url))),
                    $"r60 {tier}/{enemy}/{squid}/aim={aimpoints} retains all r59 files in order and adds only the private E-Web triplet");
            }
            else
            {
                using var baseline = typeof(HellForgePack).Assembly.GetManifestResourceStream("Clonedivers.Tests.Clones.R30.Manifest.json")!;
                using var bytes = new MemoryStream(); baseline.CopyTo(bytes);
                audioSelection = HellForgePack.ResolveSelection(bytes.ToArray(), null, mode, tier, options);
                var repaired = new HashSet<string>(StringComparer.Ordinal) {
                    "9ba626afa44a3aa3.patch_7", "9ba626afa44a3aa3.patch_15", "9ba626afa44a3aa3.patch_28"
                };
                bool identical = audioSelection.Files.Count == selected.Files.Count &&
                    audioSelection.Files.Zip(selected.Files).All(pair => {
                        var (before, after) = pair;
                        if (before.Name != after.Name || before.Size != after.Size) return false;
                        if (repaired.Remove(before.Name))
                            return before.Sha256 != after.Sha256 &&
                                after.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{revision}-files/{after.Sha256}";
                        return before.Sha256 == after.Sha256 && before.Url == after.Url;
                    });
                check(audioSelection.ManifestSha256 == "49b84377f8bc040b0fe4888bb787a62a1666331ae01bb943cfd3a349384db479" &&
                      identical && repaired.Count == 0,
                    $"r31 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints} only repairs the three extraction radio MAINs over r30");
            }
            var sha = empire ? "3492f94c9624dfdaa748897211a86d7c153fd79e9670c7f3a3494d730dac1589" : "b32f4ae0087d6121d6cb983c25681638148568271f9ac4146050e384842d8c80";
            var changedStreams = new HashSet<string>(StringComparer.Ordinal);
            bool exact = audioSelection.Files.Count == prior.Count && audioSelection.Files.All(f => {
                if (!prior.Remove(f.Name, out var before)) return false;
                if (before.Sha256 == f.Sha256) return before.Size == f.Size && before.Url == f.Url;
                if (f.Name.EndsWith(".gpu_resources", StringComparison.Ordinal)) return false;
                if (f.Name.EndsWith(".stream", StringComparison.Ordinal)) changedStreams.Add(f.Name);
                return f.Size > 0 && f.Url == $"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{audioRevision}-files/{f.Sha256}";
            });
            var expectedStreams = streams.Select(slot => $"9ba626afa44a3aa3.patch_{slot}.stream")
                .Where(name => previous.Files.Any(f => f.Name == name));
            check(selected.Version == revision && selected.ManifestSha256 == sha && exact && prior.Count == 0 &&
                changedStreams.SetEquals(expectedStreams) &&
                selected.Files.All(f => !f.Name.Contains("patch_110", StringComparison.Ordinal)),
                $"candidate {mode}/{tier}/{enemy}/{squid}/aim={aimpoints}: exact catalog, unchanged base visuals, expected audio streams and download pins");
            combinations++;
        }
        check(combinations == 270, "all270 candidate appearance selections validated across both packs and five tiers");
    }
}

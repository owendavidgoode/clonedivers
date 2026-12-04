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
        var currentBytes = Read("Clonedivers.HellForge.Manifest.json");
        var oldBytes = Read("Clonedivers.Tests.Clones.R26.Manifest.json");
        var acceptedBytes = Read("Clonedivers.Tests.Clones.R27.Armored07.Manifest.json");
        var current = Manifest.Parse(Encoding.UTF8.GetString(currentBytes));
        var old = Manifest.Parse(Encoding.UTF8.GetString(oldBytes));
        var accepted = Manifest.Parse(Encoding.UTF8.GetString(acceptedBytes));
        var currentSha = Convert.ToHexString(SHA256.HashData(currentBytes)).ToLowerInvariant();
        var oldSha = Convert.ToHexString(SHA256.HashData(oldBytes)).ToLowerInvariant();
        var acceptedSha = Convert.ToHexString(SHA256.HashData(acceptedBytes)).ToLowerInvariant();
        check(currentSha == "87fa56dc270d94487e346943bbd00a9955a03a18312246f8e5a78ad850679dc5" &&
            acceptedSha == "50be8936ea11f6ff3638e4f31d704a24a4767a2c9cba36fef7865f52760f8240",
            "draft r27 embeds lifecycle0.3.2 and exact corrected FX12 MAIN while preserving accepted Armored07 comparison bytes");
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
            var selected = HellForgePack.PinnedSelection(mode, tier, options);
            var previous = HellForgePack.Select(old, oldSha, mode, tier, options);
            var acceptedSelection = HellForgePack.Select(accepted, acceptedSha, mode, tier, options);
            var count = enemy == "native" ? 43 : 48;
            var names = selected.Files.Select(f => f.Name).ToHashSet(StringComparer.Ordinal);
            var expected = Enumerable.Range(0, count).SelectMany(slot => new[] { "", ".stream", ".gpu_resources" }
                .Select(suffix => $"9ba626afa44a3aa3.patch_{slot}{suffix}")).ToHashSet(StringComparer.Ordinal);
            var unchanged = previous.Files.All(before => {
                var slot = before.Name.Split(".patch_")[1].Split('.')[0];
                if (before.Name == "9ba626afa44a3aa3.patch_22")
                    return CorrectedClonesMain(before, selected.Files.Single(f => f.Name == before.Name), tier);
                if (slot == "16" || (slot == "35" && enemy != "native")) return true;
                var after = selected.Files.Single(f => f.Name == before.Name);
                return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
            });
            var lifecycleOnly = acceptedSelection.Files.All(before => {
                var after = selected.Files.Single(f => f.Name == before.Name);
                if (before.Name == "9ba626afa44a3aa3.patch_22") return CorrectedClonesMain(before, after, tier);
                if (before.Name == "9ba626afa44a3aa3.patch_35" && enemy != "native")
                    return after.Size - before.Size == 9744 && after.Sha256 != before.Sha256;
                return before.Sha256 == after.Sha256 && before.Size == after.Size && before.Url == after.Url;
            });
            check(selected.Version == "2026.12.04-r27" && selected.ManifestSha256 == currentSha &&
                selected.Files.Count == count * 3 && names.SetEquals(expected) && unchanged && lifecycleOnly &&
                selected.Files.All(f => !f.Name.Contains("patch_110", StringComparison.Ordinal)),
                $"r27 {mode}/{tier}/{enemy}/{squid}/aim={aimpoints}: draft contiguous/trial-free, only exact FX12 MAIN and lifecycle Lua MAIN differ from accepted r27");
            combinations++;
        }
        check(combinations == 180, "all180 draft r27 selections compared with accepted Armored07 r27 and historical r26");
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
        check(upgradedEmpire.SelectionKey.StartsWith($"r56/{HellForgePack.SupportedBuild}/empire/", StringComparison.Ordinal) &&
            upgradedEmpire.SelectionKey != upgradedEmpire.AppliedSelection,
            "Empire r56 selection identity invalidates an applied r55 preparation without rewriting historical receipts");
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
            var after = HellForgePack.PinnedSelection("empire", tier, options);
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
}

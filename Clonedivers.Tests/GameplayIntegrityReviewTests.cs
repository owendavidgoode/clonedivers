using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;

namespace Clonedivers.Tests;

internal static class GameplayIntegrityReviewTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        foreach (var scenario in new[] { "clean", "extra", "changed", "missing" })
        {
            var forge = Path.Combine(root, scenario, "Forge");
            var folder = Path.Combine(forge, "mods", "fixture");
            Directory.CreateDirectory(folder);
            var archive = Path.Combine(forge, "mods", "fixture.zip");
            using (var zip = ZipFile.Open(archive, ZipArchiveMode.Create))
            {
                using var writer = new StreamWriter(zip.CreateEntry("core/payload.patch_0").Open());
                writer.Write("pinned original");
            }
            ZipFile.ExtractToDirectory(archive, folder);
            var contentHash = new string('a', 64);
            var artifact = new GameplayArtifact("pack.fixture", "Fixture", "", "", new FileInfo(archive).Length,
                Convert.ToHexString(SHA256.HashData(await File.ReadAllBytesAsync(archive))).ToLowerInvariant(), contentHash, "fixture");
            if (scenario == "extra") await File.WriteAllTextAsync(Path.Combine(folder, "core", "unexpected.patch_99"), "unverified extra content");
            if (scenario == "changed") await File.WriteAllTextAsync(Path.Combine(folder, "core", "payload.patch_0"), "changed original");
            if (scenario == "missing") File.Delete(Path.Combine(folder, "core", "payload.patch_0"));
            var mod = new HellForgeMod(artifact.Id, artifact.Name, true, folder, ["pack"], Archive: archive);
            var client = new HellForgeClient(forge, new HashCommands(contentHash));
            var method = typeof(HellForgeClient).GetMethod("InstalledGameplayHashAsync", BindingFlags.Instance | BindingFlags.NonPublic)!;
            bool accepted;
            try { accepted = await (Task<string>)method.Invoke(client, [mod, artifact, CancellationToken.None])! == contentHash; }
            catch (InvalidDataException) { accepted = false; }
            check(accepted == (scenario == "clean"), "retained ZIP attestation checks unpacked file inventory: " + scenario);
        }
    }

    sealed class HashCommands(string hash) : IHellForgeCommands
    {
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            if (args[0] != "mod-hash") throw new InvalidOperationException("Fixture only supports local hashing.");
            return Task.FromResult(JsonSerializer.SerializeToElement(new { hash }));
        }
    }
}

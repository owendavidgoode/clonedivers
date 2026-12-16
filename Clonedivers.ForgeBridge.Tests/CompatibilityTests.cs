using System.Text.Json;
using System.Text.Json.Nodes;
using Clonedivers;

namespace Clonedivers.ForgeBridge.Tests;

internal static class CompatibilityTests
{
    static JsonObject Status(string root) => JsonSerializer.SerializeToNode(new {
        install = root, hellforge = "0.5.0-beta (d8a8b46)", engine = "0.1.58", modSdk = 20, gameBuild = HellForgePack.SupportedBuild,
        networkBlock = "wfp", ready = new { gameCopy = true, sessionRunner = true, linuxNamespace = false },
        settings = new { sandbox = true, multiplayer = true, localPlayFab = true },
        session = new { running = false, lastStatus = (string?)null, lastFailure = (string?)null }
    })!.AsObject();
    static JsonElement Element(JsonNode node) => JsonSerializer.SerializeToElement(node);
    internal static async Task RunAsync(Action<bool, string> check)
    {
        var root = Path.Combine(Path.GetTempPath(), "clonedivers-compatibility-" + Guid.NewGuid().ToString("N"));
        var install = Path.Combine(root, "installation");
        check(HellForgeClient.PinnedProblem(Element(Status(install))) == null, "the pinned Windows HF/engine/SDK/WFP/sandbox status is accepted");
        var updated = Status(install);
        updated["gameBuild"] = "27243501";
        check(HellForgeClient.PinnedProblem(Element(updated))?.Contains("25480438") == true,
            "a ready Forge copy on Steam build 27243501 reports the required separate build 25480438");
        updated.Remove("gameBuild");
        check(HellForgeClient.PinnedProblem(Element(updated)) != null, "missing Forge build cannot pass the compatibility check");
        foreach (var name in new[] { "engine", "sdk", "sdk-string", "sdk-overflow", "hf", "hf-040", "missing-engine", "missing-sdk", "sandbox-off", "missing-sandbox", "no-isolation", "linux-marker-in-windows" })
        {
            var status = Status(install);
            switch (name)
            {
                case "engine": status["engine"] = "0.1.47"; break;
                case "sdk": status["modSdk"] = 16; break;
                case "sdk-string": status["modSdk"] = "20"; break;
                case "sdk-overflow": status["modSdk"] = long.MaxValue; break;
                case "hf": status["hellforge"] = "0.5.0"; break;
                case "hf-040": status["hellforge"] = "0.4.0-beta"; break;
                case "missing-engine": status.Remove("engine"); break;
                case "missing-sdk": status.Remove("modSdk"); break;
                case "sandbox-off": status["settings"]!["sandbox"] = false; break;
                case "missing-sandbox": status["settings"]!.AsObject().Remove("sandbox"); break;
                case "no-isolation": status["networkBlock"] = "none"; break;
                case "linux-marker-in-windows": status["networkBlock"] = "linux-netns"; break;
            }
            check(HellForgeClient.PinnedProblem(Element(status)) != null, "changed or unverifiable pin fails closed: " + name);
        }
        var linux = Status(install); linux["networkBlock"] = "linux-netns"; linux["ready"]!["linuxNamespace"] = true;
        check(HellForgeClient.PinnedProblem(Element(linux), linuxNamespace: true) == null, "the namespace bridge requires the actual Linux isolation status fields");
        linux["ready"]!["linuxNamespace"] = false;
        check((HellForgeClient.PinnedProblem(Element(linux), linuxNamespace: true) == null) == OperatingSystem.IsLinux() && HellForgeClient.PinnedProblem(Element(Status(install)), linuxNamespace: true) != null,
            "native control delegates namespace entry to the official runner; a Wine bridge still requires entry and neither accepts WFP as Linux isolation");
        Directory.CreateDirectory(root);
        try
        {
            var commands = new Commands(install); var client = new HellForgeClient(install, commands);
            check((await client.StatusAsync()).CompatibilityProblem != null, "incompatibility remains a read-only diagnostic instead of hiding session status");
            foreach (var action in new Func<Task>[] { () => client.PrepareRegularAsync(), () => client.SelectAccountAsync(), () => client.PlayRegularAsync(), () => client.RecoverInterruptedPackAsync() })
            {
                bool refused = false;
                try { await action(); } catch (InvalidDataException) { refused = true; }
                check(refused && commands.Calls.All(c => c == "status"), "an incompatible idle runtime cannot receive a prepare/account/launch/recovery mutation");
            }
            commands.Running = true;
            check((await client.StatusAsync()) is { Running: true, GameCopyReady: false, CompatibilityProblem: not null }, "an incompatible active session preserves its staged gameCopy=false status");
            await client.EndSessionAsync();
            check(!commands.Running && commands.Calls.Count(c => c == "stop") == 1 && commands.Calls.All(c => c is "status" or "stop"),
                "End session still completes official cleanup when engine compatibility changes");
        }
        finally
        {
            var full = Path.GetFullPath(root);
            if (!full.StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(Path.GetTempPath())) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase) ||
                !Path.GetFileName(full).StartsWith("clonedivers-compatibility-", StringComparison.Ordinal)) throw new IOException("Invalid fixture cleanup path.");
            Directory.Delete(full, true);
        }
    }
    sealed class Commands(string root) : IHellForgeCommands
    {
        readonly string run = Path.Combine(root, "logs", "sessions", Guid.NewGuid().ToString("N"));
        internal bool Running;
        internal List<string> Calls = [];
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default)
        {
            ct.ThrowIfCancellationRequested(); Calls.Add(args[0]);
            if (args[0] == "stop" && args.SequenceEqual(new[] { "stop", "--run", run })) { Running = false; return Task.FromResult(JsonSerializer.SerializeToElement(new { @event = "stopping" })); }
            if (args[0] != "status") throw new Exception("Unexpected mutation in compatibility fixture: " + args[0]);
            var status = Status(root); status["engine"] = "0.1.42"; status["session"]!["running"] = Running;
            status["session"]!["lastRun"] = run; status["ready"]!["gameCopy"] = !Running;
            return Task.FromResult(Element(status));
        }
    }
}

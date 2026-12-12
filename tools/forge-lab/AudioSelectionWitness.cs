// Compile alongside the shared ForgeBridge source (see AUDIO-QA.md).
using Clonedivers;
using System.Text.Json;
using System.Security.Cryptography;
using System.Text;

try
{
    await Run(args);
}
catch (Exception error) when (error is IOException or InvalidDataException or ArgumentException or UnauthorizedAccessException)
{
    Console.Error.WriteLine(error.Message);
    Environment.ExitCode = 1;
}

static async Task Run(string[] args)
{
    if (args is ["--export", var requestedMode, var requestedTier, var outputDir, var flags, .. var sources])
    {
        if (requestedMode is not ("empire" or "clonedivers" or "commandos")
            || requestedTier is not ("full" or "lighter" or "reduced1024" or "reduced512" or "potato256")
            || sources.Length == 0)
            throw new ArgumentException("Supply an exact mode, tier, new output directory, options and source roots.");
        foreach (var source in sources)
            if (!Directory.Exists(source))
                throw new DirectoryNotFoundException(source);
        if (Path.Exists(outputDir))
            throw new IOException("Supply a fresh export directory.");
        string[] names = ["droids", "mixed-droids", "covenant", "mixed-covenant", "aimpoints"];
        string[] enabled = flags switch {
            "mixed" => names, "default" or "none" => [],
            _ => flags.Split(',')
        };
        if (enabled.Except(names).Any() || enabled.Distinct().Count() != enabled.Length
            || enabled.Contains("mixed-droids") && !enabled.Contains("droids")
            || enabled.Contains("mixed-covenant") && !enabled.Contains("covenant"))
            throw new ArgumentException("Use default, mixed, none or comma-separated supported option names.");
        var changes = flags == "default" ? null : names.ToDictionary(key => key, key => enabled.Contains(key));
        var requested = HellForgePack.PinnedSelection(requestedMode, requestedTier, changes);
        if (requested.Texture != requestedTier || requested.Mode != requestedMode)
            throw new InvalidDataException("Launcher did not resolve the requested mode and tier.");
        var plan = await HellForgePack.PlanAsync(requested, outputDir, sources);
        if (plan.Missing.Count != 0)
            throw new IOException($"{requestedMode} missing {plan.Missing.Count} files in local sources");
        await HellForgePack.ExportAsync(plan, download: false);
        await HellForgePack.VerifyAsync(plan.Output, requested, CancellationToken.None);
        Console.WriteLine(JsonSerializer.Serialize(new {
            plan.Output, requested.ManifestSha256, requested.Mode, requested.Texture, requested.Options,
            verifiedFiles = requested.Files.Count
        }));
        return;
    }
    if (args is ["--exports", var cloneSource, var empireSource, var root])
    {
        if (Path.Exists(root))
            throw new IOException("Supply a fresh export directory.");
        foreach (var (mode, source) in new[] { ("commandos", cloneSource), ("empire", empireSource) })
        {
            if (!Directory.Exists(source))
                throw new DirectoryNotFoundException(source);
            var selection = HellForgePack.PinnedSelection(mode, "full", new Dictionary<string, bool> {
                ["droids"] = true, ["mixed-droids"] = true, ["covenant"] = true,
                ["mixed-covenant"] = true, ["aimpoints"] = true
            });
            var plan = await HellForgePack.PlanAsync(selection, Path.Combine(root, mode), new[] { source });
            if (plan.Missing.Count != 0)
                throw new IOException($"{mode} missing {plan.Missing.Count} files in local sources");
            await HellForgePack.ExportAsync(plan, download: false);
            await HellForgePack.VerifyAsync(plan.Output, selection, CancellationToken.None);
            Console.WriteLine($"{mode} verified");
        }
        return;
    }
    if (args.Length != 1 || args[0].StartsWith("--"))
        throw new ArgumentException("Provide a new witness JSON path or --exports CLONES_FULL EMPIRE_FULL OUTPUT_DIR or --export MODE TIER OUTPUT_DIR OPTIONS ROOT...");

    var rows = new List<object>();
    foreach (bool empire in new[] { false, true })
    foreach (string tier in new[] { "full", "lighter", "reduced1024", "reduced512", "potato256" })
    foreach (bool commandos in new[] { false, true })
    foreach (int droids in new[] { 0, 1, 2 })
    foreach (bool aim in new[] { false, true })
    foreach (int covenant in new[] { 0, 1, 2 })
    {
        var mode = empire ? "empire" : commandos ? "commandos" : "clonedivers";
        var options = new Dictionary<string, bool> {
            ["empire"] = empire, ["commandos"] = commandos, ["aimpoints"] = aim,
            ["droids"] = droids > 0, ["mixed-droids"] = droids == 2,
            ["covenant"] = covenant > 0, ["mixed-covenant"] = covenant == 2
        };
        var selection = HellForgePack.PinnedSelection(mode, tier, options);
        var selector = tier + "/" + mode + "/" + String.Join(",", options.Where(k => k.Value)
            .Select(k => k.Key).OrderBy(key => key, StringComparer.Ordinal));
        var payload = String.Concat(selection.Files.OrderBy(f => f.Name, StringComparer.Ordinal)
            .Select(f => $"{f.Name}\t{f.Size}\t{f.Sha256}\n"));
        var sha256 = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(payload))).ToLowerInvariant();
        rows.Add(new { selector, sha256, selection.ManifestSha256, selection.Texture, selection.Mode });
    }
    using var output = File.Open(args[0], FileMode.CreateNew);
    JsonSerializer.Serialize(output, rows);
}

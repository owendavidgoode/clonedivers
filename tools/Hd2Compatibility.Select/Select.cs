using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Clonedivers;

static class CompatibilitySelect
{
    static int Main(string[] args)
    {
        if (args.Length != 2 || File.Exists(args[1])) throw new ArgumentException("manifest fresh-output-json");
        var raw = File.ReadAllBytes(args[0]);
        var pack = Manifest.Parse(Encoding.UTF8.GetString(raw)).Pack ?? throw new InvalidDataException("Missing pack.");
        var options = new JsonSerializerOptions { WriteIndented = true, PropertyNamingPolicy = JsonNamingPolicy.CamelCase };
        var sets = new Dictionary<string, List<PackFile>>();
        var selections = new List<object>();
        // A split catalog only supplies its own modes. Never report an empty file set as a pass.
        bool HasMode(string mode) => pack.Files.Any(f => f.Modes == null || f.Modes.Contains(mode, StringComparer.OrdinalIgnoreCase));
        var modes = new List<LauncherMode>();
        if (HasMode("clonedivers")) modes.Add(LauncherMode.Clonedivers);
        if (HasMode("commandos") && pack.Options.Any(o => o.Id.Equals(LauncherModes.CommandoOption, StringComparison.OrdinalIgnoreCase)))
            modes.Add(LauncherMode.CommandoDivers);
        if (HasMode("empire") && LauncherModes.SupportsEmpire(pack)) modes.Add(LauncherMode.EmpireDivers);
        if (modes.Count == 0) throw new InvalidDataException("No selectable pack modes.");
        foreach (var profile in PackProfiles.Supported(pack).Select(p => p.Id))
        foreach (var droids in new[] { false, true }) foreach (var covenant in new[] { false, true })
        foreach (var delta in new[] { false, true }) foreach (var aimpoints in new[] { false, true })
        foreach (var mode in modes)
        {
            var requested = new Dictionary<string, bool> { ["droids"] = droids, ["covenant"] = covenant, ["commandos"] = delta, ["aimpoints"] = aimpoints };
            var settings = new Settings { TextureProfile = profile, Options = requested };
            var flags = LauncherModes.OptionsFor(settings, pack, mode);
            var files = Pack.EffectiveFiles(pack, id => flags[id], profile);
            if (files.Count == 0) throw new InvalidDataException($"No files for {mode} / {profile}.");
            var id = Convert.ToHexString(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes(files, options))).ToLowerInvariant();
            sets.TryAdd(id, files);
            selections.Add(new { profile, mode = mode.ToString(), requestedOptions = requested, effectiveOptions = flags, fileSet = id });
        }
        var report = new { passed = true, manifestSha256 = Convert.ToHexString(SHA256.HashData(raw)).ToLowerInvariant(), productionSelector = "LauncherModes.OptionsFor + Pack.EffectiveFiles", requestedStates = selections.Count, uniqueFileSets = sets.Count, selections, fileSets = sets };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(args[1]))!);
        File.WriteAllText(args[1], JsonSerializer.Serialize(report, options));
        Console.WriteLine($"PASS {selections.Count} selections / {sets.Count} distinct file sets (manifest build {pack.GameBuild ?? "unknown"}, selection only)");
        return 0;
    }
}

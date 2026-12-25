using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

/// <summary>
/// Reversibly applies and restores the Level 12 ULTRAKILL / Full Clone Wars crowd-scaling engine
/// and render profile (Stingray fiber job pool 32,768, D3D12 256 MiB scratch, Wwise 2 MiB queue /
/// 64 MiB pool, distance LOD step-down with close-up HQ bubble, trample off, and Lua SEAF scan
/// storm suppression) while preserving SHA-256-verified byte-exact originals in &lt;cacheRoot&gt;/ultrakill/.
/// </summary>
public static class UltrakillRuntimeProfile
{
    public const string ManifestFileName = "ultrakill-backup-manifest.json";
    static readonly UTF8Encoding Utf8NoBom = new(encoderShouldEmitUTF8Identifier: false);
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };

    public sealed record BackedUpFileEntry(
        string RelativeInstallPath,
        string BackupFileName,
        long OriginalBytes,
        string OriginalSha256);

    public sealed class BackupManifest
    {
        public int Format { get; set; } = 1;
        public string InstallRoot { get; set; } = "";
        public DateTimeOffset CreatedUtc { get; set; } = DateTimeOffset.UtcNow;
        public int LodMigratedVersion { get; set; }
        public List<BackedUpFileEntry> Files { get; set; } = [];
    }

    public static string GetBackupDirectory(string installRoot)
    {
        var root = NormalizeSafeInstallRoot(installRoot);
        var cacheRoot = HellForgeCacheLocation.Resolve(root);
        var ultrakillRoot = Path.Combine(cacheRoot, "ultrakill");
        if (Directory.Exists(ultrakillRoot)) FileSafety.RejectLink(ultrakillRoot);
        var identitySource = OperatingSystem.IsWindows() ? root.ToLowerInvariant() : root;
        var rootHash = Convert.ToHexString(SHA256.HashData(Utf8NoBom.GetBytes(identitySource))).ToLowerInvariant()[..16];
        var rawLeaf = Path.GetFileName(root);
        var safeLeaf = Regex.Replace(string.IsNullOrWhiteSpace(rawLeaf) ? "install" : rawLeaf, @"[^A-Za-z0-9._-]", "_");
        if (safeLeaf.Length > 32) safeLeaf = safeLeaf[..32];
        return Path.Combine(ultrakillRoot, $"{safeLeaf}-{rootHash}");
    }

    /// <summary>
    /// Synchronizes Stingray job/Wwise/D3D12 settings in &lt;installRoot&gt;/game/data/settings.ini and
    /// crowd-rendering overrides in &lt;installRoot&gt;/userdata/profiles/*/user_settings.config.
    /// Captures byte-exact originals before the first apply. Standard restores pristine files
    /// byte-for-byte and rolls back only unchanged preset values in player-edited files.
    /// </summary>
    public static bool SyncEngineFiles(string installRoot, bool enableUltrakill)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return false;
        var root = NormalizeSafeInstallRoot(installRoot);
        var marker = Path.Combine(root, "hellforge-install.json");
        if (!File.Exists(marker)) return false; // Skip synthetic partial test roots that lack a Forge layout.
        FileSafety.RejectLink(marker);

        var backupDir = GetBackupDirectory(root);
        var manifestPath = Path.Combine(backupDir, ManifestFileName);

        if (!enableUltrakill)
            return RestoreOriginals(root, backupDir, manifestPath);

        var targets = DiscoverTargetConfigFiles(root);
        if (targets.Count == 0) return false;

        Directory.CreateDirectory(backupDir);
        FileSafety.RejectLink(backupDir);
        var originalsDir = FileSafety.Child(backupDir, "originals");
        Directory.CreateDirectory(originalsDir);
        FileSafety.RejectLink(originalsDir);

        bool hadManifest = File.Exists(manifestPath);
        var manifest = hadManifest
            ? LoadExistingManifestOrThrow(root, manifestPath)
            : new BackupManifest { Format = 1, InstallRoot = root, LodMigratedVersion = 1 };
        bool runLodMigration = hadManifest && manifest.LodMigratedVersion < 1;
        var existingRel = manifest.Files.ToDictionary(f => f.RelativeInstallPath, PlatformPaths.Comparer);
        bool manifestDirty = !hadManifest;

        foreach (var fullTarget in targets)
        {
            FileSafety.RejectLink(fullTarget);
            var rel = Path.GetRelativePath(root, fullTarget).Replace('\\', '/');
            if (!existingRel.ContainsKey(rel))
            {
                var rawOrig = File.ReadAllBytes(fullTarget);
                var origSha = Convert.ToHexString(SHA256.HashData(rawOrig)).ToLowerInvariant();
                var backupLeaf = Convert.ToHexString(SHA256.HashData(Utf8NoBom.GetBytes(rel))).ToLowerInvariant()[..24] + "_" + Path.GetFileName(fullTarget);
                var backupFile = FileSafety.Child(originalsDir, backupLeaf);
                WriteBytesAtomic(backupFile, rawOrig);
                var entry = new BackedUpFileEntry(rel, backupLeaf, rawOrig.Length, origSha);
                manifest.Files.Add(entry);
                existingRel[rel] = entry;
                manifestDirty = true;
            }
        }

        // Persist the clean backup manifest atomically BEFORE mutating any target file.
        if (manifestDirty)
            WriteBytesAtomic(manifestPath, Utf8NoBom.GetBytes(JsonSerializer.Serialize(manifest, Json)));

        foreach (var fullTarget in targets)
        {
            var rel = Path.GetRelativePath(root, fullTarget).Replace('\\', '/');
            var currentText = File.ReadAllText(fullTarget, Encoding.UTF8);
            string patchedText;
            if (rel.Equals("game/data/settings.ini", StringComparison.OrdinalIgnoreCase))
            {
                patchedText = ApplySettingsIniOverrides(currentText);
            }
            else
            {
                var baseText = currentText;
                if (runLodMigration &&
                    string.Equals(TryExtractScalarKey(baseText, "lod_selection_multiplier"), "0.6", StringComparison.Ordinal) &&
                    existingRel.TryGetValue(rel, out var backupEntry))
                {
                    var origBytes = ReadVerifiedBackupBytesOrThrow(originalsDir, backupEntry);
                    var origText = Encoding.UTF8.GetString(origBytes);
                    var origLod = TryExtractScalarKey(origText, "lod_selection_multiplier");
                    if (origLod != null && !string.Equals(origLod, "0.6", StringComparison.Ordinal))
                        baseText = ReplaceScalarKey(baseText, "lod_selection_multiplier", origLod);
                }
                patchedText = ApplyUserSettingsOverrides(baseText);
            }

            if (!string.Equals(currentText, patchedText, StringComparison.Ordinal))
                WriteBytesAtomic(fullTarget, Utf8NoBom.GetBytes(patchedText));
        }

        if (runLodMigration)
        {
            manifest.LodMigratedVersion = 1;
            WriteBytesAtomic(manifestPath, Utf8NoBom.GetBytes(JsonSerializer.Serialize(manifest, Json)));
        }
        return true;
    }

    public static bool RestoreOriginals(string installRoot)
    {
        if (string.IsNullOrWhiteSpace(installRoot)) return false;
        var root = NormalizeSafeInstallRoot(installRoot);
        var backupDir = GetBackupDirectory(root);
        return RestoreOriginals(root, backupDir, Path.Combine(backupDir, ManifestFileName));
    }

    static bool RestoreOriginals(string root, string backupDir, string manifestPath)
    {
        if (!File.Exists(manifestPath)) return false;
        FileSafety.RejectLink(backupDir);
        FileSafety.RejectLink(manifestPath);

        var manifest = LoadExistingManifestOrThrow(root, manifestPath);
        var originalsDir = FileSafety.Child(backupDir, "originals");
        FileSafety.RejectLink(originalsDir);

        foreach (var entry in manifest.Files)
        {
            var origBytes = ReadVerifiedBackupBytesOrThrow(originalsDir, entry);

            var targetPath = Path.GetFullPath(Path.Combine(root, entry.RelativeInstallPath.Replace('/', Path.DirectorySeparatorChar)));
            if (!targetPath.StartsWith(root + Path.DirectorySeparatorChar, PlatformPaths.Comparison))
                throw new InvalidDataException("ULTRAKILL restore target escaped installation root.");
            for (var dir = new DirectoryInfo(Path.GetDirectoryName(targetPath)!); dir != null && dir.FullName.Length >= root.Length; dir = dir.Parent)
                FileSafety.RejectLink(dir.FullName);

            FileSafety.RejectLink(targetPath);
            byte[] liveBytes;
            try { liveBytes = File.ReadAllBytes(targetPath); }
            catch (IOException e) when ((e is FileNotFoundException or DirectoryNotFoundException) &&
                targetPath.StartsWith(Path.Combine(root, "userdata", "profiles") + Path.DirectorySeparatorChar, PlatformPaths.Comparison))
            {
                continue; // A reset or deleted profile/save must stay deleted.
            }
            if (liveBytes.AsSpan().SequenceEqual(origBytes)) continue; // Retry after an interrupted restore.

            using var reader = new StreamReader(new MemoryStream(origBytes), Encoding.UTF8);
            var original = reader.ReadToEnd();
            bool ini = entry.RelativeInstallPath.Equals("game/data/settings.ini", StringComparison.OrdinalIgnoreCase);
            var preset = ini ? ApplySettingsIniOverrides(original) : ApplyUserSettingsOverrides(original);
            if (preset == original) continue;
            if (liveBytes.AsSpan().SequenceEqual(Utf8NoBom.GetBytes(preset)))
            {
                WriteBytesAtomic(targetPath, origBytes);
                continue;
            }

            // Use the same keys, blocks and values as activation. Never normalize unrelated edits.
            using var liveReader = new StreamReader(new MemoryStream(liveBytes), new UTF8Encoding(false, true));
            var live = liveReader.ReadToEnd();
            var restored = ini ? ApplySettingsIniOverrides(live, original) : ApplyUserSettingsOverrides(live, original);
            if (restored == live) continue;
            var encoding = liveReader.CurrentEncoding;
            WriteBytesAtomic(targetPath, [.. encoding.GetPreamble(), .. encoding.GetBytes(restored)]);
        }

        // A failed retirement must leave every verified original available for retry.
        File.Delete(manifestPath);
        foreach (var entry in manifest.Files)
        {
            var backupFile = FileSafety.Child(originalsDir, entry.BackupFileName);
            File.Delete(backupFile);
        }
        try
        {
            if (Directory.Exists(originalsDir) && !Directory.EnumerateFileSystemEntries(originalsDir).Any())
                Directory.Delete(originalsDir);
            if (Directory.Exists(backupDir) && !Directory.EnumerateFileSystemEntries(backupDir).Any())
                Directory.Delete(backupDir);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return true;
    }

    /// <summary>
    /// Suppresses Smarter SEAF 1.0.4's 500k–900k/sec Lua FFI ReadProcessMemory storm when Level 12 ULTRAKILL /
    /// Clone Wars theater is armed (keeping the mod enabled so Squad Match Codes stay identical), restores it
    /// when disarmed, and ensures Smarter Guard Dogs &amp; Sentries keeps SEAF Safety, Sentry Safety, Targeting
    /// Laser, and Targeting Marker OFF so turrets shoot enemies in heavy Clone/Stormtrooper SEAF battles and
    /// Star Wars Guard Dog lasers have no barrel-laser visual conflict.
    /// </summary>
    public static async Task SyncCompanionModOptionsAsync(
        Func<string[], CancellationToken, Task> runCliAsync,
        HellForgeMods? catalog,
        bool enableUltrakill,
        CancellationToken ct = default)
    {
        ArgumentNullException.ThrowIfNull(runCliAsync);
        if (catalog == null) return;

        var smarterSeaf = catalog.Mods.SingleOrDefault(m => m.Id == HellForgePreset.SmarterSeaf && m.Enabled);
        if (smarterSeaf != null)
        {
            bool anyOn = smarterSeaf.Options == null || smarterSeaf.Options.Length == 0 || smarterSeaf.Options.Any(o => o.On);
            bool allOn = smarterSeaf.Options != null && smarterSeaf.Options.Length > 0 && smarterSeaf.Options.All(o => o.On);
            if (enableUltrakill && anyOn)
                await runCliAsync(["mod-pack", "--id", HellForgePreset.SmarterSeaf, "--all", "no"], ct).ConfigureAwait(false);
            else if (!enableUltrakill && !allOn)
                await runCliAsync(["mod-pack", "--id", HellForgePreset.SmarterSeaf, "--all", "yes"], ct).ConfigureAwait(false);
        }

        var dogs = catalog.Mods.SingleOrDefault(m => m.Id == HellForgePreset.GuardDogs && m.Enabled);
        if (dogs != null)
        {
            foreach (var offOption in HellForgePreset.GuardDogsRequiredOffOptions.Concat(HellForgePreset.GuardDogsAuxiliaryOffOptions))
            {
                if (dogs.Options?.SingleOrDefault(o => o.Name == offOption) is { On: true })
                    await runCliAsync(["mod-pack", "--id", HellForgePreset.GuardDogs, "--option", offOption, "--on", "no"], ct).ConfigureAwait(false);
            }
        }
    }

    public static string ApplySettingsIniOverrides(string sjson) => ApplySettingsIniOverrides(sjson, null);

    static string ApplySettingsIniOverrides(string sjson, string? restoreFrom)
    {
        ArgumentNullException.ThrowIfNull(sjson);
        var newline = sjson.Contains("\r\n", StringComparison.Ordinal) ? "\r\n" : "\n";
        var updated = ReplaceScalarKey(sjson, "max_num_jobs", "32768", restoreFrom);
        updated = ReplaceScalarKeyInBlock(updated, "d3d12", "scratch_space", "256", restoreFrom);
        updated = ReplaceScalarKeyInBlock(updated, "sound_engine", "command_queue_size", "2097152", restoreFrom);
        updated = ReplaceScalarKeyInBlock(updated, "sound_engine", "pool_size", "67108864", restoreFrom);
        return restoreFrom == null ? NormalizeLineEndings(updated, newline) : updated;
    }

    public static string ApplyUserSettingsOverrides(string sjson) => ApplyUserSettingsOverrides(sjson, null);

    static string ApplyUserSettingsOverrides(string sjson, string? restoreFrom)
    {
        ArgumentNullException.ThrowIfNull(sjson);
        var newline = sjson.Contains("\r\n", StringComparison.Ordinal) ? "\r\n" : "\n";
        var updated = ReplaceScalarKey(sjson, "enable_resource_lock_debug", "false", restoreFrom);
        updated = ReplaceScalarKey(updated, "hq_bubble_enabled", "true", restoreFrom);
        updated = ReplaceScalarKey(updated, "terrain_trample_enabled", "false", restoreFrom);
        updated = ReplaceScalarKey(updated, "shadows", "2", restoreFrom);
        updated = ReplaceScalarKey(updated, "forward_local_lights_cast_shadows", "false", restoreFrom);
        updated = ReplaceScalarKey(updated, "particles_receive_shadows", "false", restoreFrom);
        updated = ReplaceScalarKey(updated, "particle_quality", "1", restoreFrom);
        updated = ReplaceTwoIntArrayKey(updated, "sun_shadow_map_size", 2048, 2048, newline, restoreFrom);
        return restoreFrom == null ? NormalizeLineEndings(updated, newline) : updated;
    }

    static byte[] ReadVerifiedBackupBytesOrThrow(string originalsDir, BackedUpFileEntry entry)
    {
        var backupFile = FileSafety.Child(originalsDir, entry.BackupFileName);
        FileSafety.RejectLink(backupFile);
        if (!File.Exists(backupFile))
            throw new InvalidDataException($"Missing ULTRAKILL original backup file: {entry.BackupFileName}");

        var origBytes = File.ReadAllBytes(backupFile);
        var actualSha = Convert.ToHexString(SHA256.HashData(origBytes)).ToLowerInvariant();
        if (origBytes.Length != entry.OriginalBytes || !string.Equals(actualSha, entry.OriginalSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"ULTRAKILL backup hash mismatch for {entry.RelativeInstallPath}; refusing to overwrite.");
        return origBytes;
    }

    static string? TryExtractScalarKey(string text, string key)
    {
        var pattern = $@"^[ \t]*{Regex.Escape(key)}[ \t]*=[ \t]*([^\r\n#]+)";
        var match = Regex.Match(text, pattern, RegexOptions.Multiline | RegexOptions.CultureInvariant);
        return match.Success ? match.Groups[1].Value.Trim() : null;
    }

    static Match? OriginalSetting(string text, string restoreFrom, string pattern, string key)
    {
        var original = Regex.Match(restoreFrom, pattern, RegexOptions.Multiline);
        var current = Regex.Match(text, pattern, RegexOptions.Multiline);
        if (!original.Success || !current.Success) return null;
        if (original.NextMatch().Success || current.NextMatch().Success)
            throw new InvalidDataException($"Cannot safely restore duplicate ULTRAKILL setting '{key}'. The backup was kept.");
        return original;
    }

    static string ReplaceScalarKey(string text, string key, string newValue, string? restoreFrom = null)
    {
        var pattern = $@"(^[ \t]*{Regex.Escape(key)}[ \t]*=[ \t]*)([^\r\n#]+)";
        if (restoreFrom != null)
        {
            var original = OriginalSetting(text, restoreFrom, pattern, key)?.Groups[2].Value.Trim();
            if (original == null || original == newValue) return text;
            return Regex.Replace(text, pattern, m => m.Groups[2].Value.TrimEnd() == newValue
                ? m.Groups[1].Value + original + m.Groups[2].Value[newValue.Length..] : m.Value,
                RegexOptions.Multiline | RegexOptions.CultureInvariant);
        }
        return Regex.Replace(text, pattern, m => m.Groups[1].Value + newValue, RegexOptions.Multiline | RegexOptions.CultureInvariant);
    }

    static string ReplaceScalarKeyInBlock(string text, string blockName, string key, string newValue, string? restoreFrom)
    {
        var blockPattern = $@"(\b{Regex.Escape(blockName)}[ \t]*=[ \t]*\{{)([^{{}}]*?)(\}})";
        var originalBody = restoreFrom == null ? null : OriginalSetting(text, restoreFrom, blockPattern, blockName)?.Groups[2].Value;
        if (restoreFrom != null && originalBody == null) return text;
        return Regex.Replace(text, blockPattern, m =>
        {
            var body = ReplaceScalarKey(m.Groups[2].Value, key, newValue, originalBody);
            return m.Groups[1].Value + body + m.Groups[3].Value;
        }, RegexOptions.Singleline | RegexOptions.CultureInvariant);
    }

    static string ReplaceTwoIntArrayKey(string text, string key, int first, int second, string nl, string? restoreFrom)
    {
        var pattern = $@"(^[ \t]*)({Regex.Escape(key)}[ \t]*=[ \t]*\[)([^\]]*)(\])";
        if (restoreFrom != null)
        {
            var original = OriginalSetting(text, restoreFrom, pattern, key);
            if (original == null) return text;
            return Regex.Replace(text, pattern, m => Regex.IsMatch(m.Groups[3].Value, $@"^\s*{first}(?:\s*,\s*|\s+){second}\s*$")
                ? m.Groups[1].Value + m.Groups[2].Value + original.Groups[3].Value + "]" : m.Value, RegexOptions.Multiline);
        }
        return Regex.Replace(text, pattern, m =>
        {
            var indent = m.Groups[1].Value;
            return $"{indent}{m.Groups[2].Value}{nl}{indent}\t{first}{nl}{indent}\t{second}{nl}{indent}]";
        }, RegexOptions.Multiline | RegexOptions.CultureInvariant);
    }

    static string NormalizeLineEndings(string text, string nl) =>
        nl == "\r\n"
            ? text.Replace("\r\n", "\n", StringComparison.Ordinal).Replace("\n", "\r\n", StringComparison.Ordinal)
            : text.Replace("\r\n", "\n", StringComparison.Ordinal);

    static List<string> DiscoverTargetConfigFiles(string root)
    {
        var files = new List<string>();
        var settingsIni = Path.Combine(root, "game", "data", "settings.ini");
        if (File.Exists(settingsIni))
        {
            RejectLinksAlong(root, settingsIni);
            files.Add(settingsIni);
        }

        var profilesRoot = Path.Combine(root, "userdata", "profiles");
        if (Directory.Exists(profilesRoot))
        {
            RejectLinksAlong(root, profilesRoot);
            foreach (var profileName in new[] { "default", "clonedivers-armory" })
            {
                var pDir = Path.Combine(profilesRoot, profileName);
                if (!Directory.Exists(pDir)) continue;
                FileSafety.RejectLink(pDir);

                var mainCfg = Path.Combine(pDir, "user_settings.config");
                if (File.Exists(mainCfg))
                {
                    FileSafety.RejectLink(mainCfg);
                    files.Add(mainCfg);
                }

                var savesDir = Path.Combine(pDir, "saves");
                if (Directory.Exists(savesDir))
                {
                    FileSafety.RejectLink(savesDir);
                    foreach (var saveCfg in Directory.EnumerateFiles(savesDir, "*_user_settings.config"))
                    {
                        FileSafety.RejectLink(saveCfg);
                        files.Add(saveCfg);
                    }
                }
            }
        }
        return files;
    }

    static BackupManifest LoadExistingManifestOrThrow(string root, string manifestPath)
    {
        FileSafety.RejectLink(manifestPath);
        if (new FileInfo(manifestPath).Length > 256 * 1024)
            throw new InvalidDataException("ULTRAKILL backup manifest is oversized.");
        BackupManifest? parsed;
        try
        {
            parsed = JsonSerializer.Deserialize<BackupManifest>(File.ReadAllText(manifestPath, Encoding.UTF8), Json);
        }
        catch (JsonException e)
        {
            throw new InvalidDataException("ULTRAKILL backup manifest is unreadable.", e);
        }
        if (parsed == null || parsed.Format != 1 || parsed.Files == null || string.IsNullOrWhiteSpace(parsed.InstallRoot))
            throw new InvalidDataException("ULTRAKILL backup manifest is unreadable or invalid.");
        if (!string.Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(parsed.InstallRoot)), root, PlatformPaths.Comparison))
            throw new InvalidDataException("ULTRAKILL backup manifest belongs to a different installation; refusing to overwrite.");
        return parsed;
    }

    static void WriteBytesAtomic(string path, byte[] bytes)
    {
        FileSafety.RejectLink(path);
        var dir = Path.GetDirectoryName(path)!;
        Directory.CreateDirectory(dir);
        FileSafety.RejectLink(dir);
        var temp = FileSafety.Child(dir, $"{Path.GetFileName(path)}.{Guid.NewGuid():N}.tmp");
        try
        {
            using (var fs = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None))
            {
                fs.Write(bytes, 0, bytes.Length);
                fs.Flush(flushToDisk: true);
            }
            FileSafety.RejectLink(path);
            File.Move(temp, path, overwrite: true);
        }
        finally
        {
            try { if (File.Exists(temp)) File.Delete(temp); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
    }

    static void RejectLinksAlong(string root, string descendant)
    {
        for (var cur = Path.GetFullPath(descendant); cur != null && cur.Length >= root.Length; cur = Path.GetDirectoryName(cur))
            FileSafety.RejectLink(cur);
    }

    static string NormalizeSafeInstallRoot(string installRoot)
    {
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(installRoot));
        for (var dir = new DirectoryInfo(root); dir != null; dir = dir.Parent)
        {
            FileSafety.RejectLink(dir.FullName);
            if (dir.Name.Equals("steamapps", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Refusing to modify files inside a Steam library.");
        }
        return root;
    }
}

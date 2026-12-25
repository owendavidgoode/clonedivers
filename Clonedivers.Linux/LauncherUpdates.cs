using System.Diagnostics;
using System.Net;
using System.Net.Http.Headers;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Clonedivers;

internal sealed record LauncherRelease(string Version, string? Tag = null)
{
    public string Url => "https://github.com/owendavidgoode/clonedivers/releases/tag/" + (string.IsNullOrEmpty(Tag) ? "linux-v" + Version : Tag);
}

internal sealed record LauncherUpdateStatus(LauncherRelease? Available, bool CheckSucceeded, bool SeparateChannel = false)
{
    public string Message => SeparateChannel ? "This Forge preview uses a separate release channel. Use the complete reviewed Forge package; no compatible public update feed is published yet."
        : Available is not null ? $"Launcher v{Available.Version} available (installed v{AppInfo.Version})."
        : CheckSucceeded ? "Launcher is up to date." : "Launcher update check unavailable. Try again later.";
    public string Url => SeparateChannel ? "" : Available?.Url ?? LauncherUpdates.ReleasesPage;
}

internal sealed class LauncherUpdates
{
    internal const string ReleasesPage = "https://github.com/owendavidgoode/clonedivers/releases?q=linux-v";
    internal const string Api = "https://api.github.com/repos/owendavidgoode/clonedivers/releases?per_page=100";
    internal const string CacheName = "linux-launcher-update.json";
    internal const string ForgeCacheName = "forge-launcher-update.json";
    const int MaxMetadataBytes = 8 * 1024 * 1024;
    const int MaxChannelMetadataBytes = 65536;
    static readonly HttpClient Web = CreateClient();
    readonly HttpClient client;
    readonly string endpoint, directory, architecture;
    readonly Func<DateTimeOffset> now;
    readonly bool allowLegacyChannel;
    readonly bool requireSignedChannel;
    readonly SemaphoreSlim gate = new(1, 1);
    internal sealed record Cache(DateTimeOffset CheckedUtc, string? LatestVersion, bool Succeeded, string? Architecture = null, string? Tag = null);
    internal sealed record ReleaseCandidate(LauncherRelease Release, string? ChannelMetadataUrl, long? TarballSize, string? TarballDigest);

    internal LauncherUpdates(HttpClient? client = null, string? endpoint = null, string? directory = null, string? architecture = null, Func<DateTimeOffset>? now = null, bool? allowLegacyChannel = null, bool? requireSignedChannel = null)
    {
        this.client = client ?? Web; this.endpoint = endpoint ?? Api; this.directory = directory ?? PlatformPaths.ConfigDirectory;
        this.architecture = architecture ?? (RuntimeInformation.ProcessArchitecture == Architecture.Arm64 ? "arm64" : "x64");
        this.now = now ?? (() => DateTimeOffset.UtcNow);
        this.allowLegacyChannel = allowLegacyChannel ?? !ForgeEntryPolicy.ForgeEdition;
        this.requireSignedChannel = requireSignedChannel ?? string.Equals(this.endpoint, Api, StringComparison.Ordinal);
    }
    static HttpClient CreateClient()
    {
        var web = new HttpClient(new HttpClientHandler { AutomaticDecompression = DecompressionMethods.All }) { Timeout = TimeSpan.FromSeconds(8), MaxResponseContentBufferSize = MaxMetadataBytes };
        web.DefaultRequestHeaders.UserAgent.ParseAdd("Clonedivers-Linux/" + AppInfo.Version);
        web.DefaultRequestHeaders.Accept.Add(new MediaTypeWithQualityHeaderValue("application/vnd.github+json"));
        return web;
    }
    internal static bool ValidVersion(string? value) => value is not null && Regex.IsMatch(value, @"^\d+\.\d+\.\d+$") && Version.TryParse(value, out _);
    internal static bool ValidTag(string? tag) => tag is not null &&
        ((tag.StartsWith("linux-v", StringComparison.Ordinal) && ValidVersion(tag[7..])) ||
         (tag.StartsWith("v", StringComparison.Ordinal) && ValidVersion(tag[1..])));
    internal static bool VerifyChannelMetadata(
        string? channelJson,
        string expectedTag,
        string expectedVersion,
        string expectedArchitecture,
        long? expectedAssetSize = null,
        string? expectedAssetDigest = null) =>
        ReleaseSigning.VerifyForgeChannelJson(channelJson, expectedTag, expectedVersion, expectedArchitecture, expectedAssetSize, expectedAssetDigest);

    internal static List<ReleaseCandidate> SelectCandidates(string json, string architecture, bool forgeOnly = false)
    {
        using var data = JsonDocument.Parse(json);
        if (data.RootElement.ValueKind != JsonValueKind.Array) throw new InvalidDataException("Invalid release list.");
        var candidates = new List<ReleaseCandidate>();
        foreach (var release in data.RootElement.EnumerateArray())
        {
            if (release.ValueKind != JsonValueKind.Object || !release.TryGetProperty("tag_name", out var tagElement) || tagElement.ValueKind != JsonValueKind.String ||
                !release.TryGetProperty("draft", out var draft) || draft.ValueKind != JsonValueKind.False ||
                !release.TryGetProperty("assets", out var assets) || assets.ValueKind != JsonValueKind.Array) continue;
            var tag = tagElement.GetString()!;
            string version;
            if (tag.StartsWith("linux-v", StringComparison.Ordinal) && ValidVersion(tag[7..]))
                version = tag[7..];
            else if (forgeOnly && tag.StartsWith("v", StringComparison.Ordinal) && ValidVersion(tag[1..]))
                version = tag[1..];
            else
                continue;

            string? channelUrl = null;
            bool hasChannelMarker = false;
            bool hasTarball = false;
            long? tarballSize = null;
            string? tarballDigest = null;
            var expectedTarName = $"Clonedivers-linux-{architecture}.tar.gz";

            foreach (var asset in assets.EnumerateArray())
            {
                if (asset.ValueKind != JsonValueKind.Object ||
                    !asset.TryGetProperty("name", out var nameEl) || nameEl.ValueKind != JsonValueKind.String ||
                    !asset.TryGetProperty("state", out var stateEl) || stateEl.ValueKind != JsonValueKind.String ||
                    stateEl.GetString() != "uploaded")
                    continue;
                var assetName = nameEl.GetString();
                if (assetName == "clonedivers-forge-channel.json")
                {
                    hasChannelMarker = true;
                    if (asset.TryGetProperty("browser_download_url", out var urlEl) && urlEl.ValueKind == JsonValueKind.String)
                        channelUrl = urlEl.GetString();
                }
                else if (assetName == expectedTarName)
                {
                    hasTarball = true;
                    if (asset.TryGetProperty("size", out var sizeEl) && sizeEl.ValueKind == JsonValueKind.Number && sizeEl.TryGetInt64(out var s))
                        tarballSize = s;
                    if (asset.TryGetProperty("digest", out var digEl) && digEl.ValueKind == JsonValueKind.String)
                        tarballDigest = digEl.GetString();
                }
            }
            if (forgeOnly && !hasChannelMarker) continue;
            if (!hasTarball) continue;
            candidates.Add(new ReleaseCandidate(new LauncherRelease(version, tag), channelUrl, tarballSize, tarballDigest));
        }
        candidates.Sort((a, b) => Version.Parse(b.Release.Version).CompareTo(Version.Parse(a.Release.Version)));
        return candidates;
    }

    internal static LauncherRelease? SelectRelease(string json, string architecture, bool forgeOnly = false) =>
        SelectCandidates(json, architecture, forgeOnly).FirstOrDefault()?.Release;

    async Task<string> FetchBoundedChannelJsonAsync(string url, string expectedTag, CancellationToken ct)
    {
        if (string.Equals(endpoint, Api, StringComparison.Ordinal))
        {
            var pinnedUrl = $"https://github.com/owendavidgoode/clonedivers/releases/download/{expectedTag}/clonedivers-forge-channel.json";
            if (!string.Equals(url, pinnedUrl, StringComparison.Ordinal))
                throw new InvalidDataException("Unpinned Forge channel metadata URL.");
        }
        using var resp = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, ct);
        resp.EnsureSuccessStatusCode();
        if (resp.Content.Headers.ContentLength is > MaxChannelMetadataBytes)
            throw new InvalidDataException("Forge channel metadata is oversized.");
        await using var stream = await resp.Content.ReadAsStreamAsync(ct);
        var buffer = new byte[MaxChannelMetadataBytes + 1];
        int total = 0, read;
        while ((read = await stream.ReadAsync(buffer.AsMemory(total, buffer.Length - total), ct)) > 0)
        {
            total += read;
            if (total > MaxChannelMetadataBytes)
                throw new InvalidDataException("Forge channel metadata is oversized.");
        }
        return System.Text.Encoding.UTF8.GetString(buffer, 0, total);
    }
    Cache? ReadCache()
    {
        try
        {
            var path = FileSafety.Child(directory, allowLegacyChannel ? CacheName : ForgeCacheName);
            if (!File.Exists(path) || new FileInfo(path).Length > 4096) return null;
            var cache = JsonSerializer.Deserialize<Cache>(File.ReadAllText(path));
            // A release offer is only valid for the architecture checked against its uploaded assets.
            // Older unscoped caches must be checked once again before showing an offer.
            return cache is not null && cache.Architecture == architecture &&
                (cache.Tag is null || ValidTag(cache.Tag)) &&
                (ValidVersion(cache.LatestVersion) || !cache.Succeeded && cache.LatestVersion is null) ? cache : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidDataException) { return null; }
    }
    static LauncherUpdateStatus Status(Cache? cache) => new(cache?.LatestVersion is { } version && Version.Parse(version) > Version.Parse(AppInfo.Version) ? new LauncherRelease(version, cache.Tag) : null, cache?.Succeeded == true);

    internal async Task<LauncherUpdateStatus> CheckAsync(CancellationToken ct = default, bool force = false)
    {
        ct.ThrowIfCancellationRequested();
        await gate.WaitAsync(ct);
        try
        {
            var cached = ReadCache(); var age = cached is null ? TimeSpan.MaxValue : now() - cached.CheckedUtc;
            if (!force && age >= TimeSpan.Zero && age < (cached?.Succeeded == true ? TimeSpan.FromHours(6) : TimeSpan.FromMinutes(15))) return Status(cached);
            Cache result;
            try
            {
                var json = await client.GetStringAsync(endpoint, ct);
                if (json.Length > MaxMetadataBytes) throw new InvalidDataException("Release list is too large.");
                var candidates = SelectCandidates(json, architecture, forgeOnly: !allowLegacyChannel);
                if (candidates.Count == 0) throw new InvalidDataException("No matching Linux launcher release available.");
                LauncherRelease? latest = null;
                var installedVersion = Version.Parse(AppInfo.Version);
                foreach (var candidate in candidates)
                {
                    bool isOffer = Version.Parse(candidate.Release.Version) > installedVersion;
                    if (!allowLegacyChannel && (isOffer && requireSignedChannel || candidate.ChannelMetadataUrl is not null))
                    {
                        if (string.IsNullOrWhiteSpace(candidate.ChannelMetadataUrl))
                            continue;
                        string channelJson;
                        try { channelJson = await FetchBoundedChannelJsonAsync(candidate.ChannelMetadataUrl, candidate.Release.Tag!, ct); }
                        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
                        catch (Exception ex) when (ex is HttpRequestException or IOException or InvalidDataException or OperationCanceledException)
                        { continue; }
                        if (!VerifyChannelMetadata(channelJson, candidate.Release.Tag!, candidate.Release.Version, architecture, candidate.TarballSize, candidate.TarballDigest))
                            continue;
                    }
                    latest = candidate.Release;
                    break;
                }
                if (latest is null) throw new InvalidDataException("No verified Linux launcher release available.");
                result = new Cache(now(), latest.Version, true, architecture, latest.Tag);
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
            catch (Exception ex) when (ex is HttpRequestException or IOException or JsonException or OperationCanceledException or InvalidOperationException or InvalidDataException)
            { result = new Cache(now(), cached?.LatestVersion, false, architecture, cached?.Tag); }
            try
            {
                Directory.CreateDirectory(directory);
                LinuxSupport.WritePrivate(FileSafety.Child(directory, allowLegacyChannel ? CacheName : ForgeCacheName), JsonSerializer.Serialize(result));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException) { /* A notice must not depend on writable settings. */ }
            return Status(result);
        }
        finally { gate.Release(); }
    }
    internal static void OpenRelease(LauncherUpdateStatus status)
    {
        if (status.SeparateChannel) throw new InvalidOperationException("Use the matching reviewed Forge package; the legacy Steam release page is a different channel.");
        Process.Start(new ProcessStartInfo(status.Url) { UseShellExecute = true });
    }
}

using System.Net;
using System.Text.Json;
using Clonedivers;

internal static class LinuxUpdateCacheEdgeTests
{
    sealed class Feed : HttpMessageHandler
    {
        internal int Requests;
        internal bool Fail;
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
        {
            Requests++;
            if (Fail) throw new HttpRequestException("offline edge fixture");
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(
                """[{"tag_name":"linux-v999.2.0","draft":false,"assets":[{"name":"Clonedivers-linux-x64.tar.gz","state":"uploaded"}]},{"tag_name":"linux-v999.1.0","draft":false,"assets":[{"name":"Clonedivers-linux-x64.tar.gz","state":"uploaded"},{"name":"Clonedivers-linux-arm64.tar.gz","state":"uploaded"},{"name":"clonedivers-forge-channel.json","state":"uploaded"}]}]""") });
        }
    }

    internal static async Task Run(string root, Action<bool, string> check)
    {
        using var feed = new Feed();
        using var client = new HttpClient(feed);
        var now = new DateTimeOffset(2026, 11, 30, 12, 0, 0, TimeSpan.Zero);
        foreach (var legacy in new[] { false, true })
        {
            var directory = Path.Combine(root, "cache-edges-" + legacy);
            Directory.CreateDirectory(directory);
            var path = Path.Combine(directory, legacy ? LauncherUpdates.CacheName : LauncherUpdates.ForgeCacheName);
            LauncherUpdates Updates(string architecture = "x64") => new(client, "https://fixture.invalid/releases",
                directory, architecture, () => now, allowLegacyChannel: legacy);
            void Cache(DateTimeOffset checkedAt, bool success, string? architecture = "x64", string? version = "999.0.0") =>
                File.WriteAllText(path, JsonSerializer.Serialize(new LauncherUpdates.Cache(checkedAt, version, success, architecture)));
            var latest = legacy ? "999.2.0" : "999.1.0";
            foreach (var (age, refresh) in new[] {
                (TimeSpan.FromHours(6) - TimeSpan.FromTicks(1), false),
                (TimeSpan.FromHours(6), true),
                (TimeSpan.FromHours(7), true),
                (TimeSpan.FromSeconds(-1), true) })
            {
                Cache(now - age, true);
                var before = feed.Requests;
                var status = await Updates().CheckAsync();
                check(status.CheckSucceeded && status.Available?.Version == (refresh ? latest : "999.0.0") &&
                    feed.Requests == before + (refresh ? 1 : 0),
                    $"success cache age {age} honors exact TTL/future-time refresh in channel {legacy}");
            }
            foreach (var (age, refresh) in new[] {
                (TimeSpan.FromMinutes(15) - TimeSpan.FromTicks(1), false),
                (TimeSpan.FromMinutes(15), true),
                (TimeSpan.FromSeconds(-1), true) })
            {
                Cache(now - age, false, version: null);
                var before = feed.Requests;
                var status = await Updates().CheckAsync();
                check(status.CheckSucceeded == refresh && status.Available?.Version == (refresh ? latest : null) &&
                    feed.Requests == before + (refresh ? 1 : 0),
                    $"failure cache age {age} honors retry TTL/future-time refresh in channel {legacy}");
            }
            foreach (var architecture in new string?[] { null, "", "unknown", "X64", "arm64" })
            {
                Cache(now, true, architecture);
                var before = feed.Requests;
                var status = await Updates().CheckAsync();
                check(status.CheckSucceeded && status.Available?.Version == latest && feed.Requests == before + 1,
                    $"missing/nonmatching cached architecture '{architecture ?? "<null>"}' is revalidated in channel {legacy}");
            }
            Cache(now.AddHours(1), true);
            feed.Fail = true;
            var failedRefresh = await Updates().CheckAsync();
            check(!failedRefresh.CheckSucceeded && failedRefresh.Available?.Version == "999.0.0",
                $"future timestamp does not prevent refresh; same-architecture offline offer remains known in channel {legacy}");
            feed.Fail = false;
            foreach (var architecture in new[] { "unknown", "", "X64" })
            {
                Cache(now, true);
                var status = await Updates(architecture).CheckAsync();
                check(!status.CheckSucceeded && status.Available is null,
                    $"unsupported requested architecture '{architecture}' does not fall back to x64 in channel {legacy}");
            }
        }

        var shared = Path.Combine(root, "cache-edges-channel-isolation");
        LauncherUpdates Channel(bool legacy) => new(client, "https://fixture.invalid/releases", shared,
            "x64", () => now, allowLegacyChannel: legacy);
        var legacyOffer = await Channel(true).CheckAsync();
        var forgeOffer = await Channel(false).CheckAsync();
        var requests = feed.Requests;
        feed.Fail = true;
        check(legacyOffer.Available?.Version == "999.2.0" && forgeOffer.Available?.Version == "999.1.0" &&
            (await Channel(true).CheckAsync()).Available?.Version == "999.2.0" &&
            (await Channel(false).CheckAsync()).Available?.Version == "999.1.0" && feed.Requests == requests,
            "separate channel caches retain distinct offers without cross-channel reuse or requests");
    }
}

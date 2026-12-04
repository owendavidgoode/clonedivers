using System.Net;
using System.Text.Json;
using Clonedivers;

internal static class LinuxUpdateCacheTests
{
    sealed class Feed : HttpMessageHandler
    {
        internal int Requests;
        internal bool Fail;
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
        {
            Requests++;
            if (Fail) throw new HttpRequestException("offline fixture");
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(
                """[{"tag_name":"linux-v999.1.0","draft":false,"assets":[{"name":"Clonedivers-linux-x64.tar.gz","state":"uploaded"},{"name":"clonedivers-forge-channel.json","state":"uploaded"}]}]""") });
        }
    }

    internal static async Task Run(string root, Action<bool, string> check)
    {
        using var feed = new Feed();
        using var client = new HttpClient(feed);
        var now = new DateTimeOffset(2026, 11, 30, 12, 0, 0, TimeSpan.Zero);
        foreach (var legacy in new[] { false, true })
        {
            var directory = Path.Combine(root, legacy ? "legacy-cache" : "forge-cache");
            LauncherUpdates Updates(string architecture) => new(client, "https://fixture.invalid/releases", directory,
                architecture, () => now, allowLegacyChannel: legacy);
            var x64 = await Updates("x64").CheckAsync();
            check(x64.CheckSucceeded && x64.Available?.Version == "999.1.0", "matching x64 update offer is cached in channel " + legacy);
            var before = feed.Requests;
            check((await Updates("x64").CheckAsync()).Available?.Version == "999.1.0" && feed.Requests == before,
                "same architecture uses its recent validated cache in channel " + legacy);
            var arm = await Updates("arm64").CheckAsync();
            check(!arm.CheckSucceeded && arm.Available is null && feed.Requests == before + 1,
                "ARM64 never inherits an x64-only cached offer in channel " + legacy);
            before = feed.Requests;
            check((await Updates("x64").CheckAsync()).Available?.Version == "999.1.0" && feed.Requests == before + 1,
                "ARM64 failure cache cannot suppress an x64 release lookup in channel " + legacy);
            feed.Fail = true;
            var offline = await Updates("x64").CheckAsync(force: true);
            check(!offline.CheckSucceeded && offline.Available?.Version == "999.1.0",
                "same architecture retains its known offer on transient failure in channel " + legacy);
            feed.Fail = false;
            var path = Path.Combine(directory, legacy ? LauncherUpdates.CacheName : LauncherUpdates.ForgeCacheName);
            File.WriteAllText(path, JsonSerializer.Serialize(new { CheckedUtc = now, LatestVersion = "999.9.0", Succeeded = true }));
            before = feed.Requests;
            var old = await Updates("arm64").CheckAsync();
            check(old.Available is null && feed.Requests == before + 1,
                "old cache without architecture is revalidated rather than offered to ARM64 in channel " + legacy);
        }
    }
}

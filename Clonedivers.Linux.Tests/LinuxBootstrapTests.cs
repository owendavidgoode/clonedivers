using System.Formats.Tar;
using System.IO.Compression;
using System.Text.Json;
using Clonedivers;

internal static class LinuxBootstrapTests
{
    static void TestJsonHomesAndKeys(Action<bool, string> check)
    {
        foreach (string home in new[] { "/srv/\U0001F680[1]Alice", "/srv/\U0001F680{}Alice" })
        {
            string path = home + "/log";
            string record = JsonSerializer.Serialize(new { dir = path, id = 12345678901234567L });
            string embedded = LinuxSupport.Redact("info " + path + " " + record + " done", home);
            const string prefix = "info $HOME/log ";
            using var part = JsonDocument.Parse(embedded[prefix.Length..^5]);
            using var standalone = JsonDocument.Parse(LinuxSupport.Redact(record, home));
            check(embedded.StartsWith(prefix) && embedded.EndsWith(" done") && !embedded.Contains("Alice") &&
                part.RootElement.GetProperty("dir").GetString() == "$HOME/log" &&
                standalone.RootElement.GetProperty("dir").GetString() == "$HOME/log" &&
                LinuxSupport.Redact(path, home) == "$HOME/log",
                $"Linux keeps JSON-like HOME segments intact in plain, embedded and standalone logs ({home})");

            string wrapped = record;
            for (int depth = 1; depth <= 8; depth++)
            {
                wrapped = JsonSerializer.Serialize(wrapped);
                foreach (string output in new[] { LinuxSupport.Redact(wrapped, home), LinuxSupport.RedactJsonDocument(wrapped, home) })
                {
                    string decoded = output;
                    for (int layer = 0; layer < depth; layer++) decoded = JsonSerializer.Deserialize<string>(decoded)!;
                    using var leaf = JsonDocument.Parse(decoded);
                    check(!output.Contains("Alice") && leaf.RootElement.GetProperty("dir").GetString() == "$HOME/log" &&
                        leaf.RootElement.GetProperty("id").GetString() == "[Steam ID]",
                        $"Linux preserves {depth} JSON string wrappers around bracketed HOME and ID");
                }
            }
        }

        const string otherHome = "/srv/unrelated";
        string payload = LinuxSupport.Redact("payload[12345678901234567]", otherHome);
        using (var array = JsonDocument.Parse(payload["payload".Length..]))
            check(payload.StartsWith("payload", StringComparison.Ordinal) && array.RootElement.GetArrayLength() == 1 &&
                array.RootElement[0].GetString() == "[Steam ID]", "An identifier-adjacent array keeps a quoted ID marker");
        foreach (string suffix in new[] { ".", ",", ";", ":", "!", "?", " status=401", " failed.", " disk full", " Doe: Access denied", " HTTP/1.1", " foo/bar" })
            check(LinuxSupport.Redact("/home/Alice [12345678901234567]" + suffix, otherHome) ==
                "/home/[user] [\"[Steam ID]\"]" + suffix,
                $"Separate JSON array stays intact after a profile before '{suffix}'");
        check(LinuxSupport.Redact("""/home/Alice {"id":12345678901234567}.""", otherHome) ==
            """/home/[user] {"id":"[Steam ID]"}.""", "Separate JSON object keeps its ID policy after a profile");
        foreach (string tail in new[] { " https://example.org/next", "\nnext/path" })
            check(LinuxSupport.Redact("/home/Alice [1]" + tail, otherHome) == "/home/[user] [1]" + tail,
                "A separator inside a later URL or line cannot extend the profile");
        foreach (var (path, expected) in new[]
        {
            (@"C:\Users\Jane [QA Team] Doe: Access denied", @"C:\Users\[user]: Access denied"),
            ("at /home/Jane [QA Team] Doe", "at /home/[user]"),
            ("at /home/Jane [1] Doe failed", "at /home/[user] failed"),
            (@"C:\Users\Jane [1] Doe: Access denied", @"C:\Users\[user]: Access denied"),
            (@"C:\Users\Jane [1] doe: Access denied", @"C:\Users\[user]: Access denied"),
            ("at /home/Jane [1] doe failed", "at /home/[user] failed"),
            ("/home/Alice [1] HTTP/1.1", "/home/[user] [1] HTTP/1.1"),
            ("/home/Alice HTTP/1.1 200 OK", "/home/[user] HTTP/1.1 200 OK"),
            ("/home/Alice HTTP/2", "/home/[user] HTTP/2"),
            ("/home/Alice 12/17/2026", "/home/[user] 12/17/2026"),
            ("/home/Alice 2026/1/7.", "/home/[user] 2026/1/7."),
            ("/home/Alice 12/17. Done", "/home/[user] 12/17. Done"),
            ("/home/Alice [1] 12/17/2026.)", "/home/[user] [1] 12/17/2026.)"),
            ("/home/Alice [1] DTLS/1.2", "/home/[user] [1] DTLS/1.2"),
            ("/home/Alice [1] RDP/10.0", "/home/[user] [1] RDP/10.0"),
            ("/home/Alice DTLS/1.2", "/home/[user] DTLS/1.2"),
            ("/home/Alice H3/1", "/home/[user] H3/1"),
            ("/home/Alice [1] ICMPV6/2, done", "/home/[user] [1] ICMPV6/2, done"),
            ("/home/Alice 12/17, done", "/home/[user] 12/17, done"),
            ("/home/Alice X-DIAG/1.0; done", "/home/[user] X-DIAG/1.0; done"),
            ("/home/Alice [1] SMTP/2!", "/home/[user] [1] SMTP/2!"),
            ("/home/Alice [1] HTTP/2 200 OK", "/home/[user] [1] HTTP/2 200 OK"),
            ("/home/Alice [1] HTTP/3", "/home/[user] [1] HTTP/3"),
            ("/home/Alice [1] HTTP/1.0", "/home/[user] [1] HTTP/1.0"),
            ("/home/Alice [1] HTTPS/2, retry", "/home/[user] [1] HTTPS/2, retry"),
            ("/home/Alice [1] SSL/3.0", "/home/[user] [1] SSL/3.0"),
            ("/home/Alice [1] QUIC/1", "/home/[user] [1] QUIC/1"),
            ("/home/Alice [1] GRPC/2", "/home/[user] [1] GRPC/2"),
            ("/home/Alice [1] SIP/2.0", "/home/[user] [1] SIP/2.0"),
            ("/home/Alice [1] RTSP/1.0", "/home/[user] [1] RTSP/1.0"),
            ("/home/Alice [1] X-TEST2/12.0;", "/home/[user] [1] X-TEST2/12.0;"),
            ("/home/Alice [1] TLS/1.3", "/home/[user] [1] TLS/1.3"),
            (@"C:\Users\Alice [1] HTTP/1.1", @"C:\Users\[user] [1] HTTP/1.1"),
            (@"C:\Users\Alice [1] 12/17/2026", @"C:\Users\[user] [1] 12/17/2026"),
            (@"C:\Users\Alice [1] other/path", @"C:\Users\[user] [1] other/path"),
            ("/home/Alice [1] steam://run/12345", "/home/[user] [1] steam://run/12345"),
            ("/home/Alice [1] discord://channels/123", "/home/[user] [1] discord://channels/123"),
            ("/home/Alice [1] file:///tmp/log", "/home/[user] [1] file:///tmp/log"),
            ("/home/Alice [1] x+v2.test-3://host/log", "/home/[user] [1] x+v2.test-3://host/log"),
            ("/home/Alice steam://run/12345", "/home/[user] steam://run/12345"),
            ("/home/Alice [1] 12/17/2026", "/home/[user] [1] 12/17/2026"),
            ("/home/Alice [1,2] foo/bar", "/home/[user] [1,2] foo/bar"),
            ("/home/Jane [1]/logs", "/home/[user]/logs"),
            ("/home/Jane [1] doe/logs", "/home/[user]/logs"),
            (@"C:\Users\Jane [1] Doe2\logs", @"C:\Users\[user]\logs"),
            (@"\\server\Users\Jane [1] Admin1\data", @"\\server\Users\[user]\data"),
            (@"\\host\c$\Users\Jane Doe/logs", @"\\host\c$\Users\[user]/logs"),
            ("C:/Users/Jane [1] User99/logs", "C:/Users/[user]/logs"),
            ("/home/Jane [1] Doe2/logs", "/home/[user]/logs"),
            ("/home/Jane Doe/1.2.3/log", "/home/[user]/1.2.3/log"),
            ("/home/Jane [1] Doe/1.2.3/log", "/home/[user]/1.2.3/log"),
            ("/home/Jane [1] DOE/1.2.3/log", "/home/[user]/1.2.3/log"),
            ("/home/Jane [1] DOE/2026-12-17/log", "/home/[user]/2026-12-17/log"),
            ("/home/Jane [1] DOE/1.2.0-rc1/log", "/home/[user]/1.2.0-rc1/log"),
            ("/home/Jane [1] DOE/1.2", "/home/[user]/1.2"),
            ("/home/Jane [1] HTTP/1.2.0-rc1/log", "/home/[user]/1.2.0-rc1/log"),
            ("/home/Jane [1] TLS/2_0/log", "/home/[user]/2_0/log"),
            ("/home/Jane HTTP/3+build/log", "/home/[user]/3+build/log"),
            ("/home/Jane [1] 12/17/2026/log", "/home/[user]/17/2026/log"),
            ("/home/Jane 12/1.2.3/log", "/home/[user]/1.2.3/log"),
            ("/home/Jane [1] 12/1.2.3/log", "/home/[user]/1.2.3/log"),
            ("/home/Jane 12/17.backup/log", "/home/[user]/17.backup/log"),
            ("/home/Jane [1] 12/17/2026.rc1/log", "/home/[user]/17/2026.rc1/log"),
            ("/home/Jane [1] DTLS/1.2/log", "/home/[user]/1.2/log"),
            ("/home/Jane [1] RDP/10.0,backup/log", "/home/[user]/10.0,backup/log"),
            ("/home/Jane 12/17,backup/log", "/home/[user]/17,backup/log"),
            ("/home/Jane [1] RDP/10.0;backup/log", "/home/[user]/10.0;backup/log"),
            ("/home/Jane 12/17;backup/log", "/home/[user]/17;backup/log"),
            ("/home/Jane [1] RDP/10.0:backup/log", "/home/[user]/10.0:backup/log"),
            ("/home/Jane 12/17:backup/log", "/home/[user]/17:backup/log"),
            ("/home/Jane [1] RDP/10.0.backup/log", "/home/[user]/10.0.backup/log"),
            ("/home/Jane [1] RDP/10.0!backup/log", "/home/[user]/10.0!backup/log"),
            ("/home/Jane 12/17!backup/log", "/home/[user]/17!backup/log"),
            ("/home/Jane [1] RDP/10.0?backup/log", "/home/[user]/10.0?backup/log"),
            ("/home/Jane 12/17?backup/log", "/home/[user]/17?backup/log"),
            ("/home/Alice [1] RDP/10.0, retry", "/home/[user] [1] RDP/10.0, retry"),
            ("/home/Alice 12/17;)", "/home/[user] 12/17;)"),
            ("/home/Jane [1] RDP/10.0)backup/log", "/home/[user]/10.0)backup/log"),
            ("/home/Jane 12/17]backup/log", "/home/[user]/17]backup/log"),
            ("/home/Jane 12/17}backup/log", "/home/[user]/17}backup/log"),
            ("/home/Jane 12/17\"backup/log", "/home/[user]/17\"backup/log"),
            ("/home/Jane 12/17'backup/log", "/home/[user]/17'backup/log"),
            ("/home/Jane [1] RDP/10.0?!)]backup/log", "/home/[user]/10.0?!)]backup/log"),
            ("/home/Alice [1] RDP/10.0... retry", "/home/[user] [1] RDP/10.0... retry"),
            ("/home/Alice 12/17?!", "/home/[user] 12/17?!"),
            ("/home/Jane [1] RDP/10.0 (old)/log", "/home/[user]/10.0 (old)/log"),
            ("/home/Jane [1] RDP/10.0 123.45/log", "/home/[user]/10.0 123.45/log"),
            ("/home/Jane HTTP/1.1 200.backup/log", "/home/[user]/1.1 200.backup/log"),
            ("/home/Jane 12/17, backup/frame", "/home/[user]/17, backup/frame"),
            ("/home/Jane 12/17, 3backup/s", "/home/[user]/17, 3backup/s"),
            ("/home/Jane 12/17, KB/s (old)/log", "/home/[user]/17, KB/s (old)/log"),
            ("/home/Jane 12/17, N/A (old)/log", "/home/[user]/17, N/A (old)/log"),
            ("/home/Jane 12/17, 3/4 (old)/log", "/home/[user]/17, 3/4 (old)/log"),
            ("/home/Jane 12/17, 1/2/2026 (old)/log", "/home/[user]/17, 1/2/2026 (old)/log"),
            ("/home/Jane 12/17, HTTP/2 (old)/log", "/home/[user]/17, HTTP/2 (old)/log"),
            ("/home/Jane 12/17, 1.5MB/s (42/128) (old)/log", "/home/[user]/17, 1.5MB/s (42/128) (old)/log"),
            ("/home/Jane 12/17, 42/128.2/log", "/home/[user]/17, 42/128.2/log"),
            ("/home/Jane 12/17, 42/128-rc1/log", "/home/[user]/17, 42/128-rc1/log"),
            ("/home/Jane 12/17, 42/128/child", "/home/[user]/17, 42/128/child"),
            ("/home/Jane 12/17, 1234567890/128", "/home/[user]/17, 1234567890/128"),
            ("/home/Jane 12/17, 42/1234567890", "/home/[user]/17, 42/1234567890"),
            ("/home/Jane HTTP/2 404 missing/page/child", "/home/[user]/2 404 missing/page/child"),
            ("/home/Jane HTTP/2 404 missing/page (old)/log", "/home/[user]/2 404 missing/page (old)/log"),
            ("/home/Jane HTTP/1.1 200 backup/frame", "/home/[user]/1.1 200 backup/frame"),
            ("'/home/Jane 12/17, 42/128'' Archive/log'", "'/home/[user]/17, 42/128'' Archive/log'"),
            ("'/home/Jane 12/17, 42/128''/log'", "'/home/[user]/17, 42/128''/log'"),
            ("'/home/Jane 12/17, 42/128''key=1/log'", "'/home/[user]/17, 42/128''key=1/log'"),
            ("'/home/Jane 12/17'' Archive/log'", "'/home/[user]/17'' Archive/log'"),
            ("'/home/Jane 12/17, KB/s'' Archive/log'", "'/home/[user]/17, KB/s'' Archive/log'"),
            ("'/home/Jane HTTP/2 404 missing/page'' Archive/log'", "'/home/[user]/2 404 missing/page'' Archive/log'"),
            ("'/home/Alice 12/17, 42/128'", "'/home/[user] 12/17, 42/128'"),
            ("'/home/Alice 12/17, 42/128' backup/log", "'/home/[user] 12/17, 42/128' backup/log"),
            ("'/home/Jane 12/17, (42/128)''key=1/log'", "'/home/[user]/17, (42/128)''key=1/log'"),
            ("'/home/Jane 12/17, 42/128 ''Archive''/log'", "'/home/[user]/17, 42/128 ''Archive''/log'"),
            ("'/home/Jane 12/17, (old)''/log'", "'/home/[user]/17, (old)''/log'"),
            ("'/home/Jane 12/17, ''O''''Brien''/log'", "'/home/[user]/17, ''O''''Brien''/log'"),
            ("'/home/Alice 12/17, (42/128)'", "'/home/[user] 12/17, (42/128)'"),
            ("'/home/Alice 12/17, (42/128)';retry=1", "'/home/[user] 12/17, (42/128)';retry=1"),
            ("/home/Alice HTTP/2 404 missing/page (text/html)", "/home/[user] HTTP/2 404 missing/page (text/html)"),
            ("/home/Alice HTTP/2 404 Not Found missing/page [application/problem+json]", "/home/[user] HTTP/2 404 Not Found missing/page [application/problem+json]"),
            ("/home/Alice HTTPS/2 500 Internal server/error response {application/json}", "/home/[user] HTTPS/2 500 Internal server/error response {application/json}"),
            ("/home/Alice HTTP/2 404 missing/page text/plain;retry=1", "/home/[user] HTTP/2 404 missing/page text/plain;retry=1"),
            ("/home/Alice HTTP/1.1 200 OK (text/plain; charset=utf-8)", "/home/[user] HTTP/1.1 200 OK (text/plain; charset=utf-8)"),
            ("/home/Alice HTTP/2 404 missing/page (text/html; charset=\"utf-8\")", "/home/[user] HTTP/2 404 missing/page (text/html; charset=\"utf-8\")"),
            ("/home/Alice HTTP/2 200 OK [application/json ; v_1.2-x=abc:1+2 ; label=\"a b\" ]", "/home/[user] HTTP/2 200 OK [application/json ; v_1.2-x=abc:1+2 ; label=\"a b\" ]"),
            ("/home/Alice HTTP/2 200 OK {text/plain;name=\"\";q=0.5}", "/home/[user] HTTP/2 200 OK {text/plain;name=\"\";q=0.5}"),
            ("/home/Alice HTTP/2 200 OK (text/plain; charset=utf-8);retry=1", "/home/[user] HTTP/2 200 OK (text/plain; charset=utf-8);retry=1"),
            ("/home/Jane HTTP/2 404 missing/page (text/html)/child", "/home/[user]/2 404 missing/page (text/html)/child"),
            ("/home/Jane HTTP/2 404 missing/page (text/html) child/log", "/home/[user]/2 404 missing/page (text/html) child/log"),
            ("/home/Jane HTTP/2 404 missing/page child/log (text/html)", "/home/[user]/2 404 missing/page child/log (text/html)"),
            ("/home/Jane HTTP/2 404 missing/page KB/s (text/html)", "/home/[user]/2 404 missing/page KB/s (text/html)"),
            ("/home/Jane HTTP/2 404 (text/html) missing/page", "/home/[user]/2 404 (text/html) missing/page"),
            ("/home/Jane HTTP/2 200 missing/page (text/html)", "/home/[user]/2 200 missing/page (text/html)"),
            ("/home/Jane HTTP/2 404 missing/page (text/html]", "/home/[user]/2 404 missing/page (text/html]"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8)/child", "/home/[user]/1.1 200 OK (text/plain; charset=utf-8)/child"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8) (old)/log", "/home/[user]/1.1 200 OK (text/plain; charset=utf-8) (old)/log"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; badparam)", "/home/[user]/1.1 200 OK (text/plain; badparam)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=a/b)", "/home/[user]/1.1 200 OK (text/plain; path=a/b)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"a/b\")", "/home/[user]/1.1 200 OK (text/plain; path=\"a/b\")"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"a\\b\")", "/home/[user]/1.1 200 OK (text/plain; path=\"a\\b\")"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; name=\"open)", "/home/[user]/1.1 200 OK (text/plain; name=\"open)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; x=)", "/home/[user]/1.1 200 OK (text/plain; x=)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; =abc)", "/home/[user]/1.1 200 OK (text/plain; =abc)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; x=1; bad)", "/home/[user]/1.1 200 OK (text/plain; x=1; bad)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8]", "/home/[user]/1.1 200 OK (text/plain; charset=utf-8]"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"abc\"def)", "/home/[user]/1.1 200 OK (text/plain; path=\"abc\"def)"),
            ("/home/Jane 12/17, 42/128;child/log", "/home/[user]/17, 42/128;child/log"),
            ("/home/Jane 12/17, 42/128;retry/log=1", "/home/[user]/17, 42/128;retry/log=1"),
            ("/home/Jane HTTP/2 404 Not Found (text/html)/child", "/home/[user]/2 404 Not Found (text/html)/child"),
            ("/home/Jane HTTP/2 404 Not Found (text/html) (old)/log", "/home/[user]/2 404 Not Found (text/html) (old)/log"),
            ("/home/Jane HTTP/2 404 missing/page child/log", "/home/[user]/2 404 missing/page child/log"),
            ("/home/Jane HTTP/2 399 Not Found missing/page", "/home/[user]/2 399 Not Found missing/page"),
            ("/home/Jane HTTP/2 399 Not Found (missing/page)", "/home/[user]/2 399 Not Found (missing/page)"),
            ("/home/Jane HTTP/1.1 200 OK (backup/frame)", "/home/[user]/1.1 200 OK (backup/frame)"),
            ("/home/Jane HTTP/2 404 Not Found (text/html]", "/home/[user]/2 404 Not Found (text/html]"),
            ("/home/Jane HTTP/2 404 Not Found (text/html", "/home/[user]/2 404 Not Found (text/html"),
            ("/home/Jane HTTP/2 600 Not Found (image/png)", "/home/[user]/2 600 Not Found (image/png)"),
            ("/home/Jane HTTP/2 099 (image/png)", "/home/[user]/2 099 (image/png)"),
            ("/home/Jane HTTP/2 200 OK (text/+bad)", "/home/[user]/2 200 OK (text/+bad)"),
            ("/home/Jane HTTP/2 404 Not-Found missing/page", "/home/[user]/2 404 Not-Found missing/page"),
            ("/home/Jane HTTP/2 404 KB/s missing/page", "/home/[user]/2 404 KB/s missing/page"),
            ("/home/Jane HTTP/2 200 OK (application/problem+json) child/log", "/home/[user]/2 200 OK (application/problem+json) child/log"),
            ("/home/Jane HTTP/2 4040 missing/page", "/home/[user]/2 4040 missing/page"),
            ("/home/Jane HTTP/2 404 Not Found missing/page/archive", "/home/[user]/2 404 Not Found missing/page/archive"),
            ("/home/Alice HTTP/2 404 missing/page;retry=1", "/home/[user] HTTP/2 404 missing/page;retry=1"),
            ("/home/Alice 12/17, 3 ops/s 42/128;retry=1", "/home/[user] 12/17, 3 ops/s 42/128;retry=1"),
            ("/home/Alice 12/17, 1.5MB/s,next=2", "/home/[user] 12/17, 1.5MB/s,next=2"),
            ("/home/Alice 12/17, (42/128)retry_1.a-b=1", "/home/[user] 12/17, (42/128)retry_1.a-b=1"),
            ("/home/Alice [1] HTTP/2 404 Not Found (text/html)", "/home/[user] [1] HTTP/2 404 Not Found (text/html)"),
            ("/home/Alice HTTP/2 404 Not Found missing/page", "/home/[user] HTTP/2 404 Not Found missing/page"),
            ("/home/Alice HTTP/1.1 200 OK text/plain", "/home/[user] HTTP/1.1 200 OK text/plain"),
            ("/home/Alice HTTPS/2 200 OK [application/problem+json]", "/home/[user] HTTPS/2 200 OK [application/problem+json]"),
            ("/home/Alice HTTP/1.1 100 Continue (application/json)", "/home/[user] HTTP/1.1 100 Continue (application/json)"),
            ("/home/Alice HTTP/2 599 Server Error image/png;retry=1", "/home/[user] HTTP/2 599 Server Error image/png;retry=1"),
            ("/home/Alice HTTP/2 302 Redirect (application/vnd.api-v2+json)", "/home/[user] HTTP/2 302 Redirect (application/vnd.api-v2+json)"),
            ("/home/Alice HTTP/2 400 Bad Request missing/page,next=2", "/home/[user] HTTP/2 400 Bad Request missing/page,next=2"),
            ("/home/Alice 12/17, 1.5MB/s", "/home/[user] 12/17, 1.5MB/s"),
            ("/home/Alice 12/17, 512KiB/s", "/home/[user] 12/17, 512KiB/s"),
            ("/home/Alice 12/17, 0.25mBiT/sec", "/home/[user] 12/17, 0.25mBiT/sec"),
            ("/home/Alice 12/17, 3 ops/s 42/128 2.5ms/op", "/home/[user] 12/17, 3 ops/s 42/128 2.5ms/op"),
            ("/home/Alice 12/17, done (42/128)", "/home/[user] 12/17, done (42/128)"),
            ("/home/Alice 12/17, 100/1000", "/home/[user] 12/17, 100/1000"),
            ("/home/Alice 12/17, [123456789/987654321]", "/home/[user] 12/17, [123456789/987654321]"),
            ("/home/Alice 12/17, {3/4} done", "/home/[user] 12/17, {3/4} done"),
            ("/home/Alice 12/17, N/A 1.5MB/s (42/128)", "/home/[user] 12/17, N/A 1.5MB/s (42/128)"),
            ("'/home/Jane 12/17, O''Brien/log'", "'/home/[user]/17, O''Brien/log'"),
            ("'/home/Jane 12/17, Users'' Data/log'", "'/home/[user]/17, Users'' Data/log'"),
            ("/home/Jane [1] RDP/10.0 O'Brien/log", "/home/[user]/10.0 O'Brien/log"),
            ("/home/Jane 12/17, O'Brien/log", "/home/[user]/17, O'Brien/log"),
            ("/home/Jane 12/17, Users' Data/log", "/home/[user]/17, Users' Data/log"),
            ("/home/Jane [1] RDP/10.0 Users' Data/log", "/home/[user]/10.0 Users' Data/log"),
            ("/home/Jane 12/17, KB/s/child", "/home/[user]/17, KB/s/child"),
            ("/home/Jane 12/17, N/A/child", "/home/[user]/17, N/A/child"),
            ("/home/Jane 12/17, KB/suffix/log", "/home/[user]/17, KB/suffix/log"),
            ("/home/Jane 12/17, (3/4)/log", "/home/[user]/17, (3/4)/log"),
            ("/home/Jane HTTP/1.1 200/log", "/home/[user]/1.1 200/log"),
            ("/home/Jane HTTP/1.1 2000 old/log", "/home/[user]/1.1 2000 old/log"),
            ("/home/Alice [1] HTTP/1.1 200 OK 512 KB/s", "/home/[user] [1] HTTP/1.1 200 OK 512 KB/s"),
            ("/home/Alice HTTP/2 404 missing/page", "/home/[user] HTTP/2 404 missing/page"),
            ("/home/Alice [1] SIP/2.0 503: service/busy", "/home/[user] [1] SIP/2.0 503: service/busy"),
            ("/home/Alice 12/17, done (3/4)", "/home/[user] 12/17, done (3/4)"),
            ("/home/Alice 12/17, retries [1/2]", "/home/[user] 12/17, retries [1/2]"),
            ("/home/Alice 12/17, done {(HTTP/2)}", "/home/[user] 12/17, done {(HTTP/2)}"),
            ("/home/Alice 12/17, 512 KB/s", "/home/[user] 12/17, 512 KB/s"),
            ("/home/Alice 12/17, N/A", "/home/[user] 12/17, N/A"),
            ("/home/Alice [1] RDP/10.0 (I/O), failed", "/home/[user] [1] RDP/10.0 (I/O), failed"),
            ("/home/Alice 12/17, i/o", "/home/[user] 12/17, i/o"),
            ("/home/Alice 12/17, 2 MiB/sec.", "/home/[user] 12/17, 2 MiB/sec."),
            ("/home/Alice 12/17, 10 ms/op", "/home/[user] 12/17, 10 ms/op"),
            ("/home/Alice 12/17, 8 km/h", "/home/[user] 12/17, 8 km/h"),
            ("/home/Alice 12/17, R/W", "/home/[user] 12/17, R/W"),
            ("/home/Alice 12/17, w/o", "/home/[user] 12/17, w/o"),
            ("/home/Alice 12/17, c/o", "/home/[user] 12/17, c/o"),
            ("'/home/Alice 12/17, done' backup/log", "'/home/[user] 12/17, done' backup/log"),
            ("'/home/Jane 12/17, O'Brien/log'", "'/home/[user]/17, O'Brien/log'"),
            ("/home/Jane 12/17, backup/log", "/home/[user]/17, backup/log"),
            ("/home/Jane [1] RDP/10.0. archive folder/log", "/home/[user]/10.0. archive folder/log"),
            ("/home/Jane 12/17 backup\\log", "/home/[user]/17 backup\\log"),
            ("/home/Jane [1] RDP/10.0)backup/log=1", "/home/[user]/10.0)backup/log=1"),
            ("/home/Jane 12/17]backup/log=1", "/home/[user]/17]backup/log=1"),
            ("/home/Alice [1] RDP/10.0);retry=1", "/home/[user] [1] RDP/10.0);retry=1"),
            ("/home/Alice 12/17];status=ok", "/home/[user] 12/17];status=ok"),
            ("/home/Alice [1] RDP/10.0;path=/var/log", "/home/[user] [1] RDP/10.0;path=/var/log"),
            ("/home/Alice [1] RDP/10.0;backup=1/log", "/home/[user] [1] RDP/10.0;backup=1/log"),
            ("/home/Alice 12/17,detail_1.ok-test=1", "/home/[user] 12/17,detail_1.ok-test=1"),
            ("/home/Alice [1] HTTP/1.1 GET /api/v1", "/home/[user] [1] HTTP/1.1 GET /api/v1"),
            ("/home/Alice 12/17 report path=/var/log", "/home/[user] 12/17 report path=/var/log"),
            ("/home/Alice [1] RDP/10.0; backup/log", "/home/[user] [1] RDP/10.0; backup/log"),
            ("/home/Alice [1] RDP/10.0 | backup/log", "/home/[user] [1] RDP/10.0 | backup/log"),
            ("/home/Alice 12/17 \"backup/log\"", "/home/[user] 12/17 \"backup/log\""),
            ("/home/Alice 12/17 D:\\backup\\log", "/home/[user] 12/17 D:\\backup\\log"),
            ("/home/Alice 12/17 file://host/share", "/home/[user] 12/17 file://host/share"),
            ("/home/Alice [1] HTTP/1.1 TLS/1.3", "/home/[user] [1] HTTP/1.1 TLS/1.3"),
            ("/home/Alice 12/17 next 2026/1/1", "/home/[user] 12/17 next 2026/1/1"),
            ("/home/Alice [1] RDP/10.0 backup\\log", "/home/[user] [1] RDP/10.0 backup\\log"),
            ("/home/Alice 12/17?!)] retry", "/home/[user] 12/17?!)] retry"),
            ("/home/Alice [1] RDP/10.0?", "/home/[user] [1] RDP/10.0?"),
            ("/home/Jane [1] 12/17-12-17/log", "/home/[user]/17-12-17/log"),
            ("/home/Jane 12/123/log", "/home/[user]/123/log"),
            ("/home/Jane 12345/12/log", "/home/[user]/12/log"),
            (@"C:\Users\Jane [1]-Doe/logs", @"C:\Users\[user]/logs"),
            (@"\\host\Users\Jane [1]-Doe/logs", @"\\host\Users\[user]/logs"),
            (@"C:\Users\Jane [1]/logs", @"C:\Users\[user]/logs"),
            (@"/home/Jane [1]-Doe\logs", @"/home/[user]\logs"),
            ("/home/Jane DOE/1.2", "/home/[user]/1.2"),
            (@"\\host\c$\Users\Jane [QA Team] Doe/logs", @"\\host\c$\Users\[user]/logs"),
            (@"C:\Users\Jane [QA Team] Doe/logs", @"C:\Users\[user]/logs"),
            (@"C:\Users\Jane {QA} Doe/logs", @"C:\Users\[user]/logs"),
            ("/home/Jane [1] user2/files", "/home/[user]/files"),
            ("/home/Jane [12345678901234] Doe", "/home/[user]"),
            ("/home/Alice [123456789012345] Doe", "/home/[user] [123456789012345] Doe"),
            ("/home/Alice [1,2] Doe", "/home/[user] [1,2] Doe"),
            ("/home/Alice [1] Status: 401", "/home/[user] [1] Status: 401"),
            ("/home/Alice [1] failed.", "/home/[user] [1] failed."),
            ("/home/Alice [1].", "/home/[user] [1]."),
            (@"C:\Users\Jane [1]-Doe\logs", @"C:\Users\[user]\logs"),
            (@"\\host\Users\Jane [1]-Doe\logs", @"\\host\Users\[user]\logs"),
            ("C:/Users/Jane [1]-Doe/logs", "C:/Users/[user]/logs"),
            ("/home/Jane [1]-Doe/logs", "/home/[user]/logs"),
            ("/home/Jane [1], Doe/logs", "/home/[user]/logs"),
            ("/home/Alice [1] \"next/path\"", "/home/[user] [1] \"next/path\""),
            ("/home/Jane [1] [2]-Doe/logs", "/home/[user]/logs"),
            ("/home/Jane [QA Team]", "/home/[user]"),
            ("/Users/Jane {QA} Doe", "/Users/[user]"),
            (@"C:\Users\Jane [1] Doe\logs", @"C:\Users\[user]\logs"),
            ("/home/Jane{QA Team}Doe/log", "/home/[user]/log"),
            ("/home/Jane [QA + \U0001F680] Doe/log", "/home/[user]/log"),
            ("/Users/Jane [QA Team] Doe/log", "/Users/[user]/log")
        })
        {
            string json = JsonSerializer.Serialize(new { dir = path });
            using var masked = JsonDocument.Parse(LinuxSupport.RedactJsonDocument(json, otherHome));
            check(LinuxSupport.Redact(path, otherHome) == expected &&
                masked.RootElement.GetProperty("dir").GetString() == expected,
                $"Linux masks bracketed profile segments in plain and JSON paths ({path})");
        }
        check(LinuxSupport.Redact("/home/Alice [12345678901234567]", otherHome) ==
            "/home/[user] [\"[Steam ID]\"]", "Linux preserves the separate JSON array after a profile path");

        foreach (string number in new[] { "123456789012345", "12345678901234567" })
        {
            string wrapped = number;
            for (int depth = 1; depth <= 18; depth++)
            {
                wrapped = JsonSerializer.Serialize(wrapped);
                foreach (string output in new[] { LinuxSupport.Redact(wrapped, otherHome), LinuxSupport.RedactJsonDocument(wrapped, otherHome) })
                {
                    string decoded = output;
                    for (int layer = 0; layer < depth; layer++)
                    {
                        using var wrapper = JsonDocument.Parse(decoded);
                        decoded = wrapper.RootElement.GetString()!;
                    }
                    using var scalar = JsonDocument.Parse(decoded);
                    check(depth > 16 ? scalar.RootElement.ValueKind == JsonValueKind.Null :
                        number.Length == 17 ? scalar.RootElement.ValueEquals("[Steam ID]") :
                        scalar.RootElement.GetRawText() == number,
                        $"Wrapped {number.Length}-digit JSON scalar parses at every layer through depth {depth}");
                }
            }
        }

        string deep = JsonSerializer.Serialize(new
        {
            dir = "/home/\U0001F680[1]Alice/log", log = "info [1,2] done",
            session = "/home/Alice/session[1]/log", file = @"C:\Users\Alice\file[1].log",
            child = "/Users/Alice/{}/[1].log", spaced = @"C:\Users\Alice\file [1] copy.log",
            repeated = "/home/Jane Doe/session[1][2]/log", protocol = "/home/Alice [1] HTTP/1.1",
            prose = "info [1] copy.log", absolute = "/tmp/captures/file [1] copy.log",
            captures = "/tmp/My Captures/file [1] copy.log",
            surname = @"/tmp/O'Brien Captures/file [1] copy.log",
            team = @"/tmp/Users' Data/file [1] copy.log",
            comma = @"C:\Program Files (x86)\App, Inc\file [1] copy.log",
            symbols = @"/tmp/Doe, Jane + @~_-/O'Brien,log [1] copy.log",
            closed = @"'/tmp/run.log' info [1] copy.log",
            program = @"C:\Program Files\App\file [1] copy.log",
            saved = @"C:\Users\Alice\Saved Games\file [1] copy.log",
            share = @"\\server\Shared Data\My Captures\file [1] copy.log",
            detached = "/tmp/run.log info [1] copy.log",
            build = "/tmp/build=123/file [1] copy.log",
            qa = "/tmp/QA; Team/file [1] copy.log",
            arg = "arg=/tmp/build=123/file [1] copy.log",
            cmd = "cmd; /tmp/QA; Team/file [1] copy.log",
            clause = "/tmp/run.log; info [1] copy.log",
            field = "/tmp/run.log key=[1]",
            nextDrive = @"C:\Logs\run.log arg=D:\Build\file [1] copy.log",
            nextPath = "/var/log/a.log out=/tmp/My Captures/file [1] copy.log",
            driveList = @"C:\Logs\run.log;D:\Build\file [1] copy.log",
            nextRoot = @"/var/log/a.log out=D:\Build\file [1] copy.log",
            indexedBuild = "/tmp/build=123[1].log",
            indexedVersion = "/tmp/file;v2[1].log",
            compactClause = "/tmp/run.log;info [1] copy.log",
            compactField = "/tmp/run.log;key=[1]",
            posixToDrive = @"/tmp/a.log;D:\Build\file[1]\foo [2]\log",
            driveToPosix = @"C:\a.log=/tmp/dir[1]/foo [2]/log",
            posixToShare = @"/tmp/a.log=\\host\share\file[1]\foo [2]\log",
            sameRoot = "/tmp/file;v2[1]/foo [2]/log",
            arrays = """[12, 34] [true,null] [12345678901234] [123456789012345] [12345678901234567] ["SampleVal"] [[1]] {"x":1}"""
        });
        for (int depth = 1; depth <= 17; depth++)
        {
            deep = JsonSerializer.Serialize(deep);
            if (depth < 16) continue;
            foreach (string output in new[] { LinuxSupport.Redact(deep, otherHome), LinuxSupport.RedactJsonDocument(deep, otherHome) })
            {
                string decoded = output;
                for (int layer = 0; layer < depth; layer++) decoded = JsonSerializer.Deserialize<string>(decoded)!;
                using var leaf = JsonDocument.Parse(decoded);
                check(depth == 17 ? decoded == "null" :
                    leaf.RootElement.GetProperty("dir").GetString() == "/home/[user]/log" &&
                    leaf.RootElement.GetProperty("session").GetString() == "/home/[user]/session[1]/log" &&
                    leaf.RootElement.GetProperty("file").GetString() == @"C:\Users\[user]\file[1].log" &&
                    leaf.RootElement.GetProperty("child").GetString() == "/Users/[user]/{}/[1].log" &&
                    leaf.RootElement.GetProperty("spaced").GetString() == @"C:\Users\[user]\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("log").GetString() == "info null done" &&
                    leaf.RootElement.GetProperty("repeated").GetString() == "/home/[user]/session[1][2]/log" &&
                    leaf.RootElement.GetProperty("protocol").GetString() == "/home/[user] null HTTP/1.1" &&
                    leaf.RootElement.GetProperty("prose").GetString() == "info null copy.log" &&
                    leaf.RootElement.GetProperty("absolute").GetString() == "/tmp/captures/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("captures").GetString() == "/tmp/My Captures/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("surname").GetString() == @"/tmp/O'Brien Captures/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("team").GetString() == @"/tmp/Users' Data/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("comma").GetString() == @"C:\Program Files (x86)\App, Inc\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("symbols").GetString() == @"/tmp/Doe, Jane + @~_-/O'Brien,log [1] copy.log" &&
                    leaf.RootElement.GetProperty("closed").GetString() == @"'/tmp/run.log' info null copy.log" &&
                    leaf.RootElement.GetProperty("program").GetString() == @"C:\Program Files\App\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("saved").GetString() == @"C:\Users\[user]\Saved Games\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("share").GetString() == @"\\server\Shared Data\My Captures\file [1] copy.log" &&
                    leaf.RootElement.GetProperty("detached").GetString() == "/tmp/run.log info null copy.log" &&
                    leaf.RootElement.GetProperty("build").GetString() == "/tmp/build=123/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("qa").GetString() == "/tmp/QA; Team/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("arg").GetString() == "arg=/tmp/build=123/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("cmd").GetString() == "cmd; /tmp/QA; Team/file [1] copy.log" &&
                    leaf.RootElement.GetProperty("clause").GetString() == "/tmp/run.log; info null copy.log" &&
                    leaf.RootElement.GetProperty("field").GetString() == "/tmp/run.log key=null" &&
                    leaf.RootElement.GetProperty("arrays").GetString() == "null null null null null null null null",
                    $"Linux preserves path brackets and omits only excess JSON at wrapper depth {depth}");
                if (depth == 16)
                {
                    check(leaf.RootElement.GetProperty("nextDrive").GetString() == @"C:\Logs\run.log arg=D:\Build\file [1] copy.log" &&
                        leaf.RootElement.GetProperty("nextPath").GetString() == "/var/log/a.log out=/tmp/My Captures/file [1] copy.log" &&
                        leaf.RootElement.GetProperty("driveList").GetString() == @"C:\Logs\run.log;D:\Build\file [1] copy.log" &&
                        leaf.RootElement.GetProperty("nextRoot").GetString() == @"/var/log/a.log out=D:\Build\file [1] copy.log",
                        "Linux preserves file indices in a second rooted path after an assignment or semicolon at depth 16");
                    check(leaf.RootElement.GetProperty("indexedBuild").GetString() == "/tmp/build=123[1].log" &&
                        leaf.RootElement.GetProperty("indexedVersion").GetString() == "/tmp/file;v2[1].log",
                        "Linux keeps attached indices after filename punctuation at depth 16");
                    check(leaf.RootElement.GetProperty("compactClause").GetString() == "/tmp/run.log;info null copy.log" &&
                        leaf.RootElement.GetProperty("compactField").GetString() == "/tmp/run.log;key=null",
                        "Linux omits detached arrays in compact semicolon clauses at depth 16");
                    check(leaf.RootElement.GetProperty("posixToDrive").GetString() == @"/tmp/a.log;D:\Build\file[1]\foo [2]\log" &&
                        leaf.RootElement.GetProperty("driveToPosix").GetString() == @"C:\a.log=/tmp/dir[1]/foo [2]/log" &&
                        leaf.RootElement.GetProperty("posixToShare").GetString() == @"/tmp/a.log=\\host\share\file[1]\foo [2]\log",
                        "Linux follows the new path root across attached and spaced indices at depth 16");
                    check(leaf.RootElement.GetProperty("sameRoot").GetString() == "/tmp/file;v2[1]/foo [2]/log",
                        "Linux keeps the original path root after a semicolon inside a directory at depth 16");
                }
            }
        }

        const string invisible = "\u200B\uFEFF\u200C\u200D\u00AD\0\t\n\v\u001C\u0085\u009F" +
            "\u034F\u0903\u180B\u180E\u202E\u2065\u20DD\uFE0F\uFFF8\u115F\u3164\uFFA0\U000E0001\U000E0100\U000E0FFF";
        foreach (var c in invisible.EnumerateRunes())
        {
            string record = JsonSerializer.Serialize(new Dictionary<string, string> { ["to" + c + "ken"] = "SampleVal" });
            using var masked = JsonDocument.Parse(LinuxSupport.RedactJsonDocument(record, null));
            check(masked.RootElement.EnumerateObject().Single().Value.GetString() == "[redacted-credential]" &&
                !LinuxSupport.Redact(record).Contains("SampleVal"),
                $"Linux JSON log and document writers classify keys containing U+{c.Value:X4}");
        }
    }

    static void TestSanitizerParity(Action<bool, string> check)
    {
        TestJsonHomesAndKeys(check);
        const string supplementary = "\U0001F680\U00020000";
        string customHome = "/srv/" + supplementary + "/SampleUser";
        check(LinuxSupport.Redact(customHome + "/logs " + supplementary + "\t\r\n\uD800!\uDC00", customHome) ==
            "$HOME/logs " + supplementary + "\t\r\n\uFFFD!\uFFFD",
            "Linux masks supplementary HOME and preserves valid pairs, tabs and line breaks");
        check(LinuxSupport.Redact("a\u0001\u009F\u200B" + supplementary + "/home/" + supplementary + "/logs", "/srv/none") ==
            "a" + supplementary + "/home/[user]/logs", "Linux removes controls without damaging non-BMP text and profiles");
        foreach (char separator in "\v\f\u0085\u001C\u001D\u001E\u001F")
        {
            string row = $"HeaderKey{separator}SampleVal";
            string record = JsonSerializer.Serialize(new { message = row });
            using var linux = JsonDocument.Parse(LinuxSupport.Redact(record));
            using var core = JsonDocument.Parse(SquadReportClient.ScrubSensitiveText(record));
            check(LinuxSupport.Redact(row) == "HeaderKey SampleVal" &&
                LinuxSupport.Redact(row) == SquadReportClient.ScrubSensitiveText(row) &&
                linux.RootElement.GetProperty("message").GetString() == "HeaderKey SampleVal" &&
                core.RootElement.GetProperty("message").GetString() == "HeaderKey SampleVal" &&
                LinuxSupport.Redact($"Bearer{separator}SampleToken") == "[sensitive line omitted]",
                $"Linux preserves token boundaries at U+{(int)separator:X4}");
        }

        const string rocketHome = "/home/\U0001F680Alice";
        var encoded = JsonSerializer.Serialize(new { dir = rocketHome + "/log", other = "/home/\U00020000Bob/log" });
        foreach (var source in new[] { encoded, encoded.Replace("\\uD83D\\uDE80", "\U0001F680") })
        {
            const string prefix = "info $HOME/log ";
            var output = LinuxSupport.Redact("info " + rocketHome + "/log " + source + " done", rocketHome);
            using var embedded = JsonDocument.Parse(output[prefix.Length..^5]);
            using var standalone = JsonDocument.Parse(LinuxSupport.Redact(source, rocketHome));
            check(output.StartsWith(prefix) && output.EndsWith(" done") && !output.Contains("Alice") && !output.Contains("Bob") &&
                embedded.RootElement.GetProperty("dir").GetString() == "$HOME/log" &&
                embedded.RootElement.GetProperty("other").GetString() == "/home/[user]/log" &&
                standalone.RootElement.GetProperty("dir").GetString() == "$HOME/log",
                "Linux masks literal and escaped supplementary homes before emitting standalone and embedded JSON");
        }
        using (var outer = JsonDocument.Parse(LinuxSupport.Redact(JsonSerializer.Serialize(new { log = encoded }), rocketHome)))
        using (var inner = JsonDocument.Parse(outer.RootElement.GetProperty("log").GetString()!))
            check(inner.RootElement.GetProperty("dir").GetString() == "$HOME/log" &&
                inner.RootElement.GetProperty("other").GetString() == "/home/[user]/log",
                "Linux masks supplementary profiles in nested JSON strings");
        check(LinuxSupport.Redact(@"C:\Users\FuzzUser\logs \\host\Users\FuzzUser\data /mnt/c/Users/FuzzUser/logs") ==
              @"C:\Users\[user]\logs \\host\Users\[user]\data /mnt/c/Users/[user]/logs",
              "Linux logs mask drive, UNC and WSL profile names without losing the remaining path");
        check(LinuxSupport.Redact("""{"id":76561198012345678,"status":401}""") == """{"id":"[Steam ID]","status":401}""",
              "Linux log redaction quotes a numeric Steam ID replacement inside JSON");
        foreach (var (source, expected) in new[]
        {
            (@"\\home\Users\SampleUser\logs", @"\\home\Users\[user]\logs"),
            ("//home/Users/SampleUser/logs", "//home/Users/[user]/logs"),
            (@"\\host\Users\Jane Doe\logs", @"\\host\Users\[user]\logs"),
            (@"\\host\Users\Jane Doe", @"\\host\Users\[user]"),
            (@"C:\Users\Jane Doe", @"C:\Users\[user]"),
            (@"C:\Users\Jane Doe: Access denied", @"C:\Users\[user]: Access denied"),
            (@"C:\Users\jane doe: Access denied", @"C:\Users\[user]: Access denied"),
            (@"C:\Users\Jane o'brien: Access denied", @"C:\Users\[user]: Access denied"),
            (@"C:\Users\jane doe", @"C:\Users\[user]"),
            ("""{"dir":"C:\\Users\\jane o'brien"}""", """{"dir":"C:\\Users\\[user]"}"""),
            (@"C:\Users\Alice Status: 401", @"C:\Users\[user] Status: 401"),
            (@"C:\Users\Alice Reason: timeout", @"C:\Users\[user] Reason: timeout"),
            (@"C:\Users\Alice Error: failed", @"C:\Users\[user] Error: failed"),
            (@"C:\Users\jane doe hReSuLt: 5", @"C:\Users\[user] hReSuLt: 5"),
            (@"C:\Users\Alice EXITCODE: 1", @"C:\Users\[user] EXITCODE: 1"),
            (@"C:\Users\Jane portman: Access denied", @"C:\Users\[user]: Access denied"),
            (@"at C:\Users\Jane Doe: Access denied", @"at C:\Users\[user]: Access denied"),
            (@"C:\Users\Alice reason: timeout", @"C:\Users\[user] reason: timeout"),
            (@"C:\Users\Alice detail: offline", @"C:\Users\[user] detail: offline"),
            (@"C:\Users\Alice error: disk full", @"C:\Users\[user] error: disk full"),
            (@"C:\Users\Alice status: 401", @"C:\Users\[user] status: 401"),
            (@"C:\Users\Alice status=401", @"C:\Users\[user] status=401"),
            (@"C:\Users\Alice failed", @"C:\Users\[user] failed"),
            (@"C:\Users\Jane Doe failed to open", @"C:\Users\[user] failed to open"),
            (@"C:\Users\Alice D:\Users\Bob", @"C:\Users\[user] D:\Users\[user]"),
            ("""{"dir":"C:\\Users\\Jane O'Brien"}""", """{"dir":"C:\\Users\\[user]"}"""),
            (@"C:\Users\Jane O'Brien\logs", @"C:\Users\[user]\logs"),
            (@"C:\Users\O'Brien\logs", @"C:\Users\[user]\logs"),
            (@"C:\Users\D'Angelo", @"C:\Users\[user]"),
            (@"C:\Users\D'Souza: Access denied", @"C:\Users\[user]: Access denied"),
            (@"'C:\Users\Jane O''Brien'", @"'C:\Users\[user]'"),
            (@"'C:\Users\Jane Doe'", @"'C:\Users\[user]'"),
            (@"C:\Users\Jane Doe's", @"C:\Users\[user]'s"),
            (@"C:\Users\Alice's", @"C:\Users\[user]'s"),
            (@"C:\Users\James'", @"C:\Users\[user]'"),
            (@"C:\Users\Jane O'Brien's", @"C:\Users\[user]'s"),
            (@"C:\Users\Jane O'Brien: Access denied", @"C:\Users\[user]: Access denied"),
            (@"at C:\Users\Jane O'Brien reason: timeout", @"at C:\Users\[user] reason: timeout"),
            (@"C:\Users\Jane Doe failed status=401", @"C:\Users\[user] failed status=401"),
            (@"C:\Users\Jane failed\logs", @"C:\Users\[user]\logs"),
            (@"'C:\Users\Jane failed'", @"'C:\Users\[user]'"),
            (@"path='\\host\Users\Jane Doe' failed", @"path='\\host\Users\[user]' failed"),
            (@"open ""C:\Users\Jane Doe"" failed", @"open ""C:\Users\[user]"" failed"),
            (@"dir=\\host\Users\Jane Doe, status=401", @"dir=\\host\Users\[user], status=401"),
            (@"dir=C:\Users\Jane Doe status=401", @"dir=C:\Users\[user] status=401"),
            (@"[C:\Users\Jane Doe] failed", @"[C:\Users\[user]] failed"),
            (@"C:\Users\[user]\logs", @"C:\Users\[user]\logs"),
            (@"Path C:\Users\Alice failed", @"Path C:\Users\[user] failed"),
            (@"at C:\Users\Alice failed to open", @"at C:\Users\[user] failed to open"),
            (@"C:\\Users\\home\\logs", @"C:\\Users\\[user]\\logs"),
            (@"D:\\Users\\Users\\logs", @"D:\\Users\\[user]\\logs"),
            (@"C:\\Users\\Jane Doe\\logs", @"C:\\Users\\[user]\\logs"),
            ("""{"dir":"C:\\Users\\Jane Doe"}""", """{"dir":"C:\\Users\\[user]"}"""),
            ("""{"profileDir":"\\\\host\\Users\\Jane Doe"}""", """{"profileDir":"\\\\host\\Users\\[user]"}"""),
            ("""{"dir":"C:\\Users\\home\\logs"}""", """{"dir":"C:\\Users\\[user]\\logs"}"""),
            ("""{"dir":"D:\\Users\\Users\\logs"}""", """{"dir":"D:\\Users\\[user]\\logs"}"""),
            ("/home/SampleUser/logs", "/home/[user]/logs")
        })
            check(LinuxSupport.Redact(source) == expected, $"Linux masks the full profile in {source}");
        using (var json = JsonDocument.Parse(LinuxSupport.RedactJsonDocument(
                   """{"token":[{"secret":[123,false,null]}],"status":401}""", null)))
        {
            var leaves = json.RootElement.GetProperty("token")[0].GetProperty("secret");
            check(leaves[0].GetString() == "[redacted-credential]" && leaves[1].GetString() == "[redacted-credential]" &&
                  leaves[2].ValueKind == JsonValueKind.Null && json.RootElement.GetProperty("status").GetInt32() == 401,
                  "Linux JSON reports preserve nested credential structure and mask non-null leaves");
        }

        const int seed = 0x51A8, cases = 5120;
        const string id = "76561198012345678", origin = "https://example.org/cb";
        var random = new Random(seed);
        string Pick(params string[] choices) => choices[random.Next(choices.Length)];
        static bool Safe(string s) => !s.Contains("FuzzKey") && !s.Contains("FuzzUser") && !s.Contains(id);
        // The two formatters deliberately use different placeholders and retain different URL parts.
        static string Canonical(string s) => s.Replace(origin + "?[query omitted]", "<url-redacted>")
            .Replace("[Steam ID]", "<steam-id>").Replace("[user]", "<user>");

        // Exercise each hot path before timing, independently of the seeded cases.
        const string warmJson = """{"status":401,"path":"/home/SampleUser/log","url":"https://example.org/cb?code=SampleVal","id":76561198012345678}""";
        const string warmStructured = """[{"token":[{"value":"SampleVal"}],"detail":"offline"}]""";
        string warmPlain = string.Join("\n", Enumerable.Repeat(
            "crash: Clients' sockets status=401 /home/SampleUser/log 76561198012345678 https://example.org/cb?code=SampleVal\npassword=SampleVal", 64));
        for (int i = 0; i < 40; i++)
        {
            LinuxSupport.RedactJsonDocument(warmStructured, null);
            LinuxSupport.Redact(warmJson);
            LinuxSupport.Redact(warmPlain);
            SquadReportClient.ScrubSensitiveText(warmStructured, int.MaxValue);
            SquadReportClient.ScrubSensitiveText(warmJson, int.MaxValue);
            SquadReportClient.ScrubSensitiveText(warmPlain, int.MaxValue);
        }
        // Reclaim the deep JSON fixtures and warmup batches before timing.
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        var clock = System.Diagnostics.Stopwatch.StartNew();
        double worst = 0;
        for (int i = 0; i < cases; i++)
        {
            // Both cycles are coprime to the six log variants and to each other.
            string profile = "FuzzUser" + i + (i % 5 == 0 ? " Doe" : "");
            bool terminal = i % 7 == 0;
            string path = Pick(@"C:\Users\", @"\\share\Users\", "/c/Users/", "/mnt/d/Users/", "/home/", "/Users/",
                               @"\\home\Users\", "//home/Users/") + profile + (terminal ? "" : "/reports");
            string quote = Pick("\"", "'", "\\\"", "\\u0022");
            string slashes = new('\\', random.Next(1, 65));
            string tail = Pick("]", "}", ")", quote, ",", ";");
            string prose = Pick("Clients' sockets", "Process' exit", "Server's disk", "Couldn't connect");
            string marker = "FuzzKey" + i;
            string url = origin + "?filter=" + Pick("ok", "[0]", "{\"a\":1}") + Pick("&", @"\u0026") + "code=" + marker;
            int depth = random.Next(1, 56);
            bool structured = i % 3 == 0;
            bool jsonLog = i % 6 == 1;
            bool credentialLine = i % 6 == 5;
            string input;
            if (structured)
                input = new string('[', depth) + JsonSerializer.Serialize(new
                {
                    status = i, path, url, id = 76561198012345678L, detail = prose + slashes + quote,
                    token = new[] { new { value = marker } }
                }) + new string(']', depth);
            else if (jsonLog)
                input = JsonSerializer.Serialize(new { status = i, id = 76561198012345678L, path, url });
            else
            {
                string pathField = terminal ? $"'{path}'" : path;
                input = Pick("crash: ", "{\"log\":", "[error: ", "msg=" + quote) +
                        $"{prose} status={i} {pathField} {id} {url}{tail} again{slashes}{quote}";
            }

            if (credentialLine)
                input += "\n" + Pick("password=", "ticket: ", "api_key = ") + quote + marker + slashes + quote;

            double Measure(string sample, out string output)
            {
                long begin = System.Diagnostics.Stopwatch.GetTimestamp();
                output = structured ? LinuxSupport.RedactJsonDocument(sample, null) : LinuxSupport.Redact(sample);
                double ms = System.Diagnostics.Stopwatch.GetElapsedTime(begin).TotalMilliseconds;
                worst = Math.Max(worst, ms);
                return ms;
            }
            long start = System.Diagnostics.Stopwatch.GetTimestamp();
            string core = SquadReportClient.ScrubSensitiveText(input, int.MaxValue);
            worst = Math.Max(worst, System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds);
            Measure(input, out string linux);
            bool ok = Safe(core) && Safe(linux) && !core.Contains(" Doe") && !linux.Contains(" Doe");
            if (i < 12)
            {
                double Best(int n)
                {
                    string batch = structured || jsonLog ? "[" + string.Join(",", Enumerable.Repeat(input, n)) + "]"
                                                         : string.Join("\n", Enumerable.Repeat(input, n));
                    return Math.Min(Measure(batch, out _), Measure(batch, out _));
                }
                double small = Best(8), large = Best(64);
                check(large <= small * 16 + 2, $"Linux fuzz scaling case {i}, 8/64 copies in {small:F2}/{large:F2} ms");
            }
            if (structured)
            {
                using var source = JsonDocument.Parse(input);
                using var windows = JsonDocument.Parse(core);
                using var report = JsonDocument.Parse(linux);
                JsonElement Leaf(JsonElement el)
                {
                    for (int level = 0; level < depth; level++)
                    {
                        if (el.GetArrayLength() != 1) throw new InvalidDataException($"Changed array at case {i}, level {level}");
                        el = el[0];
                    }
                    return el;
                }
                var original = Leaf(source.RootElement);
                var a = Leaf(windows.RootElement);
                var b = Leaf(report.RootElement);
                foreach (var el in new[] { a, b })
                {
                    ok &= original.EnumerateObject().Select(p => p.Name).SequenceEqual(el.EnumerateObject().Select(p => p.Name))
                        && el.GetProperty("status").GetInt32() == i
                        && el.GetProperty("token").GetArrayLength() == 1
                        && el.GetProperty("token")[0].EnumerateObject().Single().NameEquals("value")
                        && el.GetProperty("token")[0].GetProperty("value").GetString() == "[redacted-credential]";
                }
                ok &= a.GetProperty("id").ValueEquals("<steam-id>") && b.GetProperty("id").ValueEquals("[Steam ID]")
                    && a.GetProperty("path").ValueEquals(path.Replace(profile, "<user>"))
                    && b.GetProperty("path").ValueEquals(path.Replace(profile, "[user]"))
                    && a.GetProperty("url").ValueEquals("<url-redacted>")
                    && b.GetProperty("url").ValueEquals(origin + "?[query omitted]")
                    && a.GetProperty("detail").ValueEquals(prose + slashes + quote)
                    && b.GetProperty("detail").ValueEquals(prose + slashes + quote);
            }
            else if (jsonLog)
            {
                using var source = JsonDocument.Parse(input);
                using var windows = JsonDocument.Parse(core);
                using var log = JsonDocument.Parse(linux);
                ok &= core == Canonical(linux) && windows.RootElement.GetProperty("id").ValueEquals("<steam-id>")
                    && log.RootElement.GetProperty("id").ValueEquals("[Steam ID]")
                    && log.RootElement.GetProperty("status").GetInt32() == i
                    && log.RootElement.GetProperty("path").ValueEquals(path.Replace(profile, "[user]"))
                    && log.RootElement.GetProperty("url").ValueEquals(origin + "?[query omitted]")
                    && source.RootElement.EnumerateObject().Select(p => p.Name)
                    .SequenceEqual(log.RootElement.EnumerateObject().Select(p => p.Name));
            }
            else
            {
                // Linux drops whole credential lines. Core flattens newlines and masks the assignment.
                string expected = Canonical(linux);
                if (credentialLine)
                {
                    ok &= expected.EndsWith("\n[sensitive line omitted]", StringComparison.Ordinal);
                    expected = expected.Replace("\n[sensitive line omitted]", " [redacted-credential]");
                }
                ok &= core == expected && core.Contains("status=" + i);
            }
            if (!ok || worst >= 50)
            {
                check(false, $"Linux sanitizer fuzz seed {seed} case {i} ({worst:F2} ms peak) {input} => {core} vs {linux}");
                return;
            }
        }
        // Each generated number is tested as a root, an array element and an object field.
        const int numericSamples = 128;
        bool CheckNumber(string number, bool steam)
        {
            const string replacement = "\"[Steam ID]\"";
            foreach (string format in new[] { "#", "[#]", "{\"id\":#}" })
            {
                string input = format.Replace("#", number);
                string expected = format.Replace("#", replacement);
                long start = System.Diagnostics.Stopwatch.GetTimestamp();
                string actual = LinuxSupport.Redact(input);
                worst = Math.Max(worst, System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                using var parsed = JsonDocument.Parse(actual);
                if (parsed.RootElement.GetRawText() != expected) return false;
                start = System.Diagnostics.Stopwatch.GetTimestamp();
                string json = LinuxSupport.RedactJsonDocument(input, null);
                worst = Math.Max(worst, System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                using var report = JsonDocument.Parse(json);
                if (JsonSerializer.Serialize(report.RootElement) != expected) return false;
                start = System.Diagnostics.Stopwatch.GetTimestamp();
                string core = SquadReportClient.ScrubSensitiveText(input);
                worst = Math.Max(worst, System.Diagnostics.Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                if (core != (steam ? Canonical(expected) : input)) return false;
            }
            return true;
        }
        check(CheckNumber(id, true), "Linux JSON Steam ID is a quoted marker at every depth");
        check(CheckNumber("12345678901234567", false), "Linux JSON masks unrelated 17-digit numbers at every depth");
        const string stringIds = """["76561198012345678","12345678901234567",123456789012345678]""";
        const string maskedIds = """["[Steam ID]","[Steam ID]",123456789012345678]""";
        using (var report = JsonDocument.Parse(LinuxSupport.RedactJsonDocument(stringIds, null)))
            check(LinuxSupport.Redact(stringIds) == maskedIds && JsonSerializer.Serialize(report.RootElement) == maskedIds,
                  "Linux JSON string IDs are masked once and ordinary counters retain their numeric type");
        for (int i = 0; i < numericSamples; i++)
        {
            bool steam = i % 2 == 0;
            long number = steam ? random.NextInt64(76561190000000000L, 76561200000000000L)
                                : random.NextInt64(10000000000000000L, 70000000000000000L);
            if (!CheckNumber(number.ToString(System.Globalization.CultureInfo.InvariantCulture), steam) || worst >= 50)
            {
                check(false, $"Linux numeric sanitizer fuzz seed {seed} input {number} ({worst:F2} ms peak)");
                return;
            }
        }
        clock.Stop();
        check(clock.ElapsedMilliseconds < 1500,
            $"Linux sanitizer fuzz {cases + 3 * numericSamples} cases in {clock.Elapsed.TotalMilliseconds:F2} ms, slowest call {worst:F2} ms");
    }

    internal static async Task Run(string root, Action<bool, string> check)
    {
        check(LinuxForgeBootstrap.Installer.Size == 451363890 && LinuxForgeBootstrap.Installer.Sha256 == "2688d0382086839f540046cce68c1d16dd44ccf5b476f4b5d3ee80de7cf06532",
            "native Linux setup uses the released 0.5.0-beta author artifact's independent byte/hash pins");
        foreach (var key in new[] { "token", "ticket", "steamLoginSecure", "sessionid", "password", "secret", "api_key", "authorization" })
            check(!LinuxSupport.Redact($"\"{key}\": \"private value\"").Contains("value"), $"redacts JSON {key}");
        check(LinuxSupport.Redact(new string('a', 160)).Contains("<hex-redacted>"), "redacts a 160-character Steam ticket");
        foreach (string credential in new[]
        {
            "Negotiate CanaryToken=", "Negotiate CanaryToken==", "Bearer MySecret=", "Bearer MyToken=abc",
            "Negotiate token=CanaryVal", "Bearer password=\"Canary Val\"", "Negotiate password=\"CanarySecret\"",
            "Bearer \"\n  [123]Canary\"", "Negotiate '\r\n  {\"k\":1}Canary'", "Bearer \"\n  {\"k\":1}Canary\"",
            "Digest username=\"alice\", response=\"\n  [123]Canary\"", "Authorization: Bearer \"\n  [123]Canary\""
        })
        {
            string output = LinuxSupport.Redact(credential + "\ncrash: retained");
            check(output is "Negotiate [redacted]\ncrash: retained" or "Digest [redacted]\ncrash: retained" or
                "[sensitive line omitted]\ncrash: retained", $"Linux support removes whole credential {credential.Replace("\r", "").Replace("\n", "\\n")}");
        }
        check(LinuxSupport.Redact("Negotiate password= abc:SampleVal") == "[sensitive line omitted]" &&
              LinuxSupport.Redact("Negotiate AAPIKEY= status=401") == "Negotiate [redacted] status=401",
              "Linux support distinguishes spaced secret values from fields after padded tokens");
        check(LinuxSupport.Redact(string.Concat(Enumerable.Repeat("Negotiate authorization== ", 4000))) ==
              string.Concat(Enumerable.Repeat("Negotiate [redacted] ", 4000)),
              "Linux support redacts each padded authorization token independently");
        const string callback = "https://example.org/cb?";
        const string nextUrl = "https://example.org/next?";
        const string omitted = callback + "[query omitted]";
        check(LinuxSupport.Redact(callback + "ids=[private crash: retained " + nextUrl + "code=Canary]") ==
                  omitted + " crash: retained " + nextUrl + "[query omitted]]" &&
              LinuxSupport.Redact(callback + "filter={ id: 1, name: SampleVal }&code=Canary") == omitted &&
              LinuxSupport.Redact(callback + "ids=[one, urn:SampleVal]&code=Canary") == omitted,
              "Linux support separates unquoted diagnostics from query object members and URNs");
        check(LinuxSupport.Redact(callback + "x=1,[1,2]") == omitted + ",[1,2]",
              "Linux support preserves closed adjacent JSON after a scalar query");
        check(LinuxSupport.Redact(callback + "ids=first,[A],[B],[ \"Canary") == omitted &&
              LinuxSupport.Redact(callback + "filter={ \"name\":\"Canary Two") == omitted &&
              LinuxSupport.Redact(callback + "filter={\"id\":1, error: boom") == omitted + ", error: boom",
              "Linux support keeps diagnostics outside incomplete query containers");
        foreach (string suffix in new[] { ".", "!", "?", ",", ";", ")", ")." })
            check(LinuxSupport.Redact(callback + "name='SampleVal msg=''" + suffix) == omitted + " msg=''" + suffix &&
                  LinuxSupport.Redact(callback + "name='SampleVal still private'" + suffix) == omitted + suffix,
                  $"Linux support distinguishes empty diagnostic fields from quoted query values before {suffix}");
        static string JsonField(string name, string value) =>
            "{\"" + name + "\":\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\t", "\\t") + "\"}";
        static string Log(string value) => JsonField("log", value);
        static string Outer(string value) => JsonField("outer", value);
        void ExpectLog(string input, bool secret)
        {
            foreach (string record in new[] { input, Log(input), Outer(Log(input)) })
                check(LinuxSupport.Redact(record) == (secret ? "[sensitive line omitted]" : record),
                    $"Linux support checks wrapper close in {record}");
        }

        void ExpectTokenLog(string input, string expected)
        {
            ExpectLog(input, true);
            check(SquadReportClient.ScrubCredentials(input) == expected &&
                  SquadReportClient.ScrubCredentials(Log(input)) == Log(expected) &&
                  SquadReportClient.ScrubCredentials(Outer(Log(input))) == Outer(Log(expected)),
                  $"Linux credentials retain diagnostics and scrub JSON fields in {input}");
        }

        const string copy = "[\\\"msg=\\u0022foo ticket=\\u0022 status=401 detail=\\u0022offline\\u0022\\\"]";
        const string masked = "[\\\"msg=\\u0022foo [redacted-credential]\\\"]";
        // A mismatched closer only invalidates scans that saw its opener.
        check(SquadReportClient.ScrubCredentials(copy + ",[" + copy + "}") == masked + ",[" + copy + "}",
            "JSON tail syntax errors stay local to the enclosing array");

        static (string Input, string Expected) ContainerSeries(string shape, int count)
        {
            static string Repeat(string value, int n) => string.Join(",", Enumerable.Repeat(value, n));
            if (shape == "unclosed")
            {
                string suffix = ",[" + Repeat(copy, count - 1);
                return (copy + suffix, masked + suffix);
            }
            if (shape.StartsWith("deep", StringComparison.Ordinal))
            {
                // A successful pop before the mismatch leaves two messages
                // outside the failing opener. The other tails leave just one.
                var (suffix, preserved) = shape switch
                {
                    "deep mismatch" => (copy + "}", 1),
                    "deep pop mismatch" => (copy + ",[" + copy + "]}", 2),
                    "deep inner colon" => (copy[..^1] + ":1]", 1),
                    _ => (copy, 1)
                };
                string Prefix(string value) => string.Concat(Enumerable.Repeat(value + ",[", count - preserved));
                return (Prefix(copy) + suffix, Prefix(masked) + suffix);
            }
            string input = shape == "nested" ? Repeat("[" + copy + "," + copy + "]", count / 2) : Repeat(copy, count);
            return (input, input);
        }

        // Interleave sizes and shapes so each gets timed after JIT warmup.
        string[] shapes = { "flat", "nested", "unclosed", "deep", "deep mismatch", "deep pop mismatch", "deep inner colon" };
        var times = new Dictionary<(string Shape, int Count), double>();
        for (int round = 0; round < 4; round++)
        foreach (string shape in shapes)
        foreach (int count in new[] { 1000, 2000, 4000, 8000 })
        {
            var (input, expected) = ContainerSeries(shape, count);
            var timer = System.Diagnostics.Stopwatch.StartNew();
            string output = SquadReportClient.ScrubCredentials(input);
            timer.Stop();
            var key = (shape, count);
            double best = times.GetValueOrDefault(key, double.MaxValue);
            times[key] = output == expected ? Math.Min(best, timer.Elapsed.TotalMilliseconds) : double.NaN;
        }
        foreach (string shape in shapes)
        {
            double t1 = times[(shape, 1000)], t2 = times[(shape, 2000)];
            double t4 = times[(shape, 4000)], t8 = times[(shape, 8000)];
            check(t4 < 15 && t4 <= t1 * 7 + 2 && t8 <= t2 * 7 + 2,
                $"JSON container benchmark {shape} scales linearly (1000/2000/4000/8000 in {t1:F2}/{t2:F2}/{t4:F2}/{t8:F2} ms)");
        }

        TestSanitizerParity(check);
        // Partial records reach the JSON tail scanner before any escape decoding.
        const string logPrefix = "{\"log\":\"msg=\\\"foo ticket=\\\" status=401 detail=\\\"offline\\\"\",\"dir\":\"";
        foreach (string path in new[] { @"C:\\temp\\", @"C:\\\\temp\\\\", "literal" + new string('\\', 3) + "\"end" })
        {
            string fragment = logPrefix + path + "\"";
            ExpectLog(fragment, false);
            ExpectLog(fragment + "}", false);
        }
        foreach (var (outerQuote, wrapper) in new[] { ("\"", "\\\""), ("\"", "\\u0022"), ("\\\"", "\\u0022") })
        {
            string start = "{\"log\":\"msg=".Replace("\"", outerQuote) + wrapper + "foo ";
            string dir = "\",\"dir\":\"".Replace("\"", outerQuote);
            string message = start + "ticket=" + wrapper + " status=401 detail=" + wrapper;
            string literalEscape = message + "offline" + wrapper + dir + @"\\u0022" + outerQuote;
            ExpectLog(literalEscape, false);
            string suffix = dir + " failed" + wrapper + " status=401" + outerQuote;
            ExpectTokenLog(message + " SampleVal" + wrapper + suffix, start + "[redacted-credential]" + suffix);
        }

        foreach (var (tail, secret) in new[]
        {
            ("", false),
            (", crash: disk full, code=12, retry failed", false),
            (". Clients' sockets closed", false),
            (", crash: disk full, code=12, retry failed\" status=401", true),
            (". failed\" status=401", true)
        })
        {
            string message = "msg=\"foo ticket=\" status=401 detail=\"" + (secret ? " SampleVal" : "offline") + "\"" + tail;
            string json = Log(message);
            string nested = Outer(json.Replace("\\\"", "\\u0022"));
            // Partial records exercise the escaped wrappers before JSON decoding.
            static string Fragment(string value) => "\\\"log\\\": \\\"" + value.Replace("\"", "\\u0022") + "\\\"";
            check(LinuxSupport.Redact(json) == (secret ? "[sensitive line omitted]" : json) &&
                  LinuxSupport.Redact(nested) == (secret ? "[sensitive line omitted]" : Outer(json)),
                  $"Linux support handles JSON and nested JSON diagnostic tails {tail}");
            check(LinuxSupport.Redact(json[..^1]) == (secret ? "[sensitive line omitted]" : json[..^1]) &&
                  LinuxSupport.Redact(Fragment(message)) == (secret ? "[sensitive line omitted]" : Fragment(message)),
                  $"Linux support handles escaped diagnostic tails in partial JSON {tail}");
        }
        foreach (string q in new[] { "\"", "'", "\\\"", "\\u0022" })
        {
            check(LinuxSupport.Redact($"msg={q}foo password={q} status=Canary YWI={q}{q}\ncrash: retained") ==
                      "[sensitive line omitted]\ncrash: retained" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=Canary YWI={q}{q}") == "[sensitive line omitted]",
                  $"Linux support consumes inner {q} secrets containing assignment-like text");
            check(LinuxSupport.Redact($"msg={q}foo password={q} status=SampleVal,YWI={q} failed{q} status=401\ncrash: retained") ==
                      "[sensitive line omitted]\ncrash: retained" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=SampleVal,YWI={q} failed{q} status=401") == "[sensitive line omitted]",
                  $"Linux support hides inner {q} secrets before trailing message text");
            check(LinuxSupport.Redact($"msg={q}error Negotiate password={q} status=SampleVal,YWI={q}{q} status=401") ==
                      "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}error Negotiate ticket={q} status=SampleVal,YWI={q}{q} status=401") ==
                      "[sensitive line omitted]",
                  $"Linux support protects inner {q} assignments after an auth scheme");
            foreach (string suffix in new[] { ", failed", "; failed", ". Fault", "!" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=SampleVal,YWI={q}{suffix}{q} status=401\ncrash: retained") ==
                          "[sensitive line omitted]\ncrash: retained",
                      $"Linux support protects inner {q} tickets before {suffix}");
            check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401,YWI={q}{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=SampleVal {q}{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q} failed{q}") == "[sensitive line omitted]",
                  $"Linux support rejects ambiguous {q} padding, stray quotes and trailing prose");
            string ticketMessage = $"msg={q}foo ticket={q} status=401 detail={q}offline{q}";
            string hidden = $"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}";
            const string retry = ", crash: disk full, code=12, retry failed";
            const string resumed = ", crash: retry failed [0] again";
            foreach (string firstField in new[]
            {
                "reason=\"timeout\"", "code=12", "\"reason\"=\"timeout\"", $"reason={q}timeout{q}",
                $"{q}reason{q}={q}timeout{q}", "reason=\",true,\"", "\",true,\""
            })
            {
                string clauseStart = ", crash: " + firstField;
                foreach (string suffix in new[] { "", " retry failed" })
                {
                    string message = ticketMessage + clauseStart + suffix;
                    ExpectLog(message, false);
                }
                foreach (string ending in new[] { " retry failed", " failed" })
                {
                    string tail = $"{clauseStart}{ending}{q} status=401";
                    ExpectLog(hidden + tail, true);
                }
            }
            foreach (string prefix in new[] { "reason=", "", "retry failed", "retry failed " })
            {
                string tail = $", crash: {prefix}\",true,\" failed{q} status=401\"";
                ExpectLog(hidden + tail, true);
            }
            foreach (string reason in new[]
            {
                "\"timeout\"", "\"\"", "\"}\"", "\",\"", "\"]\"", "\":\"", "\"timeout\" ",
                "\",[1]\"", "\",true,\"", "\"}, failed\""
            })
            {
                string tail = $"{resumed}, reason={reason}{q} status=401";
                ExpectLog(hidden + tail, true);
            }
            foreach (string diagnosticClause in new[]
            {
                resumed + " reason=\"timeout\"", ", crash: disk full reason=\"timeout\"",
                $"{resumed}  reason={q}timeout{q} retry failed", $"{resumed}\t reason={q}timeout{q}",
                $"{resumed} code=12 retry failed reason={q}timeout{q} still offline",
                $"{resumed} reason={q}timeout{q} retry failed", resumed + " code=12 retry failed",
                resumed + " \"reason\"=\"timeout\" retry failed", resumed + " reason=\"timeout\" retry failed",
                ", crash: disk full reason=\"timeout\" retry failed"
            })
            {
                ExpectLog(ticketMessage + diagnosticClause, false);
                string tail = $"{diagnosticClause} failed{q} status=401";
                ExpectLog(hidden + tail, true);
            }
            if (q.Length > 1)
            {
                string outer = q.Length == 6 ? "\\\"" : "\"";
                string nestedTail = $"{outer}log{outer}:{outer}{ticketMessage}{outer},{outer}next{outer}:[false,null,12],{outer}ok{outer}:true}}";
                ExpectLog(nestedTail, false);
                string lateClose = $", crash: retry failed{outer},true,[0],{outer} failed{q} status=401{outer}";
                ExpectLog(hidden + lateClose, true);
                foreach (string literal in new[] { "true", "false", "null", "-1.25e+3", "0" })
                {
                    string fragment = $"{outer}log{outer}: {outer}{ticketMessage}{outer},{literal},{outer}two {q}pairs{q}{outer}]";
                    ExpectLog(fragment, false);
                    foreach (string endQuote in new[] { "", outer })
                    {
                        string tail = $", crash: retry failed{outer},{literal},{outer} failed{q} status=401{endQuote}";
                        ExpectLog(hidden + tail, true);
                    }
                }
                foreach (string invalid in new[] { ",true,,false", ",true,]", ",true,processed", ",true,01", ",true,1.", ",true,NaN" })
                {
                    string tail = ", crash: retry failed" + outer + invalid;
                    ExpectLog(hidden + tail, true);
                }
                foreach (string close in new[] { "}", " ] }", $", {outer}next{outer}: 1", ", 42]", ", true]" })
                {
                    string fragment = $"{outer}log{outer}: {outer}{ticketMessage}{outer}{close}";
                    ExpectLog(fragment, false);
                }
                if (q.Length == 6)
                {
                    string nestedClose = $"{outer}log{outer}: {outer}{ticketMessage}{outer}}}\"}}";
                    ExpectLog(nestedClose, false);
                }
                foreach (string reason in new[] { "timeout", "", "}", ",", ", failed" })
                {
                    string tail = $"{resumed} reason={outer}{reason}{outer}{q} status=401";
                    ExpectLog(hidden + tail, true);
                }
                string stray = $"{resumed} failed{outer}, failed{q} status=401";
                ExpectLog(hidden + stray, true);
            }
            foreach (string note in new[]
            {
                "[0] again", "{\"k\":1} again", "[0] and [1]", "[0] and {\"k\":1}",
                "[0] again, code=12, retry failed", "[0] again {\"k\":1} later"
            })
            {
                string prose = ", crash: retry failed " + note;
                string withReason = $"{prose}, reason={q}timeout{q}";
                ExpectLog(ticketMessage + withReason, false);
                foreach (string ending in new[] { prose, withReason + " failed" })
                {
                    string tail = $"{ending}{q} status=401";
                    ExpectLog(hidden + tail, true);
                }
            }
            foreach (string suffix in new[]
            {
                " and [1,2]", " and  [1,2]", " and {\"a\":1}", " and [1,{\"a\":[0]}]",
                " and [1,2] and [3,4]", ", crash: retry failed [0] again, reason=\"timeout\" failed",
                ", crash: disk full reason=\"timeout\"", resumed + " reason=\"timeout\", failed",
                " and [1] and [2]", retry + " [0]", retry + " [0], failed", retry + " [0] again",
                " and  [1,2]. failed", " and [1,2] reason=\"timeout\", failed", " and [1,2",
                " and [0] and {\"a\":1}, failed", retry + " [0] requests"
            })
            {
                string tail = $"{suffix}{q} status=401";
                ExpectLog(hidden + tail, true);
            }
            foreach (string suffix in new[]
            {
                " and  [1,2]", " and [1] and [2]", retry + " [0]", retry + " [0] again",
                ", crash: retry failed [0] again, reason=\"timeout\"",
                $", crash: retry failed [0] reason={q}timeout{q}",
                $", crash: retry failed [0] again; reason={q}timeout{q}",
                ". Clients' sockets [offline]", ". Clients' sockets[0] closed", ", crash: Clients' sockets [offline]",
                retry + " [0] Clients' sockets closed"
            })
            {
                string preserved = ticketMessage + suffix;
                ExpectLog(preserved, false);
            }
            const string tokenObject = "{\"token\":\"SampleVal\"}";
            const string safeObject = "{\"token\":\"[redacted-credential]\"}";
            foreach (string suffix in new[] { "", " status=401", $" reason={q}timeout{q}", ". Done.", ", crash: disk full" })
                ExpectTokenLog(ticketMessage + " and  " + tokenObject + suffix, ticketMessage + " and  " + safeObject + suffix);
            ExpectTokenLog(ticketMessage + retry + " " + tokenObject + " again", ticketMessage + retry + " " + safeObject + " again");
            ExpectTokenLog(tokenObject + $" msg={q}unclosed", safeObject + $" msg={q}unclosed");
            ExpectTokenLog($"msg={q}ok{q} {tokenObject} msg2={q}unclosed", $"msg={q}ok{q} {safeObject} msg2={q}unclosed");
            ExpectTokenLog(hidden + $" and {tokenObject}{q} status=401", $"msg={q}foo [redacted-credential] and {safeObject}{q} status=401");
            foreach (string note in new[] { "(offline)", "[offline]", "{offline}", "([offline] {retry})" })
            {
                string withNote = ticketMessage + retry + " " + note + " again";
                ExpectLog(withNote, false);
                string tail = $"{retry} {note}{q} status=401";
                ExpectLog(hidden + tail, true);
            }
            foreach (string close in new[] { ")", "]", "}", "])}" })
            {
                foreach (string ending in new[] { close, retry + close, retry + close + " failed" })
                {
                    string tail = $"{ending}{q} status=401";
                    ExpectLog(hidden + tail, true);
                }
            }
            foreach (string suffix in new[]
            {
                "status= 401", "status = 401", "status: 401", "status : 401", "status[0]= 401", "status[0] = 401", "status[0][1] = 401",
                "'status'= 401", "and  {\"k\":1}", "and   [1,2]", "and\t {\"k\":1}"
            })
            {
                string tail = $". requests{q} {suffix}";
                ExpectLog(hidden + tail, true);
                string clauseTail = $"{retry} requests{q} {suffix}";
                ExpectLog(hidden + clauseTail, true);
            }
            string joined = ticketMessage + " and  {\"k\":1}";
            ExpectLog(joined, false);
            string unfinished = $"{retry} (failed{q} status=401";
            ExpectLog(hidden + unfinished, true);
            string wrapped = "(" + ticketMessage + ") status=401";
            ExpectLog(wrapped, false);
            if (q.Length > 1)
            {
                string outer = q.Length == 6 ? "\\\"" : "\"";
                check(LinuxSupport.Redact(ticketMessage + $", msg={outer}foo ticket={outer} status=401 detail={outer} SampleVal{outer}, crash: retry failed{outer} status=401") ==
                          "[sensitive line omitted]", $"Linux support isolates cached diagnostic tails for {q} and {outer}");
            }
            check(LinuxSupport.Redact(ticketMessage + ", crash: disk full, " + hidden + ", code=12, retry failed") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact(hidden + ", crash: disk full; code=12, retry failed") == "[sensitive line omitted]",
                  $"Linux support isolates cached {q} diagnostic fields inside and outside colon clauses");
            check(LinuxSupport.Redact(hidden + $". requests{q} and {{\"code\":401}}") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact(hidden + $". requests{q} and [1,2]") == "[sensitive line omitted]",
                  $"Linux support recognizes {q} wrapper closes before joined JSON");
            if (q != "'")
                check(LinuxSupport.Redact(ticketMessage + ", msg='foo ticket=' status=401 detail=' SampleVal', crash: requests' status=401") ==
                          "[sensitive line omitted]", $"Linux support isolates cached {q} and single-quoted tails");
            foreach (string tail in new[]
            {
                ", crash: disk full, code=12, retry failed",
                $", crash: disk full, reason={q}timeout{q}, retry failed",
                $", crash: disk full, code=12, retry failed, reason={q}timeout{q}, no response",
                ", crash: disk full, 'reason'='timeout', Clients' sockets closed",
                ", crash: disk full, code=12 , retry failed, retry=0, Clients' sockets closed",
                ", crash: disk full, code=12; retry=0, error: timeout, code=15, still offline",
                ". Clients' sockets closed", "! Users' profiles unavailable", "? Process' exit delayed",
                ". USERS' sessions expired", ", crash: Clients' sockets closed", ", crash: process' exit delayed",
                ", crash: disk full, code=12, Users' profiles missing; error: no connection"
            })
            {
                string message = ticketMessage + tail;
                check(LinuxSupport.Redact(message) == message, $"Linux support preserves {q} diagnostic prose in {tail}");
            }
            foreach (string tail in new[]
            {
                ", crash: disk full, code=12, retry failed",
                $", crash: disk full, reason={q}timeout{q}, retry failed",
                ", crash: disk full, code=12, Clients' sockets failed",
                ", crash: disk full, reason=\"timeout\", requests",
                ". failed", ". requests", ". Clients' sockets failed", ", crash: requests"
            })
            {
                string message = $"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{tail}{q}";
                check(LinuxSupport.Redact(message + " status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact(message + "\nok=1") == "[sensitive line omitted]\nok=1",
                      $"Linux support protects {q} credentials before a wrapper close in {tail}");
            }
            string spacedField = $"msg={q}foo ticket={q} status=401 message= {q}offline{q}";
            check(LinuxSupport.Redact(spacedField) == spacedField &&
                  LinuxSupport.Redact($"msg={q}Negotiate ticket={q} abcdabc= {q} failed{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} Z/token={q}, failed{q} status=401") == "[sensitive line omitted]",
                  $"Linux support distinguishes spaced {q} diagnostic names from padded credentials");
            foreach (string padded in new[] { "abcdabc= ", "abcdabc=\t", "Z/8=", "Y+I=", "YWI= ", "Zg==", "Zg== ", "Z/8= \t", "Y+I= " })
            {
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 {padded}{q} failed{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}Negotiate ticket={q} status=401 {padded}{q} failed{q} status=401") == "[sensitive line omitted]",
                      $"Linux support protects padded {q} ticket values ending in '{padded}'");
                foreach (string tail in new[] { ", failed", ". failed", ", crash: write error, failed" })
                    check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} {padded}{q}{tail}{q} status=401\nok=1") ==
                              "[sensitive line omitted]\nok=1",
                          $"Linux support hides nested {q} padding '{padded}' before {tail}");
            }
            foreach (string tail in new[] { ". Couldn't connect", "! Server's socket closed", "? Retry didn't work",
                ", crash: write error, disk full", ", crash: disk full, code=12", $", crash: disk full, reason={q}timeout{q}",
                $", error: Couldn't connect, {q}reason{q}: {q}timeout{q}", $", crash: write error, disk full, retry=0, reason={q}timeout{q}" })
            {
                string message = $"msg={q}foo ticket={q} status=401 detail={q}offline{q}" + tail;
                check(LinuxSupport.Redact(message) == message, $"Linux support preserves {q} diagnostics before {tail}");
            }
            foreach (string tail in new[] { ". Couldn't connect", ". Server's socket closed", ", crash: write error, failed" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{tail}{q} status=401") ==
                          "[sensitive line omitted]",
                      $"Linux support distinguishes a {q} wrapper close from prose in {tail}");
            foreach (string padded in new[] { "abc=", "abcdabc=", "abcdefghijk=", "abcdefghijklmno=", "Message=" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 {padded}{q} failed{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}Negotiate ticket={q} {padded}{q} failed{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}Negotiate ticket={q} status=401 {padded}{q} failed{q} status=401") == "[sensitive line omitted]",
                      $"Linux support distinguishes {padded} from a diagnostic field in {q} messages");
            foreach (string suffix in new[] { ". failed", "! failed", "? failed", ", failed", "; failed", ": failed", " failed", ", crash: failed", "; error: connection failed" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{suffix}{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} YWI={q}{suffix}{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 retry=0 {q}detail{q}: {q} YWI={q}{suffix}{q} status=401") == "[sensitive line omitted]",
                      $"Linux support hides nested {q} values before {suffix}");
            foreach (string fields in new[] { "status=401", "status=401 retry=0" })
            {
                foreach (string tail in new[] { ", crash: disk full", "; error: connection reset", ", crash: disk full; retry=1",
                    ". All retries exhausted.", "! Try again", "? No response", $". status=401 detail={q}ok{q}",
                    $"! retry=0 reason={q}offline{q}? All retries exhausted." })
                {
                    string message = $"msg={q}foo ticket={q} {fields} detail={q}offline{q}" + tail;
                    check(LinuxSupport.Redact(message) == message, $"Linux support preserves {q} fields {fields} before {tail}");
                }
            }
            check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 message={q} failed{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}Negotiate ticket={q} url={q}! failed{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} YWI={q}. retry=0 failed{q} status=401") == "[sensitive line omitted]",
                  $"Linux support keeps ambiguous {q} diagnostic names and nested padding private before wrapper prose");
            foreach (string prefix in new[] { "", "status=401 ", "status=401, ", "status=401,\t" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} {prefix}YWI={q}, failed{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}foo ticket={q} {prefix}dG9rZW4={q} failed{q} status=401") == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}error Negotiate ticket={q} {prefix}YWI={q}, failed{q} status=401") == "[sensitive line omitted]",
                      $"Linux support protects padded values after '{prefix}' in {q} tickets");
            check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401, url={q} failed{q} status=401") == "[sensitive line omitted]" &&
                  LinuxSupport.Redact($"msg={q}error Negotiate token={q} url={q}offline{q}") ==
                      $"msg={q}error Negotiate [redacted]{q} url={q}offline{q}",
                  $"Linux support distinguishes comma-separated padding from a direct {q} auth diagnostic");
            foreach (string suffix in new[] { ", failed", "; failed", ": failed", ") failed", " retry=0, failed", ", retry=0; code=3 failed" })
                check(LinuxSupport.Redact($"msg={q}foo ticket={q} status=401 detail={q} SampleVal{q}{suffix}{q} status=401\nok=1") ==
                          "[sensitive line omitted]\nok=1",
                      $"Linux support rejects a false {q} diagnostic before {suffix}");
            foreach (string fields in new[] { "status=401 retry=0 ", "status=401, retry=0, ", "status=offline;retry=0; attempt=2 ", "status=401 retry=0 attempt=2 " })
            {
                string message = $"msg={q}foo ticket={q} {fields}detail={q}offline{q}";
                string chain = message + $", retry=0; {q}reason{q}={q}no network{q} code=401";
                check(LinuxSupport.Redact(message) == message && LinuxSupport.Redact(chain) == chain,
                      $"Linux support preserves multiple {q} diagnostic fields after {fields}");
            }
            foreach (string fields in new[] { $"{q} status=401 detail={q} offline{q}", $"{q} status=401 {q}detail{q}={q}offline{q} retry=0" })
                check(LinuxSupport.Redact($"msg={q}foo ticket=" + fields) == $"msg={q}foo ticket=" + fields &&
                      LinuxSupport.Redact($"msg={q}error Negotiate token=" + fields) == $"msg={q}error Negotiate [redacted]" + fields,
                      $"Linux support preserves complete diagnostic fields {fields}");
            string emptyDetail = $"{q} status=401 detail={q}{q}";
            check(LinuxSupport.Redact($"msg={q}foo ticket=" + emptyDetail) == $"msg={q}foo ticket=" + emptyDetail &&
                  LinuxSupport.Redact($"msg={q}error Negotiate token=" + emptyDetail) == $"msg={q}error Negotiate [redacted]" + emptyDetail &&
                  LinuxSupport.Redact($"msg={q}error Negotiate token={q} status=offline detail={q}{q}") ==
                      $"msg={q}error Negotiate [redacted]{q} status=offline detail={q}{q}" &&
                  LinuxSupport.Redact($"msg={q}error Basic token==" + emptyDetail) == $"msg={q}error Basic [redacted]" + emptyDetail,
                  $"Linux support preserves empty {q} diagnostic siblings after an empty field or padded token");
            string inner = q == "'" ? "\"" : "'";
            foreach (string quote in new[] { inner, q })
                check(LinuxSupport.Redact($"msg={q}GET https://a/?ids=[{quote}see https://b/p YWI={quote}]{q} status=401") ==
                          $"msg={q}GET https://a/?[query omitted]{q} status=401",
                      $"Linux support keeps the {q} wrapper after a balanced {quote} query element");
            foreach (string separator in new[] { ",", ";", " " })
            {
                string tail = $"{q} status=401{separator}detail={q}offline{q}";
                check(LinuxSupport.Redact($"msg={q}error Negotiate password= YWI=" + tail) == "[sensitive line omitted]" &&
                      LinuxSupport.Redact($"msg={q}error Negotiate token=" + tail) == $"msg={q}error Negotiate [redacted]" + tail,
                      $"Linux support preserves {q} sibling fields separated by '{separator}' after padded credentials");
            }
            check(LinuxSupport.Redact(callback + $"ids=[{q}see https://b/p YWI={q}]&code=Canary") == omitted &&
                  LinuxSupport.Redact(callback + $"filter={{{q}ids{q}:[{q}see https://b/p?x=1 YWI={q}]}}&code=Canary") == omitted &&
                  LinuxSupport.Redact(callback + $"ids=[{q}private crash: retained https://b/?ids=[{q}]{q}]&code=Canary") ==
                      omitted + " crash: retained https://b/?[query omitted]",
                  $"Linux support keeps URLs inside balanced {q} query elements private and separates a later query");
            check(LinuxSupport.Redact($"msg={q}error Negotiate password= YWI={q} status=401 detail={q}offline{q}\ncrash: retained") ==
                      "[sensitive line omitted]\ncrash: retained",
                  $"Linux support removes a padded credential before unquoted and {q} sibling fields");
            string diagnostic = $" crash: retained msg={q}{q}";
            check(LinuxSupport.Redact(callback + $"name={q}SampleVal" + diagnostic) == omitted + diagnostic &&
                  LinuxSupport.Redact(callback + $"tok={q}YWI={q}") == omitted &&
                  LinuxSupport.Redact(callback + $"tok={q}SampleVal crash: still private={q}") == omitted,
                  $"Linux support preserves empty {q} diagnostic fields outside padded query values");
            check(LinuxSupport.Redact(callback + $"ids=[{q}private crash: retained " + nextUrl + $"ids=[{q}]{q}]&code=Canary") ==
                      omitted + " crash: retained " + nextUrl + "[query omitted]" &&
                  LinuxSupport.Redact(callback + $"filter={{{q}ids{q}:[{q}private crash: retained " + nextUrl + $"ids=[{q}]}}{q}]&code=Canary") ==
                      omitted + " crash: retained " + nextUrl + "[query omitted]",
                  $"Linux support separates {q} query containers when the next URL contains quoted closing brackets");
            check(LinuxSupport.Redact($"msg={q}Negotiate password= YWI={q}\ncrash: retained") ==
                      "[sensitive line omitted]\ncrash: retained" &&
                  LinuxSupport.Redact($"Negotiate SampleToken= status={q}offline{q}") == $"Negotiate [redacted] status={q}offline{q}",
                  $"Linux support distinguishes trailing padding from a quoted {q} status field");
            check(LinuxSupport.Redact($"Negotiate {q}\n  [123]{{{q}k{q}:{q}see https://example.org/path={q}}}SampleVal{q}") ==
                      "Negotiate [redacted]",
                  $"Linux support keeps URL-like JSON strings inside folded {q} credentials");
            check(LinuxSupport.Redact(callback + $"name={q}SampleVal crash: still private{q}.") == omitted + "." &&
                  LinuxSupport.Redact(callback + $"ids=[ {q}SampleVal crash: retained msg={q}ok{q}") ==
                      omitted + $" crash: retained msg={q}ok{q}" &&
                  LinuxSupport.Redact(callback + $"ids=[ {q}SampleVal crash: retained " + nextUrl + $"ids=[{q}two{q}].") ==
                      omitted + " crash: retained " + nextUrl + "[query omitted].",
                  $"Linux support preserves punctuation and external diagnostics around {q} query values");
            check(LinuxSupport.Redact($"Bearer {q}\n  [123]{{{q}k{q}:1}}SampleVal{q}\ncrash: retained") ==
                      "[sensitive line omitted]\ncrash: retained" &&
                  LinuxSupport.Redact($"Negotiate {q}\r\n  [{{{q}k{q}:[{q}private{q}]}}] [123]SampleVal{q}") ==
                      "Negotiate [redacted]",
                  $"Linux support consumes consecutive folded containers in {q} credentials");
            check(LinuxSupport.Redact(callback + $"ids=first,[ {q}SampleVal") == omitted &&
                  LinuxSupport.Redact(callback + $"filter=first,{{ {q}k{q}: {q}SampleVal") == omitted &&
                  LinuxSupport.Redact(callback + $"ids=[ {q}SampleVal crash: retained " + nextUrl + $"ids=[{q}two{q}]") ==
                      omitted + " crash: retained " + nextUrl + "[query omitted]",
                  $"Linux support separates incomplete {q} query lists from the next quoted URL");
            check(LinuxSupport.Redact(callback + $"filter={{\"id\":1, {q}name{q}:{q}Canary") == omitted &&
                  LinuxSupport.Redact(callback + $"ids=first,[A],[B],[\"one\", {q}CanaryC crash: retained " + nextUrl + "x=1") ==
                      omitted + " crash: retained " + nextUrl + "[query omitted]",
                  $"Linux support removes incomplete {q} query members and preserves the next URL separately");
        }
        var linuxUrlOut = LinuxSupport.Redact("Redirect 'https://user:O'Brien@example.org/cb?ids=[1,2]&code=Secret99' and https://example.org/cb?x=1,token=\"CanaryUrlAdj\" and https://example.org/cb?x=1;password='private CanaryLinuxMultiPw' and https://user:Canary42@[::1]/cb?state=a)b&code=Secret99\r\npassword=correct horse CanaryHorse\r\ninvitation=CanaryInvite\r\nok=1");
        var linuxUrlKeepLine = LinuxSupport.Redact("Redirect https://user:Canary42@[::1]/cb?state=a)b&code=Secret99");
        var linuxEscapedJsonUrl = LinuxSupport.Redact("{\"url\":\"https:\\/\\/user:CanaryJsonUser@example.org\\/cb?code=CanaryJsonUrl\",\"u2\":\"https://example.org/cb\\u003fcode=CanaryJsonU3f\"}");
        var linuxMalformedEscapedUrl = LinuxSupport.Redact("{\"url\":\"https:\\/\\/user:CanaryBadUser@example.org\\/cb\\u003fcode=CanaryBadUrl\", oops}");
        var linuxSemiQuerySuffix = LinuxSupport.Redact("Redirect https://example.org/cb?x=1;token=abc;code=CanaryLinuxSemi and https://example.org/cb?x=1;ids=[1,2]&code=CanaryLinuxBracketSemi and https://example.org/cb?x=1;ids=[]&code=CanaryLinuxEmptyBracket and https://example.org/cb?x=1;ids=['a']&code=CanaryLinuxApostropheBracket and https://example.org/cb?ids=[\"a\"]&code=CanaryLinuxDblQuoteBracket and https://example.org/cb?scope=read,urn:example&code=CanaryLinuxUrnScope and https://example.org/cb?ids=[[1,2]]&code=CanaryLinuxNestedBracket and https://example.org/cb?x=1;ids=[[1,2]]&code=CanaryLinuxSemiNestedBracket and https://example.org/cb?x=1&code='private CanaryLinuxMultiCode' and https://example.org/cb?x=1;'field'=value&code=CanaryLinuxSqField and https://example.org/cb?x=1;'field'='Jane Doe'&code=CanaryLinuxSqFieldVal and https://example.org/cb?x=1;'field'=[1, 2]&code=CanaryLinuxSpacedBracket crash: linux_retained_spaced_bracket and https://example.org/cb?filter={\"id\":1}&code=CanaryLinuxJsonObj and https://example.org/cb?filters=[{\"id\": 1}]&code=CanaryLinuxJsonArr and https://example.org/cb?x=1;filter={\"id\":1}&code=CanaryLinuxSemiJsonObj crash: linux_retained_json_obj and https://example.org/cb?ids=[O'Brien] crash: linux_retained_bracket_apostrophe and https://example.org/cb?x=1;ids=[O'Brien]&code=CanaryLinuxSemiBracketApostrophe crash: linux_retained_semi_bracket_apostrophe and https://example.org/cb?filter=[name='Jane Doe']&code=CanaryLinuxFilterTail crash: linux_retained_bracket_assign and https://example.org/cb?x=1;filter=[name='Jane Doe']&code=CanaryLinuxSemiFilterTail crash: linux_retained_semi_bracket_assign\ntoken=\u00A0CanaryLinuxNbspToken\nBearer\u00A0CanaryLinuxNbspBearer\nsemi_diag https://example.org/semi-cb?x=1;password='private CanaryLinuxCombPw';code=CanaryLinuxAfterCombPw\ncomma_diag https://example.org/comma-cb?x=1,token=\"private CanaryLinuxCommaPw\",code=CanaryLinuxAfterCommaPw\nesc_diag {\"url\":\"https://example.org/esc-cb?x=1;password=\\\"private CanaryLinuxEscPw\\\";code=CanaryLinuxAfterEscPw\", oops}\ncrash: survived_linux_combined_url");
        var linuxInchToken = LinuxSupport.Redact("error display=27\" token=\"CanaryLinuxInch\"\nlabel=\"unclosed token=\" CanaryLinuxSpaced\".\nmsg=\"token=\" password=\".CanaryLinuxDotSib\"\nlabel=\"broken token=\n  abc msg=\"token=\" password=\"CanaryLinuxCross\"\naccess_token CanaryLinuxAccess\nrefreshToken CanaryLinuxRefresh\nhttps://example.org/cb?filter=\\u0022a\\\"b\\u0022&code=CanaryLinuxU0022Url crash: retained_u0022_url\nhttps://example.org/cb?ids=[1],[2]&code=CanaryLinuxMultiBracket crash: retained_multi_bracket_url\nhttps://example.org/cb?ids=first,[1],last&code=CanaryLinuxMixedList crash: retained_mixed_list_url\nhttps://example.org/cb?ids=first,[CanaryLinuxEofA],[CanaryLinuxEofB]\nhttps://example.org/cb?ids=first,[CanaryLinuxTruncA],[CanaryLinuxTruncB],[CanaryLinuxTruncC\nhttps://example.org/cb?ids=first,[A],[B],[\"one\", \"CanaryLinuxTruncSpaced\nhttps://example.org/cb?ids=first,[1],[2];{\"error\":500}: crash: retained_chain_semi_json\nhttps://example.org/cb?code=CanaryLinuxExtSemi,{\"error\":500}; crash: retained_ext_semi_json\nhttps://example.org/cb?code=CanaryLinuxExtColon,{\"error\":500}: crash: retained_ext_colon_json\npassword=\"\n  YWI=\"\npassword=\"\n  abc=CanaryLinuxEqFold\"\nBearer \"\n  YWI=\"\n{\"token\": [\"\n  YWI=\", \" Y2Q=\"]}\n{\"token\": [\"\n  YWI=\" , \" Y2Q=\"]}\ntoken\ncrash: retained_after_linux_inch");
        var linuxQuotedSiblingCred = SquadReportClient.ScrubCredentials("msg=\"token=\" status=\"offline\" and msg=\"token=\" status= \"offline\" and msg=\"token=\" listen= \":443\" and {\"token\": [\"\n  YWI=\" , \" Y2Q=\"], \"code\":401}");
        var swLinuxUrl = System.Diagnostics.Stopwatch.StartNew();
        var linuxManyUrls = LinuxSupport.Redact(
            string.Concat(Enumerable.Repeat("https://example.org/path,", 4000))
            + string.Concat(Enumerable.Repeat("https://e/p?x=1;ids=[", 2000))
            + string.Concat(Enumerable.Repeat("https://e/p?filter={", 2000)) + " "
            + string.Concat(Enumerable.Repeat("a.b.", 8000)) + "@ "
            + "https://example.org/cb?code=Canary42 crash: survived_linux_url_batch");
        swLinuxUrl.Stop();
        check(!linuxUrlOut.Contains("Canary42") && !linuxUrlOut.Contains("Secret99") &&
              !linuxUrlOut.Contains("O'Brien") && !linuxUrlOut.Contains("CanaryInvite") &&
              !linuxUrlOut.Contains("CanaryUrlAdj") && !linuxUrlOut.Contains("CanaryLinuxMultiPw") && !linuxUrlOut.Contains("CanaryHorse") &&
              !linuxUrlOut.Contains("horse") &&
              linuxUrlOut.Contains("ok=1") &&
              !linuxUrlKeepLine.Contains("Canary42") && !linuxUrlKeepLine.Contains("Secret99") &&
              linuxUrlKeepLine.Contains("?[query omitted]") &&
              !linuxEscapedJsonUrl.Contains("CanaryJsonUser") && !linuxEscapedJsonUrl.Contains("CanaryJsonUrl") && !linuxEscapedJsonUrl.Contains("CanaryJsonU3f") &&
              linuxEscapedJsonUrl.Contains("?[query omitted]") &&
              !linuxMalformedEscapedUrl.Contains("CanaryBadUser") && !linuxMalformedEscapedUrl.Contains("CanaryBadUrl") &&
              !linuxSemiQuerySuffix.Contains("Canary") && linuxSemiQuerySuffix.Contains("crash: linux_retained_spaced_bracket") && linuxSemiQuerySuffix.Contains("crash: linux_retained_json_obj") && linuxSemiQuerySuffix.Contains("crash: linux_retained_bracket_apostrophe") && linuxSemiQuerySuffix.Contains("crash: linux_retained_semi_bracket_apostrophe") && linuxSemiQuerySuffix.Contains("crash: linux_retained_bracket_assign") && linuxSemiQuerySuffix.Contains("crash: linux_retained_semi_bracket_assign") && linuxSemiQuerySuffix.Contains("semi_diag https://example.org/semi-cb?[query omitted]") && linuxSemiQuerySuffix.Contains("comma_diag https://example.org/comma-cb?[query omitted]") && linuxSemiQuerySuffix.Contains("esc_diag {\"url\":\"https://example.org/esc-cb?[query omitted]\"") && linuxSemiQuerySuffix.Contains("crash: survived_linux_combined_url") &&
              !linuxInchToken.Contains("Canary") && !linuxInchToken.Contains("YWI=") && !linuxInchToken.Contains("Y2Q=") && !linuxInchToken.Contains("token") && linuxInchToken.Contains("crash: retained_u0022_url") && linuxInchToken.Contains("crash: retained_multi_bracket_url") && linuxInchToken.Contains("crash: retained_mixed_list_url") && !linuxInchToken.Contains(",[") && linuxInchToken.Contains("https://example.org/cb?[query omitted];{\"error\":500}: crash: retained_chain_semi_json") && linuxInchToken.Contains("https://example.org/cb?[query omitted],{\"error\":500}; crash: retained_ext_semi_json") && linuxInchToken.Contains("https://example.org/cb?[query omitted],{\"error\":500}: crash: retained_ext_colon_json") && linuxInchToken.Contains("crash: retained_after_linux_inch") &&
              linuxQuotedSiblingCred == "msg=\"token=\" status=\"offline\" and msg=\"token=\" status= \"offline\" and msg=\"token=\" listen= \":443\" and {\"token\":\"[redacted-credential]\", \"code\":401}" &&
              !linuxManyUrls.Contains("Canary42") && linuxManyUrls.Contains("crash: survived_linux_url_batch") && swLinuxUrl.Elapsed.TotalMilliseconds < 200,
              "LinuxSupport.Redact redacts URL-adjacent credentials, multi-word sensitive lines, IPv6 userinfo, CRLF invitation lines, and punctuation-heavy @ text in linear time");

        var reportGameDir = Path.Combine(root, "linux-report-game");
        var reportSessionDir = Path.Combine(reportGameDir, "mods_diagnostics", "sessions", "0123456789abcdef0123456789abcdef");
        Directory.CreateDirectory(Path.Combine(reportSessionDir, "proton"));
        var bundleRandom = new Random(23005);
        var bundleTimer = System.Diagnostics.Stopwatch.StartNew();
        string[] probes = ["token=SampleVal", "tok\0en=SampleVal", @"C:\Users\SampleUser\log", "/home/SampleUser/log",
            "12345678901234567", "76561198012345678", "Bearer SampleVal", @"\\host\Users\SampleUser\log"];
        var log = new System.Text.StringBuilder();
        for (int i = 0; i < 96; i++)
            log.AppendLine($"capture-{i} {new string('x', bundleRandom.Next(40))} {probes[i % probes.Length]}");
        string status = Path.Combine(reportSessionDir, "status.txt");
        File.WriteAllText(status, log + "capture-end\U0001F680\U00020000", System.Text.Encoding.Unicode);
        LinuxSupport.Record("token=SampleVal", "76561198012345678", Path.Combine(root, "linux-report-cfg"));
        check(bundleTimer.ElapsedMilliseconds < 1500, $"Wave 23 bundle fixture 96 rows in {bundleTimer.Elapsed.TotalMilliseconds:F2} ms");
        foreach (var badJsonCase in new[]
        {
            "{\"bad\":\"\\uD800\",\"token\":\"CanarySurrogate\"}",
            "{\"token\":\"\\uD800\",\"ok\":true}",
            "{\"token\":[{\"value\":\"\\uD800\"}],\"ok\":true}",
            "{\"token\":oops,\"ok\":true}"
        })
        {
            File.WriteAllText(Path.Combine(reportSessionDir, "selection.json"),
                "{\"token\":\"Canary42\",\"invitation\":\"CanaryInvite\",\"nested\":{\"api_key\":12345},\"steamId\":76561198012345678,\"email\":\"alice@example.org\",\"ok\":true}");
            File.WriteAllText(Path.Combine(reportSessionDir, "selection-at-launch.json"), badJsonCase);
            var protonAuthSchemes = new[] { "Bearer", "Basic", "Negotiate", "Token", "ApiKey", "Hawk" };
            var protonFoldedBlock = string.Concat(protonAuthSchemes.Select((s, idx) =>
                $"Authorization: {s}\r\n  CanaryMultiline_{s}==\r\n  at Clonedivers.Program.FoldFrame{idx}()\r\ncrash: diag_after_fold_{idx}\r\n" +
                $"\"Authorization\": {s}\r\n  CanaryQuoted_{s}==\r\ncrash: diag_after_qfold_{idx}\r\n" +
                $"Authorization: {s} CanaryPadded_{s}==\r\n  at Clonedivers.Program.PaddedFrame{idx}()\r\n" +
                $"Authorization: {s}\r\ncrash: diag_after_empty_{idx}\r\n"));
            File.WriteAllText(Path.Combine(reportSessionDir, "proton", "steam-553850.log"),
                "password =\n  correct horse CanaryMultilinePlain\n" +
                protonFoldedBlock +
                "Authorization: Digest username=\"alice\",\r\n  response=\"CanaryMultilineDigest==\"\n  at Clonedivers.Program.DigestFrame()\ncrash: diag_after_digest\nAuthorization: Digest\r\ncrash: diag_after_empty_digest\nAuthorization: Bearer\r\n  at Clonedivers.Program.EmptyBearerProtonFrame()\nAuthorization: CanaryRawProton==\r\n  at Clonedivers.Program.RawProtonFrame()\nAuthorization: [\"CanaryProtonAuthArr\"]\n\"token\": abc=CanaryProtonEqVal\n{\"url\":\"https:\\/\\/example.org\\/cb?code=CanaryProtonJsonUrl\"}\n\"Authorization\":\r\n  \"token\": \"CanaryAfterEmptyQuotedAuth\"\n\"token\":\r\n  password=\"CanaryAfterEmptyQuotedToken\"\n\"token\": password=\"CanarySameLineProtonPw\"\npassword=[abc]CanaryProtonBracketPrefix\npassword=abc[CanaryProtonUnclosed\ncrash: diag_after_unclosed_proton\npassword=\"CanaryProtonUnclosedQuote1\npassword=\"CanaryProtonQuote2\"\nAuthorization: Digest username=\"CanaryProtonUnclosedDigest\ncrash: diag_after_unclosed_digest_proton\nDigest username=\"CanaryProtonBareDigest\ncrash: diag_after_bare_digest_proton\nBearer \"CanaryProtonBareBearer\ncrash: diag_after_bare_bearer_proton\nproton_semi_diag https://example.org/semi-cb?x=1;password='private CanaryProtonUrlMultiPw';code=CanaryProtonAfterUrlMultiPw\nproton_comma_diag https://example.org/comma-cb?x=1,token=\"private CanaryProtonCommaPw\",code=CanaryProtonAfterCommaPw\nproton_esc_diag {\"url\":\"https://example.org/esc-cb?x=1;password=\\\"private CanaryProtonEscPw\\\";code=CanaryProtonAfterEscPw\", oops}\nproton_apostrophe_bracket https://example.org/apostrophe-cb?ids=[O'Brien] crash: proton_retained_bracket_apostrophe\nproton_semi_apostrophe https://example.org/semi-ap-cb?x=1;ids=[O'Brien]&code=CanaryProtonSemiAp crash: proton_retained_semi_bracket_apostrophe\nproton_filter_assign https://example.org/filter-cb?filter=[name='Jane Doe']&code=CanaryProtonFilterTail crash: proton_retained_bracket_assign\nproton_semi_filter_assign https://example.org/semi-filter-cb?x=1;filter=[name='Jane Doe']&code=CanaryProtonSemiFilterTail crash: proton_retained_semi_bracket_assign\nproton_sq_field https://example.org/sq-field-cb?x=1;'field'=value&code=CanaryProtonSqField crash: proton_retained_sq_field\nproton_spaced_bracket https://example.org/spaced-cb?x=1;'field'=[1, 2]&code=CanaryProtonSpacedBracket crash: proton_retained_spaced_bracket\nproton_json_obj https://example.org/json-cb?filter={\"id\":1}&code=CanaryProtonJsonObj crash: proton_retained_json_obj\ntoken=\u00A0CanaryProtonNbsp\npassword=abc\"CanaryProtonEmbQuote\ncrash: diag_after_proton_combined_url\n{\n  \"access_token\":\n    \"CanaryMultilineJson\"\n}\nok\n");
            var scan = System.Diagnostics.Stopwatch.StartNew();
            var exportedZip = LinuxSupport.SaveReport(
                reportGameDir,
                new Settings(),
                output: Path.Combine(root, "exported-report-" + Guid.NewGuid().ToString("N") + ".zip"),
                configDirectory: Path.Combine(root, "linux-report-cfg"),
                home: Path.Combine(root, "linux-home"));
            using var za = ZipFile.OpenRead(exportedZip);
            bool privateBundle = true, retained = false;
            foreach (var entry in za.Entries)
            {
                using var input = new StreamReader(entry.Open(), new System.Text.UTF8Encoding(false, true));
                var content = input.ReadToEnd();
                if (entry.Name.EndsWith(".json", StringComparison.Ordinal))
                    using (JsonDocument.Parse(content)) { }
                privateBundle &= !content.Contains("SampleVal") && !content.Contains("SampleUser") &&
                    !content.Contains("12345678901234567") && !content.Contains("76561198012345678");
                if (entry.FullName == "session/status.txt")
                    retained = content.Contains("capture-end\U0001F680\U00020000") && content.Contains("capture-2") && !content.Contains('\0');
            }
            check(privateBundle && retained && scan.ElapsedMilliseconds < 1500,
                $"Wave 23 bundle fuzz validates every entry and UTF-16 capture in {scan.Elapsed.TotalMilliseconds:F2} ms");
            using var sr = new StreamReader(za.GetEntry("session/selection.json")!.Open());
            using var srBad = new StreamReader(za.GetEntry("session/selection-at-launch.json")!.Open());
            using var srLog = new StreamReader(za.GetEntry("session/proton.log")!.Open());
            var exportedJson = sr.ReadToEnd();
            var exportedBadJson = srBad.ReadToEnd();
            var exportedProtonLog = srLog.ReadToEnd();
            using var parsedExport = System.Text.Json.JsonDocument.Parse(exportedJson);
            using var parsedBad = System.Text.Json.JsonDocument.Parse(exportedBadJson);
            check(!exportedJson.Contains("Canary42") &&
                  !exportedJson.Contains("CanaryInvite") &&
                  !exportedJson.Contains("12345") &&
                  !exportedJson.Contains("76561198012345678") &&
                  !exportedJson.Contains("alice@example.org") &&
                  parsedExport.RootElement.GetProperty("invitation").GetString() == "[redacted-credential]" &&
                  parsedExport.RootElement.GetProperty("ok").GetBoolean() &&
                  !exportedBadJson.Contains("CanarySurrogate") &&
                  !exportedBadJson.Contains("oops") &&
                  parsedBad.RootElement.TryGetProperty("Unavailable", out _) &&
                  !exportedProtonLog.Contains("CanaryMultilinePlain") &&
                  !exportedProtonLog.Contains("horse") &&
                  protonAuthSchemes.Select((s, idx) => (s, idx)).All(item =>
                      !exportedProtonLog.Contains($"CanaryMultiline_{item.s}") &&
                      !exportedProtonLog.Contains($"CanaryQuoted_{item.s}") &&
                      !exportedProtonLog.Contains($"CanaryPadded_{item.s}") &&
                      exportedProtonLog.Contains($"at Clonedivers.Program.FoldFrame{item.idx}()") &&
                      exportedProtonLog.Contains($"at Clonedivers.Program.PaddedFrame{item.idx}()") &&
                      exportedProtonLog.Contains($"crash: diag_after_fold_{item.idx}") &&
                      exportedProtonLog.Contains($"crash: diag_after_qfold_{item.idx}") &&
                      exportedProtonLog.Contains($"crash: diag_after_empty_{item.idx}")) &&
                  !exportedProtonLog.Contains("CanaryMultilineDigest") &&
                  exportedProtonLog.Contains("at Clonedivers.Program.DigestFrame()") &&
                  exportedProtonLog.Contains("crash: diag_after_digest") &&
                  exportedProtonLog.Contains("crash: diag_after_empty_digest") &&
                  exportedProtonLog.Contains("at Clonedivers.Program.EmptyBearerProtonFrame()") &&
                  !exportedProtonLog.Contains("CanaryRawProton") &&
                  exportedProtonLog.Contains("at Clonedivers.Program.RawProtonFrame()") &&
                  !exportedProtonLog.Contains("CanaryProtonAuthArr") &&
                  !exportedProtonLog.Contains("CanaryProtonEqVal") &&
                  !exportedProtonLog.Contains("CanaryProtonJsonUrl") &&
                  !exportedProtonLog.Contains("CanaryAfterEmptyQuotedAuth") &&
                  !exportedProtonLog.Contains("CanaryAfterEmptyQuotedToken") &&
                  !exportedProtonLog.Contains("CanarySameLineProtonPw") &&
                  !exportedProtonLog.Contains("CanaryProtonBracketPrefix") &&
                  !exportedProtonLog.Contains("CanaryProtonUnclosed") &&
                  exportedProtonLog.Contains("crash: diag_after_unclosed_proton") &&
                  !exportedProtonLog.Contains("CanaryProtonUnclosedQuote1") &&
                  !exportedProtonLog.Contains("CanaryProtonQuote2") &&
                  !exportedProtonLog.Contains("CanaryProtonUnclosedDigest") &&
                  exportedProtonLog.Contains("crash: diag_after_unclosed_digest_proton") &&
                  !exportedProtonLog.Contains("CanaryProtonBareDigest") &&
                  exportedProtonLog.Contains("crash: diag_after_bare_digest_proton") &&
                  !exportedProtonLog.Contains("CanaryProtonBareBearer") &&
                  exportedProtonLog.Contains("crash: diag_after_bare_bearer_proton") &&
                  !exportedProtonLog.Contains("CanaryProtonUrlMultiPw") &&
                  !exportedProtonLog.Contains("CanaryProtonAfterUrlMultiPw") &&
                  !exportedProtonLog.Contains("CanaryProtonCommaPw") &&
                  !exportedProtonLog.Contains("CanaryProtonAfterCommaPw") &&
                  !exportedProtonLog.Contains("CanaryProtonEscPw") &&
                  !exportedProtonLog.Contains("CanaryProtonAfterEscPw") &&
                  exportedProtonLog.Contains("proton_semi_diag https://example.org/semi-cb?[query omitted]") &&
                  exportedProtonLog.Contains("proton_comma_diag https://example.org/comma-cb?[query omitted]") &&
                  exportedProtonLog.Contains("proton_esc_diag {\"url\":\"https://example.org/esc-cb?[query omitted]\"") &&
                  exportedProtonLog.Contains("proton_apostrophe_bracket https://example.org/apostrophe-cb?[query omitted] crash: proton_retained_bracket_apostrophe") &&
                  !exportedProtonLog.Contains("CanaryProtonSemiAp") &&
                  exportedProtonLog.Contains("proton_semi_apostrophe https://example.org/semi-ap-cb?[query omitted] crash: proton_retained_semi_bracket_apostrophe") &&
                  !exportedProtonLog.Contains("CanaryProtonFilterTail") &&
                  exportedProtonLog.Contains("proton_filter_assign https://example.org/filter-cb?[query omitted] crash: proton_retained_bracket_assign") &&
                  !exportedProtonLog.Contains("CanaryProtonSemiFilterTail") &&
                  exportedProtonLog.Contains("proton_semi_filter_assign https://example.org/semi-filter-cb?[query omitted] crash: proton_retained_semi_bracket_assign") &&
                  !exportedProtonLog.Contains("CanaryProtonSqField") &&
                  exportedProtonLog.Contains("proton_sq_field https://example.org/sq-field-cb?[query omitted] crash: proton_retained_sq_field") &&
                  !exportedProtonLog.Contains("CanaryProtonSpacedBracket") &&
                  exportedProtonLog.Contains("proton_spaced_bracket https://example.org/spaced-cb?[query omitted] crash: proton_retained_spaced_bracket") &&
                  !exportedProtonLog.Contains("CanaryProtonJsonObj") &&
                  exportedProtonLog.Contains("proton_json_obj https://example.org/json-cb?[query omitted] crash: proton_retained_json_obj") &&
                  !exportedProtonLog.Contains("CanaryProtonNbsp") &&
                  !exportedProtonLog.Contains("CanaryProtonEmbQuote") &&
                  exportedProtonLog.Contains("crash: diag_after_proton_combined_url") &&
                  exportedProtonLog.Contains("\nok\n") &&
                  !exportedProtonLog.Contains("CanaryMultilineJson"),
                  "LinuxSupport.SaveReport scrubs multiline/folded plaintext logs across all auth schemes, retains subsequent diagnostic lines, scrubs secret/invitation JSON properties, and fails closed to Unavailable on malformed or lone-surrogate JSON entries");
        }
        check(!DiscordRpcClient.CandidateLinuxSocketPaths("/run/user/1", "/tmp").Any(p => p.StartsWith("/tmp")) &&
              DiscordRpcClient.CandidateLinuxSocketPaths(" ", "/tmp").Count == 10, "temp IPC only without XDG");
        var home = Path.Combine(root, "bootstrap-home");
        var install = Path.Combine(home, ".local", "share", "hellforge-prefix", "pfx", "drive_c", "users", "steamuser", "Documents", "HellForge");
        Directory.CreateDirectory(install); File.WriteAllText(Path.Combine(install, "hellforge-install.json"), "{}");
        check(LinuxForgeBootstrap.Detect(home: home) == install && LinuxForgeBootstrap.Detect(install, home) == install,
            "default-prefix setup reconnects without Locate and an existing selected root wins over discovery");
        check(LinuxForgeBootstrap.PrefixFor(install).EndsWith("hellforge-prefix"), "an existing player's prefix is identified before offering an application update");
        var loose = Path.Combine(root, "loose-forge"); Directory.CreateDirectory(loose); File.WriteAllText(Path.Combine(loose, "hellforge-install.json"), "{}");
        check(LinuxForgeBootstrap.ExistingRoot("") == null && LinuxForgeBootstrap.ExistingRoot("  ") == null && LinuxForgeBootstrap.ExistingRoot(home) == null &&
            LinuxForgeBootstrap.ExistingRoot(loose) == null && LinuxForgeBootstrap.ExistingRoot(" " + install + " ") == install,
            "setup treats a blank, unmarked or prefix-less saved folder as a fresh install instead of failing after the download");
        var emptyHome = Path.Combine(root, "bootstrap-empty-home"); Directory.CreateDirectory(emptyHome);
        check(LinuxForgeBootstrap.StartupRoot("", home) == install && LinuxForgeBootstrap.StartupRoot(Path.Combine(root, "moved"), home) == install &&
            LinuxForgeBootstrap.StartupRoot(install, emptyHome) == install && LinuxForgeBootstrap.StartupRoot(" ", emptyHome) == null,
            "a blank or stale saved Forge folder never disables startup discovery");
        var staging = Path.Combine(root, "bootstrap-staging"); Directory.CreateDirectory(Path.Combine(staging, "unpacked-a", "nested")); Directory.CreateDirectory(Path.Combine(staging, "unpacked-b"));
        File.WriteAllText(Path.Combine(staging, "unpacked-a", "nested", "HellForge-Linux.zip"), "fixture"); File.WriteAllText(Path.Combine(staging, LinuxForgeBootstrap.Installer.Name), "archive");
        LinuxForgeBootstrap.SweepStaging(staging);
        check(!Directory.EnumerateDirectories(staging, "unpacked-*").Any() && File.Exists(Path.Combine(staging, LinuxForgeBootstrap.Installer.Name)),
            "repeated setup runs remove earlier extracted installers and keep the verified archive");
        var tools = Path.Combine(root, "bootstrap-tools"); Directory.CreateDirectory(tools);
        foreach (var name in new[] { "ip", "unshare", "flock", "pgrep", "python3" }) File.WriteAllText(Path.Combine(tools, name), "fixture");
        check(LinuxForgeBootstrap.MissingTools(tools).SequenceEqual(new[] { "pasta" }), "co-op preflight identifies the missing relay program instead of accepting a solo-only setup");
        foreach (var unsafeEntry in new[] { "../outside", "/outside", "link", "" })
        {
            var archive = Path.Combine(root, "bootstrap-" + Guid.NewGuid().ToString("N") + ".tgz");
            using (var output = File.Create(archive))
            using (var gzip = new GZipStream(output, CompressionMode.Compress))
            using (var writer = new TarWriter(gzip))
            {
                foreach (var name in new[] { "./HellForge.Launcher", "./HellForge-Linux.zip" })
                    writer.WriteEntry(new PaxTarEntry(TarEntryType.RegularFile, name) { Mode = UnixFileMode.UserRead | UnixFileMode.UserExecute, DataStream = new MemoryStream("fixture"u8.ToArray()) });
                if (unsafeEntry.Length > 0)
                    writer.WriteEntry(unsafeEntry == "link" ? new PaxTarEntry(TarEntryType.SymbolicLink, "link") { LinkName = "outside" } :
                        new PaxTarEntry(TarEntryType.RegularFile, unsafeEntry) { DataStream = new MemoryStream("bad"u8.ToArray()) });
            }
            var target = Path.Combine(root, "bootstrap-extract-" + Guid.NewGuid().ToString("N"));
            try
            {
                using var input = File.OpenRead(archive);
                var program = await LinuxForgeBootstrap.ExtractAsync(input, target, CancellationToken.None);
                check(unsafeEntry.Length == 0 && File.Exists(program), "complete native installer stages without running any program");
                if (OperatingSystem.IsLinux()) check((File.GetUnixFileMode(program) & UnixFileMode.UserExecute) != 0, "native installer executable mode survives archive staging");
            }
            catch (InvalidDataException) { check(unsafeEntry.Length > 0 && !File.Exists(Path.Combine(root, "outside")), "unsafe archive entry cannot escape staging: " + unsafeEntry); }
        }

        // HellForge 0.5: TryRestoreModListAfter05Upgrade restores custom hellforge-mods.json (including UTF-8 BOM), sets importDone=true, and syncs app/bundled-mods
        var upgLinuxRoot = Path.Combine(root, "bootstrap-05-modlist", "pfx", "drive_c", "HellForge");
        Directory.CreateDirectory(Path.Combine(upgLinuxRoot, "app", "bundled-mods", "hell-forge"));
        Directory.CreateDirectory(Path.Combine(upgLinuxRoot, "mods"));
        File.WriteAllText(Path.Combine(upgLinuxRoot, "app", "app-build.json"), """{"version":"0.5.0-beta","engine":"0.1.58"}""");
        File.WriteAllText(Path.Combine(upgLinuxRoot, "app", "bundled-mods", "hell-forge", "hellforge-mod.json"), """{"id":"skyeshade.hell-forge","version":"0.16.1"}""");
        File.WriteAllText(Path.Combine(upgLinuxRoot, "mods", "hellforge-mods.json"), """{"format":1,"share":true,"order":["hellforge.editor"]}""");
        var bomSaved = new byte[] { 0xEF, 0xBB, 0xBF }.Concat(System.Text.Encoding.UTF8.GetBytes("""{"format":1,"share":false,"order":["clonedivers.chaos-invasions"]}""")).ToArray();
        LinuxForgeBootstrap.TryRestoreModListAfter05Upgrade(upgLinuxRoot, bomSaved);
        using var restoredLinuxDoc = System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(upgLinuxRoot, "mods", "hellforge-mods.json")));
        check(!restoredLinuxDoc.RootElement.GetProperty("share").GetBoolean() &&
              restoredLinuxDoc.RootElement.GetProperty("importDone").GetBoolean() &&
              restoredLinuxDoc.RootElement.GetProperty("order")[0].GetString() == "clonedivers.chaos-invasions" &&
              File.Exists(Path.Combine(upgLinuxRoot, "mods", "hell-forge", "hellforge-mod.json")),
              "LinuxForgeBootstrap.TryRestoreModListAfter05Upgrade restores BOM-prefixed mod list with importDone=true and syncs app/bundled-mods on 0.5.0-beta");

        // Issue #44: Idempotent hf-inner.sh self_cmdline subshell-exclusion patch against verbatim 0.5.0-beta hf-inner.sh + LinuxStaleSessionGuard orphan cleanup
        var innerRoot = Path.Combine(root, "hf-inner-patch", "pfx", "drive_c", "HellForge");
        Directory.CreateDirectory(Path.Combine(innerRoot, "app", "linux"));
        var upstreamUnpatchedInner = """
            #!/usr/bin/env bash
            # Processes of this installation only. The wrapper and its parents have the Windows exe path in their arguments, so leave
            # them out. Wine shows Windows paths (with backslashes) in command lines; the environment works for both forms. This is
            # also the scan a Proton timeout uses to end what timeout(1) left behind (H.9).
            wrapper_pids=" $$"
            parent=$PPID
            while [[ "$parent" =~ ^[0-9]+$ ]] && [ "$parent" -gt 1 ]; do
              wrapper_pids+=" $parent"
              parent="$(ps -o ppid= -p "$parent" 2>/dev/null | tr -d '[:space:]')"
            done
            windows_install="Z:${INSTALL//\//\\}"
            case "$INSTALL" in
              */pfx/drive_c/*)
                windows_install="C:\\${INSTALL#*/pfx/drive_c/}"
                windows_install="${windows_install//\//\\}"
                ;;
            esac
            of_this_install() {
              local pid=$1 text
              case " $wrapper_pids " in *" $pid "*) return 1 ;; esac
              text="$({ tr '\0' '\n' < "/proc/$pid/cmdline"; } 2>/dev/null || true)"
              case "$text" in *"$INSTALL"*|*"$windows_install"*) return 0 ;; esac
              text="$({ tr '\0' '\n' < "/proc/$pid/environ"; } 2>/dev/null || true)"
              case $'\n'"$text"$'\n' in *$'\n'"INSTALL=$INSTALL"$'\n'*) return 0 ;; esac
              case "$(readlink "/proc/$pid/cwd" 2>/dev/null || true)" in "$INSTALL"|"$INSTALL"/*) return 0 ;; esac
              return 1
            }
            matching_pids() {
              local pattern=$1 pid
              while IFS= read -r pid; do
                [ -n "$pid" ] && of_this_install "$pid" && printf '%s\n' "$pid"
              done < <(pgrep -u "$(id -u)" -f "$pattern" 2>/dev/null || true)
              return 0
            }
            """.Replace("\r\n", "\n", StringComparison.Ordinal) + "\n";
        var innerScript = Path.Combine(innerRoot, "app", "linux", "hf-inner.sh");
        File.WriteAllBytes(innerScript, System.Text.Encoding.UTF8.GetBytes(upstreamUnpatchedInner));
        int firstPatch = HellForgeRelease.PatchLinuxInnerWrapper(innerRoot);
        var patchedText = File.ReadAllText(innerScript);
        int secondPatch = HellForgeRelease.PatchLinuxInnerWrapper(innerRoot);
        check(firstPatch == 1 &&
              secondPatch == 0 &&
              !patchedText.Contains('\r') &&
              patchedText.Contains("  parent=\"$(ps -o ppid= -p \"$parent\" 2>/dev/null | tr -d '[:space:]')\"\ndone\nself_cmdline=\"$({ tr '\\0' '\\n' < \"/proc/$$/cmdline\"; } 2>/dev/null || true)\"\nwindows_install=\"Z:${INSTALL//\\//\\\\}\"", StringComparison.Ordinal) &&
              patchedText.Contains("  text=\"$({ tr '\\0' '\\n' < \"/proc/$pid/cmdline\"; } 2>/dev/null || true)\"\n  [ -n \"$self_cmdline\" ] && [ \"$text\" = \"$self_cmdline\" ] && return 1\n  case \"$text\" in *\"$INSTALL\"*|*\"$windows_install\"*) return 0 ;; esac", StringComparison.Ordinal),
              "Issue #44: HellForgeRelease.PatchLinuxInnerWrapper idempotently patches verbatim 0.5.0-beta hf-inner.sh with LF line endings");

        var stock = Environment.GetEnvironmentVariable("CLONEDIVERS_STOCK_HF05_ROOT");
        var shipped = stock == null
            ? patchedText.Replace("  [ -n \"${bridge_pid:-}\" ] && [ \"$pid\" = \"$bridge_pid\" ] && return 1\n", "") +
                "\"$cliNative\" steam-bridge inner &\nbridge_pid=$!\n"
            : File.ReadAllText(Path.Combine(stock, "app", "linux", "hf-inner.sh"));
        File.WriteAllText(innerScript, shipped);
        check(HellForgeRelease.PatchLinuxInnerScriptFile(innerScript) &&
              File.ReadAllText(innerScript).Contains("  [ -n \"${bridge_pid:-}\" ] && [ \"$pid\" = \"$bridge_pid\" ] && return 1\n  text=") &&
              File.ReadAllText(innerScript).Contains("steam-bridge inner &\nbridge_pid=$!") &&
              !HellForgeRelease.PatchLinuxInnerScriptFile(innerScript),
              "Issue #44: skip the child relay even when 0.5.0 already excludes self_cmdline");

        File.WriteAllText(innerScript, shipped.Replace("of_this_install() {", "of_this_install(){"));
        var stderr = Console.Error;
        using var warning = new StringWriter();
        try
        {
            Console.SetError(warning);
            check(!HellForgeRelease.PatchLinuxInnerScriptFile(innerScript) && warning.ToString().Contains("anchor missing"),
                "Issue #44: log a 0.5.0 wrapper anchor miss");
        }
        finally { Console.SetError(stderr); }

        var futureUpstreamScript = Path.Combine(innerRoot, "hf-inner.sh");
        const string futureUpstream = "#!/usr/bin/env bash\n# Upstream fixed with $BASHPID\n[ \"$pid\" = \"$BASHPID\" ] && return 1\n";
        File.WriteAllText(futureUpstreamScript, futureUpstream);
        check(!HellForgeRelease.PatchLinuxInnerScriptFile(futureUpstreamScript) &&
              File.ReadAllText(futureUpstreamScript) == futureUpstream,
              "Issue #44: PatchLinuxInnerScriptFile leaves upstream BASHPID-fixed scripts untouched");

        // Synthetic /proc test for LinuxStaleSessionGuard (#44 + Codex Findings #4 & #11):
        // - Requires HasCrashedIncompleteSession(installRoot) before killing anything
        // - Cleans orphaned hf-inner.sh & steam-bridge inner when crashed incomplete session exists
        // - Preserves steam-bridge host AND ClonediversBridge child
        // - Aborts if helldivers2.exe, HellForge.Cli play, proton, or pressure-vessel is alive
        // - Verifies /proc/<pid>/stat starttime (field 22) right before Kill to block PID-reuse races
        var fakeProc = Path.Combine(root, "fake-proc-44");
        void WriteProcStat(int pid, string comm, int ppid, long startTicks)
        {
            var pDir = Path.Combine(fakeProc, pid.ToString());
            Directory.CreateDirectory(pDir);
            // Fields after "(comm) ": 3=S, 4=ppid, 5..21=zeros (17 fields), 22=starttime
            var middle = string.Join(" ", Enumerable.Repeat("0", 17));
            File.WriteAllText(Path.Combine(pDir, "stat"), $"{pid} ({comm}) S {ppid} {middle} {startTicks} 0 0\n");
        }
        void WriteProc(int pid, string comm, string[] cmdline, string[] environ, int ppid = 1, string? cwdPath = null, long startTicks = 123456)
        {
            var pDir = Path.Combine(fakeProc, pid.ToString());
            Directory.CreateDirectory(pDir);
            File.WriteAllText(Path.Combine(pDir, "comm"), comm + "\n");
            File.WriteAllText(Path.Combine(pDir, "status"), $"Name:\t{comm}\nPPid:\t{ppid}\n");
            File.WriteAllText(Path.Combine(pDir, "cmdline"), string.Join("\0", cmdline) + "\0");
            File.WriteAllText(Path.Combine(pDir, "environ"), string.Join("\0", environ) + "\0");
            WriteProcStat(pid, comm, ppid, startTicks);
            if (cwdPath != null && OperatingSystem.IsLinux())
                File.CreateSymbolicLink(Path.Combine(pDir, "cwd"), cwdPath);
        }
        var normRoot = Path.TrimEndingDirectorySeparator(Path.GetFullPath(innerRoot));
        WriteProc(9999, "Clonedivers", ["/opt/clonedivers/Clonedivers"], [], ppid: 1000, startTicks: 10000);
        WriteProc(4100, "HellForge.Launc", [Path.Combine(root, "ClonediversLauncher", "HellForge.Launcher.ClonediversBridge"), "--install", normRoot], [$"INSTALL={normRoot}"], ppid: 9999, cwdPath: normRoot, startTicks: 10010);
        WriteProc(4101, "hf-inner.sh", ["bash", Path.Combine(normRoot, "app", "linux", "hf-inner.sh"), @"C:\HellForge\app\HellForge.Session.exe", "play"], [$"INSTALL={normRoot}"], startTicks: 20001);
        WriteProc(4102, "HellForge.Cli", [Path.Combine(normRoot, "app", "cli-linux", "HellForge.Cli"), "steam-bridge", "inner"], [$"INSTALL={normRoot}"], startTicks: 20002);
        WriteProc(4103, "HellForge.Cli", [Path.Combine(normRoot, "app", "cli-linux", "HellForge.Cli"), "steam-bridge", "host"], [$"INSTALL={normRoot}"], startTicks: 20003);

        // 1. Without a crashed incomplete session on disk, CleanupStaleOrphans MUST NOT kill a healthy starting wrapper (Finding #4)
        var killedPids = new List<int>();
        var noCrashClean = LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add);
        check(noCrashClean.Count == 0 && killedPids.Count == 0,
              "Finding #4: LinuxStaleSessionGuard does not kill hf-inner.sh when no crashed incomplete session exists");

        // 2. Seed crashed incomplete session (result.json missing completedUtc) -> orphans 4101 & 4102 are cleaned
        var crashSessDir = Path.Combine(normRoot, "logs", "sessions", "0da73d9f111122223333444455556666");
        Directory.CreateDirectory(crashSessDir);
        File.WriteAllText(Path.Combine(crashSessDir, "result.json"), """{"exitCode":139}""");
        check(LinuxStaleSessionGuard.HasCrashedIncompleteSession(normRoot) &&
              LinuxStaleSessionGuard.ReadProcStartTime(fakeProc, 4101) == "20001",
              "Issue #44: HasCrashedIncompleteSession detects crashed session lacking completedUtc and ReadProcStartTime parses stat field 22");

        check(LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add).Count == 0 &&
              killedPids.Count == 0, "A crash in a shared install alone cannot authorize wrapper cleanup");
        var instance = Guid.NewGuid().ToString("N");
        var env = new[] { $"INSTALL={normRoot}", $"{LinuxStaleSessionGuard.InstanceVariable}={instance}" };
        WriteProc(6001, "Clonedivers", ["/opt/clonedivers/Clonedivers"], [], startTicks: 18000);
        WriteProc(4101, "hf-inner.sh", ["bash", Path.Combine(normRoot, "app", "linux", "hf-inner.sh"), @"C:\HellForge\app\HellForge.Session.exe", "play"], env, startTicks: 20001);
        WriteProc(4102, "HellForge.Cli", [Path.Combine(normRoot, "app", "cli-linux", "HellForge.Cli"), "steam-bridge", "inner"], env, startTicks: 20002);
        WriteProc(4110, "HellForge.Cli", [Path.Combine(normRoot, "app", "cli-linux", "HellForge.Cli"), "steam-bridge", "inner"],
            [$"INSTALL={normRoot}", $"{LinuxStaleSessionGuard.InstanceVariable}={Guid.NewGuid():N}"], startTicks: 20004);
        check(LinuxStaleSessionGuard.RecordOwnership(normRoot, Path.GetFileName(crashSessDir), instance, fakeProc, selfPid: 6001),
              "Record launch provenance while the owning frontend is active");
        check(LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add).Count == 0 &&
              killedPids.Count == 0, "An incomplete session with a living owner is left alone");
        WriteProcStat(6001, "replacement", 1, 26000);
        WriteProcStat(4101, "reused-before-scan", 1, 999999);
        var stale = LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add);
        check(stale.Count == 1 && killedPids.SequenceEqual(new[] { 4102 }), "A PID reused before the scan and a same-install foreign wrapper survive cleanup");
        WriteProcStat(4101, "hf-inner.sh", 1, 20001);
        killedPids.Clear();
        var cleanedLabels = LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add);
        check(killedPids.OrderBy(x => x).SequenceEqual(new[] { 4101, 4102 }) &&
              !killedPids.Contains(4100) &&
              !killedPids.Contains(4103) &&
              cleanedLabels.Count == 2,
              "Issue #44: LinuxStaleSessionGuard cleans orphaned hf-inner.sh and steam-bridge inner while preserving steam-bridge host and live ClonediversBridge child");

        // 3. PID reuse guard (Finding #11): if starttime changes before Kill runs, that PID is skipped!
        killedPids.Clear();
        var reusedClean = LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: pid =>
        {
            killedPids.Add(pid);
            int otherPid = pid == 4101 ? 4102 : 4101;
            WriteProcStat(otherPid, "unrelated-reused", 1, 999999); // Simulate remaining orphan PID reused while first was terminating!
        });
        check(killedPids.SequenceEqual(new[] { 4101 }) && reusedClean.Count == 1,
              "Finding #11: LinuxStaleSessionGuard verifies /proc/<pid>/stat starttime before Kill and skips reused PIDs");
        WriteProcStat(4101, "hf-inner.sh", 1, 20001);
        WriteProcStat(4102, "HellForge.Cli", 1, 20002);

        // 4. Active HellForge.Cli play / proton / pressure-vessel / helldivers2.exe aborts cleanup (Finding #4)
        foreach (var (livePid, liveComm, liveCmd) in new (int, string, string[])[]
        {
            (4104, "HellForge.Cli", [Path.Combine(normRoot, "app", "cli-linux", "HellForge.Cli"), "play", "--install", normRoot]),
            (4105, "proton", ["/home/deck/.steam/compatibilitytools.d/GE-Proton/proton", "waitforexitandrun"]),
            (4106, "pressure-vessel", ["/usr/libexec/steam-runtime-tools-0/pressure-vessel-wrap", "--", Path.Combine(normRoot, "hf-inner.sh")]),
            (4107, "Main", [@"C:\HellForge\game\bin\helldivers2.exe"])
        })
        {
            WriteProc(livePid, liveComm, liveCmd, [$"INSTALL={normRoot}"], startTicks: 30000 + livePid);
            killedPids.Clear();
            var liveScan = LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add);
            check(liveScan.Count == 0 && killedPids.Count == 0,
                  $"Finding #4: LinuxStaleSessionGuard aborts without killing anything when {liveComm} is active");
            Directory.Delete(Path.Combine(fakeProc, livePid.ToString()), recursive: true);
        }

        // 5. Once completedUtc is recorded, HasCrashedIncompleteSession returns false and CleanupStaleOrphans is a no-op
        File.WriteAllText(Path.Combine(crashSessDir, "result.json"), """{"exitCode":0,"completedUtc":"2026-11-28T05:00:00Z"}""");
        killedPids.Clear();
        check(!LinuxStaleSessionGuard.HasCrashedIncompleteSession(normRoot) &&
              LinuxStaleSessionGuard.CleanupStaleOrphans(normRoot, fakeProc, selfPid: 9999, killOverride: killedPids.Add).Count == 0 &&
              killedPids.Count == 0,
              "Issue #44: HasCrashedIncompleteSession returns false once completedUtc is recorded and blocks orphan kills");

        // Issues #43/#45/#46: Ethan's RX 9070 (16 GB VRAM / 30.2 GiB RAM + 8 GiB swap) Auto -> High (lighter) + /proc DRM VRAM/GTT & TTM sampler
        var ethanRec = PerformanceTierAdvisor.Recommend("AMD Radeon RX 9070", 16.0, 30.21, isSoftwareOrIntegrated: false, swapGb: 8.0, isLinux: true);
        var linuxLowSwap4090 = PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 4090", 24.0, 40.0, isSoftwareOrIntegrated: false, swapGb: 4.0, isLinux: true);
        var linuxGood4090 = PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 4090", 24.0, 40.0, isSoftwareOrIntegrated: false, swapGb: 8.0, isLinux: true);
        check(ethanRec.RecommendedTierId == PerformanceTierAdvisor.High &&
              PerformanceTierAdvisor.ResolvePackTexture(PerformanceTierAdvisor.Auto, ethanRec) == "lighter" &&
              linuxLowSwap4090.RecommendedTierId == PerformanceTierAdvisor.High &&
              linuxGood4090.RecommendedTierId == PerformanceTierAdvisor.Ultra,
              "Issues #45/#46: Linux AutoPerformanceTier selects High (lighter) on 16 GB VRAM / 30.2 GiB RAM and requires >18 GB VRAM + >=40 GiB RAM + >=48 GiB RAM+Swap for Ultra");
    }
}

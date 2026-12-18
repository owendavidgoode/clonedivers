using System.Text.Json;

namespace Clonedivers.Tests;

internal static class SanitizerPathFixtures
{
    internal static IEnumerable<(string Path, string Expected)> Cases(string userMarker)
    {
        foreach (var (path, expected) in new[]
        {
            (@"C:\Users\Jane [QA Team] Doe: Access denied", @"C:\Users\<user>: Access denied"),
            ("at /home/Jane [QA Team] Doe", "at /home/<user>"),
            ("at /home/Jane [1] Doe failed", "at /home/<user> failed"),
            (@"C:\Users\Jane [1] Doe: Access denied", @"C:\Users\<user>: Access denied"),
            (@"C:\Users\Jane [1] doe: Access denied", @"C:\Users\<user>: Access denied"),
            ("at /home/Jane [1] doe failed", "at /home/<user> failed"),
            ("/home/Alice [1] HTTP/1.1", "/home/<user> [1] HTTP/1.1"),
            ("/home/Alice HTTP/1.1 200 OK", "/home/<user> HTTP/1.1 200 OK"),
            ("/home/Alice HTTP/2", "/home/<user> HTTP/2"),
            ("/home/Alice 12/17/2026", "/home/<user> 12/17/2026"),
            ("/home/Alice 2026/1/7.", "/home/<user> 2026/1/7."),
            ("/home/Alice 12/17. Done", "/home/<user> 12/17. Done"),
            ("/home/Alice [1] 12/17/2026.)", "/home/<user> [1] 12/17/2026.)"),
            ("/home/Alice [1] DTLS/1.2", "/home/<user> [1] DTLS/1.2"),
            ("/home/Alice [1] RDP/10.0", "/home/<user> [1] RDP/10.0"),
            ("/home/Alice DTLS/1.2", "/home/<user> DTLS/1.2"),
            ("/home/Alice H3/1", "/home/<user> H3/1"),
            ("/home/Alice [1] ICMPV6/2, done", "/home/<user> [1] ICMPV6/2, done"),
            ("/home/Alice 12/17, done", "/home/<user> 12/17, done"),
            ("/home/Alice X-DIAG/1.0; done", "/home/<user> X-DIAG/1.0; done"),
            ("/home/Alice [1] SMTP/2!", "/home/<user> [1] SMTP/2!"),
            ("/home/Alice [1] HTTP/2 200 OK", "/home/<user> [1] HTTP/2 200 OK"),
            ("/home/Alice [1] HTTP/3", "/home/<user> [1] HTTP/3"),
            ("/home/Alice [1] HTTP/1.0", "/home/<user> [1] HTTP/1.0"),
            ("/home/Alice [1] HTTPS/2, retry", "/home/<user> [1] HTTPS/2, retry"),
            ("/home/Alice [1] SSL/3.0", "/home/<user> [1] SSL/3.0"),
            ("/home/Alice [1] QUIC/1", "/home/<user> [1] QUIC/1"),
            ("/home/Alice [1] GRPC/2", "/home/<user> [1] GRPC/2"),
            ("/home/Alice [1] SIP/2.0", "/home/<user> [1] SIP/2.0"),
            ("/home/Alice [1] RTSP/1.0", "/home/<user> [1] RTSP/1.0"),
            ("/home/Alice [1] X-TEST2/12.0;", "/home/<user> [1] X-TEST2/12.0;"),
            ("/home/Alice [1] TLS/1.3", "/home/<user> [1] TLS/1.3"),
            (@"C:\Users\Alice [1] HTTP/1.1", @"C:\Users\<user> [1] HTTP/1.1"),
            (@"C:\Users\Alice [1] 12/17/2026", @"C:\Users\<user> [1] 12/17/2026"),
            (@"C:\Users\Alice [1] other/path", @"C:\Users\<user> [1] other/path"),
            ("/home/Alice [1] steam://run/12345", "/home/<user> [1] steam://run/12345"),
            ("/home/Alice [1] discord://channels/123", "/home/<user> [1] discord://channels/123"),
            ("/home/Alice [1] file:///tmp/log", "/home/<user> [1] file:///tmp/log"),
            ("/home/Alice [1] x+v2.test-3://host/log", "/home/<user> [1] x+v2.test-3://host/log"),
            ("/home/Alice steam://run/12345", "/home/<user> steam://run/12345"),
            ("/home/Alice [1] 12/17/2026", "/home/<user> [1] 12/17/2026"),
            ("/home/Alice [1,2] foo/bar", "/home/<user> [1,2] foo/bar"),
            ("/home/Jane [1]/logs", "/home/<user>/logs"),
            ("/home/Jane [1] doe/logs", "/home/<user>/logs"),
            (@"C:\Users\Jane [1] Doe2\logs", @"C:\Users\<user>\logs"),
            (@"\\server\Users\Jane [1] Admin1\data", @"\\server\Users\<user>\data"),
            (@"\\host\c$\Users\Jane Doe/logs", @"\\host\c$\Users\<user>/logs"),
            ("C:/Users/Jane [1] User99/logs", "C:/Users/<user>/logs"),
            ("/home/Jane [1] Doe2/logs", "/home/<user>/logs"),
            ("/home/Jane Doe/1.2.3/log", "/home/<user>/1.2.3/log"),
            ("/home/Jane [1] Doe/1.2.3/log", "/home/<user>/1.2.3/log"),
            ("/home/Jane [1] DOE/1.2.3/log", "/home/<user>/1.2.3/log"),
            ("/home/Jane [1] DOE/2026-12-17/log", "/home/<user>/2026-12-17/log"),
            ("/home/Jane [1] DOE/1.2.0-rc1/log", "/home/<user>/1.2.0-rc1/log"),
            ("/home/Jane [1] DOE/1.2", "/home/<user>/1.2"),
            ("/home/Jane [1] HTTP/1.2.0-rc1/log", "/home/<user>/1.2.0-rc1/log"),
            ("/home/Jane [1] TLS/2_0/log", "/home/<user>/2_0/log"),
            ("/home/Jane HTTP/3+build/log", "/home/<user>/3+build/log"),
            ("/home/Jane [1] 12/17/2026/log", "/home/<user>/17/2026/log"),
            ("/home/Jane 12/1.2.3/log", "/home/<user>/1.2.3/log"),
            ("/home/Jane [1] 12/1.2.3/log", "/home/<user>/1.2.3/log"),
            ("/home/Jane 12/17.backup/log", "/home/<user>/17.backup/log"),
            ("/home/Jane [1] 12/17/2026.rc1/log", "/home/<user>/17/2026.rc1/log"),
            ("/home/Jane [1] DTLS/1.2/log", "/home/<user>/1.2/log"),
            ("/home/Jane [1] RDP/10.0,backup/log", "/home/<user>/10.0,backup/log"),
            ("/home/Jane 12/17,backup/log", "/home/<user>/17,backup/log"),
            ("/home/Jane [1] RDP/10.0;backup/log", "/home/<user>/10.0;backup/log"),
            ("/home/Jane 12/17;backup/log", "/home/<user>/17;backup/log"),
            ("/home/Jane [1] RDP/10.0:backup/log", "/home/<user>/10.0:backup/log"),
            ("/home/Jane 12/17:backup/log", "/home/<user>/17:backup/log"),
            ("/home/Jane [1] RDP/10.0.backup/log", "/home/<user>/10.0.backup/log"),
            ("/home/Jane [1] RDP/10.0!backup/log", "/home/<user>/10.0!backup/log"),
            ("/home/Jane 12/17!backup/log", "/home/<user>/17!backup/log"),
            ("/home/Jane [1] RDP/10.0?backup/log", "/home/<user>/10.0?backup/log"),
            ("/home/Jane 12/17?backup/log", "/home/<user>/17?backup/log"),
            ("/home/Alice [1] RDP/10.0, retry", "/home/<user> [1] RDP/10.0, retry"),
            ("/home/Alice 12/17;)", "/home/<user> 12/17;)"),
            ("/home/Jane [1] RDP/10.0)backup/log", "/home/<user>/10.0)backup/log"),
            ("/home/Jane 12/17]backup/log", "/home/<user>/17]backup/log"),
            ("/home/Jane 12/17}backup/log", "/home/<user>/17}backup/log"),
            ("/home/Jane 12/17\"backup/log", "/home/<user>/17\"backup/log"),
            ("/home/Jane 12/17'backup/log", "/home/<user>/17'backup/log"),
            ("/home/Jane [1] RDP/10.0?!)]backup/log", "/home/<user>/10.0?!)]backup/log"),
            ("/home/Alice [1] RDP/10.0... retry", "/home/<user> [1] RDP/10.0... retry"),
            ("/home/Alice 12/17?!", "/home/<user> 12/17?!"),
            ("/home/Jane [1] RDP/10.0 (old)/log", "/home/<user>/10.0 (old)/log"),
            ("/home/Jane [1] RDP/10.0 123.45/log", "/home/<user>/10.0 123.45/log"),
            ("/home/Jane HTTP/1.1 200.backup/log", "/home/<user>/1.1 200.backup/log"),
            ("/home/Jane 12/17, backup/frame", "/home/<user>/17, backup/frame"),
            ("/home/Jane 12/17, 3backup/s", "/home/<user>/17, 3backup/s"),
            ("/home/Jane 12/17, KB/s (old)/log", "/home/<user>/17, KB/s (old)/log"),
            ("/home/Jane 12/17, N/A (old)/log", "/home/<user>/17, N/A (old)/log"),
            ("/home/Jane 12/17, 3/4 (old)/log", "/home/<user>/17, 3/4 (old)/log"),
            ("/home/Jane 12/17, 1/2/2026 (old)/log", "/home/<user>/17, 1/2/2026 (old)/log"),
            ("/home/Jane 12/17, HTTP/2 (old)/log", "/home/<user>/17, HTTP/2 (old)/log"),
            ("/home/Jane 12/17, 1.5MB/s (42/128) (old)/log", "/home/<user>/17, 1.5MB/s (42/128) (old)/log"),
            ("/home/Jane 12/17, 42/128.2/log", "/home/<user>/17, 42/128.2/log"),
            ("/home/Jane 12/17, 42/128-rc1/log", "/home/<user>/17, 42/128-rc1/log"),
            ("/home/Jane 12/17, 42/128/child", "/home/<user>/17, 42/128/child"),
            ("/home/Jane 12/17, 1234567890/128", "/home/<user>/17, 1234567890/128"),
            ("/home/Jane 12/17, 42/1234567890", "/home/<user>/17, 42/1234567890"),
            ("/home/Jane HTTP/2 404 missing/page/child", "/home/<user>/2 404 missing/page/child"),
            ("/home/Jane HTTP/2 404 missing/page (old)/log", "/home/<user>/2 404 missing/page (old)/log"),
            ("/home/Jane HTTP/1.1 200 backup/frame", "/home/<user>/1.1 200 backup/frame"),
            ("'/home/Jane 12/17, 42/128'' Archive/log'", "'/home/<user>/17, 42/128'' Archive/log'"),
            ("'/home/Jane 12/17, 42/128''/log'", "'/home/<user>/17, 42/128''/log'"),
            ("'/home/Jane 12/17, 42/128''key=1/log'", "'/home/<user>/17, 42/128''key=1/log'"),
            ("'/home/Jane 12/17'' Archive/log'", "'/home/<user>/17'' Archive/log'"),
            ("'/home/Jane 12/17, KB/s'' Archive/log'", "'/home/<user>/17, KB/s'' Archive/log'"),
            ("'/home/Jane HTTP/2 404 missing/page'' Archive/log'", "'/home/<user>/2 404 missing/page'' Archive/log'"),
            ("'/home/Alice 12/17, 42/128'", "'/home/<user> 12/17, 42/128'"),
            ("'/home/Alice 12/17, 42/128' backup/log", "'/home/<user> 12/17, 42/128' backup/log"),
            ("'/home/Jane 12/17, (42/128)''key=1/log'", "'/home/<user>/17, (42/128)''key=1/log'"),
            ("'/home/Jane 12/17, 42/128 ''Archive''/log'", "'/home/<user>/17, 42/128 ''Archive''/log'"),
            ("'/home/Jane 12/17, (old)''/log'", "'/home/<user>/17, (old)''/log'"),
            ("'/home/Jane 12/17, ''O''''Brien''/log'", "'/home/<user>/17, ''O''''Brien''/log'"),
            ("'/home/Alice 12/17, (42/128)'", "'/home/<user> 12/17, (42/128)'"),
            ("'/home/Alice 12/17, (42/128)';retry=1", "'/home/<user> 12/17, (42/128)';retry=1"),
            ("/home/Alice HTTP/2 404 missing/page (text/html)", "/home/<user> HTTP/2 404 missing/page (text/html)"),
            ("/home/Alice HTTP/2 404 Not Found missing/page [application/problem+json]", "/home/<user> HTTP/2 404 Not Found missing/page [application/problem+json]"),
            ("/home/Alice HTTPS/2 500 Internal server/error response {application/json}", "/home/<user> HTTPS/2 500 Internal server/error response {application/json}"),
            ("/home/Alice HTTP/2 404 missing/page text/plain;retry=1", "/home/<user> HTTP/2 404 missing/page text/plain;retry=1"),
            ("/home/Alice HTTP/1.1 200 OK (text/plain; charset=utf-8)", "/home/<user> HTTP/1.1 200 OK (text/plain; charset=utf-8)"),
            ("/home/Alice HTTP/2 404 missing/page (text/html; charset=\"utf-8\")", "/home/<user> HTTP/2 404 missing/page (text/html; charset=\"utf-8\")"),
            ("/home/Alice HTTP/2 200 OK [application/json ; v_1.2-x=abc:1+2 ; label=\"a b\" ]", "/home/<user> HTTP/2 200 OK [application/json ; v_1.2-x=abc:1+2 ; label=\"a b\" ]"),
            ("/home/Alice HTTP/2 200 OK {text/plain;name=\"\";q=0.5}", "/home/<user> HTTP/2 200 OK {text/plain;name=\"\";q=0.5}"),
            ("/home/Alice HTTP/2 200 OK (text/plain; charset=utf-8);retry=1", "/home/<user> HTTP/2 200 OK (text/plain; charset=utf-8);retry=1"),
            ("/home/Jane HTTP/2 404 missing/page (text/html)/child", "/home/<user>/2 404 missing/page (text/html)/child"),
            ("/home/Jane HTTP/2 404 missing/page (text/html) child/log", "/home/<user>/2 404 missing/page (text/html) child/log"),
            ("/home/Jane HTTP/2 404 missing/page child/log (text/html)", "/home/<user>/2 404 missing/page child/log (text/html)"),
            ("/home/Jane HTTP/2 404 missing/page KB/s (text/html)", "/home/<user>/2 404 missing/page KB/s (text/html)"),
            ("/home/Jane HTTP/2 404 (text/html) missing/page", "/home/<user>/2 404 (text/html) missing/page"),
            ("/home/Jane HTTP/2 200 missing/page (text/html)", "/home/<user>/2 200 missing/page (text/html)"),
            ("/home/Jane HTTP/2 404 missing/page (text/html]", "/home/<user>/2 404 missing/page (text/html]"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8)/child", "/home/<user>/1.1 200 OK (text/plain; charset=utf-8)/child"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8) (old)/log", "/home/<user>/1.1 200 OK (text/plain; charset=utf-8) (old)/log"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; badparam)", "/home/<user>/1.1 200 OK (text/plain; badparam)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=a/b)", "/home/<user>/1.1 200 OK (text/plain; path=a/b)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"a/b\")", "/home/<user>/1.1 200 OK (text/plain; path=\"a/b\")"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"a\\b\")", "/home/<user>/1.1 200 OK (text/plain; path=\"a\\b\")"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; name=\"open)", "/home/<user>/1.1 200 OK (text/plain; name=\"open)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; x=)", "/home/<user>/1.1 200 OK (text/plain; x=)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; =abc)", "/home/<user>/1.1 200 OK (text/plain; =abc)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; x=1; bad)", "/home/<user>/1.1 200 OK (text/plain; x=1; bad)"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; charset=utf-8]", "/home/<user>/1.1 200 OK (text/plain; charset=utf-8]"),
            ("/home/Jane HTTP/1.1 200 OK (text/plain; path=\"abc\"def)", "/home/<user>/1.1 200 OK (text/plain; path=\"abc\"def)"),
            ("/home/Jane 12/17, 42/128;child/log", "/home/<user>/17, 42/128;child/log"),
            ("/home/Jane 12/17, 42/128;retry/log=1", "/home/<user>/17, 42/128;retry/log=1"),
            ("/home/Jane HTTP/2 404 Not Found (text/html)/child", "/home/<user>/2 404 Not Found (text/html)/child"),
            ("/home/Jane HTTP/2 404 Not Found (text/html) (old)/log", "/home/<user>/2 404 Not Found (text/html) (old)/log"),
            ("/home/Jane HTTP/2 404 missing/page child/log", "/home/<user>/2 404 missing/page child/log"),
            ("/home/Jane HTTP/2 399 Not Found missing/page", "/home/<user>/2 399 Not Found missing/page"),
            ("/home/Jane HTTP/2 399 Not Found (missing/page)", "/home/<user>/2 399 Not Found (missing/page)"),
            ("/home/Jane HTTP/1.1 200 OK (backup/frame)", "/home/<user>/1.1 200 OK (backup/frame)"),
            ("/home/Jane HTTP/2 404 Not Found (text/html]", "/home/<user>/2 404 Not Found (text/html]"),
            ("/home/Jane HTTP/2 404 Not Found (text/html", "/home/<user>/2 404 Not Found (text/html"),
            ("/home/Jane HTTP/2 600 Not Found (image/png)", "/home/<user>/2 600 Not Found (image/png)"),
            ("/home/Jane HTTP/2 099 (image/png)", "/home/<user>/2 099 (image/png)"),
            ("/home/Jane HTTP/2 200 OK (text/+bad)", "/home/<user>/2 200 OK (text/+bad)"),
            ("/home/Jane HTTP/2 404 Not-Found missing/page", "/home/<user>/2 404 Not-Found missing/page"),
            ("/home/Jane HTTP/2 404 KB/s missing/page", "/home/<user>/2 404 KB/s missing/page"),
            ("/home/Jane HTTP/2 200 OK (application/problem+json) child/log", "/home/<user>/2 200 OK (application/problem+json) child/log"),
            ("/home/Jane HTTP/2 4040 missing/page", "/home/<user>/2 4040 missing/page"),
            ("/home/Jane HTTP/2 404 Not Found missing/page/archive", "/home/<user>/2 404 Not Found missing/page/archive"),
            ("/home/Alice HTTP/2 404 missing/page;retry=1", "/home/<user> HTTP/2 404 missing/page;retry=1"),
            ("/home/Alice 12/17, 3 ops/s 42/128;retry=1", "/home/<user> 12/17, 3 ops/s 42/128;retry=1"),
            ("/home/Alice 12/17, 1.5MB/s,next=2", "/home/<user> 12/17, 1.5MB/s,next=2"),
            ("/home/Alice 12/17, (42/128)retry_1.a-b=1", "/home/<user> 12/17, (42/128)retry_1.a-b=1"),
            ("/home/Alice [1] HTTP/2 404 Not Found (text/html)", "/home/<user> [1] HTTP/2 404 Not Found (text/html)"),
            ("/home/Alice HTTP/2 404 Not Found missing/page", "/home/<user> HTTP/2 404 Not Found missing/page"),
            ("/home/Alice HTTP/1.1 200 OK text/plain", "/home/<user> HTTP/1.1 200 OK text/plain"),
            ("/home/Alice HTTPS/2 200 OK [application/problem+json]", "/home/<user> HTTPS/2 200 OK [application/problem+json]"),
            ("/home/Alice HTTP/1.1 100 Continue (application/json)", "/home/<user> HTTP/1.1 100 Continue (application/json)"),
            ("/home/Alice HTTP/2 599 Server Error image/png;retry=1", "/home/<user> HTTP/2 599 Server Error image/png;retry=1"),
            ("/home/Alice HTTP/2 302 Redirect (application/vnd.api-v2+json)", "/home/<user> HTTP/2 302 Redirect (application/vnd.api-v2+json)"),
            ("/home/Alice HTTP/2 400 Bad Request missing/page,next=2", "/home/<user> HTTP/2 400 Bad Request missing/page,next=2"),
            ("/home/Alice 12/17, 1.5MB/s", "/home/<user> 12/17, 1.5MB/s"),
            ("/home/Alice 12/17, 512KiB/s", "/home/<user> 12/17, 512KiB/s"),
            ("/home/Alice 12/17, 0.25mBiT/sec", "/home/<user> 12/17, 0.25mBiT/sec"),
            ("/home/Alice 12/17, 3 ops/s 42/128 2.5ms/op", "/home/<user> 12/17, 3 ops/s 42/128 2.5ms/op"),
            ("/home/Alice 12/17, done (42/128)", "/home/<user> 12/17, done (42/128)"),
            ("/home/Alice 12/17, 100/1000", "/home/<user> 12/17, 100/1000"),
            ("/home/Alice 12/17, [123456789/987654321]", "/home/<user> 12/17, [123456789/987654321]"),
            ("/home/Alice 12/17, {3/4} done", "/home/<user> 12/17, {3/4} done"),
            ("/home/Alice 12/17, N/A 1.5MB/s (42/128)", "/home/<user> 12/17, N/A 1.5MB/s (42/128)"),
            ("'/home/Jane 12/17, O''Brien/log'", "'/home/<user>/17, O''Brien/log'"),
            ("'/home/Jane 12/17, Users'' Data/log'", "'/home/<user>/17, Users'' Data/log'"),
            ("/home/Jane [1] RDP/10.0 O'Brien/log", "/home/<user>/10.0 O'Brien/log"),
            ("/home/Jane 12/17, O'Brien/log", "/home/<user>/17, O'Brien/log"),
            ("/home/Jane 12/17, Users' Data/log", "/home/<user>/17, Users' Data/log"),
            ("/home/Jane [1] RDP/10.0 Users' Data/log", "/home/<user>/10.0 Users' Data/log"),
            ("/home/Jane 12/17, KB/s/child", "/home/<user>/17, KB/s/child"),
            ("/home/Jane 12/17, N/A/child", "/home/<user>/17, N/A/child"),
            ("/home/Jane 12/17, KB/suffix/log", "/home/<user>/17, KB/suffix/log"),
            ("/home/Jane 12/17, (3/4)/log", "/home/<user>/17, (3/4)/log"),
            ("/home/Jane HTTP/1.1 200/log", "/home/<user>/1.1 200/log"),
            ("/home/Jane HTTP/1.1 2000 old/log", "/home/<user>/1.1 2000 old/log"),
            ("/home/Alice [1] HTTP/1.1 200 OK 512 KB/s", "/home/<user> [1] HTTP/1.1 200 OK 512 KB/s"),
            ("/home/Alice HTTP/2 404 missing/page", "/home/<user> HTTP/2 404 missing/page"),
            ("/home/Alice [1] SIP/2.0 503: service/busy", "/home/<user> [1] SIP/2.0 503: service/busy"),
            ("/home/Alice 12/17, done (3/4)", "/home/<user> 12/17, done (3/4)"),
            ("/home/Alice 12/17, retries [1/2]", "/home/<user> 12/17, retries [1/2]"),
            ("/home/Alice 12/17, done {(HTTP/2)}", "/home/<user> 12/17, done {(HTTP/2)}"),
            ("/home/Alice 12/17, 512 KB/s", "/home/<user> 12/17, 512 KB/s"),
            ("/home/Alice 12/17, N/A", "/home/<user> 12/17, N/A"),
            ("/home/Alice [1] RDP/10.0 (I/O), failed", "/home/<user> [1] RDP/10.0 (I/O), failed"),
            ("/home/Alice 12/17, i/o", "/home/<user> 12/17, i/o"),
            ("/home/Alice 12/17, 2 MiB/sec.", "/home/<user> 12/17, 2 MiB/sec."),
            ("/home/Alice 12/17, 10 ms/op", "/home/<user> 12/17, 10 ms/op"),
            ("/home/Alice 12/17, 8 km/h", "/home/<user> 12/17, 8 km/h"),
            ("/home/Alice 12/17, R/W", "/home/<user> 12/17, R/W"),
            ("/home/Alice 12/17, w/o", "/home/<user> 12/17, w/o"),
            ("/home/Alice 12/17, c/o", "/home/<user> 12/17, c/o"),
            ("'/home/Alice 12/17, done' backup/log", "'/home/<user> 12/17, done' backup/log"),
            ("'/home/Jane 12/17, O'Brien/log'", "'/home/<user>/17, O'Brien/log'"),
            ("/home/Jane 12/17, backup/log", "/home/<user>/17, backup/log"),
            ("/home/Jane [1] RDP/10.0. archive folder/log", "/home/<user>/10.0. archive folder/log"),
            ("/home/Jane 12/17 backup\\log", "/home/<user>/17 backup\\log"),
            ("/home/Jane [1] RDP/10.0)backup/log=1", "/home/<user>/10.0)backup/log=1"),
            ("/home/Jane 12/17]backup/log=1", "/home/<user>/17]backup/log=1"),
            ("/home/Alice [1] RDP/10.0);retry=1", "/home/<user> [1] RDP/10.0);retry=1"),
            ("/home/Alice 12/17];status=ok", "/home/<user> 12/17];status=ok"),
            ("/home/Alice [1] RDP/10.0;path=/var/log", "/home/<user> [1] RDP/10.0;path=/var/log"),
            ("/home/Alice [1] RDP/10.0;backup=1/log", "/home/<user> [1] RDP/10.0;backup=1/log"),
            ("/home/Alice 12/17,detail_1.ok-test=1", "/home/<user> 12/17,detail_1.ok-test=1"),
            ("/home/Alice [1] HTTP/1.1 GET /api/v1", "/home/<user> [1] HTTP/1.1 GET /api/v1"),
            ("/home/Alice 12/17 report path=/var/log", "/home/<user> 12/17 report path=/var/log"),
            ("/home/Alice [1] RDP/10.0; backup/log", "/home/<user> [1] RDP/10.0; backup/log"),
            ("/home/Alice [1] RDP/10.0 | backup/log", "/home/<user> [1] RDP/10.0 | backup/log"),
            ("/home/Alice 12/17 \"backup/log\"", "/home/<user> 12/17 \"backup/log\""),
            ("/home/Alice 12/17 D:\\backup\\log", "/home/<user> 12/17 D:\\backup\\log"),
            ("/home/Alice 12/17 file://host/share", "/home/<user> 12/17 file://host/share"),
            ("/home/Alice [1] HTTP/1.1 TLS/1.3", "/home/<user> [1] HTTP/1.1 TLS/1.3"),
            ("/home/Alice 12/17 next 2026/1/1", "/home/<user> 12/17 next 2026/1/1"),
            ("/home/Alice [1] RDP/10.0 backup\\log", "/home/<user> [1] RDP/10.0 backup\\log"),
            ("/home/Alice 12/17?!)] retry", "/home/<user> 12/17?!)] retry"),
            ("/home/Alice [1] RDP/10.0?", "/home/<user> [1] RDP/10.0?"),
            ("/home/Jane [1] 12/17-12-17/log", "/home/<user>/17-12-17/log"),
            ("/home/Jane 12/123/log", "/home/<user>/123/log"),
            ("/home/Jane 12345/12/log", "/home/<user>/12/log"),
            (@"C:\Users\Jane [1]-Doe/logs", @"C:\Users\<user>/logs"),
            (@"\\host\Users\Jane [1]-Doe/logs", @"\\host\Users\<user>/logs"),
            (@"C:\Users\Jane [1]/logs", @"C:\Users\<user>/logs"),
            (@"/home/Jane [1]-Doe\logs", @"/home/<user>\logs"),
            ("/home/Jane DOE/1.2", "/home/<user>/1.2"),
            (@"\\host\c$\Users\Jane [QA Team] Doe/logs", @"\\host\c$\Users\<user>/logs"),
            (@"C:\Users\Jane [QA Team] Doe/logs", @"C:\Users\<user>/logs"),
            (@"C:\Users\Jane {QA} Doe/logs", @"C:\Users\<user>/logs"),
            ("/home/Jane [1] user2/files", "/home/<user>/files"),
            ("/home/Jane [12345678901234] Doe", "/home/<user>"),
            ("/home/Alice [123456789012345] Doe", "/home/<user> [123456789012345] Doe"),
            ("/home/Alice [1,2] Doe", "/home/<user> [1,2] Doe"),
            ("/home/Alice [1] Status: 401", "/home/<user> [1] Status: 401"),
            ("/home/Alice [1] failed.", "/home/<user> [1] failed."),
            ("/home/Alice [1].", "/home/<user> [1]."),
            (@"C:\Users\Jane [1]-Doe\logs", @"C:\Users\<user>\logs"),
            (@"\\host\Users\Jane [1]-Doe\logs", @"\\host\Users\<user>\logs"),
            ("C:/Users/Jane [1]-Doe/logs", "C:/Users/<user>/logs"),
            ("/home/Jane [1]-Doe/logs", "/home/<user>/logs"),
            ("/home/Jane [1], Doe/logs", "/home/<user>/logs"),
            ("/home/Alice [1] \"next/path\"", "/home/<user> [1] \"next/path\""),
            ("/home/Jane [1] [2]-Doe/logs", "/home/<user>/logs"),
            ("/home/Jane [QA Team]", "/home/<user>"),
            ("/Users/Jane {QA} Doe", "/Users/<user>"),
            (@"C:\Users\Jane [1] Doe\logs", @"C:\Users\<user>\logs"),
            ("/home/Jane{QA Team}Doe/log", "/home/<user>/log"),
            ("/home/Jane [QA + \U0001F680] Doe/log", "/home/<user>/log"),
            ("/Users/Jane [QA Team] Doe/log", "/Users/<user>/log"),
            ("'/home/Jane 12/17, (old)''key=1/log'", "'/home/<user>/17, (old)''key=1/log'"),
            ("'/home/Jane 12/17, a;b/log'", "'/home/<user>/17, a;b/log'"),
            ("'/home/Jane 12/17;key=1/log'", "'/home/<user>/17;key=1/log'"),
            ("'/home/Jane 12/17; backup/log'", "'/home/<user>/17; backup/log'"),
            ("'/home/Jane 12/17, a|b/log'", "'/home/<user>/17, a|b/log'"),
            ("'/home/Jane 12/17, a:b/log'", "'/home/<user>/17, a:b/log'"),
            ("'/home/Jane 12/17, a\"b/log'", "'/home/<user>/17, a\"b/log'"),
            ("'/home/Alice 12/17, retry=1'", "'/home/<user> 12/17, retry=1'"),
            ("/home/Alice 12/17, retry=1/2", "/home/<user> 12/17, retry=1/2"),
            ("'/home/Alice 12/17','backup/log'", "'/home/<user> 12/17','backup/log'"),
            ("'/home/Alice 12/17, (42/128)','backup/log'", "'/home/<user> 12/17, (42/128)','backup/log'"),
            ("'/home/Alice HTTP/2 404 missing/page','backup/log'", "'/home/<user> HTTP/2 404 missing/page','backup/log'"),
            ("/home/Jane HTTP/2 200 OK text/plain; charset=utf-8/child", "/home/<user>/2 200 OK text/plain; charset=utf-8/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; charset=utf-8 (old)/log", "/home/<user>/2 200 OK text/plain; charset=utf-8 (old)/log"),
            ("/home/Jane HTTP/2 200 OK text/plain; path=a/b", "/home/<user>/2 200 OK text/plain; path=a/b"),
            ("/home/Jane HTTP/2 200 OK text/plain; path=\"a/b\"", "/home/<user>/2 200 OK text/plain; path=\"a/b\""),
            ("/home/Jane HTTP/2 200 OK text/plain; x=", "/home/<user>/2 200 OK text/plain; x="),
            ("/home/Jane HTTP/2 200 OK text/plain; x=\"open", "/home/<user>/2 200 OK text/plain; x=\"open"),
            ("/home/Jane HTTP/2 200 OK text/plain; x=1; y=\"ok\"/child", "/home/<user>/2 200 OK text/plain; x=1; y=\"ok\"/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; =abc/child", "/home/<user>/2 200 OK text/plain; =abc/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; =abc", "/home/<user>/2 200 OK text/plain; =abc"),
            ("/home/Jane HTTP/2 200 OK text/plain; sub/child", "/home/<user>/2 200 OK text/plain; sub/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; a$b=1/child", "/home/<user>/2 200 OK text/plain; a$b=1/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; v=1; sub/child", "/home/<user>/2 200 OK text/plain; v=1; sub/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; charset =utf-8/child", "/home/<user>/2 200 OK text/plain; charset =utf-8/child"),
            ("/home/Jane HTTP/2 200 OK text/plain; charset =utf-8", "/home/<user>/2 200 OK text/plain; charset =utf-8"),
            ("/home/Jane HTTP/2 200 OK text/plain; connection closed/child", "/home/<user>/2 200 OK text/plain; connection closed/child"),
            (@"/home/Jane HTTP/2 200 OK text/plain; connection closed\child", @"/home/<user>/2 200 OK text/plain; connection closed\child"),
            ("/home/Jane HTTP/2 200 OK text/plain; v=1; charset =utf-8", "/home/<user>/2 200 OK text/plain; v=1; charset =utf-8"),
            ("'/home/Jane HTTP/2 200 OK text/plain; Team/child'", "'/home/<user>/2 200 OK text/plain; Team/child'"),
            ("'/home/Jane HTTP/2 200 OK text/plain; Team''s folder/child'", "'/home/<user>/2 200 OK text/plain; Team''s folder/child'"),
            ("'/home/Alice HTTP/2 200 OK text/plain; done','backup/log'", "'/home/<user> HTTP/2 200 OK text/plain; done','backup/log'"),
            ("'/home/Alice HTTP/2 200 OK text/plain;','backup/log'", "'/home/<user> HTTP/2 200 OK text/plain;','backup/log'"),
            ("/home/Alice HTTP/2 200 OK text/plain;", "/home/<user> HTTP/2 200 OK text/plain;"),
            ("/home/Alice HTTP/2 200 OK text/plain; done!", "/home/<user> HTTP/2 200 OK text/plain; done!"),
            ("/home/Alice HTTP/1.1 200 OK text/plain; charset=utf-8", "/home/<user> HTTP/1.1 200 OK text/plain; charset=utf-8"),
            ("/home/Alice HTTP/2 200 OK text/plain; connection closed", "/home/<user> HTTP/2 200 OK text/plain; connection closed"),
            ("/home/Alice HTTP/2 200 OK text/plain; charset=utf-8 done", "/home/<user> HTTP/2 200 OK text/plain; charset=utf-8 done"),
            ("/home/Alice HTTP/2 200 OK text/plain done", "/home/<user> HTTP/2 200 OK text/plain done"),
            ("/home/Alice HTTP/2 200 OK text/plain; v=1; name=\"a b\"; done", "/home/<user> HTTP/2 200 OK text/plain; v=1; name=\"a b\"; done")
        })
            yield return (path, expected.Replace("<user>", userMarker, StringComparison.Ordinal));
    }
}

internal static class SanitizerControlFixtures
{
    static IEnumerable<string> DecoratedKeys()
    {
        foreach (var mark in ("\u034F\uFE0F\u0301\u0903\u20DD\u180B\u115F\u1160\u3164\uFFA0\u2065\uFFF0\uFFF8" +
                 "\U000E0100\U000E0FFF").EnumerateRunes())
        {
            yield return "tok\u001b7e" + mark + "n";
            yield return "to" + mark + "ken";
        }
        yield return "to\u034Fk\u001b[31me\uFE0Fn";
        yield return "tok\u001b\u034F[31men";
        yield return "tok\u001b[38:2::255:0:0me\u034Fn";
        yield return "tok\u009b38:2::255:0:0me\uFE0Fn";
        foreach (string csi in new[] { "\u009b", "\u001b[" })
        foreach (string invisible in new[] { "\u034F", "\u200C", "\u180B", "\u180E", "\uFE0F", "\U000E0100", "\U000E0001", "\0", "\u0081" })
            yield return "tok" + csi + "3" + invisible + "1men";
        foreach (string osc in new[] { "\u009d", "\u001b]" })
        foreach (string end in new[] { "\u009c", "\u001b\\", "\u001b\u034F\\", "\u0007" })
            yield return "tok" + osc + "0;title" + end + "en";
        yield return "to\u001b Bk\u001b Be\u034Fn";
        yield return "tok\u001b 7en";
        yield return "api\u001b 7_key";
        yield return "access\u001b B_token";
        yield return "api_key\u001b B";
        yield return "password\u001b 7";
        yield return "secret\u001b B";
        yield return "secret\u001b B\u001b7";
        yield return "secret\u001b B\u034F";
        yield return "secret\u034F\u001b B";
        yield return "secret\u001b B\u0301\u001b7\U000E0100\u001b C\u0903";
        yield return "password\u001b B\u001bM\u001b C";
        yield return "tok\u001b Ben\u001b B\u001b 7";
        yield return "tok\u001b]decoration\u0007e\u034Fn";
        yield return "tok\u001b7e\uFE0Fn\u001b";
        for (char intermediate = ' '; intermediate <= '/'; intermediate++)
            yield return "tok\u001b" + intermediate + "Be\u034Fn";
        foreach (string invisible in new[] { "\u200c", "\u200b", "\u200d", "\ufeff", "\u00ad", "\U000E0001",
                     "\0", "\u0001", "\u0007", "\u007f", "\u0081", "\u009c", "\u009f" })
        {
            yield return "tok\u001b7e" + invisible + "n";
            yield return "tok\u001b" + invisible + "[31men";
        }
        foreach (string name in new[] { "tok\u001b$Ben", "tok\u001b$(Cen", "se\u001bc\u001bMret",
            "tok\u001b-Aen", "tok\u001b..Aen", "se\u001bM\u001bcret", "api\u001b-key\u001b7",
            "tok" + string.Concat(Enumerable.Repeat("\u001bM", 64)) + "en" })
            yield return name;
        // Each possible intermediate can interrupt a key, including punctuation
        // that must remain literal in ordinary prose.
        for (char intermediate = ' '; intermediate <= '/'; intermediate++)
            yield return "tok\u001b" + intermediate + "Ben";
        foreach (string name in new[] { "api\u001b-key", "api\u001b.key", "api\u001b_key", "\u001bPassword",
            "\u001bPRIVATE_KEY", "tok\u001b7\u001b8en", "to\u001bk\u001b7\u001b(Ben", "tok\u001b(B\u001b7en",
            "tok\u001b7e\u001b8n", "tok\u001bM\u001b7en", "to\u001bken\u001b", "se\u001bc\u001b7ret" })
            yield return name;
        foreach (var intro in new[] { ']', 'P', 'X', '^', '_' })
            foreach (var terminator in new[] { "\u0007", "\u001b\\", "\u009c" })
                yield return "tok\u001b" + intro + "decoration" + terminator + "en";
        foreach (string name in new[] { "api-key", "api_key", "api.key", "token" })
            foreach (string escape in new[] { "\u001b7", "\u001b8", "\u001bM", "\u001b7\u001b[31m" })
                for (int i = 0; i <= name.Length; i++)
                    yield return name.Insert(i, escape);
    }

    internal static void CheckJsonEscapes(Action<bool, string> check, Func<string, string> scrub, string marker, string label,
        bool omitSensitiveLines = false)
    {
        for (char final = '0'; final <= '?'; final++)
        {
            check(SquadReportClient.CleanControls($"id=\u001b {final}1234567890123456.ticket") == $"id= {final}1234567890123456.ticket",
                $"{label} keeps literal U+{(int)final:X4} in an ID value");
            check(SquadReportClient.CleanControls($"--tok\u001b {final}en SampleVal") == "--token SampleVal",
                $"{label} joins U+{(int)final:X4} inside a credential option");
        }
        check(SquadReportClient.CleanControls("--token\u001b info-\u001b Bticket arrived") == "--token info- Bticket arrived",
            $"{label} a completed option does not make its argument a key");
        foreach (string argument in new[] { "--format e-ticket ready", "-f e-ticket ready", "--mode B-token ok" })
            check(SquadReportClient.CleanControls(argument.Insert(argument.IndexOf(' '), "\u001b")) == argument,
                $"{label} preserves the separate argument in {argument}");
        foreach (string compound in new[] { "access", "refresh" })
            check(SquadReportClient.CleanControls($"--{compound}\u001b B-token SampleVal") == $"--{compound}-token SampleVal",
                $"{label} recognizes the full {compound}-token option across ESC SP");
        foreach (string name in DecoratedKeys())
        {
            string json = JsonSerializer.Serialize(new Dictionary<string, string> { [name] = "SampleVal" });
            string safe = scrub(json);
            using var doc = omitSensitiveLines ? null : JsonDocument.Parse(safe);
            check(doc == null ? safe == "[sensitive line omitted]" :
                doc.RootElement.EnumerateObject().Single().Value.GetString() == "[redacted-credential]",
                $"{label} masks ESC-decorated JSON property in {json}");
        }
        // The four digits of a JSON escape must never count toward a 17-digit ID.
        foreach (var (json, expected) in new[]
        {
            ("""{"log":"\u20281234567890123"}""", "\u20281234567890123"),
            ("""{"log":"\u202876561198012345678"}""", "\u2028" + marker),
            ("""{"log":"76561198012345678\u2029"}""", marker + "\u2029")
        })
        {
            using var result = JsonDocument.Parse(scrub(json));
            using var outer = JsonDocument.Parse(scrub(JsonSerializer.Serialize(new { nested = json })));
            using var nested = JsonDocument.Parse(outer.RootElement.GetProperty("nested").GetString()!);
            check(result.RootElement.GetProperty("log").GetString() == expected &&
                nested.RootElement.GetProperty("log").GetString() == expected,
                $"{label} masks decoded IDs independently of JSON escapes in {json}");
        }

        using var keys = JsonDocument.Parse(scrub("""{"id\u000076561198012345678":1}"""));
        var key = keys.RootElement.EnumerateObject().Single();
        check(key.Name == "id" + marker && key.Value.GetInt32() == 1,
            $"{label} cleans decoded property names before masking IDs");

        if (marker == "[Steam ID]")
        {
            foreach (var (json, expected) in new[]
            {
                ("""{"log":"\u2028alice@example.org"}""", "\u2028[email]"),
                ("""{"log":"alice76561198012345678@example.org"}""", "[email]")
            })
            {
                using var mailDoc = JsonDocument.Parse(scrub(json));
                check(mailDoc.RootElement.GetProperty("log").GetString() == expected,
                    $"{label} masks decoded emails before IDs without corrupting JSON escapes in {json}");
            }
            using var mailKeys = JsonDocument.Parse(scrub("""{"\u2028alice76561198012345678@example.org":1}"""));
            var mailKey = mailKeys.RootElement.EnumerateObject().Single();
            check(mailKey.Name == "\u2028[email]" && mailKey.Value.GetInt32() == 1,
                $"{label} masks decoded email property names without corrupting JSON escapes");
        }
    }

    internal static IEnumerable<(string Input, string Expected, string Decoded)> Cases(bool linux)
    {
        string id = linux ? "[Steam ID]" : "<steam-id>";
        string secret = linux ? "[sensitive line omitted]" : "[redacted-credential]";
        const string steam = "76561198012345678";
        const string hex = "78abcdef0123456789abcdef0123456789abcdef";
        yield return ("status\u001b]52;c;SampleVal", "status", "status");
        yield return ("status\u009d52;c;SampleVal", "status", "status");
        yield return ("id=\u001b " + steam + ".ticket", $"id= {id}.ticket", $"id= {id}.ticket");
        foreach (string prose in new[] { "info e-ticket", "info- e-ticket", "info e-ticket arrived",
                     "info- e-ticket arrived", "id= e-ticket", "tok Ben", "--tok Ben", "--access- Btoken" })
            yield return (prose.Replace(" ", "\u001b "), prose, prose);
        foreach (char digit in "0123456789")
        {
            string expected = $"id= {digit}123456789012345.ticket";
            yield return (expected.Replace(" ", "\u001b "), expected, expected);
        }
        yield return ("info\u001b e-ticket=SampleVal", linux ? secret : "info " + secret,
            linux ? secret : "info " + secret);
        yield return ("api-\u001b Bkey=SampleVal", secret, secret);
        yield return ("--\u001b Btoken SampleVal", secret, secret);
        foreach (var prose in new[] { "Cafe\u0301 \u2764\uFE0F", "no\u0308te=op\u0301en", "a\u0301-ticket remained",
                     "message=to\u0301ken", "cafe\u0301; status=ok", "\u0915\u0903 \u20DD \U00020000\U000E0100" })
            yield return (prose, prose, prose);
        yield return ("--to\u034Fken SampleVal", secret, secret);
        yield return ("--to\u034Fken\u001b SampleVal", secret, secret);
        yield return ("--token\u001b SampleVal=OtherVal", secret, secret);
        foreach (string prefix in new[] { "", "args: ", "run\t" })
        foreach (string flag in new[] { "-secret", "-token", "--secret", "/secret", "-client-secret", "-tok\u001b Ben" })
        {
            string expected = linux ? secret : prefix + (flag[0] == '/' ? "/" : "") + secret;
            // Windows flattens literal tabs only in the single-line export.
            yield return (prefix + "\u001b B" + flag + " SampleVal", expected.Replace('\t', ' '), expected);
        }
        foreach (string tail in new[] { "\u001b B\u034F", "\u034F\u001b B", "\u001b B\u0301\u001b7\U000E0100\u001b C\u0903" })
        {
            yield return ("secret" + tail + ": SampleVal", secret, secret);
            yield return ("--secret" + tail + " SampleVal", secret, secret);
        }
        foreach (string key in new[] { "api_key", "password", "secret", "--access-token" })
        foreach (string escape in new[] { "\u001b B", "\u001b 7", "\u001b B\u001b 7", "\u001b B\u001b7", "\u001b B\u001bM\u001b C" })
        foreach (string delimiter in new[] { "=", ": ", " = " })
            yield return (key + escape + delimiter + "SampleVal", secret, secret);
        foreach (string flag in new[] { "--secret", "-password", "--client-secret", "--tok\u001b Ben" })
        foreach (string suffix in new[] { "\u001b B ", "\u001b 7\t", "\u001b B\u001b 7  ", "\u001b B\u001b7 " })
            yield return (flag + suffix + "SampleVal", secret, secret);
        foreach (string flag in new[] { "--format", "-f", "/format" })
            yield return (flag + "\u001b e-ticket ready", flag + " e-ticket ready", flag + " e-ticket ready");
        foreach (string flag in new[] { "--format", "--file", "--mode", "--output", "--sort", "--filter", "--type", "--status" })
        foreach (string argument in new[] { "123.ticket", "e-ticket", "e_ticket", "B-report.ticket", "Bfoo_ticket", "B.ticket", "e_\u001b7ticket" })
        {
            string expected = $"{flag} {argument.Replace("\u001b", "")} ready";
            yield return ($"{flag}\u001b {argument} ready", expected, expected);
        }
        foreach (string qualifier in new[] { "client", "api", "auth", "private", "secret", "bearer", "session",
                     "webhook", "oauth", "id", "app", "bot", "user", "service", "account", "signing", "master",
                     "admin", "encryption", "csrf", "sync", "reset", "deploy", "upload", "invite", "verify",
                     "registry", "steam", "discord", "github", "CLIENT" })
            yield return ($"--{qualifier}\u001b B-secret SampleVal", secret, secret);
        foreach (string mark in new[] { "\u034F", "\u0301", "\u0903", "\u20DD", "\U000E0100", "\u034F\u0301" })
        {
            foreach (string separator in new[] { "-", "_", "." })
            {
                yield return ($"--client{separator}{mark}\u001b Bsecret SampleVal", secret, secret);
                yield return ($"--oauth2{separator}\u001b B{mark}\u001b7secret SampleVal", secret, secret);
                yield return ($"--client{separator}{mark}\u001b B{mark}\u001b Csecret=SampleVal", secret, secret);
            }
            string prose = $"--format{mark} e-ticket ready";
            yield return ($"--format{mark}\u001b e-ticket ready", prose, prose);
        }
        foreach (string first in new[] { "-", "_", "." })
        foreach (string second in new[] { "-", "_", "." })
        {
            foreach (string split in new[] { $"oauth2\u001b B{first}client{second}secret",
                         $"OAUTH2{first}\u001b 7client{second}secret",
                         $"oauth2{first}client\u001b B{second}secret",
                         $"oauth2\u001b B{first}cli\u001b7ent{second}\u034F\u001b Csecret",
                         $"github\u001b B{first}oauth2{second}client\u001b C-secret" })
                yield return ($"--{split} SampleVal", secret, secret);
            string argument = $"B{first}client{second}ticket";
            string expected = $"--format {argument} ready";
            yield return ($"--format\u001b {argument} ready", expected, expected);
        }
        yield return ("--oauth2\u001b B-" + string.Concat(Enumerable.Repeat("client-", 256)) + "secret SampleVal", secret, secret);
        foreach (string qualifier in new[] { "se\u001b Bcret", "s\u001b 7ec\u001b Cret", "se\u034F\u001b Bcr\u001b7et",
                     "oauth2-client-se\u001b Bcret", "oauth2\u001b B-se\u001b Ccret" })
        foreach (string suffix in new[] { "-token", "_secret", ".password", "-client-secret", "-to\u001b Cken" })
        {
            yield return ($"--{qualifier}\u001b B{suffix} SampleVal", secret, secret);
            yield return ($"--{qualifier}\u001b B{suffix}=SampleVal", secret, secret);
        }
        yield return ("--se\u001b Bcret\u001b SampleVal", secret, secret);
        foreach (string separator in new[] { "-", "_", "." })
            yield return ($"--se\u001b Bcret\u001b B{separator}SampleVal", secret, secret);
        foreach (string split in new[] { "oauth2\u001b B_secret", "oauth2\u001b B-token", "OAUTH2\u001b B_\u001b7secret",
                     "oauth2\u001b B\u001b7_secret", "clien\u001bt\u001b B-secret", "client\u001b B\u001b_secret",
                     "client\u001b B-\u001b7secret", "client\u001b B_\u001bM\u001b7secret",
                     "client\u001b B-\u001b7\u001b Csecret", "client-\u001b B\u001b7secret",
                     "cli\u001b7ent\u001b B-secret", "cli\u001b7\u001b8ent\u001b B_secret",
                     "cl\u001bi\u001bMent\u001b B-secret", "cli\u001b7e\u0301nt\u001b B-secret",
                     "client\u001b B_secret", "client-\u001b 7secret", "client\u001b B-se\u001b Bcret",
                     "api_\u001b Bkey", "auth\u001b B-ticket", "access\u001b B\u001b C-token",
                     "client\u001b B-\u001b Csecret", "cli\u001b Bent-secret", "cli\u0301ent\u001b B-secret",
                     "client\u001b B\u0301-secret", "client\u001b B\u0301-se\u001b Bcret" })
            yield return ($"--{split} SampleVal", secret, secret);
        foreach (string next in new[] { "--secret", "--client-secret", "--tok\u001b Ben" })
        {
            string expected = linux ? secret : "--format " + secret;
            yield return ($"--format\u001b e{next} SampleVal", expected, expected);
        }
        // Linux omits lines containing the standalone keyword "token" even without ESC.
        string mode = linux ? secret : "--mode B-token ok";
        yield return ("--mode\u001b B-token ok", mode, mode);
        foreach (string prefix in new[] { "ticket", "info", "--flag" })
        foreach (string next in new[] { "tok\u001b7en=SampleVal", "to\u034Fk\u001b7en=SampleVal",
                     "tok\u001b Ben=SampleVal", "--tok\u001b7en SampleVal" })
        {
            string expected = linux ? secret : prefix + " " + secret;
            yield return (prefix + "\u001b " + next, expected, expected);
        }
        yield return ("access-\u001b Btoken=SampleVal", secret, secret);
        yield return ("tok\u001b 7en=SampleVal", secret, secret);
        yield return ("api\u001b 7_key: SampleVal", secret, secret);
        yield return ("--access-\u001b Btoken\u001b SampleVal", secret, secret);
        yield return ("--to\u0301ken\u001b SampleVal", secret, secret);
        yield return ("--to\u0301" + string.Concat(Enumerable.Repeat("\u001b B", 256)) +
            "ken\u001b SampleVal", secret, secret);
        for (char final = '0'; final <= '~'; final++)
            yield return ("--tok\u001b " + final + "en SampleVal", secret, secret);
        yield return ("\u009b3\u034F1ma\u0301-ticket \u2764\uFE0F", "a\u0301-ticket \u2764\uFE0F", "a\u0301-ticket \u2764\uFE0F");
        yield return ("--to\u034Fken\u001b\tSampleVal", secret, secret);
        yield return ("\u001b7--to\u034Fken SampleVal", secret, secret);
        yield return ("\u001b[31ma\u0301-ticket remained", "a\u0301-ticket remained", "a\u0301-ticket remained");
        yield return ("\u001b7a\u0301-ticket remained", "7a\u0301-ticket remained", "7a\u0301-ticket remained");
        yield return ("info\u001b ready", "info ready", "info ready");
        string info = linux ? secret : "info " + secret;
        yield return ("info\u001b to\u034Fken=SampleVal", info, info);
        yield return ("info\u001b token=SampleVal", info, info);
        yield return ("tok\u001b7e\uFE0Fn: SampleVal", secret, secret);
        foreach (string name in DecoratedKeys())
            yield return (name + "=SampleVal", secret, secret);
        foreach (string flag in new[] { "--", "-", "/" })
        {
            // Windows keeps the slash outside the masked key. Linux omits the whole line.
            string masked = !linux && flag == "/" ? "/" + secret : secret;
            foreach (string split in new[] { "access-\u001b Btoken", "access_\u001b Btoken", "access.\u001b Btoken",
                         "access\u001b B_token", "access\u001b B-token", "refresh\u001b B-token", "access\u001b 7.token", "access-\u001b 7token",
                         "access-\u001b Bto\u034Fken", "access-\u001b Btok\u001b7en", "access-\u001b B\u001b Ctoken" })
                foreach (string separator in new[] { " ", "=", ":" })
                    yield return (flag + split + separator + "SampleVal", masked, masked);
            foreach (string split in new[] { "\u001b Btoken", "tok\u001b Ben", "to\u001b Bk\u001b Ben", "tok\u001b 7en", "to\u0301k\u001b @en" })
                foreach (string separator in new[] { " ", "=", ":" })
                    yield return (flag + split + separator + "SampleVal", masked, masked);
            foreach (string option in new[] { "\u001b7" + flag + "secret", flag + "\u001b7secret",
                         "\u001b7\u001bM" + flag + "se\u001bc\u001bMret", "\u001b\u200c7" + flag + "secret",
                         "\u001b7\u001b" + flag + "secret", "\u001b_" + flag + "secret" })
                foreach (string separator in new[] { " ", "=", ":" })
                    yield return (option + separator + "SampleVal", masked, masked);
        }
        for (int i = 0; i < steam.Length; i++)
            yield return ("id=" + steam.Insert(i, "\u001b"), "id=" + id, "id=" + id);
        for (int i = 0; i < hex.Length; i++)
            yield return ("hash=" + hex.Insert(i, "\u001b"), "hash=<hex-redacted>", "hash=<hex-redacted>");
        // Reassembling a standalone numeric JSON document requires a quoted marker.
        yield return ("7656\0\u200c1198012345678", $"\"{id}\"", id);
        if (linux)
        {
            yield return ("alice76561198012345678@example.org", "[email]", "[email]");
            yield return ("alice@example.org\076561198012345678", "[email][Steam ID]", "[email][Steam ID]");
            yield return ("alice@example.org\0\u200c42", "[email]42", "[email]42");
            yield return ("alice@example.org\0_next", "[email]_next", "[email]_next");
            yield return ("\U00020000\0alice@example.org\042", "\U00020000[email]42", "\U00020000[email]42");
        }
        foreach (var (input, expected) in new[]
        {
            ("id\0\u200c76561198012345678", "id" + id),
            ("id\076561198012345678", "id" + id),
            ("id\u200c76561198012345678", "id" + id),
            ("steam_\076561198012345678", "steam_" + id),
            ("76561198012345678\0\u200cok", id + "ok"),
            ("76561198012345678\0ok", id + "ok"),
            ("id=7656\01198012345678", "id=" + id),
            ("id=1\0token=SampleVal", linux ? secret : "id=" + secret),
            ("token=abc1\u200cSampleVal", secret),
            ("token=abc1\0SampleVal", secret),
            ("abcdef0123456789abcd\u200c0123456789abcdef0123", "<hex-redacted>"),
            ("abcdef0123456789abcd\00123456789abcdef0123", "<hex-redacted>"),
            ("0123456789abcdef0123\u200c456789abcdef01234567", "<hex-redacted>"),
            ("abcdef\076561198012345678abcdef0123456789ab", "<hex-redacted>"),
            ("hash\00123456789abcdef0123456789abcdef01234567", "hash<hex-redacted>"),
            ("hash\u200c0123456789abcdef0123456789abcdef01234567", "hash<hex-redacted>"),
            ("key_0123456789abcdef0123456789abcdef01234567", "key_<hex-redacted>"),
            ("abcdef0123456789abcd0123456789abcdef0123\0ok", "<hex-redacted>ok"),
            ("hash0123456789abcdef0123456789abcdef0123456", "hash0123456789abcdef0123456789abcdef0123456"),
            ("count=123456789012345678", "count=123456789012345678"),
            ("count=765611980123456789", "count=765611980123456789"),
            ("count=176561198012345678", "count=176561198012345678"),
            ("tok\0en=SampleVal", secret),
            ("to\u001bken\u001b=SampleVal", secret),
            ("tok\u001b7\u001b8en\u001b=SampleVal", secret),
            ("se\u001bc\u001bMret\u001b:SampleVal", secret),
            ("se\u001bc\u001bMret\u001b=SampleVal", secret),
            ("--se\u001bc\u001bMret\u001b SampleVal", secret),
            ("\u001b7--secret\u001b SampleVal", secret),
            ("--to\u001bk\u001b7\u001b(Ben SampleVal", secret),
            ("id=\u001b7\u001b81234", "id=781234"),
            ("to\u001bken\u001b:SampleVal", secret),
            ("tok\u001b7en=SampleVal", secret),
            ("tok\u001b8en=SampleVal", secret),
            ("--api.\u001b7key SampleVal", secret),
            ("--\u001b7token SampleVal", secret),
            ("--token\u001b8 SampleVal", secret),
            ("api_\u001b8key: SampleVal", secret),
            ("args:--secret SampleVal", linux ? secret : "args:" + secret),
            ("env:--password SampleVal", linux ? secret : "env:" + secret),
            ("cmd=--secret SampleVal", linux ? secret : "cmd=" + secret),
            ("--foo--secret output", "--foo--secret output"),
            ("https://example.org/--secret output", "https://example.org/--secret output"),
            ("to\u200Bken=SampleVal", secret),
            ("worker cr\0as\u0002h", "worker crash"),
            ("guard_interven\0tion=1", "guard_intervention=1"),
            ("unhandled fa\u0001ult", "unhandled fault"),
            ("a\u0001\u009F\u200B\U0001F680\u200B\U00020000", "a\U0001F680\U00020000"),
            ("\U00020000\U000E000176561198012345678", "\U00020000" + id),
            ("a\u0301\0\u0661\u200c_", "a\u0301\u0661_"),
            ("a\0\U0001D7CE\0b", "a\U0001D7CEb")
        })
            yield return (input, expected, expected);
    }
}

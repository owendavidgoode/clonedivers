using System.Text;
using System.Text.Json;

namespace Clonedivers.Tests;

internal static class CrashTriageTests
{
    internal static void Run(DirectoryInfo root, Action<bool, string> check)
    {
        var session = root.CreateSubdirectory(Path.Combine("logs", "sessions", Guid.NewGuid().ToString("N")));
        File.WriteAllText(Path.Combine(session.FullName, "result.json"), """{"exitCode":0}""");
        var log = Path.Combine(session.FullName, "modloader.log");
        void CheckLog(byte[] bytes, string[] lines, bool crash, string label)
        {
            File.WriteAllBytes(log, bytes);
            var actual = CrashTriage.ReadBoundedModloaderEvidence(session.FullName);
            var result = CrashTriage.AnalyzeLastSession(root.FullName, null);
            check(actual.SequenceEqual(lines) && result.Kind == (crash ? CrashKind.OutOfVram : CrashKind.Clean)
                && result.ShouldUploadCrash == crash, label);
        }

        var console = Path.Combine(session.CreateSubdirectory("engine-logs").FullName, "console.txt");
        foreach (string line in new[] { "[Crash] stack exhausted", "[Crash]", "Access violation", "Crash report", "c0000005" })
        foreach (string ending in new[] { "\n\0", "\r\n\0", "\n\0\0\0", "\n\0O\0K\0" })
        {
            File.WriteAllBytes(console, Encoding.UTF8.GetBytes("\n" + line + ending));
            var result = CrashTriage.AnalyzeLastSession(root.FullName, null);
            check(CrashTriage.ReadBoundedEngineLogTail(session.FullName).FirstOrDefault() == line &&
                result.Kind == CrashKind.UnexpectedCrash && result.ShouldUploadCrash,
                $"Padded UTF-8 engine crash {line} before {JsonSerializer.Serialize(ending)}");
        }
        File.Delete(console);
        // Both the CJK headers and ordinary NUL-terminated UTF-8 lines can
        // look like printable ASCII words with a space or tab between them.
        foreach (var encoding in new[] { Encoding.Unicode, Encoding.BigEndianUnicode })
        foreach (string header in new[] { "上海传奇", "上海嘉兴", "上海传奇嘉兴", "上海传奇传奇", "在上海传奇" })
        foreach (string ending in new[] { "\n", "\r\n", "\nOK", "\nGPU OOM" })
        {
            string text = header + ending;
            CheckLog(encoding.GetBytes(text), text.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries),
                text.Contains("GPU"), $"BOM-less {encoding.WebName} word-like bytes {JsonSerializer.Serialize(text)}");
        }
        foreach (string line in new[] { "Now ready", "Now Ready", "now ready", "NOW RUN", "now\tready", "X Y OK" })
            CheckLog(Encoding.UTF8.GetBytes("\n" + line + "\n\0"), [line], false,
                $"Padded UTF-8 prose {JsonSerializer.Serialize(line)}");
        foreach (string line in new[] { "TCP ready", "TCP Ready", "UDP\tready", "TLS timeout", "net TLS",
                     "[net] login timeout", "[network] login pending", "[net]\tready", "[net] TCP ready", "[net] [tcp] ready" })
        foreach (int padding in new[] { 1, 3 })
            CheckLog(Encoding.UTF8.GetBytes("\n" + line + "\n" + new string('\0', padding)), [line], false,
                $"UTF-8 log label {JsonSerializer.Serialize(line)} with {padding} trailing NULs");
        CheckLog(Encoding.UTF8.GetBytes("\nGpu OOM\n\0"), ["Gpu OOM"], true, "Mixed-case GPU marker takes priority over prose");
        foreach (string line in new[] { "custom plugin failed", "all clear", "system tasks ready", "x y ok", "plugin unloaded",
                     "helldivers2.exe+0x626296", "c0000409", "freeze: thread blocked", "pasta required", "ALAMO041" })
        {
            File.WriteAllBytes(log, Encoding.UTF8.GetBytes("\n" + line + "\n\0"));
            check(CrashTriage.ReadBoundedModloaderEvidence(session.FullName).SequenceEqual([line]),
                $"Padded UTF-8 log line {line}");
        }

        foreach (string text in new[] { "INFO\nGPU OOM\nexiting\n", "exiting\n", "GPU OOM\n", "GPU crash\r\n",
                     "INFO\nGPU OOM\nexiting\r\n", "INFO\nGPU OOM\nexiting\nfinished\n",
                     "A\0B\0C\0D\0E\0\nGPU OOM", "A\0B\0C\0D\0E\0\nGPU OOM\nexiting\n" })
        foreach (int padding in new[] { 0, 1, 3 })
        {
            var bytes = Encoding.UTF8.GetBytes(text + new string('\0', padding));
            CheckLog(bytes, text.Replace("\0", "").Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries),
                text.Contains("GPU"), $"UTF-8 {JsonSerializer.Serialize(text)} with {padding} trailing NULs");
        }
        foreach (int leading in new[] { 1, 2, 3, 511, 512, 513 })
        foreach (int trailing in new[] { 0, 1, 2, 3 })
        {
            string text = new string('\0', leading) + "GPU OOM\nexiting\n" + new string('\0', trailing);
            CheckLog(Encoding.UTF8.GetBytes(text), ["GPU OOM", "exiting"], true,
                $"UTF-8 GPU OOM between {leading} and {trailing} NULs");
        }
        foreach (string text in new[] { "INFO\ngpu oom\nexiting\n", "INFO\ngpu oom\n", "INFO\nexiting\n",
                     "\ngpu:oom\n", "\ngpu=oom\n", "\ngpu:oom\nexiting\n",
                     "\n[gpu] oom\n", "\n[gpu]:oom\n", "\n(gpu) oom\n", "\ngpu [oom]\n",
                     "\ngpu oom\n", "INFO\ngpu:oom\nexiting\n", "INFO\ngpu\toom\nexiting\n" })
        foreach (int leading in new[] { 0, 1, 2, 512 })
        foreach (int trailing in new[] { 1, 2, 3 })
        {
            var bytes = Encoding.UTF8.GetBytes(new string('\0', leading) + text + new string('\0', trailing));
            CheckLog(bytes, text.Split('\n', StringSplitOptions.RemoveEmptyEntries), text.Contains("gpu"),
                $"UTF-8 {JsonSerializer.Serialize(text)} between {leading} and {trailing} NULs");
        }
        foreach (string header in new[] { "INFO\ngpu oom", "INFO\ngpu:oom", "\ngpu oom", "\ngpu:oom",
                     "\n[gpu] oom", "\n[gpu]:oom" })
        foreach (string trailer in new[] { "X", "OK", "Done", "exiting\n" })
        {
            var bytes = Encoding.UTF8.GetBytes(header + "\n\0").Concat(Encoding.Unicode.GetBytes(trailer)).ToArray();
            CheckLog(bytes, (header + "\n" + trailer).Split('\n', StringSplitOptions.RemoveEmptyEntries), true,
                $"UTF-8 evidence {JsonSerializer.Serialize(header)} before padded {trailer.Trim()}");
        }
        foreach (string header in new[] { "A\0B\0C\0D\0E\0", "INFO\0\0", "INFO\0\0\0" })
        foreach (string footer in new[] { "\n\0", "\nexiting\n\0" })
        {
            string text = header + "\ngpu oom" + footer;
            CheckLog(Encoding.UTF8.GetBytes(text), text.Replace("\0", "").Split('\n', StringSplitOptions.RemoveEmptyEntries),
                true, $"UTF-8 with interior padding {JsonSerializer.Serialize(text)}");
        }
        foreach (string header in new[] { "\n\0A\0B\0C\0D\0", "\0\n\0A\0B\0C\0D" })
        foreach (string footer in new[] { "", "\n\0" })
            CheckLog(Encoding.UTF8.GetBytes(header + "\ngpu oom" + footer), ["ABCD", "gpu oom"], true,
                $"UTF-8 follows aligned header {JsonSerializer.Serialize(header + footer)}");
        foreach (var encoding in new[] { new UnicodeEncoding(false, false), new UnicodeEncoding(true, false) })
        foreach (string header in new[] { "上海大学", "上海张大学", "上海大学\n上海大学", "在上海大学", "界界上故故上",
                     "上海为界", "上海张界", "上海为海", "上海为界\n上海为界" })
        foreach (string ending in new[] { "\nOK", "\nX", "\r\nOK\r\n", "\nGPU OOM" })
        {
            string text = header + ending;
            CheckLog(encoding.GetBytes(text), text.Split(['\r', '\n'], StringSplitOptions.RemoveEmptyEntries),
                text.Contains("GPU"), $"Aligned {encoding.WebName} after CJK {JsonSerializer.Serialize(text)}");
        }
        foreach (var encoding in new[] { new UnicodeEncoding(false, false), new UnicodeEncoding(true, false) })
        foreach (string text in new[] { "上海张三丰\nOK", "上海市\n上海市\nOK", "上海张三丰\n", "上海市\n上海市\n",
                     "上海为界\n", "上海为界\r\n", "上海为界\n上海市\nOK",
                     "上海大学\n", "上海大学\r\n", "上海大学\n上海市\nOK",
                     "上海\n", "上海\r\n", "上海\nOK", "上海\nGPU OOM", "上海上海\n",
                     "在上海\n", "在上海\r\n", "在上海\nOK", "在上海\nGPU OOM", "在上海张三丰\n",
                     "上海张三丰\n上海市\nOK", "上海张三丰\nGPU OOM", "ABCDE\nGPU OOM" })
        {
            CheckLog(encoding.GetBytes(text), text.Replace("\r\n", "\n").Split('\n', StringSplitOptions.RemoveEmptyEntries),
                text.Contains("GPU"), $"BOM-less {encoding.WebName} {JsonSerializer.Serialize(text)}");
        }

        void CheckIncident(string line, bool crash) =>
            CheckLog(Encoding.UTF8.GetBytes(line), [line], crash, $"GPU evidence {crash}: {line}");

        CheckIncident("GPU: crash while signed in via Steam was not detected", false);
        CheckIncident("GPU: crash while logged in as a guest count=0", false);
        CheckIncident("GPU: crash while connected to Steam audio device not found", true);
        CheckIncident("GPU: crash while signed in to PlayFab was not detected", false);
        CheckIncident("GPU: crash while signed in via Steam was detected", true);
        CheckIncident("GPU: crash while logged in as a guest count=1", true);
        CheckIncident("GPU: crash while signed in with DRED enabled was not detected", false);
        CheckIncident("GPU: crash while signed in via Steam endpoint was not present", true);
        CheckIncident("GPU: crash while logged in as a guest shader never found", true);
        CheckIncident("GPU: crash while connected to Steam audio device 0 not found", true);
        CheckIncident("GPU: crash while signed in as a guest \"audio.dll\" was not present", true);
        CheckIncident("GPU: crash while signed in via \"Steam\" was not detected", false);
        CheckIncident("GPU: crash while connected to 'Steam' count=0", false);
        CheckIncident("GPU: crash while rendering frame 0 was not found", false);
        CheckIncident("GPU: crash while connected to Steam device 0 was not detected", false);
        CheckIncident("GPU: crash while connected to Steam was not detected; GPU hang detected", true);

        CheckIncident("GPU: during this game session 0 crashes were detected", false);
        CheckIncident("GPU: crash while rendering frame 0 was not detected", false);
        CheckIncident("GPU: crash while loading level 1 count=0", false);
        CheckIncident("GPU: crash while connected to Steam was not detected", false);
        CheckIncident("GPU: crash while logged out count=0", false);
        CheckIncident("GPU: during this game session 1 crash was detected", true);
        CheckIncident("GPU: during this game session at frame 0 crash events=1", true);
        CheckIncident("GPU: crash while rendering frame 0 was detected", true);
        CheckIncident("GPU: crash while loading level 1 count=1", true);
        CheckIncident("GPU: crash while connected to Steam was detected", true);
        CheckIncident("GPU: crash while logged out count=1", true);
        CheckIncident("GPU: crash while logged in dump file not found", true);
        CheckIncident("GPU: crash while connected to Steam was not detected; DRED page fault detected", true);
        CheckIncident("GPU: at frame 0 crash events count=0", false);
        CheckIncident("GPU: crash and page fault events: 0", true);

        CheckIncident("GPU: at frame 0 crash events=1", true);
        CheckIncident("GPU: frame 0 crash count=1", true);
        CheckIncident("GPU: crash while recording was disabled", true);
        CheckIncident("GPU: crash while idle dump file not found", true);
        CheckIncident("GPU: at frame 0 crash events=0", false);
        CheckIncident("GPU: frame 0 crash count=0", false);
        CheckIncident("GPU: crash while recording was not detected", false);
        CheckIncident("GPU: crash while idle was not detected", false);
        CheckIncident("GPU: during this session 0 crash events were detected", false);
        CheckIncident("GPU: crash while recording was disabled; no hangs detected", true);
        CheckIncident("GPU: crash while loading the main menu was not detected", false);
        CheckIncident("GPU: crash while recording dump not found", true);
        CheckIncident("GPU: crash while loading files was not detected", false);
        CheckIncident("GPU hang timeout -- detected while recording was disabled", true);
        CheckIncident("GPU hang timeout -- detected while idle dump file not found", true);
        CheckIncident("GPU hang timeout -- detected while loading files count=0", false);
        CheckIncident("GPU hang monitor: in session 0 errors were detected", false);
        CheckIncident("GPU hang monitor: in session 0 GPU failures were detected", false);
        CheckIncident("GPU: at frame 0 crash errors=1", true);
        CheckIncident("GPU: at frame 0 crash errors=0", false);

        CheckIncident("GPU: at frame 0 crash count=1", true);
        CheckIncident("GPU: crash at 10:30 UTC-0000 count=1", true);
        CheckIncident("GPU: crash at 10:30 AM was not detected", false);
        CheckIncident("GPU: crash on GPU 0 while idle was not detected", false);
        CheckIncident("GPU: at frame 0 crash count=0", false);
        CheckIncident("GPU: crash at 10:30 UTC-0000 count=0", false);
        CheckIncident("GPU: crash at 10:30 AM was detected", true);
        CheckIncident("GPU: crash on GPU 0 while idle was detected", true);
        CheckIncident("GPU: crash while idle was not detected; DRED page fault detected", true);
        CheckIncident("GPU: crash on GPU 0 while dump file not found", true);
        CheckIncident("GPU: crash while the driver was not detected", true);
        CheckIncident("GPU: crash while under load was not detected", false);
        CheckIncident("GPU: at 10:30 UTC-0000 crash count=1", true);
        CheckIncident("GPU: during this session 0 crashes were detected", false);
        CheckIncident("GPU hang monitor reported during this session 0 failures", false);

        CheckIncident("GPU: crash on thread 1 count=0", false);
        CheckIncident("GPU: crash in session 1 was not detected", false);
        CheckIncident("GPU: crash at 10:30 UTC was not detected", false);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled and telemetry disabled was not detected", false);
        CheckIncident("GPU: crash on thread 1 count=1", true);
        CheckIncident("GPU: crash in session 1 was detected", true);
        CheckIncident("GPU: crash at 10:30 UTC was detected", true);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled and telemetry disabled", true);
        CheckIncident("GPU: crash with DRED enabled and dump file not found", true);
        CheckIncident("GPU: crash with DRED enabled and telemetry disabled was not detected; GPU hang detected", true);

        CheckIncident("GPU: crash at frame 0 count=0", false);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled was not detected", false);
        CheckIncident("GPU: crash on GPU 0 with recovery enabled during the current session was not detected", false);
        CheckIncident("GPU: crash on GPU 0 telemetry disabled", true);
        CheckIncident("GPU: crash at frame 0 count=1", true);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled was detected", true);
        CheckIncident("GPU: crash on GPU 0 with recovery enabled during the current session was detected", true);
        CheckIncident("GPU: crash on GPU 0 with telemetry disabled was not detected", false);
        CheckIncident("GPU: crash on GPU 0 driver service disabled", true);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled at frame 0 with validation off during this session count=0", false);
        CheckIncident("GPU hang timeout -- detected at frame 0 count=0", false);
        CheckIncident("GPU hang timeout -- detected on GPU 0 telemetry disabled", true);
        CheckIncident("GPU hang timeout -- detected with DRED enabled on GPU 0", true);
        CheckIncident("GPU hang timeout -- detected with DRED enabled on GPU 0 count=0", false);
        CheckIncident("GPU hang monitor -- detected with login failed", false);
        CheckIncident("GPU: crash at frame 0 with dump file not found", true);
        CheckIncident("GPU: crash on GPU 0 with DRED enabled during this session; no page faults", true);

        CheckIncident("GPU: crash during the current session false", false);
        CheckIncident("GPU: crash on GPU 0 with crash reporting disabled was not detected", false);
        CheckIncident("GPU: crash on GPU 0 with dump file not found", true);
        CheckIncident("GPU: crash during the current session false; page fault detected", true);
        CheckIncident("GPU: crash on GPU 0 with crash reporting disabled was detected", true);
        CheckIncident("GPU: crash with crash reporting disabled was not detected", false);
        CheckIncident("GPU: crash on GPU 0 with crash dump not found", true);
        CheckIncident("GPU hang timeout -- detected during the current session false", false);
        CheckIncident("GPU hang timeout -- detected on GPU 0 with dump file not found", true);
        CheckIncident("GPU hang monitor: no hangs caused by driver.dll or crash.dll on GPU 0 with recovery disabled", false);

        CheckIncident("GPU: crash at frame=0 caused a reset", true);
        CheckIncident("GPU: crash on GPU 0 with recovery disabled", true);
        CheckIncident("GPU: did not detect a crash, a hang, or a page fault on the primary adapter caused a reset", true);
        CheckIncident("GPU: crash at frame=0 was not detected", false);
        CheckIncident("GPU: crash on GPU 0 with recovery disabled was not detected", false);
        CheckIncident("GPU: did not detect a crash, a hang, or a page fault on the primary adapter", false);
        CheckIncident("GPU: did not detect a crash, a hang, or a page fault on the primary adapter caused by the driver", false);
        foreach (string place in new[] { "on the primary adapter", "on GPU 0", "at frame=0" })
        {
            string series = $"GPU: did not detect a crash, a hang, or a page fault {place}";
            CheckIncident(series + " count=0", false);
            CheckIncident(series + " count=1", true);
            CheckIncident(series + " detected=false", false);
            CheckIncident(series + " detected=true", true);
        }
        CheckIncident("GPU hang timeout -- detected at frame=0", true);
        CheckIncident("GPU hang timeout -- detected at frame=0 count=0", false);
        CheckIncident("GPU hang timeout -- detected at exit=0", false);
        CheckIncident("GPU hang timeout -- detected during the current session: 0", false);
        CheckIncident("GPU hang timeout -- detected on GPU 0 with recovery disabled", true);

        CheckIncident("GPU hang monitor configured with a fixed threshold=2 GPU failures", false);
        CheckIncident("GPU: frame limit=60 GPU crash on the primary adapter was not detected", false);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, user login timed out", false);
        CheckIncident("GPU: did not detect a crash, a hang, or a page fault", false);
        CheckIncident("GPU hang monitor configured with a fixed threshold=2 GPU failures; GPU crash detected", true);
        CheckIncident("GPU: frame limit=60 GPU crash on the primary adapter was detected", true);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, GPU recovery timed out", true);
        CheckIncident("GPU: did not detect a crash, a hang, or a page fault; GPU crash detected", true);
        CheckIncident("GPU: did not detect a crash, a page fault caused a reset", true);
        CheckIncident("GPU: crash and page fault on the primary adapter were not detected", false);
        foreach (string place in new[] { "on GPU 0", "on GPU=0", "on GPU:0", "on GPU-0", "on GPU = 0", "at 12:00",
                     "on the primary adapter", "on the secondary GPU", "during the current session" })
        {
            CheckIncident($"GPU: crash {place}", true);
            CheckIncident($"GPU: crash {place} was not detected", false);
            CheckIncident($"GPU: crash {place} was not detected; page fault detected", true);
        }

        CheckIncident("GPU: frame limit=60 GPU crash detected", true);
        CheckIncident("GPU hang monitor configured to allow 0 errors, 1 GPU crash on the primary adapter caused a reset", true);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, GPU recovery failed", true);
        CheckIncident("GPU: did not detect either a crash or a page fault", false);
        CheckIncident("GPU: frame limit=60 GPU crash was not detected", false);
        CheckIncident("GPU hang monitor configured to allow 0 errors, 1 GPU crash on the primary adapter", false);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, user login failed; GPU recovery enabled", false);
        CheckIncident("GPU: did not detect either a crash or a page fault; DXGI_ERROR_DEVICE_HUNG", true);

        CheckIncident("GPU hang monitor reported up to 3 GPU failures per minute", true);
        CheckIncident("GPU hang monitor configured to allow 0 errors, 1 GPU crash caused a reset", true);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, user login failed", false);
        CheckIncident("DRED: page fault threshold of 5 was exceeded", true);
        CheckIncident("GPU: neither a crash nor a page fault was detected", false);
        CheckIncident("GPU hang monitor detected 0 errors, 1 GPU error, user login failed", true);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, user login failed; DXGI_ERROR_DEVICE_HUNG", true);
        CheckIncident("GPU hang monitor reported 1 error, user login failed", true);
        CheckIncident("GPU hang monitor configured to allow 0 errors, 1 GPU crash and 2 timeouts", false);
        CheckIncident("GPU: neither a crash nor a page fault was detected; GPU hang occurred", true);
        CheckIncident("GPU hang monitor detected 0 errors or a failure", true);

        CheckIncident("GPU hang timeout -- detected at game startup: false", false);
        CheckIncident("GPU hang monitor configured to allow 3 GPU errors", false);
        CheckIncident("GPU hang monitor detected 0 GPU errors and 1 GPU failure", true);
        CheckIncident("GPU hang monitor detected 0 GPU timeouts, 1 GPU error", true);
        CheckIncident("GPU hang monitor detected 0 errors then reported the GPU error threshold of 5 was exceeded", true);
        CheckIncident("GPU hang monitor detected 0 errors then reported the DRED page fault threshold of 5 was exceeded", true);
        CheckIncident("GPU hang monitor detected 0 errors then reported the DRED page fault threshold of 5 was not exceeded", false);
        CheckIncident("GPU hang monitor configured to allow 3 GPU errors and reported 1 GPU failure", true);
        CheckIncident("GPU hang monitor configured to allow 3 GPU errors and 1 GPU failure", false);
        CheckIncident("GPU hang recovery enabled, 1 error", false);
        CheckIncident("GPU hang monitor detected 0 errors, 1 error, login failed", false);
        CheckIncident("GPU hang monitor detected 0 errors, 1 GPU error, login failed", true);
        CheckIncident("GPU hang monitor reported 1 error, login failed", true);
        CheckGraphicsMatrix(check);

        foreach (string section in new[] { "DRED", "GPU", "DX12", "D3D12", "DXGI" })
        foreach (string separator in new[] { ":", ": ", " :\t" })
        {
            string header = section + separator;
            CheckIncident(header + "0 page faults", false);
            CheckIncident(header + "1 page fault", true);
            CheckIncident(header + "0 DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string incident in new[] { "OOM", "out of memory", "out of video memory", "device removed" })
        {
            CheckIncident($"GPU: 0 {incident} events", false);
            CheckIncident($"GPU:00 {incident} event", false);
            CheckIncident($"GPU: 2 {incident} events", true);
            CheckIncident($"GPU: 0 {incident} events; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"GPU: adapter=0 {incident} events", true);
        }
        foreach (string setting in new[] { "GPU hang recovery enabled", "GPU hang timeout set to 60 seconds",
                     "GPU hang recovery is disabled", "GPU hang recovery configured", "GPU hang timeout=60s",
                     "GPU hang timeout was set to 30 seconds", "GPU hang monitoring initialized",
                     "GPU hang recovery disabled by default", "GPU hang recovery mode: on", "GPU hang watchdog active",
                     "GPU hang recovery=true", "GPU hang recovery=false", "GPU hang recovery = FALSE adapter=0",
                     "GPU hang monitoring: True", "GPU hang recovery on", "GPU hang recovery=off",
                     "GPU hang recovery=on adapter=0", "GPU hang recovery on adapter 0 is enabled",
                     "GPU hang recovery on device #1 disabled", "GPU hang recovery on adapter=0 configured",
                     "GPU hang watchdog interval=500ms adapter=1", "GPU hang timeout: 1.5 seconds." })
        {
            CheckIncident(setting, false);
            CheckIncident(setting + "; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(setting + "; GPU hang detected", true);
        }
        foreach (string line in new[] { "GPU hang recovery failed", "GPU hang timeout expired",
                     "GPU hang recovery on adapter 0 failed", "GPU hang recovery on device #1 failed",
                     "GPU hang recovery: on adapter 0 failed", "GPU hang timeout 0.5s expired",
                     "GPU hang recovery on GPU 0 timed out", "GPU hang recovery on adapter=0 failed",
                     "GPU hang detected", "GPU:0 hangs; device=0 hung", "GPU: adapter:0 crash" })
            CheckIncident(line, true);
        foreach (string duration in new[] { "60s", "60 seconds", "500ms", "1.5 sec", "30" })
        {
            CheckIncident($"GPU hang timeout {duration}", false);
            CheckIncident($"GPU hang timeout {duration} expired", true);
            CheckIncident($"GPU hang timeout={duration} exceeded", true);
        }
        foreach (string setting in new[] { "GPU hang recovery on adapter 0: enabled", "GPU hang timeout: 60s (default)",
                     "GPU hang timeout=60s on adapter 0", "GPU hang watchdog=on (60000ms)", "GPU hang recovery: disabled",
                     "GPU hang policy [default]", "GPU hang limit 3 per minute", "GPU hang intervals: 500 ms",
                     "GPU hang checks on startup", "GPU hang protection", "GPU hang prevention", "GPU hang thresholds",
                     "GPU hang policies active", "GPU hang recoveries: 0" })
        {
            CheckIncident(setting, false);
            CheckIncident(setting + ", DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(setting + "; GPU hang detected", true);
        }
        foreach (string line in new[] { "GPU hang recovery: on adapter=0 failed", "GPU hang timeout=60s adapter=0 expired",
                     "GPU hang watchdog triggered on adapter 0", "GPU hang timeout timed out", "GPU hang recovery failure",
                     "GPU hang timeout failures: 2", "GPU hang threshold exceeded", "GPU hang monitor unresponsive",
                     "GPU hang watchdog tripped", "GPU hang check aborted", "GPU hang limit elapsed",
                     "DRED hang-timeout timed-out", "adapter=0 hang monitoring failed", "GPU hang recovery: on, DXGI_ERROR_DEVICE_HUNG",
                     "GPU hang", "GPU 0 hang detected", "GPU hang recovery 0 failures, crash",
                     "GPU hang recovery adapter=0 failure", "DX12: hang recovery enabled; adapter removed",
                     "DX12: hang monitoring on; D3D12CreateDevice(adapter, options) failed" })
            CheckIncident(line, true);
        foreach (string outcome in new[] { "failed", "expired", "timed out", "triggered", "exceeded", "aborted" })
        {
            CheckIncident($"GPU hang timeout not {outcome}", false);
            CheckIncident($"GPU hang timeout never {outcome}", false);
            CheckIncident($"GPU hang timeout {outcome}=false", false);
            CheckIncident($"GPU hang timeout {outcome}: 0", false);
            CheckIncident($"GPU hang timeout {outcome}=true", true);
        }
        foreach (string line in new[] { "GPU hang timeout did not expire", "GPU hang watchdog didn't trigger",
                     "GPU hang watchdog hasn't triggered", "GPU hang timeout has not been exceeded",
                     "GPU hang recovery no failures", "GPU hang recovery 0 failures", "GPU hang timeout failures=0",
                     "GPU hang recovery failure not detected", "GPU hang recovery failure detected=false",
                     "GPU hang timeout failure count: 0", "GPU hang timeout expired: false", "GPU hang timeout expired=false adapter=1",
                     "GPU hang watchdog triggered reporting enabled", "GPU hang recovery: on, login failed",
                     "DX12: GPU hang recovery: on; login failed", "GPU hang recovery: on | login failed",
                     "GPU hang timeout: 60s; network timeout expired", "Network hang watchdog triggered" })
            CheckIncident(line, false);

        foreach (string outcome in new[] { "detected", "occurred" })
        {
            CheckIncident($"GPU hang timeout {outcome}=true", true);
            CheckIncident($"GPU hang timeout {outcome} on adapter 0", true);
            CheckIncident($"GPU hang timeout {outcome}=false adapter=0", false);
            CheckIncident($"GPU hang timeout {outcome}: 0", false);
            CheckIncident($"GPU hang timeout not {outcome}", false);
            CheckIncident($"GPU hang timeout has never {outcome}", false);
        }
        foreach (string prefix in new[] { "GPU hang recovery: on", "DX12: GPU hang recovery enabled" })
        foreach (string separator in new[] { ". ", "! ", "? ", "; ", ", ", " | " })
        {
            CheckIncident(prefix + separator + "Login failed.", false);
            CheckIncident(prefix + separator + "DXGI_ERROR_DEVICE_REMOVED", true);
        }
        foreach (string count in new[] { "0", "00", "no", "zero" })
        {
            CheckIncident($"GPU hang recovery: {count} failures", false);
            CheckIncident($"GPU hang recovery: {count} failures detected", false);
            CheckIncident($"GPU hang recovery: {count} failures; GPU hang detected", true);
        }
        foreach (string line in new[] { "GPU hang recovery: 1 failure", "GPU hang recovery: 2 failures detected",
                     "GPU hang recovery: adapter: 0 failure", "GPU hang timeout=0.5s adapter=0 expired",
                     "DX12: GPU hang recovery enabled; CreateCommittedResource failed (0x80004005)",
                     "DX12: GPU hang recovery enabled. CreatePlacedResource(heap, desc) failed",
                     "DX12: GPU hang recovery enabled; Present failed", "D3D12: hang timeout=30s, CreateGraphicsPipelineState failed" })
            CheckIncident(line, true);
        foreach (string line in new[] { "GPU hang recovery: 0 failures were detected",
                     "DX12: GPU hang recovery enabled; CreateCommittedResource failed=false",
                     "DX12: GPU hang recovery enabled; CreateCommittedResource succeeded; login failed",
                     "GPU hang recovery: on. Network timeout expired.", "GPU hang timeout: 0.5s (default)" })
            CheckIncident(line, false);

        foreach (string monitor in new[] { "GPU hang watchdog", "GPU hang monitor" })
        {
            foreach (string absent in new[] { "no hangs", "0 hangs", "zero GPU hangs", "00 page faults", "no failures",
                         "no device removed errors", "0 out of memory events" })
            {
                CheckIncident($"{monitor} detected {absent}", false);
                CheckIncident($"{monitor}: {absent} detected", false);
                CheckIncident($"{monitor} detected {absent}; DXGI_ERROR_DEVICE_HUNG", true);
            }
            CheckIncident($"{monitor} detected 2 hangs", true);
            CheckIncident($"{monitor} detected 0 failures, crash", true);
            CheckIncident($"{monitor} detected 0 DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"{monitor} detected no hangs, GPU crash detected", true);
            CheckIncident($"{monitor} triggered; {monitor} detected 0 hangs", true);
        }
        foreach (string field in new[] { "adapter.id=0", "gpu.adapter.id=1", "adapter_0.queue.index=0" })
        {
            CheckIncident($"GPU hang timeout=60s {field} expired", true);
            CheckIncident($"GPU hang timeout=0.5s {field} expired=false", false);
            CheckIncident($"GPU hang recovery {field} failed", true);
            CheckIncident($"GPU hang recovery {field} enabled. Login failed.", false);
        }
        foreach (string call in new[] { "CreateCommandAllocator", "CreateRootSignature" })
        {
            string prefix = $"DX12: GPU hang recovery enabled; {call}";
            CheckIncident(prefix + " failed", true);
            CheckIncident(prefix + "(device, options) failed (0x80004005)", true);
            CheckIncident(prefix + " failed=false", false);
            CheckIncident(prefix + " succeeded; login failed", false);
        }

        foreach (string result in new[] { "errors", "failures", "timeouts", "issues", "problems",
                     "hangs or failures", "errors and hangs", "hangs and failures", "failures, hangs, or timeouts" })
        {
            CheckIncident($"GPU hang watchdog: no {result} detected", false);
            CheckIncident($"GPU hang monitor: 0 {result} were detected", false);
            CheckIncident($"GPU hang monitor detected no {result}", false);
            CheckIncident($"GPU hang monitor detected zero {result}; GPU crash detected", true);
            CheckIncident($"GPU hang monitor: {result} were not detected", false);
            CheckIncident($"GPU hang monitor: {result} count=0", false);
            CheckIncident($"GPU hang monitor: {result}: none", false);
            CheckIncident($"GPU hang monitor detected {result}: 0", false);
        }
        foreach (string verb in new[] { "detected", "found", "observed", "reported", "recorded", "saw" })
        {
            CheckIncident($"GPU hang monitor {verb} no failures or hangs", false);
            CheckIncident($"GPU hang monitor {verb} 0 errors and failures", false);
            CheckIncident($"GPU hang monitor {verb} 1 failure", true);
        }
        foreach (string line in new[] { "GPU hang watchdog without errors or failures", "GPU hang monitor: failures: false",
                     "GPU hang monitor: errors=0 failures=0", "GPU hang timeout=0; GPU hang watchdog detected no errors" })
            CheckIncident(line, false);
        foreach (string line in new[] { "GPU hang monitor detected no errors, crash", "GPU hang recovery failure, errors: 0",
                     "GPU hang monitor detected no hangs or failures; DXGI_ERROR_DEVICE_RESET",
                     "GPU hang recovery: no errors and GPU crash detected", "GPU hang timeout=0 adapter=0 expired",
                     "GPU hang timeout detected without errors", "GPU hang monitor: no errors and DRED page fault detected" })
            CheckIncident(line, true);

        foreach (string call in new[] { "CreateSwapChainForHwnd", "CreateSwapChainForCoreWindow", "CreateSwapChainForComposition",
                     "CreateCommittedResource", "CreatePlacedResource1", "CreateReservedResource", "CreateGraphicsPipelineState",
                     "CreateComputePipelineState", "EnumAdapters1", "MakeWindowAssociation", "GetDeviceRemovedReason",
                     "Map", "Signal", "OpenSharedHandle", "CheckFeatureSupport", "CreateShaderResourceView", "ResizeBuffers1" })
        {
            string prefix = $"DXGI: GPU hang recovery enabled; {call}";
            CheckIncident(prefix + " failed", true);
            CheckIncident(prefix + "(device, options) failed (0x80004005)", true);
            CheckIncident(prefix + " failed=false", false);
            CheckIncident(prefix + " succeeded; login failed", false);
        }
        foreach (string separator in new[] { "; ", ", ", " | " })
        {
            CheckIncident($"DXGI: GPU hang recovery enabled{separator}swapchain creation failed", true);
            CheckIncident($"D3D12: hang watchdog=on{separator}buffer map failed", true);
            CheckIncident($"DX12: hang timeout=60s{separator}texture upload failed", true);
            CheckIncident($"DXGI: GPU hang recovery enabled{separator}swapchain creation failed=false", false);
            CheckIncident($"DXGI: GPU hang recovery enabled{separator}account creation failed", false);
            CheckIncident($"DXGI: GPU hang recovery enabled{separator}buffer map succeeded; login failed", false);
        }

        foreach (string verb in new[] { "found", "detected", "observed", "reported", "recorded", "saw" })
        {
            string prefix = $"GPU hang monitor {verb} no issues";
            CheckIncident(prefix + " and GPU crashes were recorded", true);
            CheckIncident(prefix + " and DRED page faults were detected", true);
            CheckIncident(prefix + " and GPU crashes were not recorded", false);
            CheckIncident(prefix + " and GPU crashes were recorded count=0", false);
            CheckIncident(prefix + " and failures", false);
            CheckIncident(prefix + " or hangs", false);
        }
        CheckIncident("GPU hang monitor found no hangs and GPU crashes were recorded", true);
        CheckIncident("GPU hang monitor: no issues and hangs were detected", false);
        CheckIncident("GPU hang monitor found no issues, hangs, or failures", false);
        foreach (string method in new[] { "ExecuteLogin", "MapDownload", "SignalR", "UnmapDrive", "Presentation",
                     "ResizePhoto", "CheckFeatureSupportLogin", "OpenSharedHandleDownload", "CreateDeviceLogin",
                     "EnumAdaptersCache", "CreateCommandAllocatorBackup", "ExecuteCommandListsDownload" })
        {
            CheckIncident($"DXGI: GPU hang recovery enabled; {method} failed", false);
            CheckIncident($"DX12: hang recovery enabled, {method}(user) failed; DXGI_ERROR_DEVICE_REMOVED", true);
        }
        foreach (string method in new[] { "ExecuteCommandLists", "ExecuteIndirect", "ExecuteBundle", "ExecuteMetaCommand",
                     "Map", "Unmap", "Signal", "Present1", "ResizeBuffers1", "ResizeTarget", "OpenSharedHandleByName",
                     "EnumAdapterByGpuPreference", "CreateCommandQueue1", "CreateCommandSignature", "CreatePipelineLibrary" })
            CheckIncident($"DXGI: GPU hang recovery enabled; {method} failed", true);

        foreach (string separator in new[] { ", ", ",", ",\t", " " })
        foreach (string counter in new[] { "errors=0", "errors=2", "timeouts=0", "adapter.id=0" })
        {
            CheckIncident($"GPU hang recovery {counter}{separator}failures=1", true);
            CheckIncident($"GPU hang recovery failures=1{separator}{counter}", true);
            CheckIncident($"GPU hang recovery {counter}{separator}failures=0", false);
        }
        CheckIncident("GPU hang recovery errors=0, timeouts=0, failures=2", true);
        CheckIncident("GPU hang recovery errors=0, failures: 1", true);
        CheckIncident("GPU hang recovery errors=0, failures: 0", false);
        CheckIncident("GPU hang recovery errors=0, login failed", false);
        CheckIncident("GPU hang recovery errors=0, login failures=1", false);
        CheckIncident("GPU hang recovery errors=0, login=failed", false);

        foreach (string verb in new[] { "found", "detected", "observed", "reported", "recorded", "saw" })
        foreach (string join in new[] { ", and ", " and ", ", or ", " or " })
        {
            string report = $"GPU hang monitor {verb} no issues, hangs{join}failures";
            CheckIncident(report, false);
            CheckIncident(report + "; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"GPU hang monitor {verb} 0 errors, timeouts, hangs{join}failures", false);
        }
        CheckIncident("GPU hang monitor found no issues, hangs, and GPU crashes were recorded", true);
        CheckIncident("GPU hang monitor found no issues, hangs, and failures count=2", true);
        CheckIncident("GPU hang monitor found no issues, GPU crash detected", true);

        foreach (string separator in new[] { ", ", ",", ",\t" })
        foreach (string failure in new[] { "1 failure", "2 failures", "01 failure" })
        {
            CheckIncident($"GPU hang monitor detected 0 errors{separator}{failure}", true);
            CheckIncident($"GPU hang monitor detected {failure}{separator}0 errors", true);
            CheckIncident($"GPU hang recovery 0 errors{separator}2 timeouts{separator}{failure}", true);
            CheckIncident($"GPU hang recovery errors=0{separator}0 timeouts{separator}{failure}", true);
        }
        foreach (string tail in new[] { "0 failures", "00 failures", "1 login failure", "1 failure not detected",
                     "1 download failed", "1 error, login failed" })
            CheckIncident($"GPU hang monitor detected 0 errors, {tail}", false);

        foreach (string join in new[] { ", and ", ", or ", ", but ", ",\tAND\t", "; " })
        {
            const string monitor = "GPU hang monitor detected 0 errors";
            CheckIncident(monitor + join + "1 failure", true);
            CheckIncident(monitor + ", 0 timeouts" + join + "1 failure", true);
            CheckIncident(monitor + ", 2 timeouts" + join + "1 failure", true);
            CheckIncident(monitor + ", 0 timeouts" + join + "failures=1", true);
            CheckIncident(monitor + join + "2 timeouts, failures: 1", true);
            CheckIncident(monitor + join + "0 timeouts, 2 failures", true);
            CheckIncident(monitor + join + "0 failures", false);
            CheckIncident(monitor + join + "failures=0", false);
            CheckIncident(monitor + join + "1 failure not detected", false);
            CheckIncident(monitor + join + "login failed", false);
        }
        CheckIncident("GPU hang monitor detected 0 errors, 2 timeouts and 1 failure", true);
        CheckIncident("GPU hang recovery: 0 errors, 2 timeouts but 1 failure", true);
        CheckIncident("GPU hang monitor detected nothing, crash", true);
        CheckIncident("GPU hang monitor detected nothing, but 1 failure", true);
        foreach (string outcome in new[] { "failed", "timed out", "expired" })
        {
            CheckIncident($"GPU hang monitor detected 0 errors, and {outcome}", true);
            CheckIncident($"GPU hang monitor detected 0 errors, but {outcome}=false", false);
            CheckIncident($"GPU hang monitor detected 0 errors, and never {outcome}", false);
        }

        foreach (string verb in new[] { "detected", "found", "observed", "reported", "recorded", "saw" })
        {
            string watchdog = $"GPU hang watchdog {verb}";
            CheckIncident(watchdog + " neither errors nor hangs", false);
            CheckIncident(watchdog + " neither crashes nor faults", false);
            CheckIncident(watchdog + " neither hangs nor timeouts", false);
            CheckIncident(watchdog + " neither errors nor hangs, but 1 failure", true);
            CheckIncident(watchdog + " neither errors nor hangs; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(watchdog + " neither errors nor hangs and GPU crashes were recorded", true);
        }
        foreach (string result in new[] { "did not detect any errors or hangs", "did not detect either crashes or faults",
                     "didn't find any hangs", "never observed either failures or hangs", "has not detected any hangs",
                     "did not see a crash", "reported neither errors, hangs, nor failures", "detected nothing",
                     "nothing was detected" })
        {
            CheckIncident("GPU hang monitor " + result, false);
            CheckIncident("GPU hang monitor " + result + "; GPU crash detected", true);
        }

        foreach (string join in new[] { " then ", ", then ", ",\tTHEN\t", ", and then ", ", but then ",
                     "\tTHEN\t", "  then  ", " and then ", " but then ", " and ", " but " })
        {
            string monitor = "GPU hang monitor detected 0 errors" + join;
            CheckIncident(monitor + "timed out", true);
            CheckIncident(monitor + "failed", true);
            CheckIncident(monitor + "1 failure", true);
            CheckIncident(monitor + "failures=0", false);
            CheckIncident(monitor + "timed out=false", false);
            CheckIncident(monitor + "never timed out", false);
            CheckIncident("GPU hang recovery errors=0, timeouts=0" + join + "expired", true);
            foreach (string tail in new[] { "login failed", "the network timed out", "1 login failure", "0 failures" })
                CheckIncident(monitor + tail, false);
            CheckIncident(monitor + "login failed; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident("DX12: hang recovery enabled" + join + "the network timed out", false);
        }
        CheckIncident("GPU hang monitor detected 0 errors then 2 timeouts, failures=1", true);
        CheckIncident("GPU hang monitor detected 0 errors then the network timed out; GPU crash detected", true);

        const string recovery = "GPU hang recovery started ";
        foreach (string continuation in new[] { "but eventually failed", "and was aborted", "and was eventually aborted",
                     "but it failed", "then it suddenly became unresponsive", "and has unexpectedly been aborted",
                     "but later timed out", "and then got aborted", "but it had already expired" })
            CheckIncident(recovery + continuation, true);
        foreach (string continuation in new[] { "and was not aborted", "and did not fail", "but it never failed",
                     "but eventually login failed", "and then the network timed out", "and was aborted=false" })
            CheckIncident(recovery + continuation, false);
        CheckIncident("GPU hang recovery enabled, then login failed", false);
        CheckIncident("GPU hang monitor started then the network timed out", false);
        CheckIncident("GPU hang watchdog ready and auth failed", false);

        const string reportPrefix = "GPU hang monitor detected 0 errors";
        foreach (string join in new[] { " then ", ", then ", " and ", " but then " })
        foreach (string verb in new[] { "detected", "found", "observed", "recorded", "reported", "saw" })
        {
            string prefix = reportPrefix + join;
            CheckIncident(prefix + verb + " 1 failure", true);
            CheckIncident(prefix + verb + " a failure", true);
            CheckIncident(prefix + "later " + verb + " one failure", true);
            CheckIncident(prefix + verb + " a login failure", false);
            CheckIncident(prefix + verb + " failures: 0 and login failed", false);
            CheckIncident(prefix + "later " + verb + " failures=1", true);
            CheckIncident(prefix + verb + " 0 timeouts and 1 failure", true);
            CheckIncident(prefix + verb + " 2 timeouts and subsequently reported failures=1", true);
            CheckIncident(prefix + verb + " 0 failures", false);
            CheckIncident(prefix + verb + " failures=0", false);
            CheckIncident(prefix + verb + " 1 login failure", false);
        }
        CheckIncident(reportPrefix + " and has reported failures=1", true);
        CheckIncident(reportPrefix + " then detected 0 timeouts and 0 failures", false);
        CheckIncident(reportPrefix + " then detected 0 timeouts and login failed", false);
        CheckIncident(reportPrefix + " then observed 2 timeouts and reported a failure", true);
        CheckIncident(reportPrefix + " then reported a failure not detected", false);
        foreach (string field in new[] { "failures: 0", "failures=0", "failures:\t00", "failures: none" })
        {
            string report = reportPrefix + " then reported " + field;
            CheckIncident(report + " but the network timed out", false);
            CheckIncident(report + " then auth failed", false);
            CheckIncident(report + " and then timed out", true);
            CheckIncident(report + " and login failed; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident(reportPrefix + " then reported failures: 1 and login failed", true);
        CheckIncident(reportPrefix + " then reported failures: 0.5 and login failed", true);

        foreach (string verb in new[] { "detected", "reported", "found", "observed", "recorded", "saw" })
        {
            string report = reportPrefix + " then " + verb + " ";
            CheckIncident(report + "a failure-free session", false);
            CheckIncident(report + "a failure-free session; GPU crash detected", true);
            CheckIncident(report + "a failure on adapter 1", true);
            CheckIncident(report + "failures: 0 on adapter 1", false);
            CheckIncident(report + "failures: 1 on adapter 1", true);
            foreach (string tail in new[] { "", ", 0 failures", " on adapter 1" })
            {
                CheckIncident(report + "1 timeout" + tail, true);
                CheckIncident(report + "2 timeouts" + tail, true);
                CheckIncident(report + "0 timeouts" + tail, false);
                CheckIncident(report + "1 login timeout" + tail, false);
            }
        }
        foreach (string field in new[] { "failures: 0", "failures=0", "failures: none", "timeouts: 00" })
        {
            string report = reportPrefix + " then reported " + field;
            CheckIncident(report + " during this session", false);
            CheckIncident(report + " on adapter 1; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang monitor detected a failure-free session", false);
        CheckIncident("GPU hang recovery was failure-free", false);
        CheckIncident("GPU hang monitor detected a timeout-free session", false);
        CheckIncident("GPU hang monitor detected an error-free session", false);
        CheckIncident("GPU hang monitor timeout=60s", false);
        CheckIncident("GPU hang monitor on adapter 1 timeout=60s", false);
        CheckIncident("GPU hang monitor adapter=2 timeout: 60 seconds", false);
        CheckIncident("GPU hang monitor: 1 timeout", true);
        CheckIncident(reportPrefix + " then reported a timeout", true);
        CheckIncident(reportPrefix + " then reported timeouts=1", true);
        CheckIncident(reportPrefix + " then reported 1 timeout not detected", false);
        CheckIncident(reportPrefix + " then reported 1 timeout not detected; GPU crash detected", true);

        foreach (string setting in new[] { "monitor configured with a timeout of 60 seconds",
                     "watchdog using a timeout of 30s", "recovery has a timeout of 10s",
                     "monitor set a timeout", "monitor with one timeout", "monitor: a timeout of 30s",
                     "monitor: one timeout set to 10", "monitor: a timeout 500ms", "monitor: timeout=60s",
                     "monitor: timeout: 60s", "monitor: timeout=60" })
        {
            CheckIncident("GPU hang " + setting, false);
            CheckIncident("GPU hang " + setting + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang monitor detected a timeout", true);
        CheckIncident("GPU hang monitor reported one timeout", true);
        CheckIncident("GPU hang recovery error count=1", true);
        CheckIncident("GPU hang recovery errors=1", true);
        CheckIncident("GPU hang recovery errors=1, failures=0; DXGI_ERROR_DEVICE_HUNG", true);
        CheckIncident("GPU hang recovery reported errors=1, failures=0", true);
        CheckIncident("GPU hang monitor detected 0 errors, errors=1", true);
        foreach (string noun in new[] { "timeout", "timeouts", "error", "errors" })
        foreach (string field in new[] { " count=", " total: ", " events=", " (count=" })
        {
            string counter = "GPU hang monitor: " + noun + field;
            string end = field.Contains('(') ? ")" : "";
            CheckIncident(counter + "1" + end, true);
            CheckIncident(counter + "0" + end, false);
        }
        foreach (string result in new[] { "1 error", "2 errors", "an error", "one error", "errors=1",
                     "errors: 1", "error count=1", "timeout count=1" })
        foreach (string tail in new[] { "", ", 0 failures" })
        {
            CheckIncident(reportPrefix + " then detected " + result + tail, true);
            CheckIncident(reportPrefix + " then reported " + result + tail, true);
            CheckIncident("GPU hang monitor: " + result + tail, true);
        }
        foreach (string result in new[] { "0 errors", "no errors", "errors=0", "error count=0", "an error-free session",
                     "1 login error", "error count=0.5", "timeout count=0.5" })
            CheckIncident(reportPrefix + " then reported " + result, false);

        foreach (string state in new[] { "enabled", "disabled", "configured", "initialized", "active", "ready" })
        {
            string feature = "GPU hang recovery " + state + " and ";
            CheckIncident(feature + "a failure to log in was reported", false);
            CheckIncident(feature + "a failure was reported", false);
            CheckIncident(feature + "1 error", false);
            CheckIncident(feature + "failed", true);
            CheckIncident(feature + "reported 1 error", true);
        }
        CheckIncident("GPU hang monitor detected 0 errors and 1 failure", true);
        CheckIncident("GPU hang monitor: 0 errors and a failure", true);
        CheckIncident("GPU hang monitor: 0 errors and a timeout", true);
        CheckIncident("GPU hang recovery started and was aborted", true);
        foreach (string action in new[] { "log in", "sign in", "authenticate", "connect", "reach", "resolve",
                     "upload", "download", "sync", "fetch", "send" })
            CheckIncident(reportPrefix + " and a failure to " + action + " was reported", false);
        CheckIncident(reportPrefix + " and a failure was reported", false);
        CheckIncident(reportPrefix + " and a failure on the server was reported", false);
        CheckIncident("GPU hang monitor detected a failure to log in", false);
        CheckIncident("GPU hang monitor detected a failure to log in; GPU crash detected", true);
        CheckIncident(reportPrefix + " and a failure to recover the GPU", true);

        foreach (string index in new[] { "adapter 0", "adapter=0", "adapter: 1", "device #2", "GPU 0", "queue-3" })
        {
            string monitor = $"GPU hang monitor on {index} detected 0 errors and ";
            CheckIncident(monitor + "1 failure", true);
            CheckIncident(monitor + "a timeout", true);
            CheckIncident(monitor + "0 failures", false);
            CheckIncident(monitor + "login failed", false);
            string feature = $"GPU hang recovery enabled on {index} and ";
            CheckIncident(feature + "a timeout occurred during login", false);
            CheckIncident(feature + "1 error", false);
            CheckIncident(feature + "reported a timeout", true);
            CheckIncident(feature + "failed", true);
        }
        CheckIncident("GPU hang recovery enabled and a timeout occurred during login", false);
        CheckIncident("GPU hang monitor enabled on adapter 0 detected 0 errors and 1 failure", true);
        CheckIncident("GPU hang monitor detected 0 errors, adapter=0, failures=1", true);
        CheckIncident("GPU hang monitor detected 0 errors, adapter=0, failures=0", false);
        foreach (string empty in new[] { "detected 0 errors", "reported no errors", "found zero errors",
                     "observed none errors", "reported errors=0" })
        foreach (string location in new[] { "", " on adapter 0", " for GPU #1", " at device=2", " in queue-3" })
        {
            string monitor = $"GPU hang monitor {empty}{location} and ";
            CheckIncident(monitor + "1 failure on adapter 1", true);
            CheckIncident(monitor + "0 failures on adapter 1", false);
            CheckIncident(monitor + "login failed", false);
        }
        CheckIncident("GPU hang monitor reported no errors and 1 failure", true);
        CheckIncident("GPU hang monitor: 0 errors on adapter 0 were detected", false);
        CheckIncident("GPU hang monitor: 2 issues on adapter 0 and 1 failure", true);
        foreach (string location in new[] { "on GPU 0", "for adapter #1", "at device=2", "on card-3" })
        {
            CheckIncident($"No crashes {location}, but 1 page fault was detected", true);
            CheckIncident($"No crashes {location} were detected, but 1 page fault was reported", true);
            CheckIncident($"No crashes {location}, and no page faults were detected", false);
            CheckIncident($"No crashes {location} were detected", false);
            string neither = $"Neither crashes {location} nor page faults on GPU 1 were detected";
            CheckIncident(neither, false);
            CheckIncident(neither + ", but a hang was reported", true);
            CheckIncident($"No crashes {location} or page faults on GPU 1 were reported", false);
            CheckIncident($"No crashes {location} and page faults on GPU 1 were detected", false);
            CheckIncident($"No crashes {location} and a page fault on GPU 1 was detected", true);
            CheckIncident($"GPU hang watchdog detected neither errors {location} nor failures on GPU 1", false);
        }
        CheckIncident("Neither crashes on GPU 0 nor page faults were detected, but a hang occurred", true);
        CheckIncident("Neither crashes on GPU 0, hangs on GPU 1, nor page faults on GPU 2 were detected", false);
        CheckIncident("Neither crashes on GPU 0 nor hangs in queue 1 were detected, but a page fault occurred", true);
        CheckIncident("Neither crashes in queue 1 nor hangs on GPU 0 were detected, but a page fault occurred", true);
        CheckIncident("GPU: crashes on GPU 0 or page faults on GPU 1 were not detected", false);
        CheckIncident("GPU: crash on GPU 0 detected, page faults on GPU 1 were not detected", true);
        foreach (string field in new[] { "errors=0", "failures=0", "errors: 0", "failures: 0", "timeouts=0",
                     "crashes=0", "page_faults=0", "faults=false", "fault count=0", "errors count: 0",
                     "page faults on GPU 1 (count=0)", "hangs on GPU 1 were detected count=0" })
        {
            CheckIncident("GPU: " + field, false);
            foreach (string join in new[] { " and ", ", and ", ", " })
            {
                CheckIncident("DXGI_ERROR_DEVICE_HUNG on GPU 0" + join + field, true);
                CheckIncident("GPU crash" + join + field, true);
            }
        }
        CheckIncident("GPU: OOM and failures: 0", true);
        CheckIncident("GPU: crash or page fault count=0", true);
        CheckIncident("GPU: crash and fault detected=false", true);
        CheckIncident("GPU: crash and errors on adapter 1: 0", true);
        foreach (string join in new[] { ", or ", ", and ", " or ", " and ", ", " })
        {
            string list = "GPU: crashes on GPU 0, hangs on GPU 1" + join + "page faults on GPU 2";
            CheckIncident(list + " were not detected", false);
            CheckIncident(list + " were never observed", false);
            CheckIncident(list + " were detected", true);
            CheckIncident(list + " were not detected; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(list + " count=0", true);
        }
        foreach (string suffix in new[] { ": none", ": 0", " not found" })
        {
            CheckIncident("GPU: crash or page fault" + suffix, false);
            CheckIncident("GPU: crash, hang, or page fault" + suffix, false);
            CheckIncident("GPU: crashes on GPU 0 and faults on GPU 1" + suffix, false);
        }
        CheckIncident("GPU: crash and errors were not detected", false);
        CheckIncident("GPU: crash, errors were not detected", false);
        foreach (string first in new[] { "1 crash", "02 crashes", "one hang", "1 page fault", "2 GPU crashes",
                     "detected 1 fatal crash", "reported 2 critical GPU crashes", "one severe page fault",
                     "observed 1 GPU fatal page fault", "1 unrecoverable hang" })
        foreach (string status in new[] { ": 0", " - none", ", none", " were not detected" })
            CheckIncident($"GPU: {first} on GPU 0 and page faults on GPU 1{status}", true);
        CheckIncident("GPU: detected 0 fatal crashes on GPU 0 and page faults on GPU 1 - none", false);
        CheckIncident("GPU 1 fatal crashes and page faults, none", false);
        CheckIncident("GPU: no fatal crashes on GPU 0, but 1 page fault was detected", true);
        CheckIncident("GPU: 0 crashes on GPU 0 and page faults on GPU 1: 0", false);
        CheckIncident("GPU 1 crashes and page faults: 0", false);
        CheckIncident("GPU: crash and errors - none", true);
        CheckIncident("GPU: crash, hang, or page fault - 1", true);
        CheckIncident("GPU: crash, hang, or page fault - 0.5", true);
        foreach (string suffix in new[] { " - none", " - 0", "\t-\tfalse", ", none", ",0", ",\tfalse" })
        {
            CheckIncident("GPU: crash, hang, or page fault" + suffix, false);
            CheckIncident("GPU: crashes on GPU 0 and faults on GPU 1" + suffix, false);
            CheckIncident("GPU: crash, hang, or page fault" + suffix + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string suffix in new[] { ", 1", ", 0.5", ", no dump available", ", none of the above" })
            CheckIncident("GPU: crash, hang, or page fault" + suffix, true);
        CheckIncident("GPU: crash and errors, none", true);
        CheckIncident("GPU: crash, errors, or page fault, none", false);
        CheckIncident("GPU: crash, errors, or page fault: none", false);
        CheckIncident("GPU: detected 1 fatal crash on GPU 0, hangs on GPU 1, or page faults on GPU 2, none", true);
        foreach (string join in new[] { " and ", ", and " })
        {
            string first = "GPU: no crash on GPU 0" + join;
            CheckIncident(first + "a fatal page fault on GPU 1 caused a reset", true);
            CheckIncident(first + "a severe page fault on GPU 1", true);
            CheckIncident(first + "an unrecoverable hang on GPU 1", true);
            CheckIncident(first + "one crash on GPU 1", true);
            CheckIncident(first + "2 hangs on GPU 1", true);
            CheckIncident(first + "a fatal page fault on GPU 1 was not detected", false);
            CheckIncident(first + "fatal page fault on GPU 1 has caused a reset", true);
            CheckIncident(first + "fatal page faults on GPU 1 have triggered recovery", true);
            CheckIncident(first + "fatal page fault on GPU 1 had already forced a restart", true);
            CheckIncident(first + "fatal page fault on GPU 1 has not caused a reset", false);
            CheckIncident(first + "no hangs on GPU 1", false);
            CheckIncident("GPU hang monitor detected no hangs" + join + "an error", true);
        }
        foreach (string impact in new[] { "caused a reset", "triggered recovery", "forced a restart", "produced a dump",
                     "resulted in a reset", "led to a crash", "crashed the driver", "hung the queue", "reset the device",
                     "terminated the game", "killed the process", "aborted the frame", "exceeded the limit", "expired",
                     "timed out", "tripped the watchdog", "corrupted memory", "stalled rendering", "blocked the queue" })
        foreach (string join in new[] { " and ", " or " })
            CheckIncident("GPU: no crash" + join + "fatal page fault on GPU 1 " + impact, true);

        foreach (string attribution in new[] { "caused by the driver", "triggered by a shader", "produced by the GPU" })
        {
            string summary = $"no crashes or hangs {attribution} were detected";
            CheckIncident("GPU: " + summary, false);
            CheckIncident("GPU hang monitor: " + summary, false);
            CheckIncident("GPU: " + summary + "; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident("GPU: " + summary + ", but a page fault caused a reset", true);
        }
        CheckIncident("GPU: no crashes or hangs have been caused by the driver", false);
        foreach (string driver in new[] { "nvlddmkm.sys", "the amdkmdag.sys driver", "vendor-gpu.31.0.1.dll",
                     "GPU #0", "GPU#1", "adapter #12", "device=#2", "\"nvlddmkm.sys\"", "'amdkmdag.sys'",
                     "the \"vendor display.31.0.dll\" driver", "\"C:\\Program Files\\GPU\\display.sys\"" })
        {
            string summary = $"GPU hang monitor: no hangs caused by {driver} were detected";
            CheckIncident(summary, false);
            CheckIncident(summary + "; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(summary + ", but a GPU crash occurred", true);
            CheckIncident($"GPU hang monitor: no crashes or hangs triggered by {driver} have been detected", false);
        }
        CheckIncident("GPU hang monitor: no hangs caused by nvlddmkm.sys. GPU crash detected", true);
        CheckIncident("No hangs caused by GPU #0 were detected; page fault on adapter 1", true);
        foreach (string hardware in new[] { "\"GPU #0\"", "'GPU#1'", "\"GPU 2\"", "'adapter #12'", "\"device=#2\"",
                     "\"GPU\"", "\"GPU #0 (primary)\"" })
        {
            string attribution = $"No hangs caused by {hardware} were detected";
            CheckIncident(attribution, false);
            CheckIncident(attribution + "; page fault on adapter 1", true);
            CheckIncident(attribution + "; no page fault on adapter 1", false);
            CheckIncident($"GPU hang monitor: {attribution}", false);
            CheckIncident($"No hangs were caused by {hardware}; page fault on adapter 1", true);
        }
        foreach (string file in new[] { "crash.dll", "hang.sys", "page-fault.1.dll", "'crash.dll'",
                     @"C:\Drivers\crash.dll", "/lib/gpu/hang.so.1",
                     "the \"GPU crash.dll\" driver", "\"C:\\Drivers\\hang.sys\"" })
        {
            string summary = $"GPU hang monitor: no hangs were caused by {file}";
            CheckIncident(summary, false);
            CheckIncident(summary + ".", false);
            CheckIncident(summary + "; GPU crash detected", true);
            CheckIncident(summary + " and a page fault occurred", true);
            CheckIncident($"GPU hang monitor: no crashes or hangs have been triggered by {file}", false);
            CheckIncident($"GPU hang monitor: no hangs caused by {file} were detected", false);
        }
        CheckIncident("No hangs caused by \"GPU #0.dll\" were detected; page fault on adapter 1", false);
        CheckIncident("No hangs were caused by crash.dll -- \"DXGI_ERROR_DEVICE_HUNG\"", true);
        foreach (string separator in new[] { " -- ", "\t--\t", " - ", " — ", "; ", " | ", ", ", " and ", " but " })
        {
            string first = "No hangs were caused by driver.dll" + separator;
            CheckIncident(first + "dxgi.dll failed to create swap chain", true);
            CheckIncident(first + "\"dxgi.dll\" failed to create swap chain", true);
            CheckIncident(first + "login failed", false);
        }
        foreach (string files in new[] { "driver.dll or crash.dll", "crash.dll or driver.dll",
                     "driver.dll and hang.sys", "driver.dll nor 'crash.dll'", "driver.dll, crash.dll",
                     "driver.dll, hang.sys, or crash.dll", @"C:\GPU\driver.dll or /lib/gpu/hang.so.1",
                     "\"display driver.dll\" or \"GPU crash.dll\"" })
        {
            CheckIncident($"GPU hang monitor: no hangs were caused by {files}", false);
            CheckIncident($"GPU hang monitor: no hangs caused by {files} were detected", false);
            CheckIncident($"GPU hang monitor: no hangs caused by {files} were detected; GPU crash detected", true);
            CheckIncident($"No hangs were caused by {files} -- dxgi.dll failed", true);
        }
        foreach (string source in new[] { "the AMD Radeon graphics driver", "the vendor-specific Windows display driver",
                     "the latest available version of the discrete graphics adapter driver",
                     "the installed GPU #0 display driver on this machine" })
        {
            string summary = $"GPU hang monitor: no hangs caused by {source} were detected";
            CheckIncident(summary, false);
            CheckIncident(summary + "; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"No hangs caused by {source} -- dxgi.dll failed", true);
            CheckIncident($"GPU hang monitor: no hangs caused by {source} and a crash was detected", true);
        }
        foreach (string detail in new[] { "0 failures", "no crashes", "0 page faults", "errors=0" })
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll {detail}", false);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll during this session", false);
        CheckIncident("GPU hang monitor: no hangs caused by driver.dll or crash.dll on GPU 0 were detected", false);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll -- login failed", false);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll -- the network timed out", false);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll -- failed", true);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll -- then timed out", true);
        CheckIncident("GPU hang timeout -- detected=true", true);
        CheckIncident("GPU hang timeout -- detected=false", false);
        CheckIncident("GPU hang timeout -- detected", true);
        foreach (string modifier in new[] { "on adapter 1", "at exit", "in session", "for GPU 0", "during mission",
                     "by the driver", "after startup", "before shutdown", "within 5 seconds", "under load" })
        {
            CheckIncident("GPU hang timeout -- detected " + modifier, true);
            CheckIncident("GPU hang timeout and was detected " + modifier, true);
            CheckIncident("GPU hang timeout -- not detected " + modifier, false);
        }
        foreach (string observation in new[] { "0 errors", "no hangs", "login issue", "online services", "input changes",
                     "in-game overlay", "on-screen notification", "at-risk process", "under-voltage warning",
                     "after-market component", "in_game overlay" })
            CheckIncident("GPU hang monitor -- detected " + observation, false);
        foreach (string location in new[] { "on adapter 1", "on GPU 0 in queue 2", "at exit", "during mission",
                     "in this session", "by the driver", "within 5 seconds", "under load", "after startup",
                     "before shutdown", "on the primary adapter", "during the mission on GPU #0",
                     "at 12:00", "at 0:00", "at 12:34:00", "at 12:00:00.000", "on adapter 1 at 08:00",
                     "at 2026-12-18T12:00:00Z", "at 12:00 on adapter 1",
                     "during the current session", "in the previous run", "during this multiplayer mission",
                     "on GPU 0 during the last game session", "during the current session on GPU 1",
                     "during the game", "during a long debugging session", "at shutdown",
                     "under heavy load", "under sustained GPU load", "under high memory pressure",
                     "under heavy load on GPU 1", "on adapter 1 under heavy load" })
        {
            string timeout = "GPU hang timeout -- detected " + location;
            CheckIncident(timeout + " count=0", false);
            CheckIncident(timeout + ": false", false);
            CheckIncident(timeout + " (count: 0)", false);
            CheckIncident(timeout + " total=0", false);
            CheckIncident(timeout + " count=1", true);
            CheckIncident(timeout + ", errors=0", true);
            CheckIncident(timeout + " errors=0", true);
            CheckIncident(timeout + " retries=0", true);
            CheckIncident(timeout + " retries: 0", true);
            CheckIncident(timeout + " retries : false", true);
            CheckIncident(timeout + " frame.id:0", true);
            CheckIncident(timeout + " adapter.id=0", true);
            CheckIncident(timeout + " session.id=0", true);
            CheckIncident(timeout + ": false retries: 0", false);
            CheckIncident(timeout + " frame.id=0", true);
            CheckIncident(timeout + " and no crash was detected", true);
            CheckIncident(timeout + " count=0; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang timeout -- occurred on adapter 1", true);
        CheckIncident("GPU hang timeout -- detected at exit=false", false);
        CheckIncident("GPU hang timeout -- detected during the current session=false", false);
        CheckIncident("GPU hang timeout -- detected during the current session: true", true);
        CheckIncident("GPU hang timeout -- detected during the current session: false; GPU crash detected", true);
        foreach (string location in new[] { "at shutdown", "at exit", "during the current session",
                     "on the primary adapter", "at 12:00", "under heavy load", "within 5 seconds" })
        {
            string timeout = "GPU hang timeout -- detected " + location;
            CheckIncident(timeout + " session=0 retries=0", true);
            CheckIncident(timeout + " session: 0", true);
            CheckIncident(timeout + " run=0", true);
            CheckIncident(timeout + " load=0", true);
            CheckIncident(timeout + ": false session=0", false);
        }
        CheckIncident("GPU hang timeout -- detected under heavy load=false", false);
        CheckIncident("GPU hang timeout -- detected under heavy load: true", true);
        CheckIncident("GPU hang timeout -- detected under heavy load: false; GPU crash detected", true);
        CheckIncident("GPU hang timeout -- detected during the game load=0", true);
        CheckIncident("GPU hang timeout -- detected on the primary GPU session=0", true);
        CheckIncident("GPU hang timeout -- detected on device=0", true);
        CheckIncident("GPU hang timeout -- detected during mission on device=0 count=0", false);
        CheckIncident("GPU hang timeout -- detected by \"display driver.dll\": false", false);
        CheckIncident("No hangs were caused by driver.dll -- dxgi.dll failed, no crashes", true);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll later failed", true);
        foreach (string location in new[] { "on GPU 0", "on adapter #1", "in queue 2", "at device=3",
                     "for GPU 4", "on GPU 0 in queue 1", "on GPU#2", "on the primary adapter",
                     "on the secondary GPU", "during this session", "at exit", "on the primary adapter in queue 1" })
        {
            string files = "No hangs were caused by driver.dll and dxgi.dll " + location;
            CheckIncident(files + " failed to create swap chain", true);
            CheckIncident(files + " later failed", true);
            CheckIncident(files + " succeeded", false);
            CheckIncident($"GPU hang monitor: no hangs caused by driver.dll or crash.dll {location} were detected", false);
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll or crash.dll {location}", false);
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll or crash.dll {location} count=0", false);
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll or crash.dll {location} (count: 0)", false);
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll or crash.dll {location} count=0; GPU crash detected", true);
        }
        CheckIncident("No hangs caused by driver.dll or crash.dll on GPU 0 in queue 1 were detected; page fault", true);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll on GPU 0; login failed", false);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll on the primary adapter has failed", true);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll on GPU 0 errors=0", false);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll on GPU 0 errors=2", true);
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll on GPU 0 count=0 adapter=1", false);
        foreach (string files in new[] { "driver.dll or crash.dll", "crash.dll or driver.dll", "driver.dll and hang.sys" })
        foreach (string field in new[] { "retries=0", "retries: 0", "retries=1", "frame.id : 0", "debug-mode=false" })
        {
            string summary = $"GPU hang monitor: no hangs were caused by {files} on GPU 0 {field}";
            CheckIncident(summary, false);
            CheckIncident(summary + " failures=1", true);
            CheckIncident(summary + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang monitor: no hangs were caused by driver.dll or crash.dll at 12:00 retries=0", false);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll at 12:00 failed to create swap chain", true);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll on GPU 0 retries=0 failed to create swap chain", true);
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll on GPU 0 retries: 0 failed to create swap chain", true);
        foreach (string method in new[] { "CreateSwapChain", "CreateSwapChainForHwnd", "Present", "ResizeBuffers1", "Map" })
        {
            string report = "No hangs were caused by driver.dll and dxgi.dll on GPU 0 ";
            CheckIncident(report + method + ": failed", true);
            CheckIncident(report + "retries=0 " + method + ": failed", true);
            CheckIncident(report + method + ":failed retries=0", true);
            CheckIncident(report + method + "=failed", true);
            CheckIncident(report + method + " failed", true);
            CheckIncident(report + method + "(): failed", true);
            CheckIncident(report + method + ": failed=false", false);
            CheckIncident(report + method + ": succeeded", false);
        }
        CheckIncident("No hangs were caused by driver.dll and dxgi.dll on GPU 0 login: failed", false);
        foreach (string files in new[] { "driver.dll or crash.dll", "crash.dll or driver.dll", "driver.dll and hang.sys" })
        foreach (string location in new[] { "on GPU 0", "on adapter 1", "at 12:00", "on GPU 0 retries=0" })
        {
            string report = $"GPU hang monitor: no hangs were caused by {files} {location} ";
            foreach (string count in new[] { "0 errors", "0 failures", "0 timeouts", "zero errors", "no failures",
                         "0 crashes", "0 hangs", "0 page faults", "no page faults",
                         "0 GPU errors", "0 GPU failures", "no GPU errors", "zero GPU timeouts",
                         "0 fatal GPU errors", "0 DRED page faults", "0 device hangs", "0 GPU crashes" })
                CheckIncident(report + count, false);
            foreach (string count in new[] { "2 errors", "1 failure", "1 timeout", "an error", "0 errors, 1 failure",
                         "1 crash", "2 page faults", "1 GPU error", "2 GPU failures", "1 GPU timeout",
                         "1 fatal GPU error", "a GPU error", "one GPU timeout", "1 DRED page fault",
                         "0 GPU errors, 1 failure" })
                CheckIncident(report + count, true);
            CheckIncident(report + "0 errors; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident(report + "0 GPU errors; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang monitor: no hangs were caused by crash.dll: 0", false);
        foreach (string details in new[] { "count=0 during this session", "retries=0 on GPU 0",
                     "retries: 0 on the primary adapter", "on GPU 0 retries=0 at 12:00" })
        {
            CheckIncident($"GPU hang monitor: no hangs were caused by driver.dll or crash.dll {details}", false);
            CheckIncident($"No hangs were caused by driver.dll and dxgi.dll {details} failed to create swap chain", true);
        }
        const string monitorSummary = "GPU hang monitor: no hangs were caused by driver.dll ";
        CheckIncident(monitorSummary + "on GPU 0 1 GPU error", true);
        CheckIncident(monitorSummary + "on GPU 0 0 GPU errors", false);
        CheckIncident(monitorSummary + "a GPU timeout of 30 seconds", false);
        CheckIncident(monitorSummary + "a GPU error threshold of 5", false);
        foreach (string result in new[] { "2 errors", "1 timeout", "1 failure", "an error", "a timeout", "a failure",
                     "one error", "one timeout", "one failure", "errors=2", "timeout count=1", "failures: 1" })
        {
            CheckIncident(monitorSummary + result, true);
            CheckIncident(monitorSummary + result + ", 0 failures", true);
        }
        foreach (string result in new[] { "0 errors", "0 timeouts", "errors=0", "timeout count=0", "failures: 0",
                     "a timeout of 30 seconds", "an error threshold of 5", "a failure to log in",
                     "configured with a timeout", "using one timeout", "has a timeout", "a timeout set to 60s" })
            CheckIncident(monitorSummary + result, false);
        CheckIncident(monitorSummary + "on GPU 0 2 errors", true);
        CheckIncident(monitorSummary + "on GPU 1 0 errors", false);
        CheckIncident(monitorSummary + "on adapter 1 timeout count=1", true);
        CheckIncident("GPU hang monitor: no hangs caused by a Radeon RX 7900 graphics driver were detected", false);
        CheckIncident("No hangs caused by \"GPU #0\" and a page fault on adapter 1 was detected", true);
        CheckIncident("GPU hang monitor: no hangs caused by \"driver.sys\". GPU hang watchdog triggered", true);
        CheckIncident("GPU hang monitor: no hangs caused by \"C:\\Drivers\\crash.dll\" were detected", false);
        CheckIncident("GPU hang monitor: no hangs caused by 'hang.sys' were detected", false);
        CheckIncident("GPU hang monitor: no hangs caused by crash.dll were detected", false);
        CheckIncident("GPU hang monitor: no hangs caused by crash.dll were detected; GPU crash detected", true);
        CheckIncident("GPU hang monitor: no hangs caused by GPU #0 and a fatal page fault was detected", true);
        CheckIncident("GPU hang monitor: no hangs caused by nvlddmkm.sys and a page fault was detected", true);
        CheckIncident("GPU hang monitor: no crashes or hangs were triggered by the driver", false);
        CheckIncident("No crashes or hangs caused by the GPU were detected; page fault on adapter 1", true);
        CheckIncident("GPU: no crashes or hangs caused by the driver and a fatal page fault was detected", true);
        CheckIncident("GPU: no crashes or hangs caused the driver to reset", true);
        CheckIncident("GPU: no crashes or hangs have caused a reset", true);
        foreach (string negative in new[] { "has not been detected", "had never been observed",
                     "has not yet been reported", "hasn't been recorded", "hasn’t been found" })
        {
            string clause = "a fatal page fault on GPU 1 " + negative;
            CheckIncident("GPU: " + clause, false);
            CheckIncident("GPU: no crash on GPU 0, and " + clause, false);
            CheckIncident("GPU: 1 crash on GPU 0, and " + clause, true);
            CheckIncident("GPU: no crash on GPU 0, and " + clause + "; DXGI_ERROR_DEVICE_RESET", true);
        }
        foreach (string negative in new[] { "have not been detected", "have never been seen", "hadn't been reported" })
        {
            CheckIncident("GPU: crashes or hangs " + negative, false);
            CheckIncident("GPU: crashes on GPU 0 and page faults on GPU 1 " + negative, false);
            CheckIncident("GPU: detected a crash on GPU 0 and page faults on GPU 1 " + negative, true);
        }
        CheckIncident("GPU: no crash on GPU 0, and a fatal page fault on GPU 1 has been detected", true);
        CheckIncident("GPU: no crash on GPU 0, and a fatal page fault on GPU 1 has occurred", true);
        foreach (string negative in new[] { "has not occurred", "hasn't occurred", "has not yet occurred",
                     "had never occurred", "hadn’t occurred", "did not occur", "didn't occur", "didn’t occur",
                     "does not occur", "doesn't occur" })
        {
            CheckIncident("GPU: a crash " + negative, false);
            CheckIncident("GPU: a crash or page fault " + negative, false);
            CheckIncident("GPU: no crash on GPU 0, and a page fault on GPU 1 " + negative, false);
            CheckIncident("GPU: 1 crash on GPU 0 and a page fault on GPU 1 " + negative, true);
        }
        CheckIncident("GPU: crashes and hangs do not occur", false);
        CheckIncident("GPU: crashes on GPU 0 and hangs on GPU 1 didn't occur", false);
        CheckIncident("GPU: a crash didn't occur, but a GPU hang was detected", true);
        CheckIncident("GPU: a crash did occur", true);
        CheckIncident("GPU: no crashes on GPU 0, and page faults on GPU 1 did occur", true);
        foreach (string join in new[] { " and ", ", and " })
        {
            string faults = $"GPU: no crashes on GPU 0{join}page faults on GPU 1 ";
            CheckIncident(faults + "have occurred", true);
            CheckIncident(faults + "had occurred", true);
            CheckIncident(faults + "have since occurred", true);
            CheckIncident(faults + "have not occurred", false);
            CheckIncident(faults + "have occurred count=0", false);
            CheckIncident(faults + "have occurred count=1", true);
            CheckIncident(faults + "haven't occurred; DXGI_ERROR_DEVICE_RESET", true);
        }
        CheckIncident("GPU: no crashes and hangs have occurred", false);
        foreach (string qualifier in new[] { "DRED", "GPU", "DX12", "critical GPU" })
        {
            string pair = $"GPU: no crashes and {qualifier} page faults have occurred";
            CheckIncident(pair, false);
            CheckIncident(pair + " count=0", false);
            CheckIncident(pair + " count=1", true);
            CheckIncident(pair + "; DXGI_ERROR_DEVICE_REMOVED", true);
            CheckIncident($"GPU: no crashes, and {qualifier} page faults have occurred", true);
            CheckIncident($"GPU: no crashes and {qualifier} page faults on GPU 1 have occurred", true);
        }
        CheckIncident("GPU: no crashes on GPU 0 and GPU 1 page faults have occurred", true);
        CheckIncident("No crashes and DRED page faults have occurred; a crash was detected", true);
        CheckIncident("No crashes and DRED page faults have occurred; no crash was detected", false);
        CheckIncident("GPU hang monitor: no crashes or hangs have occurred", false);
        CheckIncident("GPU: no crashes, hangs, and page faults have occurred", false);
        CheckIncident("GPU: no crashes, hangs, and DRED page faults have occurred", false);
        CheckIncident("GPU: no crashes, hangs, and DRED page faults have occurred count=1", true);
        CheckIncident("GPU: no crashes, hangs, and DRED page faults have occurred count=0", false);
        CheckIncident("GPU: no crashes, and fatal page fault has just occurred", true);
        CheckIncident("GPU hang monitor: nothing has occurred", false);
        CheckIncident("GPU: crashes and hangs have never occurred", false);
        CheckIncident("GPU: detected a crash and hangs have never occurred", true);

        foreach (string verb in new[] { "detected", "found", "observed", "recorded", "reported", "saw" })
        {
            string first = "GPU: " + verb + " ";
            CheckIncident(first + "a fatal crash on GPU 0 and page faults on GPU 1, none", true);
            CheckIncident(first + "crashes and page faults: 0", true);
            CheckIncident(first + "a severe page fault and crashes were not detected", true);
            CheckIncident(first + "GPU hangs, faults on GPU 1 - none", true);
            CheckIncident(first + "no crashes or page faults", false);
        }
        foreach (string first in new[] { "a crash", "a fatal crash", "a GPU page fault", "an unrecoverable hang" })
        {
            CheckIncident($"GPU: {first} on GPU 0 and page faults on GPU 1: none", true);
            CheckIncident($"GPU: {first} or page fault was not detected", false);
            CheckIncident($"GPU: {first} and hangs were never observed", false);
        }
        foreach (string summary in new[] { "GPU: crash, page fault count: 0",
                     "GPU: crash, hang, or GPU page fault count: 0", "GPU: crash, hang, or page fault detected=false" })
        {
            CheckIncident(summary, false);
            CheckIncident(summary + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU: crash, page fault count: 1", true);
        CheckIncident("GPU: crash on GPU 0, page fault count: 0", true);
        CheckIncident("GPU: crash, errors count: 0", true);
        CheckIncident("GPU: crash and page fault count: 0", true);
        foreach (string heading in new[] { "GPU 0", "GPU #1", "GPU=2", "GPU-3", "adapter 4" })
        {
            CheckIncident($"{heading}: crash, hang, or page fault detected=false", false);
            CheckIncident($"{heading}: crash, hang, or page fault detected=true", true);
            CheckIncident($"{heading}: crash, page fault count: 0", false);
            CheckIncident($"{heading}: crash, page fault count: 0; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"{heading}: 0 crashes", false);
            CheckIncident($"{heading}: 1 crash and page faults: 0", true);
        }
        foreach (string location in new[] { "on adapter 0", "for GPU #1", "at device=2", "in queue-3" })
        {
            string heading = $"GPU hang monitor {location}: ";
            CheckIncident(heading + "hangs and failures count=0", false);
            CheckIncident(heading + "hangs and failures count=1", true);
            CheckIncident(heading + "hangs and failures=0", true);
            CheckIncident(heading + "hangs and failures count=0; DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string prefix in new[] { "GPU hang monitor: ", "GPU hang monitor reported " })
        {
            CheckIncident(prefix + "hangs and failures count=0", false);
            CheckIncident(prefix + "hangs and failures count=1", true);
            CheckIncident(prefix + "hangs and failures=0", true);
            CheckIncident(prefix + "hangs on GPU 0 and failures count=0", true);
            CheckIncident(prefix + "DXGI_ERROR_DEVICE_HUNG and errors: 0", true);
            CheckIncident(prefix + "hangs and failures count=0; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang monitor detected neither errors on GPU 0 nor timeouts in queue 1, but 1 failure", true);
        CheckIncident("No crashes on GPU 0, but page faults on GPU 1 were detected count=0", false);
        CheckIncident("No crashes on GPU 0, but page faults on GPU 1 were detected count=1", true);

        foreach (string heading in new[] { "GPU hang recovery ", "GPU hang recovery: ", "GPU hang recovery:", "GPU hang recovery :\t" })
        foreach (string separator in new[] { ", ", ",", "\t" })
        {
            CheckIncident(heading + "errors=2" + separator + "failures=0", false);
            CheckIncident(heading + "failures=0" + separator + "errors=2", false);
            CheckIncident(heading + "failures: 00" + separator + "errors: 2", false);
            CheckIncident(heading + "errors=2" + separator + "failures=1", true);
            CheckIncident(heading + "failures=1" + separator + "errors=2", true);
            CheckIncident(heading + "failures=0" + separator + "errors=2; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang recovery: reported errors=2, failures=0", true);
        CheckIncident("GPU hang monitor: failures=0, errors=2", true);
        foreach (var (first, second) in new[] { ("errors=2", "failures=0"), ("failures=0", "errors=2") })
        foreach (string separator in new[] { ", ", " ", ",\t" })
        {
            string Summary(params string[] fields) => "GPU hang recovery: " + string.Join(separator, fields);
            CheckIncident(Summary(first, "timeouts=0", second), false);
            CheckIncident(Summary("timeouts=0", first, second), false);
            CheckIncident(Summary(first, second, "timeouts=0"), false);
            CheckIncident(Summary(first, "timeouts: 00", second), false);
            CheckIncident(Summary(first, "timeouts=1", second), true);
            CheckIncident(Summary(first, "timeouts=0", second) + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang recovery: errors=2, timeouts=0, failures=1", true);
        CheckIncident("GPU hang recovery: errors=2, timeouts=0, issues=0, failures=0", false);
        CheckIncident("GPU hang recovery: failures=0, errors=2, timeouts=1", true);
        CheckIncident("GPU hang recovery reported errors=2, timeouts=0, failures=0", true);
        foreach (string field in new[] { "adapter=0", "gpu=0", "device=0", "card=0", "slot=0", "node=0",
                     "queue=0", "id=0", "on adapter 0", "attempts=2", "retries=2", "recovered=2" })
        {
            CheckIncident($"GPU hang recovery: errors=2, {field}, failures=0", false);
            CheckIncident($"GPU hang recovery: failures=0, {field}, errors=2", false);
            CheckIncident($"GPU hang recovery: errors=2, {field}, failures=1", true);
            CheckIncident($"GPU hang recovery: errors=2, {field}, failures=0; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang recovery: adapter=0, errors=2, attempts=2, timeouts=0, failures=0", false);
        CheckIncident("GPU hang recovery: errors=2, adapter=0, timeouts=1, failures=0", true);

        foreach (string setting in new[] { "configured with an error threshold of 5", "using an error limit of 10",
                     "with a 1 error threshold", "configured with one error threshold", "with an error-threshold of 2" })
        {
            CheckIncident("GPU hang monitor " + setting, false);
            CheckIncident("GPU hang monitor " + setting + "; GPU crash detected", true);
        }
        CheckIncident("GPU hang monitor error threshold exceeded", true);
        CheckIncident("GPU hang monitor configured with an error threshold of 5 and reported an error", true);
        CheckIncident("GPU hang monitor configured with a threshold of 2 failures", false);
        CheckIncident("GPU hang monitor: failure limit=2 failures=1", true);
        CheckIncident("GPU hang monitor: failure limit=2 failures=0", false);
        foreach (string noun in new[] { "timeout", "timeouts", "error", "failure", "hangs" })
        foreach (string count in new[] { " count=", " total: ", " events=", " count ", " (count=", ", count=" })
        {
            string counter = $"GPU hang monitor: error limit=5 {noun}{count}";
            string close = count.Contains('(') ? ")" : "";
            CheckIncident(counter + "1" + close, true);
            CheckIncident(counter + "0" + close, false);
        }
        foreach (string name in new[] { "the error threshold of 5", "that the error threshold of 5 errors",
                     "an error limit (5)", "the error threshold (5 errors)", "the error limit=5",
                     "the error threshold: 5", "the timeout limit of 3", "a failure threshold of 2",
                     "a timeout threshold of 3", "the hang limit of 4",
                     "the timeout limit of 30 seconds", "the timeout threshold of 1.5s",
                     "the timeout limit (250 ms)", "that the timeout limit=2 minutes",
                     "the failure threshold of 2 failures", "the failure threshold (1 failure)",
                     "the failure limit: 3 failures", "the timeout limit of 2 timeouts",
                     "the hang threshold of 2 hangs" })
        {
            string threshold = reportPrefix + " then reported " + name;
            CheckIncident(threshold + " was exceeded", true);
            CheckIncident(threshold + " was not exceeded", false);
            CheckIncident(threshold + " was configured", false);
            CheckIncident("GPU hang monitor reported " + name + " was not exceeded", false);
            CheckIncident("GPU hang monitor detected " + name + " was configured", false);
            CheckIncident("GPU hang monitor reported " + name + " was exceeded", true);
            CheckIncident("GPU hang monitor reported " + name + " was not exceeded; DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string verb in new[] { "reported", "detected", "observed" })
        {
            string threshold = reportPrefix + " then " + verb + " an error threshold";
            CheckIncident(threshold + " was exceeded", true);
            CheckIncident(threshold + " exceeded", true);
            CheckIncident(threshold + " has been exceeded", true);
            CheckIncident(threshold + " was not exceeded", false);
            CheckIncident(threshold + " was exceeded=false", false);
            CheckIncident(threshold + " of 5", false);
            CheckIncident(threshold + " was configured; login failed", false);
        }

        foreach (string join in new[] { ", or ", " or ", ", and ", " and " })
        foreach (string qualifier in new[] { "other", "any other", "other GPU" })
        {
            string report = $"GPU hang monitor detected no errors, hangs{join}{qualifier} failures";
            CheckIncident(report, false);
            CheckIncident(report + ", then timed out", true);
            CheckIncident(report + "; DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU hang watchdog detected neither hangs nor other failures", false);
        CheckIncident("GPU hang monitor found no other errors, hangs, or timeouts", false);
        CheckIncident("GPU hang monitor: hangs or other failures were not detected", false);
        CheckIncident("GPU hang monitor found no errors and other GPU crashes were recorded", true);
        CheckIncident("GPU hang monitor detected no errors, hangs, or other failures count=2", true);
        CheckIncident("GPU hang monitor detected no errors, hangs, or other failures count=0", false);

        foreach (string method in new[] { "OpenAudioDevice", "CreateLoginView", "CreateSqlCommand",
                     "OpenBluetoothDevice", "GetNetworkAdapter", "SetConsoleOutput", "CreateDatabaseQuery",
                     "CreatePreviewTexture", "CreateMailCommandQueue", "GetAudioDeviceRemovedReason" })
        {
            CheckIncident($"DXGI: GPU hang recovery enabled; {method} failed", false);
            CheckIncident($"D3D12: hang watchdog=on, {method}(options) failed", false);
            CheckIncident($"DX12: hang monitor enabled; {method} failed; GPU crash detected", true);
        }
        foreach (string method in new[] { "CreateDevice", "CreateDepthStencilView", "CreateRenderTargetView",
                     "CreateConstantBufferView", "CreateUnorderedAccessView", "CreateDescriptorHeap",
                     "CreateCommandList1", "CreateCommandQueue", "GetDevice", "GetAdapter", "EnumOutputs",
                     "GetBuffer", "OpenSharedResource1", "CreateTexture2D" })
            CheckIncident($"DXGI: GPU hang recovery enabled; {method} failed", true);

        // A field or index owns its zero even when the next token is an incident.
        foreach (string field in new[] { "adapter=0", "adapter: 0", "gpu=0", "device=#0", "card-0", "node : 0",
                     "queue 0", "engine #0", "display-0", "slot=0", "index: 0", "id=0", "code=0", "rc = 00",
                     "err=0", "status=0", "frame=0", "flags=0", "flags: 0" })
        {
            CheckIncident($"GPU: {field} DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"GPU: {field} crash detected", true);
            CheckIncident($"GPU: {field} page faults: 0", false);
        }
        foreach (string line in new[] { "adapter: 0 crash", "device=0 hung", "device=#0 hung", "adapter-0 hang",
                     "card-0 page fault", "GPU 0 crash", "GPU=0 crashes", "GPU: flags=0 OOM",
                     "DX12: rc=0 failed", "GPU: code=0 E_OUTOFMEMORY", "GPU: 0 DXGI_ERROR_DEVICE_HUNG" })
            CheckIncident(line, true);
        foreach (string line in new[] { "GPU: 0 crashes", "DRED: 0 page faults", "DX12: 0 GPU crashes",
                     "GPU: 0 out of memory errors", "GPU: 0 crashes or page faults", "GPU: no adapter=0 crash",
                     "GPU: crashes: 0", "GPU: 0 hangs", "GPU: hang detection enabled" })
            CheckIncident(line, false);

        const string observed = "GPU: no crash, and DRED page faults were detected";
        foreach (string field in new[] { " count=0", " count: 0", " total=00", " events=0", ", count=0", "=false" })
        {
            CheckIncident(observed + field + " adapter=1", false);
            CheckIncident(observed + field + " on adapter 1", false);
            CheckIncident(observed + field + " during session", false);
            CheckIncident(observed + field + " adapter=0 DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string line in new[] { "DRED: page faults=0 during session", "GPU crash=none on adapter 1",
                     "GPU crash detected=false adapter=1", "GPU crash: false adapter=1", "DRED: page faults: 0 adapter=1",
                     "GPU crash: no\tdevice.id = 0", "GPU crash detected: false gpu-index=0" })
            CheckIncident(line, false);
        foreach (string line in new[] { "GPU crash: no dump", "GPU crash: null pointer dereference", "GPU crash: 0 free bytes",
                     "GPU crash: false alarm ruled out", "GPU crash=0.5 GB free", "GPU crash=0x10 adapter=1",
                     "GPU crash detected=falsehood", "DRED: page faults: 0.25 adapter=1", observed + " count=0.5 adapter=1",
                     observed + " count=0x10 adapter=1", observed + " count=3 adapter=1",
                     "GPU: no crash, DRED page fault detected=true adapter=0", "GPU: no crash, page fault observed=1",
                     "GPU: page faults=0 crash detected", "GPU: crash: false adapter=0 DXGI_ERROR_DEVICE_HUNG" })
            CheckIncident(line, true);

        foreach (string separator in new[] { " and ", ", and ", ",and " })
        {
            string line = $"GPU: no crash{separator}DRED page faults were detected";
            CheckIncident(line + " (count: 3)", true);
            CheckIncident(line + " (count: 0)", false);
            CheckIncident(line + " (total=12)", true);
            CheckIncident(line + " (count: 0); DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"GPU: no crash{separator}DRED page faults (count: 0)", false);
            CheckIncident($"GPU: no crash{separator}DRED page faults (count: 3)", true);
            foreach (string field in new[] { ", count=", ",count: ", " ,\ttotal = ", ", events:",
                         " count=", " count: ", "\ttotal=", " events = ", " count ", " count-" })
            {
                CheckIncident(line + field + "2", true);
                CheckIncident(line + field + "0", false);
                CheckIncident(line + field + "0; DXGI_ERROR_DEVICE_HUNG", true);
                CheckIncident($"GPU: no crash{separator}DRED page faults{field}2", true);
                CheckIncident($"GPU: no crash{separator}DRED page faults{field}0", false);
            }
        }
        CheckIncident("GPU: no crash and DRED page faults were detected count=3", true);
        CheckIncident("GPU: no crash, and DRED page faults were detected count=0", false);
        foreach (string qualifier in new[] { "", "DRED ", "GPU " })
        foreach (string auxiliary in new[] { "were", "are", "have been" })
        {
            string series = $"GPU: no crashes, hangs, and {qualifier}page faults {auxiliary} detected";
            CheckIncident(series, false);
            CheckIncident(series + " during this session.", false);
            CheckIncident(series + " count=3", true);
            CheckIncident(series + " count=0", false);
            CheckIncident(series + " (count=0); DXGI_ERROR_DEVICE_HUNG", true);
        }
        CheckIncident("GPU: crash detected, DRED page faults were detected count=0", true);
        CheckIncident("GPU: no crash, page faults, count=2", true);
        CheckIncident("GPU: no crash, page faults, count=0", false);
        CheckIncident("GPU: no crashes, hangs, and page faults were detected, count=2", true);
        CheckIncident("GPU: no crashes, hangs, and page faults were detected, count=0", false);
        CheckIncident("GPU: no crash and DRED page faults were detected, no dump available", false);
        CheckIncident("GPU: crash detected, no dump available", true);
        CheckIncident("GPU: crash detected, page faults, count=0", true);
        CheckIncident("GPU: no crash, and DRED page faults were detected", true);
        CheckIncident("GPU: no crash, and GPU crashes were reported in the driver", true);
        CheckIncident("GPU: no crashes and page faults were detected during this session.", false);
        CheckIncident("GPU: no crashes, hangs, and page faults were detected (count: 2)", true);

        foreach (string separator in new[] { " and ", ", and ", ",and " })
        {
            CheckIncident($"GPU: no crashes, hangs{separator}page faults were detected during this session.", false);
            CheckIncident($"GPU: no crash, hang{separator}page fault found in this run", false);
            CheckIncident($"GPU: no crash, hang{separator}page fault was observed on GPU 0", false);
            CheckIncident($"GPU: no crash, hang{separator}page fault were detected: 1", true);
            CheckIncident($"GPU: no crash, hang{separator}page fault were detected during this run; DXGI_ERROR_DEVICE_HUNG", true);
            CheckIncident($"GPU: no crash, hang{separator}page fault found", false);
            CheckIncident($"GPU: no crash, hang, fault{separator}page fault detected.", false);
            CheckIncident($"GPU: no crash, hang{separator}page fault detected=true", true);
            CheckIncident($"GPU: no crash, hang{separator}DRED page fault detected", true);
            CheckIncident($"GPU: no crash, hang{separator}GPU crash dump saved", true);
            CheckIncident($"GPU: no crash, hang{separator}page fault found; DXGI_ERROR_DEVICE_HUNG", true);
            foreach (string auxiliary in new[] { "were", "was", "are", "is", "have been", "has been" })
            {
                CheckIncident($"GPU: no crash, hang{separator}page fault {auxiliary} found", false);
                CheckIncident($"GPU: no crash, hang{separator}page fault {auxiliary} observed.", false);
                CheckIncident($"GPU: no crash, hang{separator}page fault {auxiliary} found; DXGI_ERROR_DEVICE_HUNG", true);
                CheckIncident($"GPU: no crash, hang{separator}DRED page fault {auxiliary} detected", true);
                CheckIncident($"GPU: no crash, hang{separator}GPU crash dump {auxiliary} saved", true);
            }
        }
        foreach (string auxiliary in new[] { "were", "are", "have been" })
        {
            CheckIncident($"GPU: no crash and page fault {auxiliary} detected during this session.", false);
            CheckIncident($"GPU: no crash and DRED page fault {auxiliary} detected during this session.", false);
            CheckIncident($"GPU: no crash and DRED page fault {auxiliary} detected: 1", true);
            CheckIncident($"GPU: no crashes and page faults {auxiliary} observed on GPU 0", false);
            CheckIncident($"GPU: no crash and page fault {auxiliary} detected=true", true);
            CheckIncident($"GPU: no crash and page fault {auxiliary} detected in this run, GPU crash detected", true);
        }
        foreach (string item in new[] { "OOM", "out of memory", "out of video memory", "device removed",
                     "DXGI_ERROR_DEVICE_HUNG", "hang, OOM", "OOM, hang" })
        {
            CheckIncident($"GPU: no crash, {item}, or page fault detected", false);
            CheckIncident($"GPU: no crash, {item} or page fault detected", false);
            CheckIncident($"GPU: neither crash, {item}, nor page fault reported", false);
        }
        foreach (string line in new[] { "GPU: no crash, OOM", "GPU: OOM, crash dump: none",
                     "GPU: no crash, out of memory", "GPU: no crash, OOM, page fault count: 0",
                     "GPU: no crash, OOM, or page fault detected; DXGI_ERROR_DEVICE_HUNG",
                     "GPU: no crash and DRED page fault detected", "GPU: no crash and page fault was observed",
                     "GPU: no crash, and DRED page fault has been recorded" })
            CheckIncident(line, true);
        foreach (string line in new[] { "GPU: no crash or page fault detected", "GPU: no crash, hang and page fault found",
                     "GPU: no crash and DRED page fault detected=false", "GPU: no crash and page fault not detected",
                     "DRED: no page fault and GPU crash dump written: false" })
            CheckIncident(line, false);
        foreach (string verb in new[] { "written", "saved", "created", "captured", "generated" })
        foreach (string auxiliary in new[] { "", "was ", "is ", "has been ", "were ", "are ", "have been " })
            CheckIncident($"DRED: no page fault and GPU crash dump {auxiliary}{verb} to logs", true);
    }

    // Exercise the same production classifier without a file round trip per combination.
    static void CheckGraphicsMatrix(Action<bool, string> check)
    {
        int cases = 0, failures = 0;
        void Probe(string line, bool expected)
        {
            cases++;
            if (CrashTriage.HasGraphicsIncident(line) == expected) return;
            failures++;
            check(false, $"GPU probe {expected}: {line}");
        }

        string[] nouns = ["error", "failure", "timeout", "hang"];
        string[] qualifiers = ["", "GPU ", "DRED ", "DX12 ", "D3D12 ", "device ", "fatal ", "critical "];
        string[] joins = [" and ", " or ", ", ", "; ", " then ", " -- "];
        const string monitor = "GPU hang monitor ";
        foreach (string position in new[] { "on thread", "on worker", "in process", "on core", "in context", "in session",
                     "at frame", "at step", "at tick", "in pass", "in stage", "in phase",
                     "on attempt", "on retry", "in run", "in round", "in match", "in mission", "in level", "in wave",
                     "in batch", "at draw", "at dispatch", "at call", "at line", "on GPU", "on adapter" })
        foreach (string index in new[] { "0", "#0", "00", "1" })
        foreach (string incident in new[] { "crash", "DRED page fault", "critical hang" })
        {
            string report = $"GPU: {incident} {position} {index}";
            Probe(report, true);
            Probe(report + " count=0", false);
            Probe(report + " count=1", true);
            Probe(report + " was not detected", false);
            Probe(report + " background service disabled", true);
            Probe(report + " on GPU 0 during this session count=0", false);
            Probe(report + " count=0; GPU crash detected", true);
            string prefix = $"GPU: {position} {index} {incident}";
            Probe(prefix + " count=1", true);
            Probe(prefix + " count=0", false);
            Probe(prefix + " was detected", true);
            Probe(prefix + " was not detected", false);
            string noun = position.Split(' ')[1];
            string activity = $"GPU: {incident} while processing {noun} {index}";
            Probe(activity + " was detected", true);
            Probe(activity + " was not detected", false);
            Probe(activity + " count=0", false);
            Probe(activity + " count=1", true);
            Probe(activity + " telemetry disabled", true);
            Probe(activity + " dump file not found", true);
            foreach (string label in new[] { position, noun })
            foreach (string field in new[] { "events=", "event: ", "count=", "total: " })
            {
                string indexed = $"GPU: {label} {index} {incident} {field}";
                Probe(indexed + "1", true);
                Probe(indexed + "0", false);
            }
        }
        foreach (string period in new[] { "this game session", "the current game session", "that multiplayer match",
                     "the previous test run", "last play session", "this entire mission" })
        foreach (string incident in new[] { "crashes", "DRED page faults", "critical hangs", "GPU crash events" })
        {
            string summary = $"GPU: during {period}";
            Probe($"{summary} 0 {incident} were detected", false);
            Probe($"{summary} 2 {incident} were detected", true);
            Probe($"{summary} 0 {incident} were detected; GPU hang detected", true);
            Probe($"{summary} at frame 0 {incident} count=1", true);
            Probe($"{summary} at frame 0 {incident} count=0", false);
        }
        foreach (string incident in new[] { "crash", "DRED page fault", "critical hang" })
        foreach (string location in new[] { "", " on GPU 0", " at frame 0", " at 10:30 AM" })
        foreach (string condition in new[] { "idle", "active", "busy", "online", "offline", "paused",
                     "recording", "streaming", "loading the game", "loading the main menu", "rendering frame 0",
                     "rendering the current frame #0", "loading level 1", "processing batch 2", "using GPU 0",
                     "connected to Steam", "disconnected from Steam", "logged in", "logged out", "signed out of Steam",
                     "signed on", "logged in to Steam", "signed into Steam", "paused on GPU 0" })
        {
            string report = $"GPU: {incident}{location} while {condition}";
            Probe(report + " was detected", true);
            Probe(report + " was not detected", false);
            Probe(report + " count=0", false);
            Probe(report + " count=1", true);
            Probe(report + " dump file not found", true);
            Probe(report + " dump not found", true);
            Probe(report + " telemetry was disabled", true);
            Probe(report + " was not detected; GPU crash detected", true);
        }
        foreach (string verb in new[] { "signed in", "logged in", "signed on", "logged on" })
        foreach (string complement in new[] { "via Steam", "as a guest", "to PlayFab", "with a local account",
                     "through the launcher", "using cached credentials", "with telemetry disabled", "via \"Steam\"" })
        foreach (string suffix in new[] { "", " on adapter 1", " at 10:30 AM", " during the current session" })
        {
            string condition = $"while {verb} {complement}{suffix}";
            foreach (string incident in new[] { "crash", "DRED page fault", "critical hang" })
            {
                string report = $"GPU: {incident} {condition}";
                Probe(report, true);
                Probe(report + " was not detected", false);
                Probe(report + " was detected", true);
                Probe(report + " count=0", false);
                Probe(report + " count=1", true);
                Probe(report + " was not detected; GPU crash detected", true);
            }
            foreach (string mechanism in new[] { "timeout", "monitor", "watchdog" })
            {
                string detected = $"GPU hang {mechanism} -- detected {condition}";
                Probe(detected + " count=0", false);
                Probe(detected + " count=1", true);
            }
        }
        foreach (string activity in new[] { "connected to Steam", "signed in via Steam", "logged in as a guest",
                     "logged on with a local account", "loading the game", "recording" })
        foreach (string resource in new[] { "audio device", "sound device", "endpoint", "cache", "shader", "module",
                     "output stream", "dump file", "texture pack", "audio.dll", "audio device 0", "sound device #1",
                     "module 'audio.dll'" })
        foreach (string auxiliary in new[] { "", "was ", "is ", "has been " })
        foreach (string status in new[] { "not found", "never found", "not present", "never present" })
        foreach (string incident in new[] { "GPU: crash", "DRED: page fault", "GPU hang timeout -- detected" })
            Probe($"{incident} while {activity} {resource} {auxiliary}{status}", true);
        foreach (string action in new[] { "rendering frame 0", "loading level 1", "processing batch #2",
                     "logged out", "logged in", "connected to Steam", "paused on GPU 0" })
        foreach (string suffix in new[] { "", " during this session", " at 10:30 AM", " with DRED enabled" })
        {
            string timeout = $"GPU hang timeout -- detected while {action}{suffix}";
            Probe(timeout, true);
            Probe(timeout + " count=0", false);
            Probe(timeout + " count=1", true);
            Probe(timeout + " count=0; GPU crash detected", true);
        }
        foreach (string place in new[] { "in session", "at frame", "during this session", "during the current run" })
        foreach (string qualifier in qualifiers)
        foreach (string result in new[] { "errors", "failures", "timeouts" })
            Probe($"GPU hang monitor: {place} 0 {qualifier}{result} were detected", false);
        foreach (string time in new[] { "10:30 UTC", "12:00 GMT", "10:30:00.125 UTC", "12:00 UTC+01:00",
                     "10:30:00-0500", "10:30 PST", "2026-12-18T12:00:00Z", "10:30 UTC-0000", "10:30 GMT-00:00",
                     "10:30-0000", "10:30 -0000", "10:30 AM", "10:30pm", "1:00:00 PM UTC-0000" })
        {
            Probe($"GPU: at {time} crash count=1", true);
            Probe($"GPU: at {time} crash count=0", false);
            Probe($"GPU: at {time} 0 crashes", false);
            foreach (string subject in new[] { "GPU: crash", "GPU hang timeout -- detected" })
            {
                string report = $"{subject} at {time}";
                Probe(report, true);
                Probe(report + " count=0", false);
                Probe(report + " count=1", true);
                Probe(report + " telemetry disabled", true);
                Probe(report + " on thread 1 count=0", false);
            }
        }
        foreach (string join in new[] { " and ", " or ", ", ", ", and " })
        foreach (string first in new[] { "DRED enabled", "recovery on", "GPU validation disabled" })
        foreach (string last in new[] { "telemetry disabled", "crash reporting off", "DX12 enabled" })
        foreach (string suffix in new[] { "", " during session 1", " at 10:30 UTC", " while idle", " at 10:30 AM" })
        {
            string report = $"GPU: crash on GPU 0 with {first}{join}{last}{suffix}";
            Probe(report, true);
            Probe(report + " was not detected", false);
            Probe(report + " was detected", true);
            Probe(report + " count=0", false);
            Probe(report + " count=1", true);
            Probe(report + " was not detected; DXGI_ERROR_DEVICE_HUNG", true);
        }
        foreach (string feature in new[] { "DRED", "DX12", "D3D12", "DXGI", "validation", "debug", "debugging",
                     "page fault reporting", "crash dumps", "telemetry", "logging", "reporting", "breadcrumbs",
                     "diagnostics", "tracking", "handler", "recovery", "watchdog", "monitoring", "detection",
                     "feature", "overlay", "vsync", "HDR" })
        foreach (string state in new[] { "enabled", "disabled", "is off", "was configured" })
        foreach (string incident in new[] { "crash", "fatal page fault", "GPU hang" })
        foreach (string location in new[] { "at startup", "on GPU 0", "during the current session", "at frame 0",
                     "on thread 1", "in session 0", "at 10:30 UTC", "at 10:30 AM", "at 10:30 UTC-0000",
                     "while idle", "while loading the game", "while under load" })
        {
            string subject = $"GPU: {incident} on GPU 0";
            string setting = $"{feature} {state}";
            Probe($"GPU: {incident} {location} {setting}", true);
            Probe($"GPU: {incident} {location} with {setting} was not detected", false);
            Probe($"{subject} with {setting} {location} was not detected", false);
            Probe($"{subject} with {setting} {location} was detected", true);
            Probe($"{subject} with {setting} {location} count=0", false);
            Probe($"{subject} with {setting} {location} count=1", true);
            Probe($"{subject} {location} with {setting} was not detected", false);
        }
        foreach (string feature in new[] { "DRED", "DXGI", "GPU validation", "page-fault reporting", "crash-dump" })
        foreach (string place in new[] { "on GPU 0", "at frame #0", "during the current session", "in session 1",
                     "on thread #1", "at 10:30 UTC" })
        foreach (string state in new[] { "on", "was disabled", "is active" })
        foreach (string modifier in new[] { $"with {feature} {state} {place}", $"{place} with {feature} {state} at startup" })
        {
            string timeout = $"GPU hang timeout -- detected {modifier}";
            Probe(timeout, true);
            Probe(timeout + " count=0", false);
            Probe(timeout + " count=1", true);
            string source = $"{monitor}no hangs caused by driver.dll or crash.dll {modifier}";
            Probe(source, false);
            Probe(source + " 0 errors", false);
            Probe(source + " 0 GPU errors", false);
            Probe(source + " 1 failure", true);
            Probe(source + "; GPU crash detected", true);
        }
        foreach (string qualifier in qualifiers)
        foreach (string noun in nouns)
        {
            string name = qualifier + noun;
            string article = name == "error" ? "an" : "a";
            Probe($"{monitor}configured with a fixed threshold of 2 {name}s", false);
            Probe($"{monitor}configured with a maximum limit (2 {name}s)", false);
            foreach (string setting in new[] { "fixed threshold", "maximum limit", "default budget", "configured tolerance" })
            foreach (string separator in new[] { "=", ": ", " of " })
            foreach (int count in new[] { 0, 1, 2 })
            {
                string config = $"{monitor}configured with a {setting}{separator}{count} {name}" + (count == 1 ? "" : "s");
                Probe(config, false);
                Probe(config + "; GPU crash detected", true);
            }
            foreach (string rate in new[] { "per minute", "during the session", "on adapter 0" })
            foreach (int amount in new[] { 0, 1, 3 })
            {
                string limit = $"up to {amount} {name}" + (amount == 1 ? "" : "s") + $" {rate}";
                Probe($"{monitor}configured to allow {limit}", false);
                Probe($"{monitor}reported {limit}", amount > 0);
                Probe($"{monitor}detected {limit}", amount > 0);
                foreach (string join in joins)
                {
                    Probe($"{monitor}detected 0 errors{join}reported {limit}", amount > 0);
                    Probe($"{monitor}configured to allow {limit}{join}reported 1 GPU failure", true);
                }
            }
            foreach (string join in new[] { ", ", " and ", ", and ", " or " })
            {
                string allowance = $"{monitor}configured to allow 0 {name}s{join}1 {qualifier}crash";
                Probe(allowance, false);
                Probe(allowance + " caused a reset", true);
                Probe(allowance + " was detected", true);
                Probe(allowance + " has triggered recovery", true);
                Probe(allowance + " on adapter 0 caused a reset", true);
                string counter = $"{monitor}configured to allow 0 errors{join}1 {name}";
                Probe(counter + " was detected", true);
                Probe(counter + " was not detected", false);
                Probe(counter + " was detected=false", false);
            }
            foreach (string second in new[] { "a crash", "a page fault", "a fatal GPU hang", "an error" })
            {
                string list = $"{monitor}detected neither {article} {name} nor {second}";
                Probe(list, false);
                Probe(list + "; DXGI_ERROR_DEVICE_REMOVED", true);
                Probe($"GPU: neither {article} {name} nor {second} was detected", false);
            }
            foreach (string count in new[] { "0", "no", "1", article, "2" })
            {
                bool positive = count is not ("0" or "no");
                string result = $"{count} {name}" + (count is "0" or "no" or "2" ? "s" : "");
                foreach (string first in nouns)
                foreach (string join in joins)
                {
                    Probe($"{monitor}detected 0 {qualifier}{first}s{join}{result}", positive);
                    Probe($"{monitor}reported no {first}s{join}reported {result}", positive);
                }
                foreach (string join in joins)
                {
                    Probe($"{monitor}detected 0 DRED timeouts on adapter 0{join}{result}", positive);
                    Probe($"{monitor}reported {result}{join}0 critical failures", positive);
                }
                foreach (string source in new[] { "driver.dll or crash.dll", "crash.dll or driver.dll" })
                    Probe($"{monitor}no hangs were caused by {source} on GPU 0 {result}", positive);
            }
            foreach (string setting in new[] { "configured with", "configured to allow", "set to tolerate",
                         "permits", "ignores", "accepts", "expects", "capped at", "allows up to" })
            foreach (string amount in new[] { $"{article} {name}", $"3 {name}s" })
            {
                Probe($"{monitor}{setting} {amount}", false);
                Probe($"{monitor}{setting} {amount}; DXGI_ERROR_DEVICE_HUNG", true);
                Probe($"{monitor}{setting} {amount} but reported 1 GPU failure", true);
            }
            foreach (string label in new[] { name, name + "s" })
            {
                Probe($"{monitor}{label} count=0", false);
                Probe($"{monitor}{label} count=1", true);
                foreach (string join in joins)
                {
                    string field = $"{monitor}detected 0 errors{join}{label} count=";
                    Probe(field + "0", false);
                    Probe(field + "1", true);
                    string threshold = $"{monitor}detected 0 errors{join}reported the {label} threshold of 5 {name}s";
                    Probe(threshold + " was exceeded", true);
                    Probe(threshold + " was not exceeded", false);
                }
            }
        }
        foreach (string qualifier in qualifiers)
        {
            foreach (string incident in new[] { "crash", "page fault", "hang" })
            {
                foreach (string field in new[] { "frame=0", "frame = 0", "frame:0", "tick=0", "frame.id=0",
                             "frame=10", "session.id=0", "the frame=0" })
                {
                    string report = $"GPU: {qualifier}{incident} at {field}";
                    Probe(report, true);
                    Probe(report + " caused a reset", true);
                    Probe(report + " was not detected", false);
                    Probe(report + " count=0", false);
                }
                foreach (string place in new[] { "on GPU 0", "on the primary adapter", "during the current session" })
                {
                    string report = $"GPU: {qualifier}{incident} {place}";
                    foreach (string status in new[] { "false", "none", "no", "off", "disabled", "n/a" })
                    {
                        Probe($"{report} {status}", false);
                        Probe($"{report} {status}; DXGI_ERROR_DEVICE_HUNG", true);
                    }
                    foreach (string feature in new[] { "recovery", "monitoring", "crash reporting", "crash dumps", "telemetry" })
                    foreach (string state in new[] { "disabled", "off", "enabled" })
                    {
                        string configured = $"{report} with {feature} {state}";
                        Probe(configured, true);
                        Probe(configured + " was not detected", false);
                        Probe(configured + " has not occurred", false);
                        Probe(configured + " was detected", true);
                        Probe(configured + " count=0", false);
                        string subject = $"{qualifier}{incident} {place} with {feature} {state}";
                        Probe($"GPU: did not detect a crash or a {subject} caused a reset", true);
                        Probe($"{monitor}configured to allow 0 errors, 1 {subject} caused a reset", true);
                    }
                    foreach (string artifact in new[] { "dump file", "crash dump", "report", "log file" })
                    foreach (string missing in new[] { "not found", "was not found", "not present", "not recorded" })
                        Probe($"{report} with {artifact} {missing}", true);
                }
            }
            foreach (string incident in new[] { "crash", "page fault", "hang" })
            foreach (string location in new[] { "", " on GPU 1", " on the primary adapter",
                         " during the current session", " at game startup" })
            {
                string subject = qualifier + incident + location;
                foreach (string setting in new[] { "frame limit=60", "frame budget: 16.7", "render threshold=5" })
                {
                    string report = $"GPU: {setting} {subject}";
                    Probe(report, true);
                    Probe(report + " detected", true);
                    Probe(report + " was observed", true);
                    Probe(report + " caused a reset", true);
                    Probe(report + " triggered a reset", true);
                    Probe(report + " was not detected", false);
                    Probe(report + " has not occurred", false);
                    Probe(report + " was not detected; GPU crash occurred", true);
                }
                foreach (string setting in new[] { "configured to allow", "allows up to", "set to tolerate" })
                foreach (string join in new[] { ", ", " and ", ", and ", " or " })
                {
                    string allowance = $"{monitor}{setting} 0 errors{join}1 {subject}";
                    Probe(allowance, false);
                    Probe(allowance + " was detected", true);
                    Probe(allowance + " has caused a reset", true);
                }
            }
            foreach (string verb in new[] { "did not detect", "didn't see", "never observed", "has not found" })
            foreach (string either in new[] { "", "either " })
            foreach (string second in new[] { "crash", "page fault", "hang", "failure" })
            {
                string list = $"GPU: {verb} {either}a crash or a {qualifier}{second}";
                Probe(list, false);
                Probe(list + "; GPU crash detected", true);
                foreach (string join in new[] { " or ", ", or " })
                foreach (string middle in new[] { "a hang", "an error", "a hang, a fatal crash" })
                {
                    string series = $"GPU: {verb} {either}a crash, {middle}{join}a {qualifier}{second}";
                    Probe(series, false);
                    Probe(series + "; DXGI_ERROR_DEVICE_HUNG", true);
                    if (second != "failure")
                    {
                        foreach (string place in new[] { "on GPU 0", "on the primary adapter", "during the current session", "at frame=0" })
                        {
                            string last = $"{series} {place}";
                            Probe(last, false);
                            Probe(last + " caused by the driver", false);
                            Probe(last + " caused a reset", true);
                            Probe(last + " has triggered recovery", true);
                        }
                    }
                }
            }
            foreach (string duration in new[] { "60", "60s", "60000ms" })
                Probe($"{monitor}{qualifier}timeout={duration}", false);
            foreach (string plural in new[] { "", "s" })
            foreach (string separator in new[] { ", ", " " })
            {
                string inputs = $"{qualifier}error{plural} count=2";
                string success = $"{qualifier}failure{plural} count=0";
                string recovery = "GPU hang recovery: ";
                Probe(recovery + inputs + separator + success, false);
                Probe(recovery + success + separator + inputs, false);
                Probe(recovery + inputs + separator + $"{qualifier}timeout{plural} count=0" + separator + success, false);
                Probe(recovery + inputs + separator + $"{qualifier}timeout{plural} count=1" + separator + success, true);
                Probe(recovery + inputs + separator + $"{qualifier}failure{plural} count=1", true);
            }
        }
        foreach (string section in new[] { "GPU", "DRED", "DX12", "D3D12" })
        foreach (string incident in new[] { "page fault", "crash", "faults", "page faults" })
        foreach (string value in new[] { "", " of 5", " (5)", "=5", ": 5", " of 5 errors", " of 5 page faults" })
        {
            string threshold = $"{section}: {incident} threshold{value}";
            Probe(threshold + " was exceeded", true);
            Probe(threshold + " has been exceeded", true);
            Probe(threshold + " was not exceeded", false);
            Probe(threshold + " was exceeded=false", false);
            Probe(threshold + " was configured", false);
            Probe(threshold + " was configured; GPU crash detected", true);
        }
        foreach (string action in new[] { "login", "user login", "account sign-in", "the network connection" })
        foreach (string separator in new[] { ", ", "; " })
        {
            string previous = $"{monitor}detected 0 errors{separator}";
            Probe($"{previous}1 error, {action} failed", false);
            Probe($"{previous}1 GPU error, {action} failed", true);
            Probe($"{previous}1 error, {action} failed; GPU crash detected", true);
            foreach (string count in new[] { "1", "one", "an" })
            foreach (string outcome in new[] { "timed out", "timed-out", "was aborted", "expired" })
            {
                string qualified = count == "an" ? "a" : count;
                Probe($"{previous}{count} error, {action} {outcome}", false);
                Probe($"{previous}{qualified} GPU error, {action} {outcome}", true);
            }
        }
        foreach (string action in new[] { "GPU recovery", "the GPU reset", "DRED initialization", "DX12 setup" })
        foreach (string separator in new[] { ", ", "; " })
        foreach (string count in new[] { "1 error", "2 errors" })
            Probe($"{monitor}detected 0 errors{separator}{count}, {action} failed", true);
        foreach (string count in new[] { "1 error", "one error", "an error", "2 errors" })
        foreach (string outcome in new[] { "timed out", "expired", "was aborted" })
            Probe($"{monitor}detected 0 errors, {count}, GPU recovery {outcome}", true);
        foreach (string phrase in new[] { "on adapter 0", "during the current session", "under heavy load",
                     "at game startup", "at game launch", "at game shutdown", "at game exit", "in the last game run",
                     "during the game match", "during this game round", "at application startup", "at driver init",
                     "during mission load", "at level load", "at system exit" })
        foreach (string join in new[] { " -- ", " and ", " then " })
        {
            string report = $"GPU hang timeout{join}detected {phrase}";
            foreach (string status in new[] { ": false", "=false", " count=0", " (total: 0)" })
                Probe(report + status, false);
            foreach (string status in new[] { " retries=0", " session.id=0", ": true", " count=2" })
                Probe(report + status, true);
        }
        check(failures == 0, $"GPU matrix: {cases} cases, {failures} failures");
    }
}

using System.Text.Json;

namespace Clonedivers.Tests;

static class TelemetryTests
{
    public static void Run(string root,Action<bool,string> check)
    {
        check(TelemetryStore.ValidEndpoint("https://collector.example/") && !TelemetryStore.ValidEndpoint("http://collector.example/") && !TelemetryStore.ValidEndpoint("https://user:password@collector.example/") && !TelemetryStore.ValidEndpoint("https://collector.example/?secret=yes"),"telemetry only sends credentials to a plain HTTPS origin");
        var fields=TelemetryStore.ParseFrame(new[]{"Application","ProcessID","SwapChainAddress","CPUFrameTime","GPUBusy","Runtime","PresentMode"},"helldivers2.exe,42,0xabcd,16.5,NaN,DXGI,Hardware: Independent Flip");
        check(!fields.ContainsKey("Application")&&!fields.ContainsKey("ProcessID") && fields["SwapChainAddress"] is string && fields["CPUFrameTime"] is double ms && ms==16.5 && fields["GPUBusy"] is null,"frame parser retains timing and swapchain while dropping identity fields and invalid numbers");
        check(TelemetryStore.ParseFrame(new[]{"CPUFrameTime"},"1,2").Count==0,"malformed frame rows are rejected");
        var folder=Path.Combine(root,"telemetry");
        var chunk=new TelemetryStore.Chunk(1,new('a',32),new('b',32),new('c',32),"Tester",new[]{new TelemetryStore.Row("event",DateTimeOffset.UtcNow,new(){["event"]="game-exit-observed"})});
        var path=TelemetryStore.Save(chunk,folder);
        using(var doc=JsonDocument.Parse(File.ReadAllText(path)))check(doc.RootElement.GetProperty("records")[0].GetProperty("kind").GetString()=="event","queued telemetry matches receiver schema");
        TelemetryStore.Save(chunk,folder);check(Directory.GetFiles(folder,"*.json").Length==1,"retrying a queued chunk keeps its stable ID");
        var huge=chunk with {Records=new[]{new TelemetryStore.Row("context",DateTimeOffset.UtcNow,new(){["data"]=new string('x',TelemetryStore.MaxChunkBytes)})}};
        var rejected=false;try{TelemetryStore.Save(huge,folder);}catch(InvalidDataException){rejected=true;}
        check(rejected,"oversized queue entries are rejected before writing");
        TelemetryStore.Prune(folder,1);check(!File.Exists(path),"offline queue enforces a hard storage limit");
        var disabled=new TelemetrySettings();check(TelemetryStore.Upload(disabled,CancellationToken.None,folder).GetAwaiter().GetResult()==0,"disabled sharing never uploads queued records");
        var queueTimer = System.Diagnostics.Stopwatch.StartNew();
        var sample = chunk with { Nickname = "token=SampleVal", Records = [
            new("context", DateTimeOffset.UnixEpoch, new() {
                ["token"] = "SampleVal", ["cpu"] = @"C:\Users\SampleUser\log 12345678901234567",
                ["gpu"] = "error token=SampleVal", ["account"] = 76561198012345678L, ["logicalProcessors"] = 8 })] };
        var stored = File.ReadAllText(TelemetryStore.Save(sample, folder));
        check(!stored.Contains("Sample") && !stored.Contains("76561198012345678") && !stored.Contains("12345678901234567") &&
            stored.Contains(chunk.SessionId) && stored.Contains("\"logicalProcessors\":8"),
            "Telemetry masks free text while retaining protocol IDs and numeric measurements");

        // Different device, so even an intact file must stay local.
        var other = new TelemetrySettings { Enabled = true, Endpoint = "https://collector.invalid/",
            DeviceId = new string('d', 32), Token = new string('e', 64) };
        File.WriteAllText(path, stored, System.Text.Encoding.UTF8);
        var random = new Random(23004);
        string[] corrupt = ["", "null", "{}", """{"deviceId":"\uD800","chunkId":"broken"}""",
            stored.Replace("\"logicalProcessors\":8", "\"logicalProcessors\":\"\\uD800\"")];
        var badPaths = new List<string>();
        for (int i = 0; i < 24; i++)
        {
            var badPath = Path.Combine(folder, i.ToString("x32") + ".json");
            var data = i < corrupt.Length ? corrupt[i] : stored[..random.Next(stored.Length)];
            File.WriteAllText(badPath, data.Replace(chunk.ChunkId, i.ToString("x32")));
            badPaths.Add(badPath);
        }
        check(Task.Run(() => TelemetryStore.Upload(other, CancellationToken.None, folder)).GetAwaiter().GetResult() == 0 &&
            File.ReadAllText(path) == stored && badPaths.All(f => !File.Exists(f) && File.Exists(Path.ChangeExtension(f, "invalid"))),
            "Only malformed chunks quarantined, BOM-prefixed foreign chunk preserved without upload");
        check(queueTimer.ElapsedMilliseconds < 1500, $"Wave 23 queue fuzz 26 cases in {queueTimer.Elapsed.TotalMilliseconds:F2} ms");
    }
}

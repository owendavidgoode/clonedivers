using System.Net;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Interactivity;
using Avalonia.Threading;
using Clonedivers.Ui;
using Button = Avalonia.Controls.Button;

namespace Clonedivers.Tests;

internal static class V29FeaturesTests
{
    internal static async Task Run(string root, Action<bool, string> check)
    {
        var area = Path.Combine(root, "v29-features-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(area);
        try
        {
            await TestParallelPrefetchAndHardlinkStagingAsync(area, check);
            await TestSquadLoadoutCodesAndLobbyParityAsync(area, check);
            TestCockpitCommsAndSidearmModelAndAudio(area, check);
            TestFramePacingAdvisorAndMemorySummary(check);
            if (Avalonia.Application.Current == null)
            {
                LauncherRedesignTests.RunDesktopFixture(keep =>
                    TestUiCockpitOfflineCodesAndPacingSnoozeAsync(Path.Combine(area, "ui"), check, keep));
            }
        }
        finally
        {
            PackArtifactEngine.ClearReadOnlyInDirectory(area);
        }
    }

    static async Task TestParallelPrefetchAndHardlinkStagingAsync(string area, Action<bool, string> check)
    {
        // 1. Bounded 4-stream parallel prefetch + HTTP Range resume + monotonic aggregate progress
        var prefetchRoot = Path.Combine(area, "prefetch", "Clonedivers-HellForge-cache");
        Directory.CreateDirectory(prefetchRoot);
        var files = new List<PackFile>();
        var payloads = new Dictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < 8; i++)
        {
            var body = Encoding.ASCII.GetBytes($"shard-{i}-" + new string((char)('A' + i), 32768));
            var sha = Convert.ToHexString(SHA256.HashData(body)).ToLowerInvariant();
            payloads[sha] = body;
            files.Add(new PackFile
            {
                Name = $"asset_{i}.patch_0",
                Size = body.Length,
                Sha256 = sha,
                Url = $"https://github.com/owendavidgoode/clonedivers/releases/download/v2.9.0/asset_{i}.patch_0"
            });
        }

        // Seed a half-downloaded .partial for asset_0 to verify resume accounting
        var exportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var dlCache = HellForgePack.DownloadCache(exportDir);
        Directory.CreateDirectory(dlCache);
        var resumedFile = files[0];
        var resumedBytes = payloads[resumedFile.Sha256];
        int halfLen = resumedBytes.Length / 2;
        await File.WriteAllBytesAsync(Path.Combine(dlCache, resumedFile.Sha256 + ".partial"), resumedBytes.AsMemory(0, halfLen).ToArray());

        var selection = new HellForgePack.Selection("clonedivers", "full", "v29-test", HellForgePack.SupportedBuild, files[0].Sha256, new(), files);
        var plan = new HellForgePack.Plan(selection, exportDir, new());

        int inFlight = 0;
        int maxConcurrent = 0;
        long observedResumedStart = -1;
        var byteReports = new List<(long Done, long Total)>();
        var richReports = new List<OperationProgress>();

        async Task SimulatedDownloadAsync(PackFile asset, string partialPath, IProgress<(long Done, long Total)> prog, CancellationToken ct)
        {
            int cur = Interlocked.Increment(ref inFlight);
            while (true)
            {
                int prev = Volatile.Read(ref maxConcurrent);
                if (cur <= prev || Interlocked.CompareExchange(ref maxConcurrent, cur, prev) == prev) break;
            }
            try
            {
                var full = payloads[asset.Sha256];
                long existing = File.Exists(partialPath) ? new FileInfo(partialPath).Length : 0;
                if (asset.Name == resumedFile.Name)
                    Interlocked.Exchange(ref observedResumedStart, existing);
                prog.Report((existing, full.Length));
                await Task.Delay(45, ct);
                using (var fs = new FileStream(partialPath, FileMode.OpenOrCreate, FileAccess.Write, FileShare.None))
                {
                    fs.Seek(existing, SeekOrigin.Begin);
                    await fs.WriteAsync(full.AsMemory((int)existing), ct);
                }
                prog.Report((full.Length, full.Length));
            }
            finally
            {
                Interlocked.Decrement(ref inFlight);
            }
        }

        await HellForgePack.ExportAsync(
            plan,
            download: true,
            progress: null,
            ct: CancellationToken.None,
            availableBytes: _ => long.MaxValue,
            bytes: new SyncProgress<(long Done, long Total)>(p => { lock (byteReports) byteReports.Add(p); }),
            downloadWithProgress: SimulatedDownloadAsync,
            richProgress: new SyncProgress<OperationProgress>(p => { lock (richReports) richReports.Add(p); }));

        await HellForgePack.VerifyAsync(exportDir, selection);
        bool monotonic = byteReports.Count >= 4 &&
                         byteReports.Zip(byteReports.Skip(1)).All(p => p.First.Done <= p.Second.Done) &&
                         byteReports[^1] == (plan.Bytes, plan.Bytes);
        check(maxConcurrent is >= 2 and <= 4, $"4-stream prefetch bounds concurrent downloads (observed max={maxConcurrent}, limit=4)");
        check(observedResumedStart == halfLen, "4-stream prefetch preserves existing .partial byte offset for HTTP Range resume");
        check(monotonic && richReports.Count > 0, "4-stream prefetch emits monotonic aggregate byte and SpeedTracker progress");

        var firstExportedBlob = Path.Combine(exportDir, files[0].Name);
        check((File.GetAttributes(firstExportedBlob) & FileAttributes.ReadOnly) != 0,
            "completed export seals immutable pack blobs with FileAttributes.ReadOnly");

        // 2. LinkOrCopyVerifiedAsync same-volume hardlink (same FileId/inode) + ReadOnly + steamapps\common\ refusal
        var secondExportDir = Path.Combine(prefetchRoot, "exports", "empire-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(secondExportDir);
        var linkedTarget = Path.Combine(secondExportDir, files[0].Name);
        var linkSha = await PackArtifactEngine.LinkOrCopyVerifiedAsync(
            firstExportedBlob, linkedTarget, files[0].Size, files[0].Sha256);
        var snapSrc = Pack.FileSnapshot.ForCache(firstExportedBlob);
        var snapDst = Pack.FileSnapshot.ForCache(linkedTarget);
        check(linkSha == files[0].Sha256 &&
              snapSrc is { } s1 && snapDst is { } s2 &&
              s1.Volume == s2.Volume && s1.IdLow == s2.IdLow && s1.IdHigh == s2.IdHigh &&
              (File.GetAttributes(linkedTarget) & FileAttributes.ReadOnly) != 0,
            "LinkOrCopyVerifiedAsync hardlinks same-volume managed immutable blobs (identical FileId/inode) and preserves ReadOnly");

        var deepLinkDir = Path.Combine(
            secondExportDir,
            new string('d', Math.Max(32, 272 - secondExportDir.Length - files[0].Name.Length - 2)));
        Directory.CreateDirectory(deepLinkDir);
        var deepLinkedTarget = Path.Combine(deepLinkDir, files[0].Name);
        var deepLinkSha = await PackArtifactEngine.LinkOrCopyVerifiedAsync(
            firstExportedBlob, deepLinkedTarget, files[0].Size, files[0].Sha256);
        var snapDeepDst = Pack.FileSnapshot.ForCache(deepLinkedTarget);
        check(deepLinkedTarget.Length >= 265 &&
              deepLinkSha == files[0].Sha256 &&
              snapSrc is { } ds1 && snapDeepDst is { } ds2 &&
              ds1.Volume == ds2.Volume && ds1.IdLow == ds2.IdLow && ds1.IdHigh == ds2.IdHigh,
            "LinkOrCopyVerifiedAsync hardlinks paths exceeding Win32 MAX_PATH (260 chars) via extended-length prefix");
        PackArtifactEngine.DeleteFileClearingReadOnly(deepLinkedTarget);
        Directory.Delete(deepLinkDir, recursive: false);

        // steamapps\common\ MUST NEVER be hardlinked or marked ReadOnly!
        var steamCommonFile = Path.Combine(area, "SteamLibrary", "steamapps", "common", "Helldivers 2", "data", "orig.patch_0");
        Directory.CreateDirectory(Path.GetDirectoryName(steamCommonFile)!);
        await File.WriteAllBytesAsync(steamCommonFile, payloads[files[1].Sha256]);
        var steamTarget = Path.Combine(secondExportDir, files[1].Name);
        var steamCopySha = await PackArtifactEngine.LinkOrCopyVerifiedAsync(
            steamCommonFile, steamTarget, files[1].Size, files[1].Sha256);
        var snapSteam = Pack.FileSnapshot.ForCache(steamCommonFile);
        var snapSteamTarget = Pack.FileSnapshot.ForCache(steamTarget);
        check(steamCopySha == files[1].Sha256 &&
              snapSteam is { } st1 && snapSteamTarget is { } st2 &&
              !(st1.Volume == st2.Volume && st1.IdLow == st2.IdLow && st1.IdHigh == st2.IdHigh) &&
              (File.GetAttributes(steamCommonFile) & FileAttributes.ReadOnly) == 0,
            "LinkOrCopyVerifiedAsync never hardlinks or marks ReadOnly on files inside steamapps\\common\\");

        // Digest mismatch guard refuses and cleans up target
        var badTarget = Path.Combine(secondExportDir, "bad.patch_0");
        bool badRefused = false;
        try
        {
            await PackArtifactEngine.LinkOrCopyVerifiedAsync(firstExportedBlob, badTarget, files[0].Size, new string('f', 64));
        }
        catch (InvalidDataException) { badRefused = true; }
        check(badRefused && !File.Exists(badTarget),
            "LinkOrCopyVerifiedAsync verifies source digest before linking and leaves no unverified target on mismatch");

        // 3. Same-volume linkable byte discounting in EnsureStagingAndInstallCapacity + 4-stream working space sum
        var fakeInstall = Path.Combine(area, "prefetch", "HellForge");
        Directory.CreateDirectory(fakeInstall);
        var reusePlan = new HellForgePack.Plan(
            selection with { Files = [files[0]] },
            Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N")),
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[0].Sha256] = firstExportedBlob });
        long exactDiscountedBudget = reusePlan.Bytes + 65536L + HellForgePack.ExportReserve;
        PackArtifactEngine.EnsureStagingAndInstallCapacity(
            fakeInstall,
            prefetchRoot,
            reusePlan,
            existingInstalledPackBytes: files[0].Size,
            availableBytes: _ => exactDiscountedBudget);
        check(true, "EnsureStagingAndInstallCapacity discounts same-volume linkable managed cache and installed backup bytes");

        // 4-stream missing-file working space must sum top-4 concurrent downloads, not just 1 max file
        var fourStreamInstall = Path.Combine(area, "four-stream-budget", "HellForge");
        var fourStreamCacheRoot = Path.Combine(area, "four-stream-budget", "Clonedivers-HellForge-cache");
        Directory.CreateDirectory(fourStreamInstall);
        Directory.CreateDirectory(fourStreamCacheRoot);
        var fourStreamMissingPlan = new HellForgePack.Plan(
            selection with { Files = files.Take(5).ToList() },
            Path.Combine(fourStreamCacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N")),
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase));
        long singleFileInsufficientBudget = fourStreamMissingPlan.Bytes + files[0].Size + HellForgePack.ExportReserve + 65536L;
        bool rejectedSingleFileBudget = false;
        try
        {
            PackArtifactEngine.EnsureStagingAndInstallCapacity(
                fourStreamInstall, fourStreamCacheRoot, fourStreamMissingPlan, existingInstalledPackBytes: 0,
                availableBytes: _ => singleFileInsufficientBudget);
        }
        catch (IOException) { rejectedSingleFileBudget = true; }
        check(rejectedSingleFileBudget,
            "EnsureStagingAndInstallCapacity rejects free space that only reserves 1 concurrent download instead of 4 streams");

        // Fallback physical copy capacity recheck when hardlink creation fails
        var fallbackTarget = Path.Combine(secondExportDir, "fallback-lowspace.patch_0");
        bool rejectedLowSpaceFallback = false;
        PackArtifactEngine.HardLinkOverrideForTests = (_, _) => false;
        try
        {
            await PackArtifactEngine.LinkOrCopyVerifiedAsync(
                firstExportedBlob, fallbackTarget, files[0].Size, files[0].Sha256,
                availableBytes: _ => files[0].Size); // lacks ExportReserve
        }
        catch (IOException) { rejectedLowSpaceFallback = true; }
        finally { PackArtifactEngine.HardLinkOverrideForTests = null; }
        check(rejectedLowSpaceFallback && !File.Exists(fallbackTarget),
            "LinkOrCopyVerifiedAsync rechecks free space before falling back from failed hardlink to physical copy");

        // Competing writer safety: failed TryCreateNativeHardLink must NEVER delete an existing destination created concurrently
        var competingTarget = Path.Combine(secondExportDir, "competing.patch_0");
        var competingBytes = Encoding.UTF8.GetBytes("competing-writer-owned-payload");
        bool competingRefused = false;
        PackArtifactEngine.HardLinkOverrideForTests = (_, dst) =>
        {
            File.WriteAllBytes(dst, competingBytes);
            return false;
        };
        try
        {
            await PackArtifactEngine.LinkOrCopyVerifiedAsync(
                firstExportedBlob, competingTarget, files[0].Size, files[0].Sha256);
        }
        catch (IOException) { competingRefused = true; }
        finally { PackArtifactEngine.HardLinkOverrideForTests = null; }
        check(competingRefused && File.Exists(competingTarget) && File.ReadAllBytes(competingTarget).SequenceEqual(competingBytes),
            "LinkOrCopyVerifiedAsync never deletes a competing writer's destination file when native hardlink creation fails");
        File.Delete(competingTarget);

        // End-to-end ExportAsync competing-writer test: outer catch cleanup MUST NOT delete a file owned by another writer!
        var competingExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var competingExportTarget = Path.Combine(competingExportDir, files[0].Name);
        var competingExportPlan = new HellForgePack.Plan(
            selection with { Files = [files[0]] },
            competingExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[0].Sha256] = firstExportedBlob });
        bool exportCompetingRefused = false;
        PackArtifactEngine.HardLinkOverrideForTests = (_, dst) =>
        {
            Directory.CreateDirectory(Path.GetDirectoryName(dst)!);
            File.WriteAllBytes(dst, competingBytes);
            return false;
        };
        try
        {
            await HellForgePack.ExportAsync(
                competingExportPlan,
                download: false,
                progress: null,
                ct: CancellationToken.None,
                availableBytes: _ => long.MaxValue);
        }
        catch (IOException) { exportCompetingRefused = true; }
        finally { PackArtifactEngine.HardLinkOverrideForTests = null; }
        check(exportCompetingRefused &&
              File.Exists(competingExportTarget) &&
              File.ReadAllBytes(competingExportTarget).SequenceEqual(competingBytes),
            "HellForgePack.ExportAsync outer failure cleanup never deletes a competing writer's file");
        HellForgePack.DeleteStorageFolder(prefetchRoot, competingExportDir);

        // Competing-writer metadata & download.lock lease collision safety (verified past upfront output check!):
        // 1) Failed download.lock acquisition happens BEFORE plan.Output is created, and if a winning writer creates
        //    plan.Output concurrently while holding download.lock, the losing writer MUST NOT delete or resume-mark it!
        var leaseCollisionDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var leaseCollisionPlan = new HellForgePack.Plan(
            selection with { Files = [files[0]] },
            leaseCollisionDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[0].Sha256] = firstExportedBlob });
        string? leaseErrorMsg = null;
        Directory.CreateDirectory(HellForgePack.DownloadCache(leaseCollisionDir));
        using (var heldLease = new FileStream(Path.Combine(HellForgePack.DownloadCache(leaseCollisionDir), "download.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None))
        {
            try
            {
                await HellForgePack.ExportAsync(leaseCollisionPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
            }
            catch (IOException ex) { leaseErrorMsg = ex.Message; }
        }
        check(leaseErrorMsg != null &&
              !leaseErrorMsg.Contains("Output already exists", StringComparison.OrdinalIgnoreCase) &&
              !Directory.Exists(leaseCollisionDir),
            "HellForgePack.ExportAsync acquires download.lock before creating plan.Output so losing writers never touch disk");

        // 2) Exclusive metadata creation: inject competing manifest.json and receipt AFTER payload copy
        //    (past line-554 upfront check & download.lock!) and prove FileMode.CreateNew refuses without truncation/deletion!
        foreach (var metaLeaf in new[] { "manifest.json", HellForgePack.ReceiptName })
        {
            var metaCollisionDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
            var metaPayloadTarget = Path.Combine(metaCollisionDir, files[1].Name);
            var metaCollisionPath = Path.Combine(metaCollisionDir, metaLeaf);
            var metaBytes = Encoding.UTF8.GetBytes("{\"owner\":\"competing-" + metaLeaf + "\"}");
            var metaPlan = new HellForgePack.Plan(
                selection with { Files = [files[1]] },
                metaCollisionDir,
                new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
            bool injectedAtLiveStage = false;
            string? metaErrorMsg = null;
            PackArtifactEngine.AfterCopyHandleClosedForTests = closedTarget =>
            {
                if (!string.Equals(Path.GetFullPath(closedTarget), Path.GetFullPath(metaPayloadTarget), PlatformPaths.Comparison))
                    return;
                injectedAtLiveStage = true;
                File.WriteAllBytes(metaCollisionPath, metaBytes);
            };
            try
            {
                await HellForgePack.ExportAsync(metaPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
            }
            catch (IOException ex) { metaErrorMsg = ex.Message; }
            finally { PackArtifactEngine.AfterCopyHandleClosedForTests = null; }
            check(injectedAtLiveStage &&
                  metaErrorMsg != null &&
                  !metaErrorMsg.Contains("Output already exists", StringComparison.OrdinalIgnoreCase) &&
                  File.Exists(metaCollisionPath) &&
                  File.ReadAllBytes(metaCollisionPath).SequenceEqual(metaBytes),
                $"HellForgePack.ExportAsync exclusively creates '{metaLeaf}' and preserves competing writer metadata on collision");
            HellForgePack.DeleteStorageFolder(prefetchRoot, metaCollisionDir);
        }

        // Untrusted donor isolation: arbitrary third-party mods/pack.* and unowned exports/* with unvalidated receipts
        // MUST NOT be treated as immutable hardlink sources — ExportAsync must copy them and keep donor attributes writable!
        var userModDonorDir = Path.Combine(area, "user-donors", "mods", "pack.user-custom-1234");
        Directory.CreateDirectory(userModDonorDir);
        var userModDonorBlob = Path.Combine(userModDonorDir, "donor.patch_0");
        await File.WriteAllBytesAsync(userModDonorBlob, payloads[files[2].Sha256]);
        var unownedExportDonorDir = Path.Combine(area, "user-donors", "exports", "user-folder-not-guid");
        Directory.CreateDirectory(unownedExportDonorDir);
        var unownedExportBlob = Path.Combine(unownedExportDonorDir, "donor2.patch_0");
        await File.WriteAllBytesAsync(unownedExportBlob, payloads[files[3].Sha256]);
        await File.WriteAllTextAsync(Path.Combine(unownedExportDonorDir, HellForgePack.ReceiptName), "{}");
        check(!PackArtifactEngine.IsManagedImmutableBlobSource(userModDonorBlob) &&
              !PackArtifactEngine.IsManagedImmutableBlobSource(unownedExportBlob),
            "IsManagedImmutableBlobSource rejects arbitrary mods/pack.* donors and unvalidated export receipts");
        var donorTestExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var donorTestPlan = new HellForgePack.Plan(
            selection with { Files = [files[2], files[3]] },
            donorTestExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
            {
                [files[2].Sha256] = userModDonorBlob,
                [files[3].Sha256] = unownedExportBlob
            });
        await HellForgePack.ExportAsync(donorTestPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        var donorSnapSrc = Pack.FileSnapshot.ForCache(userModDonorBlob)!.Value;
        var donorSnapExported = Pack.FileSnapshot.ForCache(Path.Combine(donorTestExportDir, files[2].Name))!.Value;
        check((donorSnapSrc.IdLow != donorSnapExported.IdLow || donorSnapSrc.IdHigh != donorSnapExported.IdHigh) &&
              (File.GetAttributes(userModDonorBlob) & FileAttributes.ReadOnly) == 0 &&
              (File.GetAttributes(unownedExportBlob) & FileAttributes.ReadOnly) == 0,
            "HellForgePack.ExportAsync copies untrusted donors instead of hardlinking and never marks user donors ReadOnly");
        HellForgePack.DeleteStorageFolder(prefetchRoot, donorTestExportDir);

        // Handle-captured FileSnapshot continuity: same-size replacement immediately after CopyAndHash closes its
        // destination handle (BEFORE RecordVerifiedTarget runs!) MUST fail closed and never poison artifact-hashes-v1.json!
        var immediateTamperDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var immediateTamperTarget = Path.Combine(immediateTamperDir, files[1].Name);
        var immediateReplacement = Encoding.ASCII.GetBytes("EARLY--" + new string('Q', (int)files[1].Size - 7));
        var immediateTamperPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            immediateTamperDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        bool immediateTamperDetected = false;
        PackArtifactEngine.AfterCopyHandleClosedForTests = closedTarget =>
        {
            if (!string.Equals(Path.GetFullPath(closedTarget), Path.GetFullPath(immediateTamperTarget), PlatformPaths.Comparison))
                return;
            var swap = closedTarget + ".early-swap";
            File.WriteAllBytes(swap, immediateReplacement);
            PackArtifactEngine.ClearReadOnlyIfPresent(closedTarget);
            File.Move(swap, closedTarget, overwrite: true);
        };
        try
        {
            await HellForgePack.ExportAsync(
                immediateTamperPlan,
                download: false,
                progress: null,
                ct: CancellationToken.None,
                availableBytes: _ => long.MaxValue);
        }
        catch (InvalidDataException) { immediateTamperDetected = true; }
        finally { PackArtifactEngine.AfterCopyHandleClosedForTests = null; }
        var cacheAfterImmediateTamper = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        check(immediateTamperDetected &&
              !File.Exists(Path.Combine(immediateTamperDir, HellForgePack.ReceiptName)) &&
              !cacheAfterImmediateTamper.ContainsKey(Path.GetFullPath(immediateTamperTarget)),
            "HellForgePack.ExportAsync detects replacement in the post-close/pre-RecordVerifiedTarget window via handle-captured FileSnapshot");
        if (Directory.Exists(immediateTamperDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, immediateTamperDir);

        // Same-inode in-place rewrite with restored LastWriteTimeUtc on a copy/link target MUST fail closed via ChangeTime/USN + read-locked rehash!
        var inplaceTamperDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var inplaceTamperTarget = Path.Combine(inplaceTamperDir, files[1].Name);
        var inplaceTamperBytes = Encoding.ASCII.GetBytes("INPLACE-" + new string('W', (int)files[1].Size - 8));
        var inplaceTamperPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            inplaceTamperDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        bool inplaceTamperDetected = false;
        HellForgePack.BeforeExportSealForTests = outDir =>
        {
            var victim = Path.Combine(outDir, files[1].Name);
            var origWriteUtc = File.GetLastWriteTimeUtc(victim);
            PackArtifactEngine.ClearReadOnlyIfPresent(victim);
            using (var rw = new FileStream(victim, FileMode.Open, FileAccess.Write, FileShare.None))
            {
                rw.Write(inplaceTamperBytes, 0, inplaceTamperBytes.Length);
                rw.Flush(flushToDisk: true);
            }
            File.SetLastWriteTimeUtc(victim, origWriteUtc);
        };
        try
        {
            await HellForgePack.ExportAsync(inplaceTamperPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        }
        catch (InvalidDataException) { inplaceTamperDetected = true; }
        finally { HellForgePack.BeforeExportSealForTests = null; }
        var cacheAfterInplace = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        check(inplaceTamperDetected &&
              !File.Exists(Path.Combine(inplaceTamperDir, HellForgePack.ReceiptName)) &&
              !cacheAfterInplace.ContainsKey(Path.GetFullPath(inplaceTamperTarget)),
            "HellForgePack.ExportAsync detects same-inode in-place rewrite with restored LastWriteTimeUtc and refuses cache publication");
        if (Directory.Exists(inplaceTamperDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, inplaceTamperDir);

        // Same-size file replacement between verification and export sealing MUST fail closed and never poison artifact-hashes-v1.json!
        var tamperExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var tamperTarget = Path.Combine(tamperExportDir, files[1].Name);
        var tamperReplacement = Encoding.ASCII.GetBytes("TAMPER-" + new string('Z', (int)files[1].Size - 7));
        var tamperPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            tamperExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        bool tamperDetected = false;
        HellForgePack.BeforeExportSealForTests = outDir =>
        {
            var victim = Path.Combine(outDir, files[1].Name);
            var tmp = victim + ".swap";
            File.WriteAllBytes(tmp, tamperReplacement);
            PackArtifactEngine.ClearReadOnlyIfPresent(victim);
            File.Move(tmp, victim, overwrite: true);
        };
        try
        {
            await HellForgePack.ExportAsync(
                tamperPlan,
                download: false,
                progress: null,
                ct: CancellationToken.None,
                availableBytes: _ => long.MaxValue);
        }
        catch (InvalidDataException) { tamperDetected = true; }
        finally { HellForgePack.BeforeExportSealForTests = null; }
        var postTamperCache = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        check(tamperDetected &&
              !File.Exists(Path.Combine(tamperExportDir, HellForgePack.ReceiptName)) &&
              !postTamperCache.ContainsKey(Path.GetFullPath(tamperTarget)),
            "HellForgePack.ExportAsync rejects same-size replacement before sealing and never certifies replaced content in hash cache");
        if (Directory.Exists(tamperExportDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, tamperExportDir);

        // Cancelled export retaining hardlinks in .clonedivers-resume must preserve ReadOnly on surviving source blob
        var cancelExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var cancelPlan = new HellForgePack.Plan(
            selection with { Files = [files[0], files[2]] },
            cancelExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[0].Sha256] = firstExportedBlob });
        bool exportCancelled = false;
        try
        {
            await HellForgePack.ExportAsync(
                cancelPlan,
                download: true,
                progress: null,
                ct: CancellationToken.None,
                availableBytes: _ => long.MaxValue,
                downloadWithProgress: (_, _, _, _) => throw new OperationCanceledException());
        }
        catch (OperationCanceledException) { exportCancelled = true; }
        check(exportCancelled &&
              (File.GetAttributes(firstExportedBlob) & FileAttributes.ReadOnly) != 0 &&
              (File.GetAttributes(linkedTarget) & FileAttributes.ReadOnly) != 0,
            "cancelled export preserves FileAttributes.ReadOnly on surviving hardlinked immutable source blobs");
        if (Directory.Exists(cancelExportDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, cancelExportDir);

        // Directory junction/symlink escape guard in MarkFilesReadOnlyInDirectory
        var outsideDir = Path.Combine(area, "outside-unmanaged");
        Directory.CreateDirectory(outsideDir);
        var outsideFile = Path.Combine(outsideDir, "outside.bin");
        await File.WriteAllBytesAsync(outsideFile, [1, 2, 3, 4]);
        var sealRoot = Path.Combine(area, "seal-root");
        Directory.CreateDirectory(sealRoot);
        var linkInside = Path.Combine(sealRoot, "junction-out");
        bool createdDirLink = false;
        try
        {
            Directory.CreateSymbolicLink(linkInside, outsideDir);
            createdDirLink = true;
        }
        catch (Exception)
        {
            if (OperatingSystem.IsWindows())
            {
                using var mk = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("cmd.exe", $"/c mklink /J \"{linkInside}\" \"{outsideDir}\"")
                {
                    CreateNoWindow = true,
                    UseShellExecute = false
                });
                mk?.WaitForExit(5000);
                createdDirLink = Directory.Exists(linkInside);
            }
        }
        if (createdDirLink)
        {
            PackArtifactEngine.MarkFilesReadOnlyInDirectory(sealRoot);
            check((File.GetAttributes(outsideFile) & FileAttributes.ReadOnly) == 0,
                "MarkFilesReadOnlyInDirectory skips directory symlinks/junctions and never seals external files");
            Directory.Delete(linkInside);
        }

        // DeleteStorageFolder clears ReadOnly to unlink exportDir while preserving ReadOnly on surviving hardlink peer!
        HellForgePack.DeleteStorageFolder(prefetchRoot, exportDir);
        check(!Directory.Exists(exportDir) &&
              File.Exists(linkedTarget) &&
              (File.GetAttributes(linkedTarget) & FileAttributes.ReadOnly) != 0,
            "DeleteStorageFolder unlinks sealed export blobs while preserving FileAttributes.ReadOnly on surviving hardlinks");

        // Rollback resealing & intermediate backup-junction rejection:
        // 1) ResealManagedImmutableFolders restores shared ReadOnly on surviving hardlink peers in receipted exports & validated backups after rollback unlinks mods/pack.*
        var resealInstallRoot = Path.Combine(area, "reseal-guard", "HellForge");
        Directory.CreateDirectory(Path.Combine(resealInstallRoot, "mods"));
        var resealClient = new HellForgeClient(
            resealInstallRoot,
            new StubCli((_, _) => JsonSerializer.SerializeToElement(new { ok = true })))
        {
            RequireCliQuiescent = () => { }
        };
        var resealExportDir = Path.Combine(resealClient.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var resealExportPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            resealExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        await HellForgePack.ExportAsync(resealExportPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        var resealExportBlob = Path.Combine(resealExportDir, files[1].Name);

        var validBackupName = "20261227-031500-" + Guid.NewGuid().ToString("N");
        var validBackupDir = Path.Combine(resealClient.CacheRoot, "backups", validBackupName);
        var validPrevPack = Path.Combine(validBackupDir, "previous-pack");
        Directory.CreateDirectory(validPrevPack);
        var validBackupBlob = Path.Combine(validPrevPack, files[1].Name);
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(resealExportBlob, validBackupBlob, files[1].Size, files[1].Sha256);
        var packGuid = HellForgePack.PackId("clonedivers")["pack.".Length..];
        await File.WriteAllTextAsync(Path.Combine(validPrevPack, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Clonedivers Backup" }));
        await File.WriteAllTextAsync(Path.Combine(validBackupDir, "before.json"), JsonSerializer.Serialize(new
        {
            files = new[]
            {
                new { Relative = "manifest.json", Bytes = new FileInfo(Path.Combine(validPrevPack, "manifest.json")).Length, Sha256 = await HellForgePack.HashAsync(Path.Combine(validPrevPack, "manifest.json")) },
                new { Relative = files[1].Name, Bytes = files[1].Size, Sha256 = files[1].Sha256 }
            }
        }, HellForgePack.Json));

        var installedModDir = Path.Combine(resealInstallRoot, "mods", "pack." + packGuid);
        Directory.CreateDirectory(installedModDir);
        File.Copy(Path.Combine(resealExportDir, "manifest.json"), Path.Combine(installedModDir, "manifest.json"));
        File.Copy(Path.Combine(resealExportDir, "clonedivers-export.json"), Path.Combine(installedModDir, "clonedivers-export.json"));
        var installedLinkedBlob = Path.Combine(installedModDir, files[1].Name);
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(resealExportBlob, installedLinkedBlob, files[1].Size, files[1].Sha256);
        resealClient.ResealManagedImmutableFolders();
        var liveInstalledSnap = Pack.FileSnapshot.ForCache(installedLinkedBlob)!.Value;
        var liveBackupSnap = Pack.FileSnapshot.ForCache(validBackupBlob)!.Value;
        bool liveSharedInodeWritable =
            (!OperatingSystem.IsWindows() || (liveInstalledSnap.Volume == liveBackupSnap.Volume && liveInstalledSnap.IdHigh == liveBackupSnap.IdHigh && liveInstalledSnap.IdLow == liveBackupSnap.IdLow)) &&
            (File.GetAttributes(installedLinkedBlob) & FileAttributes.ReadOnly) == 0 &&
            (File.GetAttributes(resealExportBlob) & FileAttributes.ReadOnly) == 0 &&
            (File.GetAttributes(validBackupBlob) & FileAttributes.ReadOnly) == 0;

        // Simulate external CLI unlinking installedModDir, after which resealing restores ReadOnly on surviving export & backup peers:
        Directory.Delete(installedModDir, recursive: true);
        resealClient.ResealManagedImmutableFolders((installedModDir, [files[1].Name]));
        check(liveSharedInodeWritable &&
              (File.GetAttributes(resealExportBlob) & FileAttributes.ReadOnly) != 0 &&
              (File.GetAttributes(validBackupBlob) & FileAttributes.ReadOnly) != 0,
            "ResealManagedImmutableFolders keeps shared hardlink inodes writable while a validated mods/<pack> is live and restores ReadOnly once unlinked");

        // 2) An intermediate directory junction at backups/<timestamp-guid> MUST throw InvalidDataException and NEVER seal external files!
        var externalTargetRoot = Path.Combine(area, "external-backup-junction-target");
        var externalPrevPack = Path.Combine(externalTargetRoot, "previous-pack");
        Directory.CreateDirectory(externalPrevPack);
        var externalUntouchedFile = Path.Combine(externalPrevPack, files[1].Name);
        await File.WriteAllBytesAsync(externalUntouchedFile, payloads[files[1].Sha256]);
        var evilBackupJunction = Path.Combine(resealClient.CacheRoot, "backups", "20261227-031501-" + Guid.NewGuid().ToString("N"));
        if (StorageTests.TryCreateJunction(evilBackupJunction, externalTargetRoot))
        {
            bool rejectedBackupJunction = false;
            try
            {
                resealClient.ResealManagedImmutableFolders();
            }
            catch (InvalidDataException) { rejectedBackupJunction = true; }
            finally
            {
                if (Directory.Exists(evilBackupJunction)) Directory.Delete(evilBackupJunction, recursive: false);
            }
            check(rejectedBackupJunction &&
                  (File.GetAttributes(externalUntouchedFile) & FileAttributes.ReadOnly) == 0,
                "ResealManagedImmutableFolders fails closed on intermediate backup directory junctions without mutating external files");
        }

        // 3) Full InstallPackAsync rollback when old installed pack contains a unique shard ('legacy_only.patch_9')
        //    absent from incoming.Selection.Files MUST restore 'legacy_only.patch_9' and leave live installed mods/<pack>
        //    shards writable (FileAttributes.ReadOnly cleared) so HellForge.Session.exe's game/data hardlinks can unstage cleanly!
        var rbRoot = Path.Combine(area, "rollback-unique-shard", "HellForge");
        Directory.CreateDirectory(Path.Combine(rbRoot, "mods"));
        var rbCommands = new Clonedivers.ModeRollbackTests.Commands(rbRoot, "clonedivers");
        var rbInstalledPack = Path.Combine(rbRoot, "mods", "pack." + packGuid);
        File.Delete(Path.Combine(rbInstalledPack, "sentinel"));
        await File.WriteAllTextAsync(Path.Combine(rbInstalledPack, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Clonedivers Old" }));
        var legacyUniquePath = Path.Combine(rbInstalledPack, "legacy_only.patch_9");
        await File.WriteAllBytesAsync(legacyUniquePath, payloads[files[4].Sha256]);
        PackArtifactEngine.SealFileReadOnlyStrict(legacyUniquePath);
        await File.WriteAllTextAsync(Path.Combine(rbRoot, "mods", "hellforge-mods.json"), "{}");

        var rbClient = new HellForgeClient(rbRoot, rbCommands)
        {
            RequireCliQuiescent = () => { },
            AvailablePackBytes = _ => long.MaxValue
        };

        var rbIncomingDir = Path.Combine(rbClient.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var rbIncomingSel = selection with { Files = [files[1]] }; // lacks legacy_only.patch_9!
        var rbIncomingPlan = new HellForgePack.Plan(
            rbIncomingSel,
            rbIncomingDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        await HellForgePack.ExportAsync(rbIncomingPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);

        string? rbFailure = null;
        try
        {
            await rbClient.InstallPackAsync(rbIncomingDir, rbIncomingSel, progress: null, ct: CancellationToken.None);
        }
        catch (IOException ex) { rbFailure = ex.Message; }
        var restoredUniquePath = Path.Combine(rbInstalledPack, "legacy_only.patch_9");
        var rbSurvivingExportShard = Path.Combine(rbIncomingDir, files[1].Name);
        // Simulate HellForge.Session.exe staging mods/<pack> shard into game/data via real hardlink and unstaging via File.Delete:
        var rbSimGameDataDir = Path.Combine(rbRoot, "game", "data");
        Directory.CreateDirectory(rbSimGameDataDir);
        var rbSimPlacedLink = Path.Combine(rbSimGameDataDir, "9ba626afa44a3aa3.patch_2");
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(restoredUniquePath, rbSimPlacedLink, payloads[files[4].Sha256].Length, files[4].Sha256, setReadOnly: false);
        var rbInstalledSnap = Pack.FileSnapshot.ForCache(restoredUniquePath)!.Value;
        var rbPlacedSnap = Pack.FileSnapshot.ForCache(rbSimPlacedLink)!.Value;
        bool rbSameInode = !OperatingSystem.IsWindows() ||
            (rbInstalledSnap.Volume == rbPlacedSnap.Volume && rbInstalledSnap.IdHigh == rbPlacedSnap.IdHigh && rbInstalledSnap.IdLow == rbPlacedSnap.IdLow);
        File.Delete(rbSimPlacedLink);

        // An unverified/incomplete mods/ folder carrying a recognized pack GUID MUST NOT strip ReadOnly from surviving sealed hardlink peers:
        var unverifiedGuidDir = Path.Combine(rbRoot, "mods", "copied-incomplete-empire");
        Directory.CreateDirectory(unverifiedGuidDir);
        var empGuid = HellForgePack.PackId("empire")["pack.".Length..];
        await File.WriteAllTextAsync(Path.Combine(unverifiedGuidDir, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = empGuid, Name = "Copied Incomplete" }));
        var unverifiedPeerInMods = Path.Combine(unverifiedGuidDir, files[1].Name);
        await PackArtifactEngine.LinkOrCopyVerifiedAsync(rbSurvivingExportShard, unverifiedPeerInMods, files[1].Size, files[1].Sha256, setReadOnly: true);
        rbClient.ResealManagedImmutableFolders();
        bool unverifiedGuidPreservedReadOnly = (File.GetAttributes(rbSurvivingExportShard) & FileAttributes.ReadOnly) != 0;
        PackArtifactEngine.DeleteFileClearingReadOnly(unverifiedPeerInMods);
        Directory.Delete(unverifiedGuidDir, recursive: true);

        bool missingShardRejected = false;
        try
        {
            HellForgeClient.EnsureWritableInstalledShards(rbInstalledPack, ["legacy_only.patch_9", "vanished.patch_99"], requireAllPresent: true);
        }
        catch (FileNotFoundException) { missingShardRejected = true; }
        bool missingFolderRejected = false;
        try
        {
            HellForgeClient.EnsureWritableInstalledShards(Path.Combine(rbRoot, "mods", "vanished-pack"), ["legacy_only.patch_9"], requireAllPresent: true);
        }
        catch (DirectoryNotFoundException) { missingFolderRejected = true; }

        check(rbFailure != null &&
              rbFailure.Contains("restored", StringComparison.OrdinalIgnoreCase) &&
              rbSameInode &&
              missingShardRejected &&
              missingFolderRejected &&
              File.Exists(restoredUniquePath) &&
              !File.Exists(rbSimPlacedLink) &&
              !File.Exists(Path.Combine(rbInstalledPack, files[1].Name)) &&
              (File.GetAttributes(restoredUniquePath) & FileAttributes.ReadOnly) == 0 &&
              (File.GetAttributes(rbSurvivingExportShard) & FileAttributes.ReadOnly) != 0 &&
              unverifiedGuidPreservedReadOnly,
            "InstallPackAsync rollback keeps validated installed mods/<pack> inodes writable, fails closed on missing launch/restore shards, and ignores unverified GUID copies");

        // 4) Crafted backup donor (backups/<ts-guid>/previous-pack) with mismatched recorded size/SHA or incomplete
        //    inventory in before.json MUST NOT qualify as a managed immutable hardlink source or inherit ReadOnly!
        var forgedBackupRoot = Path.Combine(area, "forged-backup-donor", "backups", "20261227-041500-" + Guid.NewGuid().ToString("N"));
        var forgedPrevPack = Path.Combine(forgedBackupRoot, "previous-pack");
        Directory.CreateDirectory(forgedPrevPack);
        var forgedDonorBlob = Path.Combine(forgedPrevPack, files[5].Name);
        await File.WriteAllBytesAsync(forgedDonorBlob, payloads[files[5].Sha256]);
        var forgedManifestPath = Path.Combine(forgedPrevPack, "manifest.json");
        await File.WriteAllTextAsync(forgedManifestPath, JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Forged Backup" }));
        // Case A: before.json records matching filename, but WRONG SHA-256 -> rejected!
        await File.WriteAllTextAsync(Path.Combine(forgedBackupRoot, "before.json"), JsonSerializer.Serialize(new
        {
            files = new[]
            {
                new { Relative = "manifest.json", Bytes = new FileInfo(forgedManifestPath).Length, Sha256 = await HellForgePack.HashAsync(forgedManifestPath) },
                new { Relative = files[5].Name, Bytes = files[5].Size, Sha256 = new string('a', 64) }
            }
        }, HellForgePack.Json));
        check(!PackArtifactEngine.IsManagedImmutableBlobSource(forgedDonorBlob, files[5].Size, files[5].Sha256),
            "IsManagedImmutableBlobSource rejects backup donor whose before.json SHA-256 mismatches expected shard digest");
        // Case B: before.json records matching filename & SHA-256, but previous-pack has an unrecorded extra file -> rejected!
        await File.WriteAllTextAsync(Path.Combine(forgedBackupRoot, "before.json"), JsonSerializer.Serialize(new
        {
            files = new[]
            {
                new { Relative = "manifest.json", Bytes = new FileInfo(forgedManifestPath).Length, Sha256 = await HellForgePack.HashAsync(forgedManifestPath) },
                new { Relative = files[5].Name, Bytes = files[5].Size, Sha256 = files[5].Sha256 }
            }
        }, HellForgePack.Json));
        await File.WriteAllBytesAsync(Path.Combine(forgedPrevPack, "unrecorded.patch_0"), [9, 9, 9]);
        check(!PackArtifactEngine.IsManagedImmutableBlobSource(forgedDonorBlob, files[5].Size, files[5].Sha256),
            "IsManagedImmutableBlobSource rejects backup donor with incomplete/extra unrecorded inventory in previous-pack");
        var forgedExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var forgedPlan = new HellForgePack.Plan(
            selection with { Files = [files[5]] },
            forgedExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[5].Sha256] = forgedDonorBlob });
        await HellForgePack.ExportAsync(forgedPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        var forgedDonorSnap = Pack.FileSnapshot.ForCache(forgedDonorBlob)!.Value;
        var forgedExportSnap = Pack.FileSnapshot.ForCache(Path.Combine(forgedExportDir, files[5].Name))!.Value;
        check((forgedDonorSnap.IdLow != forgedExportSnap.IdLow || forgedDonorSnap.IdHigh != forgedExportSnap.IdHigh) &&
              (File.GetAttributes(forgedDonorBlob) & FileAttributes.ReadOnly) == 0,
            "ExportAsync copies crafted backup donors with unverified before.json inventory and never marks donor ReadOnly");
        HellForgePack.DeleteStorageFolder(prefetchRoot, forgedExportDir);

        // 5) Write exclusion across source verification and hardlinking:
        //    sourceGuard holds FileShare.Read before hashing through CreateHardLinkW, blocking any concurrent same-inode
        //    in-place rewrite with restored mtime during linking (and rejecting sources already held open for write)!
        var writeLockedDonor = Path.Combine(validPrevPack, files[1].Name);
        PackArtifactEngine.ClearReadOnlyIfPresent(writeLockedDonor);
        bool blockedOpenWriter = false;
        using (var activeWriter = new FileStream(writeLockedDonor, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite))
        {
            try
            {
                await PackArtifactEngine.LinkOrCopyVerifiedAsync(
                    writeLockedDonor,
                    Path.Combine(secondExportDir, "blocked-open-writer.patch_0"),
                    files[1].Size,
                    files[1].Sha256);
            }
            catch (IOException) { blockedOpenWriter = true; }
        }
        bool blockedMidLinkRewrite = false;
        PackArtifactEngine.HardLinkOverrideForTests = (src, _) =>
        {
            // Attempt an in-place same-inode rewrite with restored LastWriteTimeUtc DURING hardlinking:
            var savedMtime = File.GetLastWriteTimeUtc(src);
            using var sneakWrite = new FileStream(src, FileMode.Open, FileAccess.Write, FileShare.ReadWrite);
            sneakWrite.WriteByte(0x7F);
            File.SetLastWriteTimeUtc(src, savedMtime);
            return true;
        };
        try
        {
            await PackArtifactEngine.LinkOrCopyVerifiedAsync(
                writeLockedDonor,
                Path.Combine(secondExportDir, "blocked-midlink-rewrite.patch_0"),
                files[1].Size,
                files[1].Sha256);
        }
        catch (Exception ex) when (ex is IOException or InvalidDataException) { blockedMidLinkRewrite = true; }
        finally
        {
            PackArtifactEngine.HardLinkOverrideForTests = null;
            PackArtifactEngine.SealFileReadOnlyStrict(writeLockedDonor);
        }
        check(blockedOpenWriter && blockedMidLinkRewrite &&
              !File.Exists(Path.Combine(secondExportDir, "blocked-open-writer.patch_0")) &&
              !File.Exists(Path.Combine(secondExportDir, "blocked-midlink-rewrite.patch_0")),
            "LinkOrCopyVerifiedAsync maintains FileShare.Read write exclusion across verification and hardlinking");

        // 6) Malformed CLI rollback response returning an out-of-bounds folder (or wrong pack ID) MUST fail closed
        //    BEFORE RunResealAfterCli runs and MUST NEVER mark external files ReadOnly!
        var extCliDir = Path.Combine(area, "external-cli-folder-escape");
        Directory.CreateDirectory(extCliDir);
        var extCliVictim = Path.Combine(extCliDir, "legacy_only.patch_9");
        await File.WriteAllBytesAsync(extCliVictim, payloads[files[4].Sha256]);
        bool directBoundaryRejected = false;
        try
        {
            resealClient.ResealManagedImmutableFolders((extCliDir, ["legacy_only.patch_9"]));
        }
        catch (InvalidDataException) { directBoundaryRejected = true; }

        var badCliRoot = Path.Combine(area, "rollback-bad-cli-folder", "HellForge");
        Directory.CreateDirectory(Path.Combine(badCliRoot, "mods"));
        var baseBadCommands = new Clonedivers.ModeRollbackTests.Commands(badCliRoot, "clonedivers");
        var badInstalledPack = Path.Combine(badCliRoot, "mods", "pack." + packGuid);
        File.Delete(Path.Combine(badInstalledPack, "sentinel"));
        await File.WriteAllTextAsync(Path.Combine(badInstalledPack, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Clonedivers Old" }));
        var badCliOldShard = Path.Combine(badInstalledPack, "legacy_only.patch_9");
        await File.WriteAllBytesAsync(badCliOldShard, payloads[files[4].Sha256]);
        PackArtifactEngine.SealFileReadOnlyStrict(badCliOldShard);
        await File.WriteAllTextAsync(Path.Combine(badCliRoot, "mods", "hellforge-mods.json"), "{}");

        var badCliWrapper = new StubCli((args, ct) =>
        {
            var resp = baseBadCommands.RunAsync(args, ct).GetAwaiter().GetResult();
            if (args.Count > 0 && args[0] == "mod-add" && baseBadCommands.Imports == 2)
            {
                return JsonSerializer.SerializeToElement(new
                {
                    id = "pack." + packGuid,
                    folder = extCliDir
                });
            }
            return resp;
        });
        var badCliClient = new HellForgeClient(badCliRoot, badCliWrapper)
        {
            RequireCliQuiescent = () => { },
            AvailablePackBytes = _ => long.MaxValue
        };
        var badCliIncomingDir = Path.Combine(badCliClient.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var badCliIncomingPlan = new HellForgePack.Plan(
            rbIncomingSel,
            badCliIncomingDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        await HellForgePack.ExportAsync(badCliIncomingPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);

        Exception? badCliErr = null;
        try
        {
            await badCliClient.InstallPackAsync(badCliIncomingDir, rbIncomingSel, progress: null, ct: CancellationToken.None);
        }
        catch (Exception ex) { badCliErr = ex; }
        check(directBoundaryRejected &&
              badCliErr != null &&
              badCliErr.ToString().Contains("outside this installation", StringComparison.OrdinalIgnoreCase) &&
              (File.GetAttributes(extCliVictim) & FileAttributes.ReadOnly) == 0,
            "RestorePackChangeAsync and ResealManagedImmutableFolders reject out-of-bounds CLI folders without mutating external file attributes");

        // 7) Post-creation metadata replacement race (injected via BeforeExportSealForTests AFTER manifest.json handle
        //    closes, with direct CreateNew receipt publication eliminating any on-disk .tmp receipt staging file):
        //    ExportAsync MUST reject publication without writing clonedivers-export.json AND MUST preserve competing bytes!
        {
            var postMetaDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
            var postMetaVictim = Path.Combine(postMetaDir, "manifest.json");
            var foreignMetaBytes = Encoding.UTF8.GetBytes("{\"owner\":\"foreign-post-create-manifest.json\"}");
            var postMetaPlan = new HellForgePack.Plan(
                selection with { Files = [files[1]] },
                postMetaDir,
                new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
            bool replacedPostCreate = false;
            bool noStagingTmpOnDisk = false;
            Exception? postMetaErr = null;
            HellForgePack.BeforeExportSealForTests = outDir =>
            {
                if (!string.Equals(Path.GetFullPath(outDir), Path.GetFullPath(postMetaDir), PlatformPaths.Comparison))
                    return;
                noStagingTmpOnDisk = !File.Exists(Path.Combine(outDir, HellForgePack.ReceiptName + ".tmp"));
                replacedPostCreate = File.Exists(postMetaVictim);
                var swap = postMetaVictim + ".foreign-swap";
                File.WriteAllBytes(swap, foreignMetaBytes);
                File.Move(swap, postMetaVictim, overwrite: true);
            };
            try
            {
                await HellForgePack.ExportAsync(postMetaPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
            }
            catch (InvalidDataException ex) { postMetaErr = ex; }
            finally { HellForgePack.BeforeExportSealForTests = null; }

            check(replacedPostCreate &&
                  noStagingTmpOnDisk &&
                  postMetaErr != null &&
                  !File.Exists(Path.Combine(postMetaDir, HellForgePack.ReceiptName)) &&
                  File.Exists(postMetaVictim) &&
                  File.ReadAllBytes(postMetaVictim).SequenceEqual(foreignMetaBytes),
                "HellForgePack.ExportAsync publishes receipts without a .tmp staging file, detects post-creation manifest.json replacement, and preserves competing bytes");
            HellForgePack.DeleteStorageFolder(prefetchRoot, postMetaDir);
        }

        // 8) Interrupted backup (previous-pack created before before.json was published) & damaged historical
        //    backups/exports during resealing:
        //    - Active backup missing before.json MUST fail closed with InvalidDataException.
        //    - Unrelated interrupted backup missing before.json MUST be quarantined without breaking subsequent
        //      imports or rollbacks and without marking unvalidated files ReadOnly.
        //    - Damaged historical backups (mismatched SHA / extra file) and damaged historical exports (extra file)
        //      rejected by IsManagedImmutableBlobSource MUST ALSO be skipped by ResealManagedImmutableFolders without
        //      mutating file attributes!
        var activeIncompleteName = "20261227-043500-" + Guid.NewGuid().ToString("N");
        var activeIncompleteBak = Path.Combine(resealClient.CacheRoot, "backups", activeIncompleteName);
        var activeIncompletePrev = Path.Combine(activeIncompleteBak, "previous-pack");
        Directory.CreateDirectory(activeIncompletePrev);
        var activeIncompleteBlob = Path.Combine(activeIncompletePrev, files[2].Name);
        await File.WriteAllBytesAsync(activeIncompleteBlob, payloads[files[2].Sha256]);
        await File.WriteAllTextAsync(Path.Combine(activeIncompletePrev, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Interrupted Active" }));
        bool activeIncompleteRejected = false;
        try
        {
            resealClient.ResealManagedImmutableFolders(activeBackupDir: activeIncompleteBak, requireActiveBackupValid: true);
        }
        catch (InvalidDataException) { activeIncompleteRejected = true; }
        check(activeIncompleteRejected && (File.GetAttributes(activeIncompleteBlob) & FileAttributes.ReadOnly) == 0,
            "ResealManagedImmutableFolders fails closed when the active transaction backup is missing before.json");

        // Now run reseal for an UNRELATED transaction: activeIncompleteBak becomes an unrelated interrupted backup,
        // so it must be quarantined via .clonedivers-quarantined without throwing or marking its blob ReadOnly!
        // Separate test cases (no masking!):
        // (a) Same-size SHA-256 mismatch ALONE (complete flat inventory, exact byte size, wrong recorded SHA-256):
        var wrongShaOnlyBakName = "20261227-043501-" + Guid.NewGuid().ToString("N");
        var wrongShaOnlyBak = Path.Combine(resealClient.CacheRoot, "backups", wrongShaOnlyBakName);
        var wrongShaOnlyPrev = Path.Combine(wrongShaOnlyBak, "previous-pack");
        Directory.CreateDirectory(wrongShaOnlyPrev);
        var wrongShaOnlyBlob = Path.Combine(wrongShaOnlyPrev, files[3].Name);
        await File.WriteAllBytesAsync(wrongShaOnlyBlob, payloads[files[3].Sha256]);
        var wrongShaOnlyManifest = Path.Combine(wrongShaOnlyPrev, "manifest.json");
        await File.WriteAllTextAsync(wrongShaOnlyManifest, JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Wrong Sha Only" }));
        await File.WriteAllTextAsync(Path.Combine(wrongShaOnlyBak, "before.json"), JsonSerializer.Serialize(new
        {
            files = new[]
            {
                new { Relative = "manifest.json", Bytes = new FileInfo(wrongShaOnlyManifest).Length, Sha256 = await HellForgePack.HashAsync(wrongShaOnlyManifest) },
                new { Relative = files[3].Name, Bytes = files[3].Size, Sha256 = new string('b', 64) } // exact size, complete inventory, wrong SHA-256 ONLY!
            }
        }, HellForgePack.Json));
        check(!PackArtifactEngine.IsManagedImmutableBlobSource(wrongShaOnlyBlob, files[3].Size, new string('b', 64)) &&
              !PackArtifactEngine.IsManagedImmutableBlobSource(wrongShaOnlyBlob, files[3].Size, files[3].Sha256) &&
              !PackArtifactEngine.IsManagedImmutableBlobSource(wrongShaOnlyBlob),
            "IsManagedImmutableBlobSource verifies on-disk payload SHA-256 against before.json even when inventory and byte size match");

        // (b) Inverse active-backup failure: before.json survives with recorded files while previous-pack disappears!
        var vanishedPrevActiveBak = Path.Combine(resealClient.CacheRoot, "backups", "20261227-043502-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(vanishedPrevActiveBak);
        await File.WriteAllTextAsync(Path.Combine(vanishedPrevActiveBak, "before.json"), JsonSerializer.Serialize(new
        {
            files = new[]
            {
                new { Relative = "manifest.json", Bytes = 64L, Sha256 = new string('c', 64) },
                new { Relative = files[2].Name, Bytes = files[2].Size, Sha256 = files[2].Sha256 }
            }
        }, HellForgePack.Json));
        bool vanishedPrevRejected = false;
        try
        {
            resealClient.ResealManagedImmutableFoldersCore(
                activeBackupDir: vanishedPrevActiveBak,
                requireActiveBackupValid: true,
                activeRequiresPreviousPack: true,
                verifiedModInventories: null);
        }
        catch (InvalidDataException) { vanishedPrevRejected = true; }
        check(vanishedPrevRejected,
            "ResealManagedImmutableFolders fails closed when previous-pack disappears while non-empty before.json remains");

        // (c) Syntactically valid non-object before.json (`[]` and `null`) MUST NOT throw InvalidOperationException
        //     and MUST be quarantined cleanly during historical resealing!
        var nonObjectJsonBaks = new List<string>();
        foreach (var rawJson in new[] { "[]", "null" })
        {
            var badJsonBak = Path.Combine(resealClient.CacheRoot, "backups", "20261227-043503-" + Guid.NewGuid().ToString("N"));
            var badJsonPrev = Path.Combine(badJsonBak, "previous-pack");
            Directory.CreateDirectory(badJsonPrev);
            await File.WriteAllBytesAsync(Path.Combine(badJsonPrev, files[2].Name), payloads[files[2].Sha256]);
            await File.WriteAllTextAsync(Path.Combine(badJsonPrev, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "NonObject Json" }));
            await File.WriteAllTextAsync(Path.Combine(badJsonBak, "before.json"), rawJson);
            nonObjectJsonBaks.Add(badJsonBak);
        }

        // (d) Unverified / same-size-replaced installed mod folder in mods/ MUST NOT have unverified files marked ReadOnly!
        var unverifiedInstalledMod = Path.Combine(resealInstallRoot, "mods", "pack." + packGuid);
        Directory.CreateDirectory(unverifiedInstalledMod);
        var unverifiedModBlob = Path.Combine(unverifiedInstalledMod, files[1].Name);
        await File.WriteAllBytesAsync(unverifiedModBlob, Encoding.ASCII.GetBytes("UNVERIF-" + new string('X', (int)files[1].Size - 8)));
        await File.WriteAllTextAsync(Path.Combine(unverifiedInstalledMod, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Unverified Mod" }));

        var damagedHistExp = Path.Combine(resealClient.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var damagedExpPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            damagedHistExp,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        await HellForgePack.ExportAsync(damagedExpPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        var damagedExpBlob = Path.Combine(damagedHistExp, files[1].Name);
        PackArtifactEngine.ClearReadOnlyIfPresent(damagedExpBlob);
        // Same-size payload corruption (no extra file!) inside historical export:
        await File.WriteAllBytesAsync(damagedExpBlob, Encoding.ASCII.GetBytes("CORRUPT-" + new string('Y', (int)files[1].Size - 8)));

        resealClient.ResealManagedImmutableFolders((unverifiedInstalledMod, [files[1].Name]));
        check(Directory.Exists(activeIncompleteBak) &&
              File.Exists(Path.Combine(activeIncompleteBak, PackArtifactEngine.QuarantinedBackupMarker)) &&
              File.Exists(Path.Combine(vanishedPrevActiveBak, PackArtifactEngine.QuarantinedBackupMarker)) &&
              nonObjectJsonBaks.All(b => File.Exists(Path.Combine(b, PackArtifactEngine.QuarantinedBackupMarker))) &&
              !PackArtifactEngine.IsManagedImmutableBlobSource(activeIncompleteBlob, files[2].Size, files[2].Sha256) &&
              (File.GetAttributes(activeIncompleteBlob) & FileAttributes.ReadOnly) == 0,
            "ResealManagedImmutableFolders quarantines missing-before.json, vanished-previous-pack, and []/null before.json backups without throwing or sealing");
        check(Directory.Exists(wrongShaOnlyBak) &&
              File.Exists(Path.Combine(wrongShaOnlyBak, PackArtifactEngine.QuarantinedBackupMarker)) &&
              !PackArtifactEngine.IsManagedImmutableBlobSource(wrongShaOnlyBlob, files[3].Size, files[3].Sha256) &&
              (File.GetAttributes(wrongShaOnlyBlob) & FileAttributes.ReadOnly) == 0 &&
              (File.GetAttributes(damagedExpBlob) & FileAttributes.ReadOnly) == 0 &&
              (File.GetAttributes(unverifiedModBlob) & FileAttributes.ReadOnly) == 0,
            "ResealManagedImmutableFolders verifies payload SHA-256 across backups, exports, and installed mods and never marks unverified bytes ReadOnly");
        Directory.Delete(unverifiedInstalledMod, recursive: true);

        // (e) Handle-locked DeleteOwnedFileByInode never deletes a competing replacement file on mid-export failure:
        var inodeSafeDir = Path.Combine(area, "inode-delete-safety");
        Directory.CreateDirectory(inodeSafeDir);
        var inodeVictim = Path.Combine(inodeSafeDir, "victim.bin");
        Pack.FileSnapshot? origInode;
        await using (var s = new FileStream(inodeVictim, FileMode.CreateNew, FileAccess.Write, FileShare.None))
        {
            await s.WriteAsync(new byte[] { 1, 2, 3, 4 });
            await s.FlushAsync();
            origInode = PackArtifactEngine.ReadHandleSnapshot(inodeVictim, s.SafeFileHandle);
        }
        var replacementBytes = Encoding.UTF8.GetBytes("competing-replacement-inode");
        var swapInodePath = inodeVictim + ".swap";
        await File.WriteAllBytesAsync(swapInodePath, replacementBytes);
        File.Move(swapInodePath, inodeVictim, overwrite: true);
        PackArtifactEngine.DeleteOwnedFileByInode(inodeVictim, origInode);
        PackArtifactEngine.DeleteOwnedFileByInode(inodeVictim, expectedInode: null);
        check(File.Exists(inodeVictim) && File.ReadAllBytes(inodeVictim).SequenceEqual(replacementBytes),
            "DeleteOwnedFileByInode refuses null snapshots and preserves competing replacement files via handle-locked FileId check");

        var failCleanupExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var failCleanupTarget = Path.Combine(failCleanupExportDir, files[1].Name);
        var competingFailureBytes = Encoding.UTF8.GetBytes("competing-writer-during-export-failure");
        var mismatchFileSpec = new PackFile
        {
            Name = files[1].Name,
            Size = files[1].Size,
            Sha256 = new string('f', 64),
            Url = files[1].Url
        };
        var failCleanupPlan = new HellForgePack.Plan(
            selection with { Files = [mismatchFileSpec] },
            failCleanupExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [mismatchFileSpec.Sha256] = steamCommonFile });
        bool failCleanupThrew = false;
        PackArtifactEngine.AfterCopyHandleClosedForTests = closedPath =>
        {
            if (!string.Equals(Path.GetFullPath(closedPath), Path.GetFullPath(failCleanupTarget), PlatformPaths.Comparison))
                return;
            var swap = closedPath + ".competing";
            File.WriteAllBytes(swap, competingFailureBytes);
            File.Move(swap, closedPath, overwrite: true);
        };
        try
        {
            await HellForgePack.ExportAsync(failCleanupPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        }
        catch (InvalidDataException) { failCleanupThrew = true; }
        finally { PackArtifactEngine.AfterCopyHandleClosedForTests = null; }
        check(failCleanupThrew &&
              File.Exists(failCleanupTarget) &&
              File.ReadAllBytes(failCleanupTarget).SequenceEqual(competingFailureBytes),
            "HellForgePack.ExportAsync failure cleanup preserves a competing replacement file when an in-flight target fails verification");
        if (Directory.Exists(failCleanupExportDir))
            Directory.Delete(failCleanupExportDir, recursive: true);

        // (f) RecordVerifiedSnapshotInCache refuses to associate a verified handle digest with a post-close
        //     same-size replacement file even when the replacement has backdated racy-clean timestamps:
        var cacheGuardDir = Path.Combine(area, "cache-handle-continuity");
        Directory.CreateDirectory(cacheGuardDir);
        var cacheGuardPath = Path.Combine(cacheGuardDir, "shard.patch_0");
        var origCacheBytes = payloads[files[1].Sha256];
        var backdatedUtc = DateTime.UtcNow.AddMinutes(-10);
        await File.WriteAllBytesAsync(cacheGuardPath, origCacheBytes);
        File.SetCreationTimeUtc(cacheGuardPath, backdatedUtc);
        File.SetLastWriteTimeUtc(cacheGuardPath, backdatedUtc);
        Pack.FileSnapshot? origVerifiedHandleSnap;
        using (var origGuard = new FileStream(cacheGuardPath, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            origVerifiedHandleSnap = PackArtifactEngine.ReadHandleSnapshot(cacheGuardPath, origGuard.SafeFileHandle);
        }
        var replacementSameSize = Encoding.ASCII.GetBytes("REPLACED" + new string('K', origCacheBytes.Length - 8));
        var swapCachePath = cacheGuardPath + ".swap";
        await File.WriteAllBytesAsync(swapCachePath, replacementSameSize);
        File.SetCreationTimeUtc(swapCachePath, backdatedUtc);
        File.SetLastWriteTimeUtc(swapCachePath, backdatedUtc);
        File.Move(swapCachePath, cacheGuardPath, overwrite: true);
        var continuityCache = new System.Collections.Concurrent.ConcurrentDictionary<string, PackArtifactEngine.CachedArtifactStamp>(PlatformPaths.Comparer);
        PackArtifactEngine.RecordVerifiedSnapshotInCache(
            cacheGuardPath,
            origCacheBytes.Length,
            files[1].Sha256,
            origVerifiedHandleSnap!.Value,
            backdatedUtc.Ticks,
            backdatedUtc.Ticks,
            continuityCache);
        bool rejectedBackdatedReplacement = false;
        try
        {
            PackArtifactEngine.VerifyFileSha256Locked(cacheGuardPath, origCacheBytes.Length, files[1].Sha256, continuityCache);
        }
        catch (InvalidDataException) { rejectedBackdatedReplacement = true; }
        check(continuityCache.IsEmpty && rejectedBackdatedReplacement,
            "RecordVerifiedSnapshotInCache binds cache publication to the verified handle snapshot and rejects backdated same-size replacements");

        // (g) Same-inode rewrite between post-seal verification handle closure and cache publication (with original
        //     CreationTimeUtc, LastWriteTimeUtc, and FileAttributes.ReadOnly restored!) MUST NOT inherit the verified
        //     digest — both directly in RecordVerifiedSnapshotInCache and end-to-end in HellForgePack.ExportAsync:
        var sameInodeCachePath = Path.Combine(cacheGuardDir, "same-inode-sealed.patch_0");
        await File.WriteAllBytesAsync(sameInodeCachePath, origCacheBytes);
        File.SetCreationTimeUtc(sameInodeCachePath, backdatedUtc);
        File.SetLastWriteTimeUtc(sameInodeCachePath, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(sameInodeCachePath);
        Pack.FileSnapshot? postSealOpenHandleSnap;
        using (var openSealedGuard = new FileStream(sameInodeCachePath, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            postSealOpenHandleSnap = PackArtifactEngine.ReadHandleSnapshot(sameInodeCachePath, openSealedGuard.SafeFileHandle);
        }
        // Perform an in-place same-inode rewrite and restore both backdated LastWriteTimeUtc AND ReadOnly:
        var sameInodeModifiedBytes = Encoding.ASCII.GetBytes("SAMEINOD" + new string('M', origCacheBytes.Length - 8));
        var expectedRewrittenSha = Convert.ToHexString(SHA256.HashData(sameInodeModifiedBytes)).ToLowerInvariant();
        PackArtifactEngine.ClearReadOnlyIfPresent(sameInodeCachePath);
        using (var rwSame = new FileStream(sameInodeCachePath, FileMode.Open, FileAccess.Write, FileShare.None))
        {
            await rwSame.WriteAsync(sameInodeModifiedBytes);
            rwSame.Flush(flushToDisk: true);
        }
        File.SetLastWriteTimeUtc(sameInodeCachePath, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(sameInodeCachePath);

        var sameInodeCache = new System.Collections.Concurrent.ConcurrentDictionary<string, PackArtifactEngine.CachedArtifactStamp>(PlatformPaths.Comparer);
        PackArtifactEngine.RecordVerifiedSnapshotInCache(
            sameInodeCachePath,
            origCacheBytes.Length,
            files[1].Sha256,
            postSealOpenHandleSnap!.Value,
            backdatedUtc.Ticks,
            backdatedUtc.Ticks,
            sameInodeCache);
        bool skippedStaleCacheOnSameInodeRewrite = sameInodeCache.IsEmpty;
        var recomputedAfterSameInode = await PackArtifactEngine.HashWithMetadataCacheAsync(
            sameInodeCachePath,
            sameInodeCache,
            CancellationToken.None,
            progress: null,
            expectedSha256: files[1].Sha256);
        check(skippedStaleCacheOnSameInodeRewrite &&
              string.Equals(recomputedAfterSameInode, expectedRewrittenSha, StringComparison.OrdinalIgnoreCase),
            "same-inode rewrite with restored LastWriteTimeUtc and ReadOnly skips cache publication and never inherits the pre-close verified digest");

        // End-to-end ExportAsync test on a pre-aged, already-ReadOnly hardlinked source (which would otherwise be
        // eligible for immediate cache publication!): inject a same-inode rewrite with restored LastWriteTimeUtc and
        // restored ReadOnly right after verifyStream closes (AfterExportSealHandleClosedForTests), and prove that
        // ExportAsync skips cache publication for the rewritten shard so VerifyExportAsync catches the modified bytes!
        var agedDonorExportDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var agedDonorPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            agedDonorExportDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile });
        await HellForgePack.ExportAsync(agedDonorPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        var agedDonorBlob = Path.Combine(agedDonorExportDir, files[1].Name);
        PackArtifactEngine.ClearReadOnlyIfPresent(agedDonorBlob);
        File.SetCreationTimeUtc(agedDonorBlob, backdatedUtc);
        File.SetLastWriteTimeUtc(agedDonorBlob, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(agedDonorBlob);

        var postSealRewriteDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var postSealRewriteTarget = Path.Combine(postSealRewriteDir, files[1].Name);
        var postSealRewritePlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            postSealRewriteDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = agedDonorBlob });
        bool injectedPostSealRewrite = false;
        HellForgePack.AfterExportSealHandleClosedForTests = sealedPath =>
        {
            if (!string.Equals(Path.GetFullPath(sealedPath), Path.GetFullPath(postSealRewriteTarget), PlatformPaths.Comparison))
                return;
            injectedPostSealRewrite = true;
            var savedWriteUtc = File.GetLastWriteTimeUtc(sealedPath);
            PackArtifactEngine.ClearReadOnlyIfPresent(sealedPath);
            using (var rw = new FileStream(sealedPath, FileMode.Open, FileAccess.Write, FileShare.None))
            {
                rw.Write(sameInodeModifiedBytes, 0, sameInodeModifiedBytes.Length);
                rw.Flush(flushToDisk: true);
            }
            File.SetLastWriteTimeUtc(sealedPath, savedWriteUtc);
            PackArtifactEngine.SealFileReadOnlyStrict(sealedPath);
        };
        try
        {
            await HellForgePack.ExportAsync(postSealRewritePlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        }
        catch (InvalidDataException) { }
        finally { HellForgePack.AfterExportSealHandleClosedForTests = null; }

        var cacheAfterPostSealRewrite = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        bool verifyCaughtPostSealRewrite = false;
        if (File.Exists(Path.Combine(postSealRewriteDir, HellForgePack.ReceiptName)))
        {
            try
            {
                await HellForgePack.VerifyExportAsync(postSealRewriteDir, selection with { Files = [files[1]] }, null, CancellationToken.None, prefetchRoot);
            }
            catch (InvalidDataException) { verifyCaughtPostSealRewrite = true; }
        }
        else
        {
            verifyCaughtPostSealRewrite = true;
        }
        check(injectedPostSealRewrite &&
              !cacheAfterPostSealRewrite.ContainsKey(Path.GetFullPath(postSealRewriteTarget)) &&
              verifyCaughtPostSealRewrite,
            "HellForgePack.ExportAsync skips cache publication on post-close same-inode rewrite (with restored mtime & ReadOnly) and VerifyExportAsync rejects modified bytes");
        if (Directory.Exists(postSealRewriteDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, postSealRewriteDir);
        // Restore agedDonorBlob (shared hardlink inode was overwritten in-place during postSealRewritePlan above):
        PackArtifactEngine.ClearReadOnlyIfPresent(agedDonorBlob);
        await File.WriteAllBytesAsync(agedDonorBlob, origCacheBytes);
        File.SetCreationTimeUtc(agedDonorBlob, backdatedUtc);
        File.SetLastWriteTimeUtc(agedDonorBlob, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(agedDonorBlob);

        // (h) Interval between verifyStream close and postSealStream open (including a pure USN-only change where
        //     Created, Written, Changed, WriteNanos, ChangeNanos, Length, and ReadOnly are all preserved!):
        //     postSealStream MUST rehash whenever finalizedSnap != preCloseSealAnchor (including USN-only delta),
        //     rejecting modified bytes before receipt or hash-cache publication!
        var betweenHandlesDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var betweenHandlesTarget = Path.Combine(betweenHandlesDir, files[1].Name);
        var betweenHandlesPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            betweenHandlesDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = agedDonorBlob });
        Pack.FileSnapshot? preIntervalSnap = null;
        bool injectedUsnOnlyBetweenHandles = false;
        bool usnOnlyBetweenHandlesRejected = false;
        using (new Clonedivers.ModeRollbackTests.SnapshotScope((simPath, actual) =>
        {
            if (injectedUsnOnlyBetweenHandles &&
                preIntervalSnap is { } frozen &&
                string.Equals(Path.GetFullPath(simPath), Path.GetFullPath(betweenHandlesTarget), PlatformPaths.Comparison))
            {
                // Keep ALL inode, size, CreationTime, LastWriteTime, and ChangeTime fields identical — advance ONLY Usn!
                return frozen with { Usn = (frozen.Usn == 0 ? 100 : frozen.Usn) + 64 };
            }
            return actual;
        }))
        {
            HellForgePack.BetweenExportSealHandlesForTests = intervalPath =>
            {
                if (!string.Equals(Path.GetFullPath(intervalPath), Path.GetFullPath(betweenHandlesTarget), PlatformPaths.Comparison))
                    return;
                preIntervalSnap = PackArtifactEngine.ReadSnapshot(intervalPath);
                var savedWriteUtc = File.GetLastWriteTimeUtc(intervalPath);
                PackArtifactEngine.ClearReadOnlyIfPresent(intervalPath);
                using (var rw = new FileStream(intervalPath, FileMode.Open, FileAccess.Write, FileShare.None))
                {
                    rw.Write(sameInodeModifiedBytes, 0, sameInodeModifiedBytes.Length);
                    rw.Flush(flushToDisk: true);
                }
                File.SetLastWriteTimeUtc(intervalPath, savedWriteUtc);
                PackArtifactEngine.SealFileReadOnlyStrict(intervalPath);
                injectedUsnOnlyBetweenHandles = true;
            };
            try
            {
                await HellForgePack.ExportAsync(betweenHandlesPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
            }
            catch (InvalidDataException) { usnOnlyBetweenHandlesRejected = true; }
            finally { HellForgePack.BetweenExportSealHandlesForTests = null; }
        }
        // Restore agedDonorBlob (shared hardlink with betweenHandlesTarget before unlink) and verify no receipt or cache poisoning:
        PackArtifactEngine.ClearReadOnlyIfPresent(agedDonorBlob);
        await File.WriteAllBytesAsync(agedDonorBlob, origCacheBytes);
        File.SetCreationTimeUtc(agedDonorBlob, backdatedUtc);
        File.SetLastWriteTimeUtc(agedDonorBlob, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(agedDonorBlob);
        var cacheAfterBetweenHandles = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        check(injectedUsnOnlyBetweenHandles &&
              usnOnlyBetweenHandlesRejected &&
              !File.Exists(Path.Combine(betweenHandlesDir, HellForgePack.ReceiptName)) &&
              !cacheAfterBetweenHandles.ContainsKey(Path.GetFullPath(betweenHandlesTarget)),
            "HellForgePack.ExportAsync rehashes on a USN-only change in the interval between seal handles and rejects modified bytes before receipt/cache publication");
        if (Directory.Exists(betweenHandlesDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, betweenHandlesDir);

        // (i) Journal-free Windows (`Usn == 0`) same-tick rewrite between seal handles AND advisory-lock (`ctime`-changing,
        //     `mtime`-restored) rewrite during both ExportAsync sealing and managed-folder resealing:
        var noUsnDir = Path.Combine(prefetchRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        var noUsnTarget = Path.Combine(noUsnDir, files[1].Name);
        var noUsnPlan = new HellForgePack.Plan(
            selection with { Files = [files[1]] },
            noUsnDir,
            new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = agedDonorBlob });
        Pack.FileSnapshot? noUsnFrozenSnap = null;
        bool injectedNoUsnRewrite = false;
        bool noUsnRewriteRejected = false;
        using (new Clonedivers.ModeRollbackTests.SnapshotScope((simPath, actual) =>
        {
            if (injectedNoUsnRewrite &&
                noUsnFrozenSnap is { } frozenZero &&
                string.Equals(Path.GetFullPath(simPath), Path.GetFullPath(noUsnTarget), PlatformPaths.Comparison))
            {
                return frozenZero with { Usn = 0 }; // Identical 10 fields with Usn == 0 (same-tick journal-free rewrite)
            }
            return actual with { Usn = 0 }; // Journal-free volume: all snapshots on the volume report Usn == 0
        }))
        {
            HellForgePack.BetweenExportSealHandlesForTests = intervalPath =>
            {
                if (!string.Equals(Path.GetFullPath(intervalPath), Path.GetFullPath(noUsnTarget), PlatformPaths.Comparison))
                    return;
                noUsnFrozenSnap = PackArtifactEngine.ReadSnapshot(intervalPath);
                var savedWriteUtc = File.GetLastWriteTimeUtc(intervalPath);
                PackArtifactEngine.ClearReadOnlyIfPresent(intervalPath);
                using (var rw = new FileStream(intervalPath, FileMode.Open, FileAccess.Write, FileShare.None))
                {
                    rw.Write(sameInodeModifiedBytes, 0, sameInodeModifiedBytes.Length);
                    rw.Flush(flushToDisk: true);
                }
                File.SetLastWriteTimeUtc(intervalPath, savedWriteUtc);
                PackArtifactEngine.SealFileReadOnlyStrict(intervalPath);
                injectedNoUsnRewrite = true;
            };
            try
            {
                await HellForgePack.ExportAsync(noUsnPlan, download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
            }
            catch (InvalidDataException) { noUsnRewriteRejected = true; }
            finally { HellForgePack.BetweenExportSealHandlesForTests = null; }
        }
        PackArtifactEngine.ClearReadOnlyIfPresent(agedDonorBlob);
        await File.WriteAllBytesAsync(agedDonorBlob, origCacheBytes);
        File.SetCreationTimeUtc(agedDonorBlob, backdatedUtc);
        File.SetLastWriteTimeUtc(agedDonorBlob, backdatedUtc);
        PackArtifactEngine.SealFileReadOnlyStrict(agedDonorBlob);
        var cacheAfterNoUsn = PackArtifactEngine.LoadHashCache(Path.Combine(prefetchRoot, PackArtifactEngine.HashCacheFileName));
        check(injectedNoUsnRewrite &&
              noUsnRewriteRejected &&
              !File.Exists(Path.Combine(noUsnDir, HellForgePack.ReceiptName)) &&
              !cacheAfterNoUsn.ContainsKey(Path.GetFullPath(noUsnTarget)),
            "HellForgePack.ExportAsync rehashes when USN is unavailable (Usn == 0) and rejects same-tick modified bytes before receipt publication");
        if (Directory.Exists(noUsnDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, noUsnDir);

        // Managed-folder resealing (`VerifyFileSha256Locked(..., sealReadOnlyWhileLocked: true)`): simulate an
        // advisory POSIX writer modifying bytes and restoring `mtime` while sealing changes `ChangeTime`, proving
        // the finalized handle is rehashed, sealing fails closed, and the modified snapshot is never cached:
        var resealAdvisoryFile = Path.Combine(cacheGuardDir, "reseal-advisory.patch_0");
        await File.WriteAllBytesAsync(resealAdvisoryFile, origCacheBytes);
        File.SetCreationTimeUtc(resealAdvisoryFile, backdatedUtc);
        File.SetLastWriteTimeUtc(resealAdvisoryFile, backdatedUtc);
        var resealAdvisoryCache = new System.Collections.Concurrent.ConcurrentDictionary<string, PackArtifactEngine.CachedArtifactStamp>(PlatformPaths.Comparer);
        // Pre-seed a valid pre-seal stamp so cacheHit == true on the initial pre-seal check:
        PackArtifactEngine.VerifyFileSha256Locked(resealAdvisoryFile, origCacheBytes.Length, files[1].Sha256, resealAdvisoryCache, sealReadOnlyWhileLocked: false);
        bool preSeededResealCache = resealAdvisoryCache.ContainsKey(Path.GetFullPath(resealAdvisoryFile));
        bool injectedAdvisoryResealRewrite = false;
        bool advisoryResealRejected = false;
        PackArtifactEngine.BetweenResealHandlesForTests = resealPath =>
        {
            if (!string.Equals(Path.GetFullPath(resealPath), Path.GetFullPath(resealAdvisoryFile), PlatformPaths.Comparison))
                return;
            var savedWriteUtc = File.GetLastWriteTimeUtc(resealPath);
            PackArtifactEngine.ClearReadOnlyIfPresent(resealPath);
            using (var rw = new FileStream(resealPath, FileMode.Open, FileAccess.Write, FileShare.None))
            {
                rw.Write(sameInodeModifiedBytes, 0, sameInodeModifiedBytes.Length);
                rw.Flush(flushToDisk: true);
            }
            File.SetLastWriteTimeUtc(resealPath, savedWriteUtc);
            PackArtifactEngine.SealFileReadOnlyStrict(resealPath);
            injectedAdvisoryResealRewrite = true;
        };
        try
        {
            PackArtifactEngine.VerifyFileSha256Locked(resealAdvisoryFile, origCacheBytes.Length, files[1].Sha256, resealAdvisoryCache, sealReadOnlyWhileLocked: true);
        }
        catch (InvalidDataException) { advisoryResealRejected = true; }
        finally { PackArtifactEngine.BetweenResealHandlesForTests = null; }
        check(preSeededResealCache &&
              injectedAdvisoryResealRewrite &&
              advisoryResealRejected &&
              !resealAdvisoryCache.ContainsKey(Path.GetFullPath(resealAdvisoryFile)),
            "VerifyFileSha256Locked rehashes the finalized post-seal handle when sealing changes the pre-seal snapshot and evicts modified files from cache");

        if (Directory.Exists(agedDonorExportDir))
            HellForgePack.DeleteStorageFolder(prefetchRoot, agedDonorExportDir);

        // End-to-end rollback resilience with an unrelated interrupted backup present in CacheRoot/backups:
        var rb2Root = Path.Combine(area, "rollback-interrupted-bak", "HellForge");
        Directory.CreateDirectory(Path.Combine(rb2Root, "mods"));
        var rb2Commands = new Clonedivers.ModeRollbackTests.Commands(rb2Root, "clonedivers");
        var rb2InstalledPack = Path.Combine(rb2Root, "mods", "pack." + packGuid);
        File.Delete(Path.Combine(rb2InstalledPack, "sentinel"));
        await File.WriteAllTextAsync(Path.Combine(rb2InstalledPack, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Clonedivers Old" }));
        var rb2OldShard = Path.Combine(rb2InstalledPack, "legacy_only.patch_9");
        await File.WriteAllBytesAsync(rb2OldShard, payloads[files[4].Sha256]);
        PackArtifactEngine.SealFileReadOnlyStrict(rb2OldShard);
        await File.WriteAllTextAsync(Path.Combine(rb2Root, "mods", "hellforge-mods.json"), "{}");
        var rb2Client = new HellForgeClient(rb2Root, rb2Commands)
        {
            RequireCliQuiescent = () => { },
            AvailablePackBytes = _ => long.MaxValue
        };
        var rbInterruptedName = "20261227-043505-" + Guid.NewGuid().ToString("N");
        var rbInterruptedBak = Path.Combine(rb2Client.CacheRoot, "backups", rbInterruptedName);
        var rbInterruptedPrev = Path.Combine(rbInterruptedBak, "previous-pack");
        Directory.CreateDirectory(rbInterruptedPrev);
        var rbInterruptedBlob = Path.Combine(rbInterruptedPrev, "interrupted.patch_0");
        await File.WriteAllBytesAsync(rbInterruptedBlob, [4, 5, 6]);
        await File.WriteAllTextAsync(Path.Combine(rbInterruptedPrev, "manifest.json"), JsonSerializer.Serialize(new { Version = 1, Guid = packGuid, Name = "Interrupted Prior Crash" }));
        var rbIncomingDir2 = Path.Combine(rb2Client.CacheRoot, "exports", "clonedivers-" + Guid.NewGuid().ToString("N"));
        await HellForgePack.ExportAsync(
            new HellForgePack.Plan(rbIncomingSel, rbIncomingDir2, new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase) { [files[1].Sha256] = steamCommonFile }),
            download: false, progress: null, ct: CancellationToken.None, availableBytes: _ => long.MaxValue);
        string? rbWithInterruptedMsg = null;
        try
        {
            await rb2Client.InstallPackAsync(rbIncomingDir2, rbIncomingSel, progress: null, ct: CancellationToken.None);
        }
        catch (IOException ex) { rbWithInterruptedMsg = ex.Message; }
        check(rbWithInterruptedMsg != null &&
              rbWithInterruptedMsg.Contains("restored", StringComparison.OrdinalIgnoreCase) &&
              File.Exists(Path.Combine(rbInterruptedBak, PackArtifactEngine.QuarantinedBackupMarker)) &&
              (File.GetAttributes(rbInterruptedBlob) & FileAttributes.ReadOnly) == 0,
            "InstallPackAsync import and rollback complete cleanly and quarantine unrelated interrupted backups left before before.json publication");
    }

    static async Task TestSquadLoadoutCodesAndLobbyParityAsync(string area, Action<bool, string> check)
    {
        // Round-trip every mode, enemy roster, theater preset, and Battle Director preset
        var cases = new (string Mode, bool Delta, string Enemy, string Squid, string Theater, string Director)[]
        {
            ("regular", false, "mixed-droids", "mixed-covenant", "standard", "standard"),
            ("clonedivers", false, "mixed-droids", "mixed-covenant", "clone-wars", "campaign-arc"),
            ("clonedivers", true, "all-droids", "all-covenant", "level12-ultrakill", "behind-enemy-lines"),
            ("empire", false, "native-automatons", "native-squids", "clone-wars", "adaptive-frontline"),
            ("empire", false, "all-droids", "mixed-covenant", "standard", "standard")
        };

        foreach (var c in cases)
        {
            var mask = c.Mode == "regular" ? "3ff" : "7ff";
            var code = SquadFingerprint.EncodeSquadLoadoutCode(
                matchHash: "r34-9a1b",
                optionalMask: mask,
                mode: c.Mode,
                deltaSquad: c.Delta,
                enemySkin: c.Enemy,
                squidSkin: c.Squid,
                theaterPreset: c.Theater,
                directorMode: c.Director);
            bool ok = SquadFingerprint.TryDecodeSquadLoadoutCode($"  `{code}`  ", out var decoded);
            bool enemyMatches = c.Mode == "regular" ||
                                (decoded.EnemySkin == c.Enemy && decoded.SquidSkin == c.Squid);
            check(ok &&
                  decoded.MatchHash == "r34-9a1b" &&
                  decoded.OptionalMask == mask &&
                  decoded.LauncherMode == c.Mode &&
                  (c.Mode != "clonedivers" || decoded.DeltaSquad == c.Delta) &&
                  enemyMatches &&
                  decoded.TheaterPreset == c.Theater &&
                  decoded.DirectorMode == c.Director,
                $"SquadLoadoutCode round-trips {c.Mode} (delta={c.Delta}, enemy={c.Enemy}, squid={c.Squid}, theater={c.Theater}, director={c.Director})");
        }

        // Strict rejection of PII, Steam64 IDs, IPv4, paths, unchecksummed codes, and single-field CRC-16 mutations
        var validSample = SquadFingerprint.EncodeSquadLoadoutCode(
            matchHash: "r34-dc5a",
            optionalMask: "7ff",
            mode: "clonedivers",
            deltaSquad: false,
            enemySkin: "mixed-droids",
            squidSkin: "mixed-covenant",
            theaterPreset: "clone-wars",
            directorMode: "standard");
        var sampleNoCrc = validSample[..validSample.LastIndexOf(':')];
        var sampleCrc = validSample[(validSample.LastIndexOf(':') + 1)..];
        var flippedCrc = (Convert.ToUInt16(sampleCrc, 16) ^ 0x0001).ToString("x4");

        foreach (var bad in new[]
        {
            "",
            sampleNoCrc, // missing CRC-16 suffix rejected
            $"{sampleNoCrc}:{flippedCrc}", // 1-bit CRC mismatch rejected
            validSample.Replace("-f-", "-5-", StringComparison.Ordinal), // mutated valid enemy mask rejected by CRC-16
            validSample.Replace(":7ff:", ":3ff:", StringComparison.Ordinal), // mutated optional mod mask rejected by CRC-16
            validSample.Replace(":cln-", ":emp-", StringComparison.Ordinal), // mutated mode rejected by CRC-16
            validSample.Replace("-cw-", "-uk-", StringComparison.Ordinal), // mutated theater rejected by CRC-16
            validSample.Replace("-std:", "-arc:", StringComparison.Ordinal), // mutated director rejected by CRC-16
            validSample[..^1], // truncated CRC rejected
            "cd28:r34-dc5a:7ff:cln-5-cw-std:0000",
            "cd29:76561198000000000:7ff:cln-5-cw-std:0000",
            "cd29:198.51.100.12:7ff:cln-5-cw-std:0000",
            "cd29:C:\\Users\\Owen:7ff:cln-5-cw-std:0000",
            "cd29:r34-dc5a:zz:cln-5-cw-std:0000",
            "cd29:r34-dc5a:7ff:cln-2-cw-std:0000", // 0x2 is an invalid 4-bit enemy/squid bit pattern
            "cd29:r34-dc5a:7ff:cln-5-invalid-std:0000",
            "cd29:r34-dc5a:7ff:cln-5-cw-cheater:0000"
        })
        {
            check(!SquadFingerprint.TryDecodeSquadLoadoutCode(bad, out _),
                $"TryDecodeSquadLoadoutCode rejects invalid/corrupted/PII payload '{bad}'");
        }

        // SquadReportClient presence & lobby JSON serialization includes theater_preset & enemy_mask
        string? postedPresenceBody = null;
        using var http = new HttpClient(new InlineHttpHandler(async req =>
        {
            if (req.Method == HttpMethod.Post && req.RequestUri?.AbsolutePath == "/presence")
            {
                postedPresenceBody = await req.Content!.ReadAsStringAsync();
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent("""{"ok":true}""", Encoding.UTF8, "application/json")
                };
            }
            if (req.Method == HttpMethod.Get && req.RequestUri?.AbsolutePath == "/squad/lobby")
            {
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent("""
                        {
                          "squad": [
                            {
                              "presence_id": "0123456789abcdef",
                              "player": "Owen",
                              "mode": "commandos",
                              "match_hash": "r34-9a1b",
                              "optional_mask": "7ff",
                              "director_mode": "behind-enemy-lines",
                              "theater_preset": "level12-ultrakill",
                              "enemy_mask": "f",
                              "launcher_version": "2.9.0",
                              "status": "playing",
                              "updated_utc": "2026-12-27T01:00:00Z"
                            }
                          ]
                        }
                        """, Encoding.UTF8, "application/json")
                };
            }
            return new HttpResponseMessage(HttpStatusCode.NotFound);
        }));
        var reporter = new SquadReportClient(http, "https://telemetry.test");
        await reporter.SendPresenceAsync(new SquadPresenceReport(
            Player: "Cody",
            LauncherVersion: "2.9.0",
            Platform: "windows",
            Mode: "commandos",
            PerfTier: "high",
            MatchHash: "r34-9a1b",
            OptionalMask: "7ff",
            DirectorMode: "campaign-arc",
            Status: "lobby",
            PresenceId: "fedcba9876543210",
            TheaterPreset: "level12-ultrakill",
            EnemyMask: "f"));
        using var sentDoc = JsonDocument.Parse(postedPresenceBody!);
        var fetched = await reporter.FetchSquadLobbyAsync();
        check(sentDoc.RootElement.GetProperty("theaterPreset").GetString() == "level12-ultrakill" &&
              sentDoc.RootElement.GetProperty("enemyMask").GetString() == "f" &&
              fetched.Count == 1 &&
              fetched[0].TheaterPreset == "level12-ultrakill" &&
              fetched[0].EnemyMask == "f",
            "SquadReportClient serializes and parses optional theaterPreset/theater_preset and enemyMask/enemy_mask on /presence and /squad/lobby");
    }

    static void TestCockpitCommsAndSidearmModelAndAudio(string area, Action<bool, string> check)
    {
        var installRoot = Path.Combine(area, "cockpit-install");
        Directory.CreateDirectory(installRoot);

        // HostMutatorOptions validation boundaries (including VK_F8 0x77 exclusion!)
        var validOpts = HostMutatorConfig.BuildOptions("total-war", "constant", true, "clone-wars") with
        {
            TacticalRadioVolumePct = 140,
            WalkerHudOpacityPct = 45,
            WalkerStartFirstPerson = true,
            WalkerToggleVk = 0x05 // VK_XBUTTON1 (Mouse 4)
        };
        HostMutatorConfig.Write(installRoot, validOpts, legoArcade: false);
        var roundTripped = HostMutatorConfig.Read(installRoot);
        check(roundTripped.TacticalRadioVolumePct == 140 &&
              roundTripped.WalkerHudOpacityPct == 45 &&
              roundTripped.WalkerStartFirstPerson == true &&
              roundTripped.WalkerToggleVk == 0x05,
            "HostMutatorConfig persists and reads tacticalRadioVolumePct, walkerHudOpacityPct, walkerStartFirstPerson, and walkerToggleVk");

        foreach (var bad in new[]
        {
            validOpts with { TacticalRadioVolumePct = 24 },
            validOpts with { TacticalRadioVolumePct = 151 },
            validOpts with { WalkerHudOpacityPct = 14 },
            validOpts with { WalkerHudOpacityPct = 101 },
            validOpts with { WalkerToggleVk = 0x77 }, // VK_F8 reserved for Tactical Radio mute!
            validOpts with { WalkerToggleVk = 0x41 }
        })
        {
            bool rejected = false;
            try { bad.Validate(); }
            catch (InvalidDataException) { rejected = true; }
            check(rejected, $"HostMutatorOptions.Validate rejects out-of-range/conflicting option (vol={bad.TacticalRadioVolumePct}, op={bad.WalkerHudOpacityPct}, vk=0x{bad.WalkerToggleVk:X2})");
        }

        // Dedicated melee sidearm atomic file write & read across all 6 canonical weapon IDs
        foreach (var (weaponId, _) in ForgeDirectorConfig.MeleeWeapons)
        {
            var writtenId = ForgeDirectorConfig.WriteMeleeSlotWeapon(installRoot, weaponId);
            bool readOk = ForgeDirectorConfig.TryReadMeleeSlotWeapon(installRoot, out var diskWeapon);
            var rawBytes = File.ReadAllBytes(ForgeDirectorConfig.GetMeleeWeaponPath(installRoot));
            check(writtenId == weaponId && readOk && diskWeapon == weaponId &&
                  Encoding.ASCII.GetString(rawBytes) == weaponId + "\n",
                $"WriteMeleeSlotWeapon atomically writes canonical '{weaponId}\\n' to mods/melee-slot-weapon.txt");
        }

        // SynthesizeCommChimePreview peak <= -14.0 dBFS across both Republic & Imperial chimes even at max 150%
        double maxAllowedSample = Math.Pow(10.0, -14.0 / 20.0) * short.MaxValue + 2.0; // -14 dBFS ceiling
        foreach (var empire in new[] { false, true })
        {
            var wav = UiSoundEffects.SynthesizeCommChimePreview(150, empire);
            bool validHeader = wav.Length > 44 && Encoding.ASCII.GetString(wav, 0, 4) == "RIFF" && Encoding.ASCII.GetString(wav, 8, 4) == "WAVE";
            int peakAbs = 0;
            for (int offset = 44; offset + 1 < wav.Length; offset += 2)
            {
                short sample = BitConverter.ToInt16(wav, offset);
                int abs = sample == short.MinValue ? short.MaxValue : Math.Abs(sample);
                if (abs > peakAbs) peakAbs = abs;
            }
            check(validHeader && peakAbs > 500 && peakAbs <= maxAllowedSample,
                $"SynthesizeCommChimePreview(empire={empire}, 150%) produces valid PCM16 WAV capped <= -14 dBFS (peak={peakAbs}, ceiling={(int)maxAllowedSample})");
        }
    }

    static void TestFramePacingAdvisorAndMemorySummary(Action<bool, string> check)
    {
        var hw = PerformanceTierAdvisor.Recommend("NVIDIA GeForce RTX 3070", 8.0, 16.0, swapGb: 8.0);

        // 1. Short session (< 180s) -> ignored
        check(!PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.Ultra, avgFps: 60, low1Fps: 12,
            peakSystemUsedRatio: 0.94, swapDeltaGb: 2.5, durationSec: 179, exitCode: 0, hardware: hw).ShouldSuggestStepDown,
            "EvaluateSessionPacing ignores sessions shorter than 180s");

        // 2. Non-zero exit -> ignored (CrashTriage owns crash exits)
        check(!PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.Ultra, avgFps: 60, low1Fps: 12,
            peakSystemUsedRatio: 0.94, swapDeltaGb: 2.5, durationSec: 400, exitCode: 1, hardware: hw).ShouldSuggestStepDown,
            "EvaluateSessionPacing ignores non-zero exit codes");

        // 3. Low512 / UltraPotato -> never nagged further
        check(!PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.Low512, avgFps: 50, low1Fps: 12,
            peakSystemUsedRatio: 0.95, swapDeltaGb: 3.0, durationSec: 400, exitCode: 0, hardware: hw).ShouldSuggestStepDown,
            "EvaluateSessionPacing never recommends stepping down below Low512");

        // 4. Intentional 30 FPS limiter (low1=25.5 / avg=30.0 = 0.85 >= 0.40) -> no false positive!
        check(!PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.High, avgFps: 30.0, low1Fps: 20.5,
            peakSystemUsedRatio: 0.92, swapDeltaGb: 2.0, durationSec: 600, exitCode: 0, hardware: hw).ShouldSuggestStepDown,
            "EvaluateSessionPacing does not false-positive on 30 FPS frame caps when low1/avg >= 0.40");

        // 5. Low 1% FPS without RAM or swap pressure -> no false positive
        check(!PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.High, avgFps: 75.0, low1Fps: 18.0,
            peakSystemUsedRatio: 0.72, swapDeltaGb: 0.4, durationSec: 600, exitCode: 0, hardware: hw).ShouldSuggestStepDown,
            "EvaluateSessionPacing requires corroborated >=88% RAM or >=1.5 GB swap growth");

        // 6. Genuine Ultra spillover stutter -> recommends High
        var ultraAdvice = PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.Ultra, avgFps: 64.0, low1Fps: 15.2,
            peakSystemUsedRatio: 0.91, swapDeltaGb: 0.8, durationSec: 420, exitCode: 0, hardware: hw);
        check(ultraAdvice.ShouldSuggestStepDown &&
              ultraAdvice.NextTierId == PerformanceTierAdvisor.High &&
              ultraAdvice.Reason!.Contains("15.2", StringComparison.Ordinal),
            "EvaluateSessionPacing recommends High when Ultra hits 1% low <22 FPS, low1/avg <0.40, and >=88% system RAM");

        // 7. Genuine High swap-growth stutter -> recommends Balanced
        var highAdvice = PerformanceTierAdvisor.EvaluateSessionPacing(
            PerformanceTierAdvisor.High, avgFps: 58.0, low1Fps: 16.0,
            peakSystemUsedRatio: 0.79, swapDeltaGb: 1.85, durationSec: 360, exitCode: 0, hardware: hw);
        check(highAdvice.ShouldSuggestStepDown &&
              highAdvice.NextTierId == PerformanceTierAdvisor.Balanced &&
              (highAdvice.Reason!.Contains("+1.8 GB", StringComparison.Ordinal) || highAdvice.Reason!.Contains("+1.9 GB", StringComparison.Ordinal)),
            "EvaluateSessionPacing recommends Balanced when High hits >=1.5 GB pagefile/swap growth");

        // 8. SessionMemoryTracker.GetPressureSummary tracks peak RAM ratio and swap growth
        ulong GiB(double g) => (ulong)(g * 1024d * 1024d * 1024d);
        var tracker = new SessionMemoryTracker();
        tracker.Ingest(new SessionMemoryObservation(
            DateTimeOffset.UtcNow,
            new SystemMemorySnapshot(GiB(16), GiB(8.0), GiB(16), GiB(1.0), GiB(10), GiB(32)),
            [new ProcessMemorySample(1001, "helldivers2.exe", (long)GiB(4), (long)GiB(4), (long)GiB(3), (long)GiB(0.5))]));
        tracker.Ingest(new SessionMemoryObservation(
            DateTimeOffset.UtcNow.AddSeconds(30),
            new SystemMemorySnapshot(GiB(16), GiB(1.4), GiB(16), GiB(3.2), GiB(18), GiB(32)),
            [new ProcessMemorySample(1001, "helldivers2.exe", (long)GiB(9), (long)GiB(9), (long)GiB(7), (long)GiB(2.5))]));
        var summary = tracker.GetPressureSummary();
        check(summary.SampleCount == 2 &&
              summary.PeakSystemUsedRatio is > 0.90 and < 0.92 &&
              summary.SwapDeltaGb is > 2.1 and < 2.3,
            "SessionMemoryTracker.GetPressureSummary computes peak system RAM ratio and positive swap delta");
    }

    internal static async Task TestUiCockpitOfflineCodesAndPacingSnoozeAsync(
        string area,
        Action<bool, string> check,
        Func<ForgeShellWindow, ForgeShellWindow> keep)
    {
        Directory.CreateDirectory(area);
        var savedPrefsEnv = Environment.GetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS");
        var origCreateCommands = HellForgeForm.CreateCommands;
        try
        {
            var fakeRoot = Path.Combine(area, "ui-install");
            Directory.CreateDirectory(Path.Combine(fakeRoot, "app", "cli"));
            Directory.CreateDirectory(Path.Combine(fakeRoot, "mods"));
            await File.WriteAllTextAsync(Path.Combine(fakeRoot, "hellforge-install.json"), """{"schemaVersion":1,"buildId":"25480438"}""");
            await File.WriteAllTextAsync(Path.Combine(fakeRoot, "HellForge.exe"), "stub");
            await File.WriteAllTextAsync(Path.Combine(fakeRoot, "app", "cli", "HellForge.Cli.exe"), "stub");
            // Seed settings.ini so we can prove cockpit/sidearm edits NEVER invoke UltrakillRuntimeProfile.SyncEngineFiles!
            Directory.CreateDirectory(Path.Combine(fakeRoot, "game", "data"));
            var settingsIniPath = Path.Combine(fakeRoot, "game", "data", "settings.ini");
            const string untouchedIni = "max_num_jobs = 4096\nd3d12 = {\n  scratch_space = 64\n}\nsound_engine = {\n  command_queue_size = 524288\n  pool_size = 16777216\n}\n";
            await File.WriteAllTextAsync(settingsIniPath, untouchedIni);

            var prefsFile = Path.Combine(area, "prefs", "hellforge.json");
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", prefsFile);

            var clonesCompanions = HellForgePreset.RequiredCompanionsForMode("clonedivers").ToHashSet(StringComparer.Ordinal);
            var currentModEnabled = new Dictionary<string, bool>(StringComparer.Ordinal);
            foreach (var art in HellForgeGameplayCatalog.Current.Artifacts)
                currentModEnabled[art.Id] = !HellForgePreset.AllModeCompanions.Contains(art.Id) || clonesCompanions.Contains(art.Id);
            currentModEnabled[HellForgePreset.SmarterSeaf] = true;
            var modPackCalls = new List<string>();

            HellForgeForm.CreateCommands = _ => new StubCli((args, _) =>
            {
                var cmd = args.FirstOrDefault() ?? "";
                if (cmd == "mod-switch")
                {
                    int idIdx = args.ToList().IndexOf("--id");
                    int onIdx = args.ToList().IndexOf("--on");
                    if (idIdx >= 0 && onIdx >= 0)
                        currentModEnabled[args[idIdx + 1]] = args[onIdx + 1] == "yes";
                }
                else if (cmd == "mod-pack")
                {
                    modPackCalls.Add(string.Join(" ", args));
                }
                else if (cmd == "mods")
                {
                    var modsJson = JsonSerializer.Serialize(new
                    {
                        mods = currentModEnabled.Select(kv => new
                        {
                            id = kv.Key,
                            name = kv.Key,
                            version = "1.0.0",
                            enabled = kv.Value,
                            folder = Path.Combine(fakeRoot, "mods", kv.Key),
                            tags = new[] { "client" }
                        }).ToArray(),
                        problems = Array.Empty<string>()
                    });
                    return JsonDocument.Parse(modsJson).RootElement.Clone();
                }
                return JsonDocument.Parse("""{"ok":true}""").RootElement.Clone();
            });

            var prefs = new HellForgePreferences
            {
                InstallRoot = fakeRoot,
                Mode = "clonedivers",
                DeltaSquad = false,
                EnemySkin = "mixed-droids",
                SquidSkin = "mixed-covenant",
                HostTheaterPreset = "standard",
                AutoPerformanceTier = false,
                PerformanceTier = PerformanceTierAdvisor.Ultra,
                Texture = "full",
                DiscordRpcEnabled = false,
                ShareSessionReports = false,
                ShareSquadPresence = false // Cloud Squad Lobby explicitly disabled!
            };
            prefs.Save(prefsFile);

            {
                void Flush() => LauncherRedesignTests.FlushDispatcher();
                const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;

                await using var host = new WindowsForgeHost(prefs) { IsGameProcessRunning = () => false };
                var seededMods = new HellForgeMods(
                    currentModEnabled.Select(kv => new HellForgeMod(kv.Key, kv.Key, kv.Value, Path.Combine(fakeRoot, "mods", kv.Key), ["client"], "1.0.0")).ToList(),
                    [], null);
                typeof(WindowsForgeHost).GetField("lastMods", flags)!.SetValue(host, seededMods);

                var win = keep(new ForgeShellWindow(host));
                string? clipboardBuffer = null;
                win.WriteClipboardTextAsyncOverride = text => { clipboardBuffer = text; return Task.CompletedTask; };
                win.ReadClipboardTextAsyncOverride = () => Task.FromResult(clipboardBuffer);
                Flush();

                var hashBeforeCockpit = host.GetHomeState().SquadMatchHash;

                // 1. Open Customize drawer and exercise Cockpit, Comms & Sidearm controls
                var openCustBtn = (Button)typeof(ForgeShellWindow).GetField("customizeOpenButton", flags)!.GetValue(win)!;
                openCustBtn.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Flush();

                var volPills = (Dictionary<int, ToggleButton>)typeof(ForgeShellWindow).GetField("radioVolumePills", flags)!.GetValue(win)!;
                var viewPills = (Dictionary<bool, ToggleButton>)typeof(ForgeShellWindow).GetField("walkerViewPills", flags)!.GetValue(win)!;
                var opPills = (Dictionary<int, ToggleButton>)typeof(ForgeShellWindow).GetField("walkerOpacityPills", flags)!.GetValue(win)!;
                var keyPills = (Dictionary<int, ToggleButton>)typeof(ForgeShellWindow).GetField("walkerKeyPills", flags)!.GetValue(win)!;
                var meleePills = (Dictionary<string, ToggleButton>)typeof(ForgeShellWindow).GetField("meleeWeaponPills", flags)!.GetValue(win)!;

                volPills[140].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                viewPills[true].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                opPills[70].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                keyPills[0x05].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                meleePills["shovel"].RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Flush();

                var afterCockpit = host.GetHomeState();
                var hostOptsOnDisk = HostMutatorConfig.Read(fakeRoot);
                ForgeDirectorConfig.TryReadMeleeSlotWeapon(fakeRoot, out var meleeOnDisk);
                check(afterCockpit.TacticalRadioVolumePct == 140 &&
                      afterCockpit.WalkerStartFirstPerson &&
                      afterCockpit.WalkerHudOpacityPct == 70 &&
                      afterCockpit.WalkerToggleVk == 0x05 &&
                      afterCockpit.DedicatedMeleeWeapon == "shovel" &&
                      hostOptsOnDisk.TacticalRadioVolumePct == 140 &&
                      hostOptsOnDisk.WalkerStartFirstPerson == true &&
                      hostOptsOnDisk.WalkerHudOpacityPct == 70 &&
                      hostOptsOnDisk.WalkerToggleVk == 0x05 &&
                      meleeOnDisk == "shovel" &&
                      afterCockpit.SquadMatchHash == hashBeforeCockpit &&
                      await File.ReadAllTextAsync(settingsIniPath) == untouchedIni,
                    "Customize Cockpit, Comms & Sidearm deck hot-writes clonedivers-host-options.json and melee-slot-weapon.txt with zero SquadFingerprint churn and zero SyncEngineFiles");

                // 2. Offline Copy Code & Paste & Match on Home Squad strip (with ShareSquadPresence == false!)
                var copyBtn = (Button)typeof(ForgeShellWindow).GetField("squadCopyCodeButton", flags)!.GetValue(win)!;
                var pasteBtn = (Button)typeof(ForgeShellWindow).GetField("squadPasteMatchButton", flags)!.GetValue(win)!;
                copyBtn.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                Flush();
                check(!string.IsNullOrWhiteSpace(clipboardBuffer) && clipboardBuffer!.StartsWith("cd29:", StringComparison.Ordinal),
                    "Home Copy Code button copies cd29:... loadout code while cloud Squad Lobby presence is disabled");

                // Paste an Empire + All Droids + All Covenant + L12 ULTRAKILL + Behind Enemy Lines code!
                clipboardBuffer = SquadFingerprint.EncodeSquadLoadoutCode(
                    matchHash: afterCockpit.SquadMatchHash,
                    optionalMask: afterCockpit.OptionalModMask,
                    mode: "empire",
                    deltaSquad: false,
                    enemySkin: "all-droids",
                    squidSkin: "all-covenant",
                    theaterPreset: "level12-ultrakill",
                    directorMode: "behind-enemy-lines");
                modPackCalls.Clear();
                pasteBtn.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                var deadline = Environment.TickCount64 + 3000;
                while (host.GetHomeState().Mode != "empire" && Environment.TickCount64 < deadline)
                {
                    Flush();
                    await Task.Delay(10);
                }
                Flush();

                var afterPaste = host.GetHomeState();
                check(afterPaste.Mode == "empire" &&
                      afterPaste.EnemySkin == "all-droids" &&
                      afterPaste.SquidSkin == "all-covenant" &&
                      afterPaste.HostTheaterPreset == "level12-ultrakill" &&
                      afterPaste.BattleDirectorMode == "behind-enemy-lines" &&
                      modPackCalls.Any(c => c.Contains(HellForgePreset.SmarterSeaf, StringComparison.Ordinal)) &&
                      afterPaste.ToastNotice?.Contains("Appearance pack needs apply before drop", StringComparison.Ordinal) == true,
                    "Paste & Match syncs mode, enemy/squid skins, L12 ULTRAKILL theater + Smarter SEAF options, Battle Director, and warns when appearance pack on disk is unapplied");

                // Verify MatchSquadHostAsync invokes confirmAsync("Prepare Matched Pack Now?") when SelectionKey != AppliedSelection
                ForgeConfirmRequest? capturedPrompt = null;
                host.AttachUiCallbacks(
                    confirmAsync: req => { capturedPrompt = req; return Task.FromResult(false); },
                    pickFolderAsync: _ => Task.FromResult<string?>(null),
                    saveFileAsync: (_, _) => Task.FromResult<string?>(null));
                await host.ApplySquadLoadoutCodeAsync(clipboardBuffer);
                check(capturedPrompt is { Title: "Prepare Matched Pack Now?" },
                    "MatchSquadHostAsync prompts immediate pack preparation when preferences.SelectionKey != preferences.AppliedSelection");

                // 3. Frame-pacing advisor banner & per-tier SnoozedPacingTier on WindowsForgeHost
                var runId = "fedcba9876543210fedcba9876543210";
                var stamp = DateTimeOffset.Parse("2026-12-27T01:15:00Z");
                var runDir = Path.Combine(fakeRoot, "logs", "sessions", runId);
                Directory.CreateDirectory(runDir);
                await File.WriteAllTextAsync(Path.Combine(runDir, "result.json"), """
                    {
                      "completedUtc": "2026-12-27T01:15:00Z",
                      "observedSeconds": 420,
                      "avgFps": 61.5,
                      "low1Fps": 14.8
                    }
                    """);
                ulong GiB(double g) => (ulong)(g * 1024d * 1024d * 1024d);
                var memTracker = (SessionMemoryTracker)typeof(WindowsForgeHost).GetField("memoryTracker", flags)!.GetValue(host)!;
                memTracker.Reset();
                memTracker.Ingest(new SessionMemoryObservation(
                    stamp,
                    new SystemMemorySnapshot(GiB(16), GiB(1.2), GiB(16), GiB(3.0), GiB(18), GiB(32)),
                    [new ProcessMemorySample(2002, "helldivers2.exe", (long)GiB(10), (long)GiB(10), (long)GiB(8), (long)GiB(2.0))]));

                var cleanStutterTriage = new CrashTriageResult(
                    CrashKind.Clean, 0, "Last session exited cleanly.", null, false, null, false, [],
                    SessionId: runId, CompletedUtc: stamp);
                host.CompleteSessionTriage(cleanStutterTriage, PerformanceTierAdvisor.Ultra, durationSec: 420);
                var banner = host.GetHomeState().StepDownBanner;
                check(banner is { NextTierId: PerformanceTierAdvisor.High } &&
                      banner.Reason.Contains("14.8", StringComparison.Ordinal),
                    "CompleteSessionTriage surfaces proactive frame-pacing step-down banner after clean >=180s session with severe 1% low stutter + >=88% RAM");

                // Snoozing dismisses the banner and persists SnoozedPacingTier = "ultra"
                host.DismissStepDownBanner();
                check(host.GetHomeState().StepDownBanner == null &&
                      prefs.SnoozedPacingTier == PerformanceTierAdvisor.Ultra,
                    "Dismissing frame-pacing banner records SnoozedPacingTier for the active concrete tier");

                // A second pacing session on the snoozed tier stays suppressed...
                var stamp2 = stamp.AddMinutes(10);
                await File.WriteAllTextAsync(Path.Combine(runDir, "result.json"), """
                    {
                      "completedUtc": "2026-12-27T01:25:00Z",
                      "observedSeconds": 480,
                      "avgFps": 59.0,
                      "low1Fps": 13.5
                    }
                    """);
                host.CompleteSessionTriage(cleanStutterTriage with { CompletedUtc = stamp2 }, PerformanceTierAdvisor.Ultra, durationSec: 480);
                check(host.GetHomeState().StepDownBanner == null,
                    "SnoozedPacingTier suppresses repeat pacing banners on the snoozed tier");

                // ...while a genuine CrashKind.OutOfVram crash STILL surfaces the step-down banner!
                var oomTriage = new CrashTriageResult(
                    CrashKind.OutOfVram, 1, "Ran out of VRAM on Ultra.", "Drop to High.", true, PerformanceTierAdvisor.High, false, [],
                    SessionId: runId, CompletedUtc: stamp2.AddMinutes(10));
                host.CompleteSessionTriage(oomTriage, PerformanceTierAdvisor.Ultra, durationSec: 120);
                check(host.GetHomeState().StepDownBanner is { NextTierId: PerformanceTierAdvisor.High },
                    "OutOfVram crash overrides SnoozedPacingTier and surfaces crash step-down banner");
                win.Close();
                Flush();
            }
        }
        finally
        {
            HellForgeForm.CreateCommands = origCreateCommands;
            Environment.SetEnvironmentVariable("CLONEDIVERS_FORGE_PREFS", savedPrefsEnv);
        }
    }

    sealed class InlineHttpHandler(Func<HttpRequestMessage, Task<HttpResponseMessage>> handler) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) =>
            handler(request);
    }

    sealed class StubCli(Func<IReadOnlyList<string>, CancellationToken, JsonElement> run) : IHellForgeCommands
    {
        public Task<JsonElement> RunAsync(IReadOnlyList<string> args, CancellationToken ct = default) =>
            Task.FromResult(run(args, ct));
    }
}

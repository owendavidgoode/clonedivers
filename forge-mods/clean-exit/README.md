# Clonedivers Clean Exit (`clonedivers.clean-exit` `0.3.10`)

On build 25480438 `World::link_unit` can leave `parent_type=2, parent_index=0xFFFF` (or an out-of-range bone index) in a child unit's `SceneGraph` topology when a parent attachment node fails to resolve, and linked world subsystems (`+0x58E9E0`, dispatched across all six world attachment tables from `+0x1E86FD..+0x1E877A`) can retain attached particle/sound/decal descriptors whose `node_index` exceeds a modded unit's `PoseOutputContainer` bone count (such as vanilla 198-node tank bone indices `186`/`196` on a 106-node CIS AAT skeleton, reading past `dirty_words` and `sqt_poses` at `+0x58EB98` / `+0x58EDFC`). `SceneGraph_TransformNode` (`+0x5B3170`), batch `SceneGraph::transform` (`+0x596F80`), and `PoseOutput_SyncUnit` (`+0x58E9E0`) are all guarded with read-only private snapshots that isolate invalid topology links and zero-pad/mask out-of-range pose dirty bits without mutating shared engine state. Deferred `Tick` diagnostics log `SCENEGRAPH_BOUNDS_GUARD` and `POSE_BOUNDS_GUARD`.

On build 25480438 a short Bink stream can receive a smaller allocation than its leading page alignment gap. Stingray rounds the remaining capacity down to whole 128 KiB blocks. When that subtraction would wrap, the movie guard passes the native empty-buffer inputs to SetInfo. Frame reads still use the original IO callbacks. Look for `BINK_IO_GUARD` with file size, allocation and gap. Larger streams and all decode jobs are unchanged.

During native renderer shutdown barriers (`+0x87B06`, `+0x88417`, `+0xFBE98`, `+0xFBF42`), a stalled device poll (`+0x528210`) or window pump (`+0x6156F0` / `+0x615714` inside `+0x106030`) can wake shared workers after 250 ms while suppressing false-positive in-play `MAIN_THREAD_STALL_SAMPLE` suspensions during active C++ teardown. This requires verified native call sites, the same device and the live task manager. The wake follows the native queue unlock or 1 ms wait pump. At most four wakes occur per wait, at least 50 ms apart. The game owns the event and waits until completion. `RENDER_CLOSE_WAIT` records slow returns, including whether the device reported an idle poll and how many wakes were sent. Movie, SceneGraph and barrier pins are checked independently. A mismatch leaves the respective path native.

During ship bridge staging (`SHIP`), mission deployment (`PREPARE_MISSION`), active missions (`MISSION`), or return to ship (`PREPARE_SHIP`), a valid readiness or completion call can wake the active worker pool when shared work is ready and the game tick has stalled for 250 ms, an allocator is waiting, or the free list is empty. Wakes on this path are limited to one per 50 ms, while in-play ship `RenderFlush` barriers retain the full 1,500 ms Bikeshed drain budget and 3-second stall sampler visibility. After a real allocation failure the guard rotates through channels 10, 0, 1 and 2. It rejects direct self-dependencies and reciprocal one-to-one links before insertion, and filters duplicate ready IDs. The reciprocal check requires matching records at both slots. Slot reuse invalidates those records. It never forces an outstanding task or GPU fence to complete.

For a three-second stall, look for `BIKESHED_STALL` next to `MAIN_THREAD_STALL_SAMPLE`. The snapshot reports capacity, free-list heads, ready-channel mask, active workers and guard counters. Each head identifies a slot. The watchdog takes this snapshot after resuming the sampled thread. It never runs engine tasks.

The normal log closes after each append so the session runner can collect it during shutdown. The pre-opened `clean-exit.journal` beside it preserves fault records and any write that encountered a sharing violation. Read both using the current PID and run interval.

A committed quit gets a diagnostic after three seconds and up to 20 seconds to return normally. Window destruction with a stopped game loop gets 12 seconds. An acknowledged close with ongoing gameplay ticks is disarmed. A timeout or guarded teardown fault writes `guard_intervention=1` to the profile's clean-exit log. Check the PID and time interval even if the session runner reports zero. Only unassisted quits count as normal.

Client-only (`gameplay: false`, SDK 20, Helldivers 2 build `25480438`) Stingray `Bikeshed` task-pool stability guard, main-thread stall sampler, and clean-shutdown helper:

1. **Stingray `Bikeshed` / `TaskManager` Task Pool Guard (`HF_EVENT_GAME_LOADED`):**
   - Verifies all eight build `25480438` prologue and singleton-witness pins (`+0x623E50`, `+0x626020`, `+0x624650`, `+0x6249D0`, `+0x626860`, `+0x625F80`, `+0x624D00`, and `+0x6255EA` -> `[helldivers2.exe+0x23B0CF8]`) via `hf->code_matches` (with `hf->read` fallback). Fails open cleanly (logging the exact mismatched RVA while keeping the `0.2.1` shutdown watchdog active) if any pin differs on a future game build.
   - **`Bikeshed_CreateTasks` (`+0x623E50`) Backpressure Drain:** Calls `orig()` first and forgets old dependencies on newly allocated slots. When all `8,192` packaged task slots (`max_num_jobs = 8192`) are momentarily occupied during a mid-mission host-leave resource-unload burst (`#53`), post-migration ship reload (`#50`), mission load (`HellForge #228`), or Esc-menu Quit teardown (`#51`), guards per-thread recursion with Win32 `TlsAlloc()`, wakes worker semaphores (`+0x625F80`) while `active_workers > 0`, and after `15 ms` (or immediately if `active_workers <= 0`) drains up to 4 ready tasks per pass strictly from thread-affinity-safe channels `{10, 0, 1, 2}` via `Bikeshed_ExecuteOne` (`+0x624D00`) without re-entrantly running dedicated Main/Render channels, so `orig()` succeeds with real `TaskID`s and zero dropped D3D12 resource contexts.
   - **`TaskManager::create_tasks` (`+0x626020`) `+0x626296` Bypass & Safe Channel Assignment:** Pre-fills `out_ids[0..count-1] = 0xFFFFFFFFu`, validates `TaskManager` and `Bikeshed` header bounds, invokes `orig(tm, specs, count, 0u, 0u, out_ids)` so `+0x6261d8` (`je +0x6262f9`) unconditionally bypasses the unguarded `+0x626296` OOB read while preserving hook chaining and `TempAllocator<8192>`, and safely writes `task->channel = queue_group + priority * 3` in C when `ok != 0`.
   - The three downstream guards reject invalid task IDs, out-of-range task indices and stale generations in `Bikeshed_AddDependencies`, `Bikeshed_ReadyTasks` and `TaskManager::is_task_complete`. The guard logs the existing pool capacity at game load and leaves it unchanged.
2. **Lock-Free Co-Op Flight-Recorder Breadcrumbs & 3s Stall Sampler (`#49`–`#53` Diagnostics):**
   - Maintains a 16-slot lock-free atomic ring buffer (zero heap allocations, zero syscalls on hot path) recording phase transitions, co-op role/host/peer/world changes, sampled guard hits (`SceneGraph`, `PoseOutput`, `ClothPool`, `Bikeshed`, renderer teardown), thread IDs, and monotonic millisecond timestamps.
   - Emits a single-line privacy-safe summary (`clean-exit flight_recorder: ...`) with phase codes, millisecond deltas, guard hit counts, and thread IDs (no OS paths, usernames, IPs, or Steam/peer IDs) on severe fault, 3s watchdog freeze, co-op lobby drop / host departure, or abnormal teardown.
   - When gameplay `Tick()` stalls `>= 3000 ms` in `SHIP`, `PREPARE_SHIP`, or `MISSION` while not quitting, captures one brief read-only `GetThreadContext` sample (`MAIN_THREAD_STALL_SAMPLE: gap_ms=... rip=... stack=...`) with up to 16 executable-looking stack words in `helldivers2.exe` / `game.dll`.
3. **VirtualQuery `MbiSpanCache` Invalidation Filters & Clean Shutdown Watchdog (`0.2.1` Preserved):**
   - Skips cross-thread `MbiSpanCache` epoch wipes on non-restricting `VirtualProtect` / `NtProtectVirtualMemory` calls and `MEM_RESERVE`-only `NtAllocateVirtualMemory` calls, logging per-source invalidation counters (`free= protect= unmap= alloc=`).
   - Monitors native `stingray.Application.quit`, top-level `WM_CLOSE`, and Esc-menu top-level `HWND` destruction (`!IsWindow`), appending session diagnostics to `%LOCALAPPDATA%\Clonedivers\clean-exit.log` and the HellForge mod log.

## Offline Deterministic Build & Verification

The pin tests need both unpacked executable sections (00001000 and 013F5000) in the same directory. The build runs the full private-desktop shutdown suite, including real-time watchdog deadlines.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build-offline.ps1
```

Or build and package with `HellForge.Cli`:

```powershell
HellForge.Cli build-mod --mod <workspace>\mods\clean-exit
HellForge.Cli package-mod --mod <workspace>\mods\clean-exit --out <dist>
```

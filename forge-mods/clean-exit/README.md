# Clonedivers Clean Exit (`clonedivers.clean-exit` `0.3.4`)

During a mission or return to ship, a valid readiness or completion call can wake the active worker pool when shared work is ready and the game tick has stalled for 250 ms, an allocator is waiting, or the free list is empty. Wakes on this path are limited to one per 50 ms. After a real allocation failure the guard rotates through channels 10, 0, 1 and 2. It rejects direct self-dependencies and reciprocal one-to-one links before insertion, and filters duplicate ready IDs. The reciprocal check requires matching records at both slots. Slot reuse invalidates those records. It never forces an outstanding task or GPU fence to complete.

For a three-second stall, look for `BIKESHED_STALL` next to `MAIN_THREAD_STALL_SAMPLE`. The snapshot reports capacity, free-list heads, ready-channel mask, active workers and guard counters. Each head identifies a slot. The watchdog takes this snapshot after resuming the sampled thread. It never runs engine tasks.

The normal log closes after each append so the session runner can collect it during shutdown. The pre-opened `clean-exit.journal` beside it preserves fault records and any write that encountered a sharing violation. Read both using the current PID and run interval.

A committed quit gets a diagnostic after three seconds and up to 20 seconds to return normally. Window destruction with a stopped game loop gets 12 seconds. An acknowledged close with ongoing gameplay ticks is disarmed. A timeout or guarded teardown fault writes `guard_intervention=1` to the profile's clean-exit log. Check the PID and time interval even if the session runner reports zero. Only unassisted quits count as normal.

Client-only (`gameplay: false`, SDK 16, Helldivers 2 build `25480438`) Stingray `Bikeshed` task-pool stability guard, main-thread stall sampler, and clean-shutdown helper:

1. **Stingray `Bikeshed` / `TaskManager` Task Pool Guard (`HF_EVENT_GAME_LOADED`):**
   - Verifies all 10 Build `25480438` prologue and singleton-witness pins (`+0x623E50`, `+0x626020`, `+0x624650`, `+0x6249D0`, `+0x626860`, `+0x625500`, `+0x625F80`, `+0x626900`, `+0x624D00`, and `+0x6255EA` -> `[helldivers2.exe+0x23B0CF8]`) via `hf->code_matches` (with `hf->read` fallback). Fails open cleanly (logging the exact mismatched RVA while keeping the `0.2.1` shutdown watchdog active) if any pin differs on a future game build.
   - **`Bikeshed_CreateTasks` (`+0x623E50`) Backpressure Drain:** Calls `orig()` first and forgets old dependencies on newly allocated slots. When all `8,192` packaged task slots (`max_num_jobs = 8192`) are momentarily occupied during a mid-mission host-leave resource-unload burst (`#53`), post-migration ship reload (`#50`), mission load (`HellForge #228`), or Esc-menu Quit teardown (`#51`), guards per-thread recursion with Win32 `TlsAlloc()`, wakes worker semaphores (`+0x625F80`) while `active_workers > 0`, and after `15 ms` (or immediately if `active_workers <= 0`) drains up to 4 ready tasks per pass strictly from thread-affinity-safe channels `{10, 0, 1, 2}` via `Bikeshed_ExecuteOne` (`+0x624D00`) without re-entrantly running dedicated Main/Render channels, so `orig()` succeeds with real `TaskID`s and zero dropped D3D12 resource contexts.
   - **`TaskManager::create_tasks` (`+0x626020`) `+0x626296` Bypass & Safe Channel Assignment:** Pre-fills `out_ids[0..count-1] = 0xFFFFFFFFu`, validates `TaskManager` and `Bikeshed` header bounds, invokes `orig(tm, specs, count, 0u, 0u, out_ids)` so `+0x6261d8` (`je +0x6262f9`) unconditionally bypasses the unguarded `+0x626296` OOB read while preserving hook chaining and `TempAllocator<8192>`, and safely writes `task->channel = queue_group + priority * 3` in C when `ok != 0`.
   - **Downstream Bounds Guards (`+0x624650`, `+0x6249D0`, `+0x626860`) & Optional Pool Widening (`+0x625500`):** Rejects `0xFFFFFFFFu`, out-of-range task indices, and stale task generations across `Bikeshed_AddDependencies`, `Bikeshed_ReadyTasks`, and `TaskManager::is_task_complete`. If `[helldivers2.exe+0x23B0CF8] == 0` when `HF_EVENT_GAME_LOADED` runs, hooks `TaskManager::TaskManager` (`+0x625500`) to widen `max_tasks` from `8,192` to `32,768` (`max_num_jobs_data_dir`).
2. **Non-Destructive 3s Main-Gameplay-Thread Stall Stack Sampler (`#49` / `#52` Diagnostics):**
   - When gameplay `Tick()` stalls `>= 3000 ms` in `SHIP`, `PREPARE_SHIP`, or `MISSION` while not quitting, captures one brief read-only `GetThreadContext` sample (`MAIN_THREAD_STALL_SAMPLE: gap_ms=... rip=... stack=...`) with up to 16 executable return-address frames in `helldivers2.exe` / `game.dll`.
3. **Clean Shutdown Watchdog & Last-Resort Teardown VEH (`0.2.1` Preserved):**
   - Monitors native `stingray.Application.quit`, top-level `WM_CLOSE`, and Esc-menu top-level `HWND` destruction (`!IsWindow`), appending session diagnostics to `%LOCALAPPDATA%\Clonedivers\clean-exit.log` and the HellForge mod log.

## Offline Deterministic Build & Verification

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build-offline.ps1
```

Or build and package with `HellForge.Cli`:

```powershell
HellForge.Cli build-mod --mod <workspace>\mods\clean-exit
HellForge.Cli package-mod --mod <workspace>\mods\clean-exit --out <dist>
```

/* SDK-20 build, SDK-16+ entry point for clonedivers.empire-atst-writer (build 25480438 pinned). */
#define WIN32_LEAN_AND_MEAN
#include "hellforge_mod.h"
#include "atst_code_pins.h"
#include "atst_writer_core.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define AT_MOD_ID "clonedivers.empire-atst-writer"

static const HfApi *g_hf = NULL;
static HfMod *g_mod = NULL;
static at_writer_state g_writer;

static int sdk_safe_read(uintptr_t addr, void *buf, size_t sz, void *user) {
    const HfApi *api = (const HfApi *)user;
    if (!api || !api->read) return -1;
    return api->read(addr, buf, sz);
}

static uintptr_t sdk_peer_module_lookup(const char *module_name, size_t *out_size, void *user) {
    const HfApi *api = (const HfApi *)user;
    if (!api || !api->module_base || !module_name) return 0u;
    return api->module_base(module_name, out_size);
}

/* Hold a loader reference across lookup and call. A reloaded camera can
 * reuse its old address, so neither the handle nor the export survives. */
static int sdk_camera_aim(uintptr_t world, uintptr_t walker, float target[3]) {
    HMODULE mod = NULL;
    if (InterlockedCompareExchange(&g_writer.ready, 0, 0) == 0 ||
        !GetModuleHandleExA(0, "empire_camera_pullback.dll", &mod)) return 0;
    at_camera_aim_fn query = (at_camera_aim_fn)(uintptr_t)GetProcAddress(mod, "hellforge_ecp_atst_aim");
    int aiming = query && query(world, walker, target);
    FreeLibrary(mod);
    return aiming;
}

static uint32_t Hook512B80(void *mesh, void *pool, void *graph) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    return at_writer_dispatch_512B80(&g_writer, mesh, pool, graph, caller, NULL);
}

static uint32_t Hook5B2990(
    void *dst,
    const void *factor,
    const void *graph,
    const void *bind,
    const void *palette,
    const void *map,
    uint32_t count) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    return at_writer_leaf_5B2990(&g_writer, dst, factor, graph, bind, palette, map, count, caller);
}

static uint64_t Hook1E7CD0(uintptr_t world, void *packet, uintptr_t aux) {
    return at_writer_retire_1E7CD0(&g_writer, world, packet, aux);
}

static int MissionMountsAllowed(void) {
    if (!g_hf || !g_mod) return 0;
    if (g_hf->size < offsetof(HfApi, game_state) + sizeof(g_hf->game_state) || !g_hf->game_state) return 0;
    return g_hf->game_state(g_mod) == HF_STATE_MISSION ? 1 : 0;
}

static void HookCameraStep(void *app) {
    DWORD saved_err = GetLastError();
    uint32_t saved_csr = _mm_getcsr();
    __atomic_store_n(&g_writer.pilot.camera_step_tid, (uint32_t)GetCurrentThreadId(), __ATOMIC_RELEASE);
    if (MissionMountsAllowed()) {
        at_writer_step_pilots(&g_writer, 0u);
    } else if (__atomic_load_n(&g_writer.pilot.mounts_armed, __ATOMIC_ACQUIRE) != 0u ||
               __atomic_load_n(&g_writer.pilot.active_mount_count, __ATOMIC_ACQUIRE) > 0u ||
               __atomic_load_n(&g_writer.pilot.pending_restore_count, __ATOMIC_ACQUIRE) > 0u) {
        at_writer_disarm_mounts(&g_writer);
    }
    _mm_setcsr(saved_csr);
    SetLastError(saved_err);
    at_camera_step_fn orig = __atomic_load_n(&g_writer.step_next, __ATOMIC_ACQUIRE);
    if (orig) orig(app);
}

static uint64_t HookCameraSubStep(void *rcx, void *rdx, void *r8, uint64_t r9, void *arg5) {
    uintptr_t caller_ret = (uintptr_t)__builtin_return_address(0);
    if (caller_ret == g_writer.engine_base + AT_RVA_CAMERA_STEP_RET) {
        DWORD saved_err = GetLastError();
        uint32_t saved_csr = _mm_getcsr();
        __atomic_store_n(&g_writer.pilot.camera_step_tid, (uint32_t)GetCurrentThreadId(), __ATOMIC_RELEASE);
        if (MissionMountsAllowed()) {
            at_writer_step_pilots(&g_writer, 0u);
        } else if (__atomic_load_n(&g_writer.pilot.mounts_armed, __ATOMIC_ACQUIRE) != 0u ||
                   __atomic_load_n(&g_writer.pilot.active_mount_count, __ATOMIC_ACQUIRE) > 0u ||
                   __atomic_load_n(&g_writer.pilot.pending_restore_count, __ATOMIC_ACQUIRE) > 0u) {
            at_writer_disarm_mounts(&g_writer);
        }
        _mm_setcsr(saved_csr);
        SetLastError(saved_err);
    }
    at_camera_sub_step_fn orig = __atomic_load_n(&g_writer.sub_step_next, __ATOMIC_ACQUIRE);
    return orig ? orig(rcx, rdx, r8, r9, arg5) : 0ULL;
}

static uint64_t g_qpf = 0u;
static uint64_t g_tick_us_sum = 0u;
static uint64_t g_tick_us_max = 0u;
static uint64_t g_tick_count = 0u;
static uint64_t g_next_poll_ms = 0u;
static uint64_t g_next_health_ms = 0u;
static uint32_t g_health_row = 0u;
static volatile LONG g_burst_frames = 120;
static uint32_t g_prev_game_state = 0u;

static void OnSpawn(HfMod *mod, const HfEventInfo *event, void *user) {
    (void)mod;
    (void)user;
    const HfSpawnEvent *spawn = (const HfSpawnEvent *)event;
    if (spawn && at_is_supported_atst_unit_id(spawn->resource))
        InterlockedExchange(&g_burst_frames, 90);
}

/* Same build-pinned damage_los_query as the camera. Recheck the live
 * physics slot when sampling, and leave the stance alone if unavailable. */
static uintptr_t g_game_base;
static at_ground_ray_fn sdk_ground_query(void) {
    uintptr_t physics, slot;
    uint32_t query;
    if (!g_game_base ||
        g_hf->read(g_game_base + 0x3326328u, &physics, sizeof(physics)) || physics < 0x10000u ||
        g_hf->read(physics + 0x68u, &slot, sizeof(slot)) || slot != g_writer.engine_base + AT_RVA_RAYCAST ||
        g_hf->read(g_writer.engine_base + 0x27B9440u + 20u*4u+12u, &query, sizeof(query)) ||
        query != 0x2315515Du) return NULL;
    return (at_ground_ray_fn)slot;
}

static uintptr_t sdk_health_manager(void) {
    return g_hf->size >= offsetof(HfApi, global) + sizeof(g_hf->global) && g_hf->global
        ? (uintptr_t)hf_global_HealthManager(g_mod) : 0;
}

static void OnKill(HfMod *mod, const HfEventInfo *event, void *user) {
    (void)mod;
    (void)user;
    const HfKillEvent *kill = (const HfKillEvent *)event;
    if (kill) at_writer_on_kill(&g_writer, kill->victim);
}

static void OnStateChange(HfMod *mod, const HfEventInfo *event, void *user) {
    (void)mod;
    (void)user;
    const HfStateEvent *sev = (const HfStateEvent *)event;
    if (!sev || !__atomic_load_n(&g_writer.ready, __ATOMIC_ACQUIRE)) return;
    if (sev->to == HF_STATE_MISSION) {
        __atomic_store_n(&g_writer.pilot.mounts_armed, 1u, __ATOMIC_RELEASE);
        InterlockedExchange(&g_burst_frames, 120);
    } else {
        /* Disarm pilot & weapon mounts immediately on 4 -> 5 (PREPARE_SHIP) or any non-mission state
         * without calling SET_LOCAL_POSE (0x1FCAD0) or UPDATE_UNIT (0x1B2DC0) during world teardown. */
        at_writer_disarm_mounts(&g_writer);
    }
}

static void OnMissionEnd(HfMod *mod, const HfEventInfo *event, void *user) {
    (void)mod;
    (void)event;
    (void)user;
    if (__atomic_load_n(&g_writer.ready, __ATOMIC_ACQUIRE)) at_writer_disarm_mounts(&g_writer);
}

static void WriterTick(HfMod *mod, float dt, void *user) {
    (void)dt;
    (void)user;
    if (!__atomic_load_n(&g_writer.ready, __ATOMIC_ACQUIRE)) return;
    uint32_t cur_state = HF_STATE_NONE;
    if (g_hf && g_hf->size >= offsetof(HfApi, game_state) + sizeof(g_hf->game_state) && g_hf->game_state && mod) {
        cur_state = g_hf->game_state(mod);
        if (cur_state != g_prev_game_state) {
            g_prev_game_state = cur_state;
            if (cur_state == HF_STATE_MISSION || cur_state == HF_STATE_PREPARE_MISSION) {
                InterlockedExchange(&g_burst_frames, 120);
            }
            if (cur_state == HF_STATE_MISSION) {
                __atomic_store_n(&g_writer.pilot.mounts_armed, 1u, __ATOMIC_RELEASE);
            } else {
                at_writer_disarm_mounts(&g_writer);
            }
        }
    }
    int run_burst = 0;
    if (InterlockedCompareExchange(&g_burst_frames, 0, 0) > 0) {
        InterlockedDecrement(&g_burst_frames);
        run_burst = 1;
    }
    uint64_t now = GetTickCount64();
    if (run_burst || now >= g_next_poll_ms) {
        if (!run_burst) {
            g_next_poll_ms = now + 200u;
        }
        LARGE_INTEGER t0, t1;
        if (!g_qpf) {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            g_qpf = f.QuadPart ? (uint64_t)f.QuadPart : 1u;
        }
        QueryPerformanceCounter(&t0);
        /* Burst mode (on mission entry & HF_ON_SPAWN): 32,768-slot slice at 60 Hz; steady state: 5 Hz 4,096-slot slice. */
        at_writer_tick(&g_writer, run_burst ? 32768u : 4096u);
        QueryPerformanceCounter(&t1);
        uint64_t us = (uint64_t)((t1.QuadPart - t0.QuadPart) * 1000000LL / (LONGLONG)g_qpf);
        g_tick_us_sum += us;
        g_tick_count++;
        if (us > g_tick_us_max) g_tick_us_max = us;
    }

    /* Step pilot & child-weapon chin/cheek cab mounts at 60 Hz on the game thread whenever in HF_STATE_MISSION
     * and any AT-ST walker or active mount exists, provided WriterTick shares HookCameraStep's main thread TID
     * (so game.dll's turret pitch/yaw aim controller solves directly from lifted Z=6.45-7.26m muzzles with
     * zero cross-thread scene-graph contention). */
    uint32_t cam_tid = __atomic_load_n(&g_writer.pilot.camera_step_tid, __ATOMIC_ACQUIRE);
    uint32_t my_tid = (uint32_t)GetCurrentThreadId();
    if (cur_state == HF_STATE_MISSION &&
        cam_tid == my_tid &&
        (__atomic_load_n(&g_writer.fast.count, __ATOMIC_ACQUIRE) > 0u ||
         __atomic_load_n(&g_writer.fast.pilot_mesh_count, __ATOMIC_ACQUIRE) > 0u ||
         __atomic_load_n(&g_writer.pilot.active_mount_count, __ATOMIC_ACQUIRE) > 0u ||
         __atomic_load_n(&g_writer.pilot.pending_restore_count, __ATOMIC_ACQUIRE) > 0u)) {
        DWORD saved_err = GetLastError();
        uint32_t saved_csr = _mm_getcsr();
        at_writer_step_pilots(&g_writer, 0u);
        _mm_setcsr(saved_csr);
        SetLastError(saved_err);
    } else if (cur_state != HF_STATE_MISSION &&
               (__atomic_load_n(&g_writer.pilot.mounts_armed, __ATOMIC_ACQUIRE) != 0u ||
                __atomic_load_n(&g_writer.pilot.active_mount_count, __ATOMIC_ACQUIRE) > 0u ||
                __atomic_load_n(&g_writer.pilot.pending_restore_count, __ATOMIC_ACQUIRE) > 0u)) {
        at_writer_disarm_mounts(&g_writer);
    }

    if (now >= g_next_health_ms && g_hf && g_hf->log && mod && g_health_row < 600u) {
        g_next_health_ms = now + 30000u;
        g_health_row++;
        uint64_t avg_us = g_tick_count ? (g_tick_us_sum / g_tick_count) : 0u;
        uint64_t max_us = g_tick_us_max;
        g_tick_us_sum = 0u;
        g_tick_us_max = 0u;
        g_tick_count = 0u;
        g_hf->log(mod, "ATST_WRITER health row=%u walkers=%u subs=%u pilot_lifts=%u weapon_lifts=%u converged=%u wrecks=%u grounded_feet=%u pilot_hides=%u leaf_fail=%u math_fail=%u chain_fail=%u env_fail=%u scav=%u ret=%u tick_us_avg=%llu tick_us_max=%llu tick_tid=%u camera_tid=%u",
                  g_health_row, __atomic_load_n(&g_writer.fast.count, __ATOMIC_ACQUIRE),
                  g_writer.substitutions,
                  __atomic_load_n(&g_writer.pilot.lifted_frames, __ATOMIC_RELAXED),
                  __atomic_load_n(&g_writer.pilot.weapon_lifted_frames, __ATOMIC_RELAXED),
                  __atomic_load_n(&g_writer.pilot.converged_frames, __ATOMIC_RELAXED),
                  __atomic_load_n(&g_writer.pilot.wrecks, __ATOMIC_RELAXED),
                  __atomic_load_n(&g_writer.pilot.grounded_feet, __ATOMIC_RELAXED),
                  __atomic_load_n(&g_writer.pilot.hidden_leaf_calls, __ATOMIC_RELAXED),
                  g_writer.leaf_failures, g_writer.math_failures,
                  g_writer.chain_failures, g_writer.env_failures,
                  g_writer.reg.scavenged, g_writer.reg.retirements,
                  (unsigned long long)avg_us, (unsigned long long)max_us, my_tid, cam_tid);
    }
}

static void OnSessionEnd(HfMod *mod, HfEvent event, void *user) {
    (void)mod;
    (void)event;
    (void)user;
    at_writer_shutdown(&g_writer);
}

static void OnGameLoaded(HfMod *mod, HfEvent event, void *user) {
    (void)event;
    (void)user;
    const HfApi *hf = g_hf;
    if (!hf || !mod) return;

    const char *build = hf->build_id ? hf->build_id() : NULL;
    if (!build || strcmp(build, AT_EXPECTED_BUILD) != 0) {
        hf->log(mod, "ATST_WRITER refused: build_mismatch got=%s expected=%s",
                build ? build : "null", AT_EXPECTED_BUILD);
        return;
    }

    uintptr_t engine = hf->module_base ? hf->module_base("helldivers2.exe", NULL) : 0u;
    if (!engine) {
        hf->log(mod, "ATST_WRITER refused: helldivers2.exe missing");
        return;
    }

    uint32_t failed_rva = 0;
    if (!atst_verify_code_pins(hf->read_code, engine, &failed_rva)) {
        hf->log(mod, "ATST_WRITER refused: code_pin_mismatch rva=0x%08X", failed_rva);
        return;
    }

    if (!at_writer_init(&g_writer, engine, sdk_safe_read, (void *)hf)) {
        hf->log(mod, "ATST_WRITER refused: writer_init_failed");
        return;
    }
    at_writer_set_peer_lookup(&g_writer, sdk_peer_module_lookup, (void *)hf);

    if (hf->hook_ex(mod, engine + AT_RVA_LEAF_SKIN, (void *)Hook5B2990, (void **)&g_writer.leaf_next, AT_HOOK_PRIORITY) != 0 ||
        !g_writer.leaf_next) {
        hf->log(mod, "ATST_WRITER refused: hook_5B2990_failed");
        return;
    }
    g_writer.approved_leaf_next = (at_leaf_skin_fn)InterlockedCompareExchangePointer(
        (PVOID *)&g_writer.leaf_next, NULL, NULL);

    if (hf->hook_ex(mod, engine + AT_RVA_SKIN_JOB, (void *)Hook512B80, (void **)&g_writer.skin_next, AT_HOOK_PRIORITY) != 0 ||
        !g_writer.skin_next) {
        hf->log(mod, "ATST_WRITER refused: hook_512B80_failed");
        return;
    }
    g_writer.approved_skin_next = (at_skin_job_fn)InterlockedCompareExchangePointer(
        (PVOID *)&g_writer.skin_next, NULL, NULL);

    if (hf->hook_ex(mod, engine + AT_RVA_RENDER_REMOVE, (void *)Hook1E7CD0, (void **)&g_writer.remove_next, AT_HOOK_PRIORITY) != 0 ||
        !g_writer.remove_next) {
        hf->log(mod, "ATST_WRITER refused: hook_1E7CD0_failed");
        return;
    }
    g_writer.approved_remove_next = (at_render_remove_fn)InterlockedCompareExchangePointer(
        (PVOID *)&g_writer.remove_next, NULL, NULL);

    g_writer.pilot.set_local_pose = (at_set_local_pose_fn)(engine + AT_RVA_SET_LOCAL_POSE);
    g_writer.pilot.update_unit = (at_update_unit_fn)(engine + AT_RVA_UPDATE_UNIT);
    g_writer.pilot.main_world = (at_main_world_fn)(engine + AT_RVA_MAIN_WORLD);
    g_game_base = hf->module_base("game.dll", NULL);
    g_writer.pilot.ground_query = sdk_ground_query;
    g_writer.pilot.health_manager = sdk_health_manager;
    g_writer.pilot.camera_aim = sdk_camera_aim;
    g_writer.pilot.lookup_unit = (at_lookup_unit_fn)(engine + AT_RVA_LOOKUP_UNIT);

    if (hf->hook_ex(mod, engine + AT_RVA_CAMERA_STEP, (void *)HookCameraStep, (void **)&g_writer.step_next, AT_HOOK_PILOT_PRIORITY) == 0 &&
        g_writer.step_next) {
        g_writer.step_hooked_rva = AT_RVA_CAMERA_STEP;
    } else if (hf->hook_ex(mod, engine + AT_RVA_CAMERA_SUB_STEP, (void *)HookCameraSubStep, (void **)&g_writer.sub_step_next, AT_HOOK_PILOT_PRIORITY) == 0 &&
               g_writer.sub_step_next) {
        g_writer.step_hooked_rva = AT_RVA_CAMERA_SUB_STEP;
    } else {
        hf->log(mod, "ATST_WRITER refused: hook_camera_step_failed");
        return;
    }

    if (!hf->on_game_thread(mod, WriterTick, NULL)) {
        hf->log(mod, "ATST_WRITER refused: tick_registration_failed");
        return;
    }
    int spawn_sub = 0;
    if (hf->size >= offsetof(HfApi, subscribe) + sizeof(hf->subscribe) && hf->subscribe != NULL) {
        spawn_sub = hf->subscribe(mod, HF_ON_SPAWN, OnSpawn, NULL, 0) ? 1 : 0;
        (void)hf->subscribe(mod, HF_ON_KILL, OnKill, NULL, 100);
        (void)hf->subscribe(mod, HF_ON_STATE, OnStateChange, NULL, 100);
        (void)hf->subscribe(mod, HF_ON_MISSION_END, OnMissionEnd, NULL, 100);
    }
    uint32_t init_state = (hf->size >= offsetof(HfApi, game_state) + sizeof(hf->game_state) && hf->game_state)
                              ? hf->game_state(mod)
                              : HF_STATE_NONE;
    __atomic_store_n(&g_writer.pilot.mounts_armed, init_state == HF_STATE_MISSION ? 1u : 0u, __ATOMIC_RELEASE);
    InterlockedExchange(&g_burst_frames, 120);

    uintptr_t init_peer_base = (uintptr_t)InterlockedCompareExchangePointer(
        (PVOID *)&g_writer.peer_leaf_base, NULL, NULL);
    size_t init_peer_size = (size_t)InterlockedCompareExchangePointer(
        (PVOID *)&g_writer.peer_leaf_size, NULL, NULL);
    InterlockedExchange(&g_writer.ready, 1);
    hf->log(mod, "ATST_WRITER ready version=0.2.14 build=%s s2c_nodes=%u max_walkers=%u spawn_sub=%d step_rva=0x%X units=79E4B3D2DA5E45E3,C2D449ECF7FACAB1,7B2326F6FD9C8069,35DBF54F016F3624 engine=0x%llX peer_leaf=0x%llX peer_size=0x%llX hook_priority=%d",
            AT_EXPECTED_BUILD, AT_S2C_NODES, AT_MAX_WALKERS, spawn_sub, g_writer.step_hooked_rva,
            (unsigned long long)engine,
            (unsigned long long)init_peer_base,
            (unsigned long long)init_peer_size,
            (int)AT_HOOK_PRIORITY);
}

HF_MOD_EXPORT int hellforge_mod_unload(const HfApi *api, HfMod *mod, uint32_t reason) {
    (void)reason;
    at_writer_shutdown(&g_writer);
    if (api && mod && g_writer.engine_base &&
        api->size >= offsetof(HfApi, unhook) + sizeof(api->unhook) && api->unhook) {
        if (g_writer.step_hooked_rva) api->unhook(mod, g_writer.engine_base + g_writer.step_hooked_rva);
        if (g_writer.remove_next) api->unhook(mod, g_writer.engine_base + AT_RVA_RENDER_REMOVE);
        if (g_writer.skin_next) api->unhook(mod, g_writer.engine_base + AT_RVA_SKIN_JOB);
        if (g_writer.leaf_next) api->unhook(mod, g_writer.engine_base + AT_RVA_LEAF_SKIN);
    }
    return 0;
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi *api, HfMod *mod) {
    if (!api || !mod || api->version < 16u ||
        api->size < offsetof(HfApi, read_code) + sizeof(api->read_code)) {
        return 1;
    }
    if (!api->build_id || !api->mod_id || !api->load_phase || !api->read ||
        !api->read_code || !api->module_base || !api->on || !api->on_game_thread ||
        !api->hook_ex || !api->log) {
        return 1;
    }
    if (api->load_phase(mod) != HF_LOAD_BOOT) return 1;

    const char *build = api->build_id();
    const char *id = api->mod_id(mod);
    if (!build || strcmp(build, AT_EXPECTED_BUILD) != 0 ||
        !id || strcmp(id, AT_MOD_ID) != 0) {
        return 1;
    }

    g_hf = api;
    g_mod = mod;

    if (api->on(mod, HF_EVENT_SESSION_END, OnSessionEnd, NULL) != 0) return 1;
    if (api->on(mod, HF_EVENT_GAME_LOADED, OnGameLoaded, NULL) != 0) return 1;
    return 0;
}

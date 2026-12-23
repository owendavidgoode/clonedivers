/* Empire & Clone Camera Pullback (clonedivers.empire-camera-pullback 0.1.16)
 * Target: Helldivers 2 Steam build 25480438, HellForge Mod SDK 20.
 *
 * Per-player third-person follow-camera pullback and dorsal-hull clearance for occupied
 * AT-TE / AT-ST combat walkers and Compact LEGO 3P armor kits, clamped against walls,
 * ceilings, and bulkheads via the engine's synchronous Havok damage_los_query raycast.
 *
 * v0.1.1-0.1.2 Performance & Concurrency Hardening:
 *   - ZERO full-world unit scans on the render thread (eliminates the 65,672-unit D11 FPS drop).
 *   - Direct O(1) local player avatar Unit* lookup via LocalUser -> PlayerManager -> EntityManager
 *     descriptor reference -> LOOKUP_UNIT (eliminates co-op teammate avatar hijack as well).
 *   - SRWLOCK + monotonic generation walker registry (render-thread-private unit_ref cache in g_rt).
 *   - Render-thread-exclusive g_rt / g_health / g_watchdog synchronized via atomic g_cacheEpoch.
 *   - Fail-closed Stingray Unit vtable pin verification (ECP_EXE_UNIT_VTABLE) before indirect calls.
 *   - Direct <= 32-child attachment garment check (removes 65k world-link fallback scan).
 *   - Unoverwritten-pose guard preventing cumulative camera drift while paused or sub-ticking.
 *   - 30-second QPC health telemetry + hard 1000 us safety watchdog that fails closed on overrun. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <xmmintrin.h>

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hellforge_mod.h"
#include "pullback_pins.h"
#include "pullback_options.h"
#include "pullback_math.h"
#include "lambda_wings.h"

typedef void (*EcpStepFn)(void* app);
typedef uint64_t (*EcpSubStepFn)(void* rcx, void* rdx, void* r8, uint64_t r9, void* arg5);
typedef void (*EcpSetLocalPoseFn)(uint32_t unit_ref, int32_t node, const float pose[16]);
typedef void (*EcpUpdateUnitFn)(uintptr_t world, uintptr_t unit);
typedef uintptr_t (*EcpLookupUnitFn)(uint32_t unit_ref);
typedef uintptr_t (*EcpMainWorldFn)(void);
typedef uintptr_t (*EcpUnitGraphFn)(uintptr_t unit);
typedef int (*EcpUnitCamCountFn)(uintptr_t unit);
typedef uintptr_t (*EcpUnitCameraFn)(uintptr_t unit, uint32_t index);

typedef enum EcpProfileKind {
    ECP_PROFILE_NONE = 0,
    ECP_PROFILE_WALKER = 1,
    ECP_PROFILE_WALKER_ATST_SCALED = 2,
    ECP_PROFILE_LEGO = 3
} EcpProfileKind;

typedef enum EcpBypassReason {
    ECP_BYPASS_NONE = 0,
    ECP_BYPASS_DISABLED = 1,
    ECP_BYPASS_DISARMED = 2,
    ECP_BYPASS_WATCHDOG = 3,
    ECP_BYPASS_TOGGLED_OFF = 4,
    ECP_BYPASS_TERMINAL_CAM = 5,
    ECP_BYPASS_PLAYER_NOT_ALIVE = 6,
    ECP_BYPASS_RAYCAST_UNREADY = 7,
    ECP_BYPASS_NO_WORLD = 8,
    ECP_BYPASS_CAM_SEARCHING = 9,
    ECP_BYPASS_CAM_POSE_INVALID = 10,
    ECP_BYPASS_NO_SUBJECT = 11,
    ECP_BYPASS_FOV = 12,
    ECP_BYPASS_SIGHTS_DISTANCE = 13,
    ECP_BYPASS_PARENT_LINK = 14,
    ECP_BYPASS_ARMORY_PREVIEW = 15,
    ECP_BYPASS_WALL_BLOCKED = 16,
    ECP_BYPASS_PEER_FIRST_PERSON = 17
} EcpBypassReason;

/* 24-byte EntityManager descriptor at em + 0xF32F18 + slot * 24 (hellforge_globals.h:78-88). */
typedef struct EcpEntityDescriptor {
    uint64_t resource;  /* +0x00 entity resource hash */
    uint32_t entity;    /* +0x08 session entity id */
    uint32_t reference; /* +0x0C Stingray unit_ref handle */
    uint32_t network;   /* +0x10 network id (0x7FFF when unnetworked) */
    uint32_t flags;     /* +0x14 bit 0 = authority */
} EcpEntityDescriptor;

typedef struct EcpSpawnSlot {
    int valid;
    uint32_t generation;
    uint32_t entity;
    uint32_t network;
    uint64_t entity_res;
} EcpSpawnSlot;

typedef struct EcpWalkerRefCache {
    uint32_t entity;
    uint32_t generation;
    uint32_t unit_ref;
} EcpWalkerRefCache;

/* One bounded read of the graph from +0x10 through the dirty BitArray.
 * Keep the original chassis spans for safe restores even after unlink. */
typedef struct EcpGraphView {
    uint32_t nodes, pad;
    uintptr_t link, locals, world;
    uintptr_t reserved[2], names, reserved48;
    uintptr_t dirty;
    uint32_t bits;
} EcpGraphView;
#define ECP_GRAPH_FIELD(field, offset) (ECP_GRAPH_NODE_COUNT + offsetof(EcpGraphView, field) == (offset))
_Static_assert(ECP_GRAPH_FIELD(link, ECP_GRAPH_LINK_PARENT) && ECP_GRAPH_FIELD(locals, ECP_GRAPH_LOCAL_POSES) &&
               ECP_GRAPH_FIELD(world, ECP_GRAPH_WORLD_POSES) && ECP_GRAPH_FIELD(names, ECP_GRAPH_NODE_NAMES) &&
               ECP_GRAPH_FIELD(dirty, ECP_GRAPH_DIRTY_WORDS) &&
               ECP_GRAPH_FIELD(bits, ECP_GRAPH_DIRTY_NUM_BITS), "SceneGraph pose and dirty layout");

typedef struct EcpWeaponSlot {
    uintptr_t walker_unit, walker_poses;
    uint32_t walker_ref;
    EcpGraphView chassis;
    uintptr_t weapon_unit, graph, locals;
    uint32_t weapon_ref;
    uint64_t resource;
    float last_base_pose[16], last_written_pose[16];
} EcpWeaponSlot;

typedef struct EcpWeaponAlias {
    uint64_t resource;
    const EcpWeaponPin* pin;
} EcpWeaponAlias;

static const HfApi* g_hf;
static HfMod* g_mod;
static uintptr_t g_exeBase;
static uintptr_t g_gameBase;

static EcpOptions g_opts;
static volatile LONG g_disarmed = 1;     /* Starts disarmed until entering an allowed game state. */
static volatile LONG g_sessionEnded = 0; /* Latches 1 permanently on HF_EVENT_SESSION_END / unload. */
static volatile LONG g_cacheEpoch = 1;   /* Incremented by lifecycle callbacks; consumed on render thread. */
static volatile LONG g_transitionLogs = 0;
static volatile LONG g_userToggledOff = 0;
/* The stat callback never reads the render thread's pose cache. */
static volatile LONG g_aimWalker;
static int g_prevKeyDown = 0;

static EcpStepFn g_origStep;
static EcpSubStepFn g_origSubStep;
static uint32_t g_hookedRva;
static EcpSetLocalPoseFn g_setLocalPose;
static EcpUpdateUnitFn g_updateUnit;
static EcpLookupUnitFn g_lookupUnit;
static EcpMainWorldFn g_mainWorld;
static EcpRaycastFn g_raycast;
static int g_raycastState; /* 0 = unchecked, 1 = verified, -1 = unavailable (fail-closed) */
static int g_hookInstalled;

/* SRWLOCK-synchronized HF_ON_SPAWN walker registry & modded walker entity resource table. */
static SRWLOCK g_walkerLock = SRWLOCK_INIT;
static EcpSpawnSlot g_walkerSlots[ECP_MAX_TRACKED_WALKERS];
static EcpSpawnSlot g_lambdaSlots[ECP_MAX_TRACKED_WALKERS];
static uint32_t g_lambdaCursor;
static volatile LONG g_lambdaPresent;
static uint32_t g_walkerGeneration = 0u;
static uint32_t g_walkerWriteCursor = 0u;
static uint64_t g_customWalkerEntities[ECP_MAX_CUSTOM_WALKERS];
static uint32_t g_customWalkerCount = 0u;
#define ECP_MAX_WEAPON_ALIASES 256u
static EcpWeaponAlias g_weaponAliases[ECP_MAX_WEAPON_ALIASES];
static uint32_t g_weaponAliasCount;

/* QPC & render-thread CPU cycle timing, 30-second health telemetry, and hard frame-budget watchdog (mutated strictly on render thread). */
static uint64_t g_qpf = 0ULL;
static uint64_t g_cyclesPerUs = 0ULL;
static int g_cyclesCalibrated = 0;
static ULONG64 g_frameCycles0 = 0ULL;
#ifdef ECP_UNIT_TEST
static uint64_t g_testSyntheticUs = 0ULL;
static ULONGLONG g_testTickMsOverride = 0ULL;
#endif

static struct {
    volatile LONG tripped;
    uint32_t slow_score;
    uint32_t trip_count;
    uint64_t last_slow_us;
} g_watchdog;

static struct {
    uint64_t tick_us_sum;
    uint64_t tick_us_max;
    uint64_t tick_count;
    ULONGLONG next_log_ms;
    uint32_t row;
} g_health;

/* A reference may survive a graph or pose-buffer replacement. A copied
 * transform alone does not authorize restoring another camera's base. */
typedef struct EcpCameraOwner {
    uintptr_t world, unit, graph, poses;
    uint32_t ref;
} EcpCameraOwner;

/* Cached render-camera & subject state (exclusively read & mutated on the render thread). */
static struct {
    LONG seen_epoch;
    uintptr_t world;
    uint32_t cam_ref;
    uint32_t cam_scan_step;
    uint32_t cam_best_ref;
    float cam_best_sq;
    int cam_retry_wait;
    int cam_logged;
    uint32_t cam_mismatch_streak;

    uintptr_t avatar_unit;
    uint32_t avatar_ref;
    uint64_t avatar_res;
    int avatar_authoritative; /* Only a fresh local descriptor can authorize weapons. */
    uint32_t avatar_entity, avatar_network, local_slot;
    uint64_t local_peer, slot_peer;
    uintptr_t player_desc;
    int32_t head_node;
    uintptr_t last_first_child;
    uint32_t garment_recheck_tick;
    uint32_t ship_scan_cursor;
    int has_lego_garment;

    uintptr_t walker_unit;
    uintptr_t mounted_graph, pilot_graph, pilot_parent;
    EcpGraphView mounted_rig;
    int pilot_linked;
    uint32_t walker_ref;
    uint64_t walker_res;
    int32_t walker_pelvis_node;
    uint32_t walker_scan_cursor;
    uint32_t walker_bg_tick;
    int walker_bg_sweep_done;
    EcpWalkerRefCache walker_slot_cache[ECP_MAX_TRACKED_WALKERS];
    EcpWeaponSlot weapons[ECP_MAX_WALKER_CHILDREN];
    uint32_t weapon_count;
    uint32_t logged_walker;
    ULONGLONG next_aim_log_ms;

    EcpLanding landings[ECP_MAX_TRACKED_WALKERS];
    int lambda_logged;
    int has_target;
    DWORD target_thread;
    ULONGLONG target_ms;
    float target[3];
    int has_last_written;
    EcpCameraOwner last_owner;
    uintptr_t last_walker_unit;
    uint32_t last_walker_ref;
    EcpGraphView last_chassis;
    float last_base_pose[16];
    float last_written_pose[16];

    /* Snapshot of Frame N's last_written_pose[9..11] preserved across Frame N+1's EcpApplyFrame entry:
     * helldivers2.exe+0x318150 (World::render, called inside 0x689BC0 post-detour) writes our displaced
     * cam->graph->world_poses[0] into world + ECP_WORLD_RENDER_POSE (+0x230920). Comparing +0x230920
     * against prev_frame_written_pos eliminates Frame N+1 false camera invalidations on displaced frames. */
    int had_prev_frame_written;
    EcpCameraOwner prev_owner;
    float prev_frame_written_pos[3];

    float blend;
    EcpProfileKind active_profile;
    EcpProfileKind logged_profile;
    EcpBypassReason last_bypass;
    ULONGLONG last_tick_ms;
    uint32_t applied_frames;
    uint32_t raycast_hits;
} g_rt;

static const char* EcpProfileName(EcpProfileKind kind)
{
    switch (kind) {
        case ECP_PROFILE_WALKER: return "walker";
        case ECP_PROFILE_WALKER_ATST_SCALED: return "walker_atst_scaled";
        case ECP_PROFILE_LEGO: return "lego";
        default: return "none";
    }
}

static const char* EcpBypassReasonName(EcpBypassReason reason)
{
    switch (reason) {
        case ECP_BYPASS_NONE: return "active";
        case ECP_BYPASS_DISABLED: return "disabled";
        case ECP_BYPASS_DISARMED: return "disarmed";
        case ECP_BYPASS_WATCHDOG: return "watchdog_tripped";
        case ECP_BYPASS_TOGGLED_OFF: return "toggled_off";
        case ECP_BYPASS_TERMINAL_CAM: return "terminal_cam";
        case ECP_BYPASS_PLAYER_NOT_ALIVE: return "player_not_alive";
        case ECP_BYPASS_RAYCAST_UNREADY: return "raycast_unready";
        case ECP_BYPASS_NO_WORLD: return "no_world";
        case ECP_BYPASS_CAM_SEARCHING: return "cam_searching";
        case ECP_BYPASS_CAM_POSE_INVALID: return "cam_pose_invalid";
        case ECP_BYPASS_NO_SUBJECT: return "no_subject";
        case ECP_BYPASS_FOV: return "fov_bypass";
        case ECP_BYPASS_SIGHTS_DISTANCE: return "sights_or_distance";
        case ECP_BYPASS_PARENT_LINK: return "parent_link";
        case ECP_BYPASS_ARMORY_PREVIEW: return "armory_preview";
        case ECP_BYPASS_WALL_BLOCKED: return "wall_blocked";
        case ECP_BYPASS_PEER_FIRST_PERSON: return "peer_1p_canopy";
        default: return "unknown";
    }
}

static void EcpSetStatus(const char* text)
{
    if (g_hf != NULL && g_hf->size >= offsetof(HfApi, set_status) + sizeof(void*) && g_hf->set_status != NULL) {
        g_hf->set_status(g_mod, text);
    }
}

static ULONGLONG EcpNowMs(void)
{
#ifdef ECP_UNIT_TEST
    if (g_testTickMsOverride != 0ULL) return g_testTickMsOverride;
#endif
    return GetTickCount64();
}

static LARGE_INTEGER EcpQpcStart(void)
{
    if (g_qpf == 0ULL) {
        LARGE_INTEGER f;
        if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) {
            g_qpf = (uint64_t)f.QuadPart;
        } else {
            g_qpf = 10000000ULL;
        }
    }
    if (!g_cyclesCalibrated) {
        g_cyclesCalibrated = 1;
        uint64_t best_rate = 0ULL;
        for (int trial = 0; trial < 4; ++trial) {
            LARGE_INTEGER c_t0, c_t1;
            ULONG64 cyc0 = 0ULL, cyc1 = 0ULL;
            if (!QueryPerformanceCounter(&c_t0) || !QueryThreadCycleTime(GetCurrentThread(), &cyc0)) {
                best_rate = 0ULL;
                break;
            }
            do {
                QueryPerformanceCounter(&c_t1);
            } while (c_t1.QuadPart > c_t0.QuadPart &&
                     (((uint64_t)(c_t1.QuadPart - c_t0.QuadPart) * 1000000ULL) / g_qpf) < 45ULL);
            if (!QueryThreadCycleTime(GetCurrentThread(), &cyc1) || !QueryPerformanceCounter(&c_t1)) {
                best_rate = 0ULL;
                break;
            }
            LONGLONG dq = c_t1.QuadPart - c_t0.QuadPart;
            if (dq > 0 && cyc1 > cyc0) {
                uint64_t wall_ns = ((uint64_t)dq / g_qpf) * 1000000000ULL +
                                   (((uint64_t)dq % g_qpf) * 1000000000ULL) / g_qpf;
                uint64_t dcyc = cyc1 - cyc0;
                if (wall_ns >= 35000ULL && dcyc <= UINT64_MAX / 1000ULL) {
                    uint64_t rate = (dcyc * 1000ULL) / wall_ns;
                    if (rate > best_rate) best_rate = rate;
                }
            }
        }
        g_cyclesPerUs = (best_rate >= 200ULL && best_rate <= 20000ULL) ? best_rate : 0ULL;
    }
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    return t0;
}

static ULONG64 EcpThreadCyclesStart(void)
{
    ULONG64 c = 0ULL;
    if (g_cyclesPerUs == 0ULL) return 0ULL;
    return QueryThreadCycleTime(GetCurrentThread(), &c) ? c : 0ULL;
}

static uint64_t EcpElapsedUs(LARGE_INTEGER t0)
{
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    LONGLONG diff = t1.QuadPart - t0.QuadPart;
    uint64_t us = diff > 0 && g_qpf > 0ULL ? (uint64_t)((diff * 1000000LL) / (LONGLONG)g_qpf) : 0ULL;
#ifdef ECP_UNIT_TEST
    us += g_testSyntheticUs;
#endif
    return us;
}

/* Charge health telemetry and the fail-closed frame-budget watchdog strictly to actual render-thread
 * CPU execution time (clamped <= wall QPC), so OS scheduler time-slice preemption or PEB LoaderLock
 * waits during D12 asset streaming never falsely disarm walker aim or Lambda crash tracking. */
static uint64_t EcpElapsedThreadCpuUs(LARGE_INTEGER t0, ULONG64 c0)
{
    LARGE_INTEGER t1;
    ULONG64 c1 = 0ULL;
    int got_c1 = (g_cyclesPerUs != 0ULL && c0 != 0ULL)
                     ? (QueryThreadCycleTime(GetCurrentThread(), &c1) != 0)
                     : 0;
    QueryPerformanceCounter(&t1);
    LONGLONG diff = t1.QuadPart - t0.QuadPart;
    uint64_t wall_us = diff > 0 && g_qpf > 0ULL ? (uint64_t)((diff * 1000000LL) / (LONGLONG)g_qpf) : 0ULL;
    uint64_t us = wall_us;
    if (got_c1 && c1 >= c0) {
        uint64_t cpu_us = (c1 - c0) / g_cyclesPerUs;
        if (cpu_us < us) us = cpu_us;
    }
#ifdef ECP_UNIT_TEST
    us += g_testSyntheticUs;
#endif
    return us;
}

static int EcpRead(uintptr_t addr, void* out, size_t bytes)
{
    if (addr < 0x10000u || g_hf == NULL || g_hf->read == NULL) return 0;
    return g_hf->read(addr, out, bytes) == 0 ? 1 : 0;
}

static int EcpReadPtr(uintptr_t addr, uintptr_t* out)
{
    uintptr_t v = 0;
    if (!EcpRead(addr, &v, sizeof(v)) || v < 0x10000u) return 0;
    *out = v;
    return 1;
}

static void EcpClearWalkerSlots(void)
{
    InterlockedExchange(&g_aimWalker, 0);
    AcquireSRWLockExclusive(&g_walkerLock);
    for (uint32_t i = 0; i < ECP_MAX_TRACKED_WALKERS; i++) {
        g_walkerSlots[i].valid = 0;
        g_walkerSlots[i].generation = ++g_walkerGeneration;
        g_walkerSlots[i].entity = 0u;
        g_walkerSlots[i].network = 0u;
        g_walkerSlots[i].entity_res = 0ULL;
    }
    g_walkerWriteCursor = 0u;
    memset(g_lambdaSlots, 0, sizeof(g_lambdaSlots));
    g_lambdaCursor = 0;
    InterlockedExchange(&g_lambdaPresent, 0);
    ReleaseSRWLockExclusive(&g_walkerLock);
}

static void EcpForgetRuntimeCache(void)
{
    InterlockedExchange(&g_aimWalker, 0);
    LONG saved_epoch = g_rt.seen_epoch;
    memset(&g_rt, 0, sizeof(g_rt));
    g_rt.seen_epoch = saved_epoch;
    g_rt.head_node = -1;
    g_rt.walker_pelvis_node = -1;
    g_rt.cam_best_sq = 4.0f;
    g_rt.last_bypass = ECP_BYPASS_DISARMED;
}

/* Resets render-thread-private cache, telemetry window, and per-mission watchdog strictly on the render thread. */
static void EcpSyncEpochOnRenderThread(LONG epoch)
{
    EcpForgetRuntimeCache();
    g_rt.seen_epoch = epoch;
    InterlockedExchange(&g_watchdog.tripped, 0);
    g_watchdog.slow_score = 0u;
    g_watchdog.last_slow_us = 0ULL;
    g_health.tick_us_sum = 0ULL;
    g_health.tick_us_max = 0ULL;
    g_health.tick_count = 0ULL;
    g_health.next_log_ms = EcpNowMs() + ECP_HEALTH_FIRST_MS;
}

/* ---- Stingray Unit & SceneGraph Readers ------------------------------------------------------------------------- */

static uintptr_t EcpUnitVtableMethod(uintptr_t unit, uint32_t slot_offset)
{
    uintptr_t vtbl = 0, fn = 0;
    if (g_exeBase == 0 || !EcpReadPtr(unit, &vtbl) || vtbl != g_exeBase + ECP_EXE_UNIT_VTABLE) {
        return 0;
    }
    if (!EcpReadPtr(vtbl + slot_offset, &fn)) return 0;
    return fn;
}

static uintptr_t EcpUnitGraph(uintptr_t unit)
{
    uintptr_t fn = EcpUnitVtableMethod(unit, ECP_UNIT_VTABLE_GRAPH);
    return fn != 0 ? ((EcpUnitGraphFn)fn)(unit) : 0;
}

/* Sample the Unit identity together, before following its resource or vtable. */
typedef struct EcpUnitHeader {
    uintptr_t vtable;
    uint32_t ref;
    uint8_t pad[ECP_UNIT_RES_PTR_OFFSET - ECP_UNIT_REF_OFFSET - sizeof(uint32_t)];
    uintptr_t resource;
} EcpUnitHeader;
_Static_assert(offsetof(EcpUnitHeader, ref) == ECP_UNIT_REF_OFFSET &&
               offsetof(EcpUnitHeader, resource) == ECP_UNIT_RES_PTR_OFFSET, "Unit header layout");

static int EcpReadOwner(uintptr_t unit, EcpUnitHeader* header)
{
    return unit && g_exeBase && g_lookupUnit && EcpRead(unit, header, sizeof(*header)) &&
           header->vtable == g_exeBase + ECP_EXE_UNIT_VTABLE && header->ref && header->ref != UINT32_MAX &&
           g_lookupUnit(header->ref) == unit;
}

static uintptr_t EcpGraphFromOwner(uintptr_t unit, const EcpUnitHeader* header)
{
    uintptr_t fn;
    if (!EcpReadPtr(header->vtable + ECP_UNIT_VTABLE_GRAPH, &fn)) return 0;
    return ((EcpUnitGraphFn)fn)(unit);
}

static uintptr_t EcpOwnedGraph(uintptr_t unit, uint32_t ref)
{
    EcpUnitHeader header;
    if (!ref || ref == UINT32_MAX || !g_lookupUnit || g_lookupUnit(ref) != unit ||
        !EcpReadOwner(unit, &header) || header.ref != ref) return 0;
    return EcpGraphFromOwner(unit, &header);
}

static int EcpUnitCameraCount(uintptr_t unit)
{
    uintptr_t fn = EcpUnitVtableMethod(unit, ECP_UNIT_VTABLE_CAM_COUNT);
    return fn != 0 ? ((EcpUnitCamCountFn)fn)(unit) : 0;
}

static uintptr_t EcpUnitCamera(uintptr_t unit, int index)
{
    uintptr_t vtable, methods[2];
    _Static_assert(ECP_UNIT_VTABLE_CAM_COUNT + sizeof(uintptr_t) == ECP_UNIT_VTABLE_CAMERA, "camera methods");
    if (index < 0 || !g_exeBase || !EcpReadPtr(unit, &vtable) || vtable != g_exeBase + ECP_EXE_UNIT_VTABLE ||
        !EcpRead(vtable + ECP_UNIT_VTABLE_CAM_COUNT, methods, sizeof(methods)) ||
        methods[0] < 0x10000u || methods[1] < 0x10000u || index >= ((EcpUnitCamCountFn)methods[0])(unit)) return 0;
    return ((EcpUnitCameraFn)methods[1])(unit, (uint32_t)index);
}

static uint32_t EcpUnitRef(uintptr_t unit)
{
    uint32_t ref = 0;
    return EcpRead(unit + ECP_UNIT_REF_OFFSET, &ref, sizeof(ref)) ? ref : 0u;
}

static uint64_t EcpUnitResource(uintptr_t unit)
{
    uintptr_t res_ptr = 0;
    uint64_t res_id = 0;
    if (!EcpReadPtr(unit + ECP_UNIT_RES_PTR_OFFSET, &res_ptr)) return 0ULL;
    return EcpRead(res_ptr, &res_id, sizeof(res_id)) ? res_id : 0ULL;
}

static uint32_t EcpGraphNodeCount(uintptr_t graph)
{
    uint32_t count = 0;
    if (!EcpRead(graph + ECP_GRAPH_NODE_COUNT, &count, sizeof(count)) || count == 0 || count > ECP_GRAPH_MAX_NODES) {
        return 0u;
    }
    return count;
}

static int EcpIsWritableSpan(uintptr_t addr, size_t bytes)
{
    if (addr < 0x10000u || !bytes || bytes > UINTPTR_MAX - addr) return 0;
    const uintptr_t end = addr + bytes;
    const DWORD writable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    DWORD saved = GetLastError();
    while (addr < end) {
        MEMORY_BASIC_INFORMATION region;
        if (VirtualQuery((const void*)addr, &region, sizeof(region)) != sizeof(region) ||
            region.State != MEM_COMMIT || (region.Protect & PAGE_GUARD) || !(region.Protect & writable)) break;
        uintptr_t next = (uintptr_t)region.BaseAddress + region.RegionSize;
        if (next <= addr) break;
        addr = next;
    }
    SetLastError(saved);
    return addr >= end;
}

static int EcpReadGraphView(uintptr_t graph, EcpGraphView* view)
{
    return graph >= 0x10000u && graph <= UINTPTR_MAX - ECP_GRAPH_DIRTY_NUM_BITS - sizeof(uint32_t) &&
           EcpRead(graph + ECP_GRAPH_NODE_COUNT, view, offsetof(EcpGraphView, bits) + sizeof(view->bits));
}

/* set_local_pose writes one transform and sets bits 0 and node+1. */
static int EcpPoseWritable(const EcpGraphView* view, uintptr_t locals, uint32_t node)
{
    size_t offset = (size_t)node * 64u;
    return node < view->nodes && view->nodes <= ECP_GRAPH_MAX_NODES && view->locals == locals &&
           locals >= 0x10000u && locals <= UINTPTR_MAX - offset && EcpIsWritableSpan(locals + offset, 64u) &&
           (view->bits >> 5) > ((node + 1u) >> 5) &&
           EcpIsWritableSpan(view->dirty, ((size_t)((node + 1u) >> 5) + 1u) * sizeof(uint32_t));
}

static int EcpCanWriteLocalPose(uintptr_t unit, uint32_t expected_ref, uintptr_t expected_graph,
                                uintptr_t expected_locals, uint32_t node)
{
    DWORD saved = GetLastError();
    EcpGraphView view;
    int ok = expected_graph && EcpOwnedGraph(unit, expected_ref) == expected_graph &&
             EcpReadGraphView(expected_graph, &view) && EcpPoseWritable(&view, expected_locals, node);
    SetLastError(saved);
    return ok;
}

static int EcpTrySetLocalPose(uintptr_t unit, uint32_t ref, uintptr_t graph, uintptr_t locals,
                              uint32_t node, const float pose[16])
{
    if (!g_setLocalPose || !EcpCanWriteLocalPose(unit, ref, graph, locals, node)) return 0;
    g_setLocalPose(ref, (int32_t)node, pose);
    return 1;
}

static int EcpSeparateSpans(uintptr_t a, size_t an, uintptr_t b, size_t bn)
{
    return a >= 0x10000u && b >= 0x10000u && an && bn && an <= UINTPTR_MAX - a && bn <= UINTPTR_MAX - b &&
           (a + an <= b || b + bn <= a);
}

static int EcpSeparateChassis(const EcpGraphView* child, const EcpGraphView* parent)
{
    if (!child->nodes || child->nodes > ECP_GRAPH_MAX_NODES || !parent->nodes ||
        parent->nodes > ECP_GRAPH_MAX_NODES || (parent->bits >> 5) <= (parent->nodes >> 5)) return 0;
    size_t locals = (size_t)child->nodes * 64u, chassis = (size_t)parent->nodes * 64u;
    size_t dirty = ((size_t)child->bits + 31u) / 32u * sizeof(uint32_t);
    size_t words = ((size_t)parent->bits + 31u) / 32u * sizeof(uint32_t);
    return EcpSeparateSpans(child->locals, locals, parent->locals, chassis) &&
           EcpSeparateSpans(child->dirty, dirty, parent->locals, chassis) &&
           EcpSeparateSpans(child->locals, locals, parent->dirty, words) &&
           EcpSeparateSpans(child->dirty, dirty, parent->dirty, words) &&
           (!parent->world || (EcpSeparateSpans(child->locals, locals, parent->world, chassis) &&
                               EcpSeparateSpans(child->dirty, dirty, parent->world, chassis)));
}

static int EcpSameRigBuffers(const EcpGraphView* a, const EcpGraphView* b)
{
    return a->nodes == b->nodes && a->world == b->world && a->locals == b->locals &&
           a->dirty == b->dirty && a->bits == b->bits;
}

static int EcpLiveWalkerSeparate(const EcpGraphView* camera, uintptr_t unit, uint32_t ref,
                                 int restoring, EcpGraphView* out_live, uintptr_t* out_graph)
{
    if (!unit || !ref || ref == UINT32_MAX || !g_lookupUnit || !g_exeBase) return restoring ? 1 : 0;
    if (g_lookupUnit(ref) != unit) return restoring ? 1 : 0;
    EcpUnitHeader header;
    if (!EcpRead(unit, &header, sizeof(header))) return -1;
    if (header.vtable != g_exeBase + ECP_EXE_UNIT_VTABLE || header.ref != ref ||
        g_lookupUnit(ref) != unit) return restoring ? 1 : 0;
    uintptr_t fn = 0;
    if (!EcpRead(header.vtable + ECP_UNIT_VTABLE_GRAPH, &fn, sizeof(fn))) return -1;
    if (fn < 0x10000u) return restoring ? 1 : 0;
    uintptr_t graph = ((EcpUnitGraphFn)fn)(unit);
    if (graph < 0x10000u) return restoring ? 1 : 0;
    if (!EcpReadGraphView(graph, out_live)) return -1;
    if (!EcpSeparateChassis(camera, out_live)) return 0;
    if (out_graph) *out_graph = graph;
    return 1;
}

/* Early bypasses can precede mount resolution. Protect the original spans
 * even after unlink, and the current buffers of every still-owned rig. */
static int EcpCameraBuffersSeparate(const EcpGraphView* camera, int restoring)
{
    EcpGraphView live;
    if (g_rt.has_last_written && g_rt.last_walker_unit) {
        if (!EcpSeparateChassis(camera, &g_rt.last_chassis)) return 0;
        if (g_rt.last_walker_unit != g_rt.walker_unit || g_rt.last_walker_ref != g_rt.walker_ref) {
            int last_sep = EcpLiveWalkerSeparate(camera, g_rt.last_walker_unit, g_rt.last_walker_ref, 1, &live, NULL);
            if (last_sep <= 0) return last_sep;
        }
    }
    if (g_rt.mounted_rig.nodes && !EcpSeparateChassis(camera, &g_rt.mounted_rig)) return 0;
    if (!g_rt.walker_unit) return 1;
    uintptr_t graph = 0;
    int sep = EcpLiveWalkerSeparate(camera, g_rt.walker_unit, g_rt.walker_ref, restoring, &live, &graph);
    if (sep <= 0) return sep;
    return (restoring || (graph == g_rt.mounted_graph && EcpSameRigBuffers(&live, &g_rt.mounted_rig))) ? 1 : 0;
}

static int EcpWriteCamera(const EcpCameraOwner* owner, const EcpGraphView* camera,
                          const float pose[16], int restoring)
{
    if (!g_setLocalPose || !g_updateUnit || !EcpPoseWritable(camera, owner->poses, 0)) return 0;
    int sep = EcpCameraBuffersSeparate(camera, restoring);
    if (sep <= 0) return sep;
    g_setLocalPose(owner->ref, 0, pose);
    g_updateUnit(owner->world, owner->unit);
    return 1;
}

/* Recheck the setter's two destination buffers on both aim and release.
 * A valid child UnitRef does not imply that its buffers are independent. */
static int EcpWriteWeapon(const EcpWeaponSlot* slot, const float pose[16], int restoring)
{
    EcpGraphView child, chassis;
    if (!g_setLocalPose || EcpOwnedGraph(slot->weapon_unit, slot->weapon_ref) != slot->graph ||
        !EcpReadGraphView(slot->graph, &child) || !EcpPoseWritable(&child, slot->locals, 0) ||
        !EcpSeparateChassis(&child, &slot->chassis)) return 0;
    if (!restoring || g_lookupUnit(slot->walker_ref) == slot->walker_unit) {
        uintptr_t graph = EcpOwnedGraph(slot->walker_unit, slot->walker_ref);
        if (!EcpReadGraphView(graph, &chassis) || !EcpSeparateChassis(&child, &chassis) ||
            (!restoring && (graph != g_rt.mounted_graph || !EcpSameRigBuffers(&chassis, &slot->chassis) ||
                            child.link != chassis.world))) return 0;
    }
    g_setLocalPose(slot->weapon_ref, 0, pose);
    return 1;
}

static uintptr_t EcpUnitLinkParentPoses(uintptr_t unit)
{
    uintptr_t graph = EcpUnitGraph(unit), link = 0;
    if (graph == 0 || !EcpRead(graph + ECP_GRAPH_LINK_PARENT, &link, sizeof(link))) return 0;
    return link >= 0x10000u ? link : 0;
}

static uintptr_t EcpUnitWorldPosesPtr(uintptr_t unit, uint32_t* out_count)
{
    uintptr_t graph = EcpUnitGraph(unit), poses = 0;
    uint32_t count = graph != 0 ? EcpGraphNodeCount(graph) : 0u;
    if (out_count) *out_count = count;
    if (count == 0 || !EcpReadPtr(graph + ECP_GRAPH_WORLD_POSES, &poses)) {
        if (out_count) *out_count = 0u;
        return 0;
    }
    return poses;
}

static int EcpUnitWorldPose(uintptr_t unit, int32_t node, float out_matrix[16])
{
    if (node < 0) return 0;
    uint32_t count = 0;
    uintptr_t poses = EcpUnitWorldPosesPtr(unit, &count);
    if (poses == 0 || (uint32_t)node >= count) return 0;
    return EcpRead(poses + (uintptr_t)node * 64u, out_matrix, 16u * sizeof(float));
}

/* Chunked bone-hash lookup (64 hashes = 256 bytes per read instead of 1 read per bone). */
static int32_t EcpUnitFindNode(uintptr_t unit, uint32_t name_hash)
{
    uintptr_t graph = EcpUnitGraph(unit), names = 0;
    uint32_t count = graph != 0 ? EcpGraphNodeCount(graph) : 0u;
    if (count == 0 || !EcpReadPtr(graph + ECP_GRAPH_NODE_NAMES, &names)) return -1;

    uint32_t chunk_buf[64];
    for (uint32_t base = 0; base < count; base += 64u) {
        uint32_t n = (count - base) < 64u ? (count - base) : 64u;
        if (!EcpRead(names + (uintptr_t)base * sizeof(uint32_t), chunk_buf, (size_t)n * sizeof(uint32_t))) {
            return -1;
        }
        for (uint32_t j = 0; j < n; j++) {
            if (chunk_buf[j] == name_hash) return (int32_t)(base + j);
        }
    }
    return -1;
}

static uint32_t EcpWorldUnits(uintptr_t world, uintptr_t* out_array)
{
    *out_array = 0;
    uint32_t count = 0;
    if (!EcpRead(world + ECP_WORLD_UNITS_COUNT, &count, sizeof(count)) || count == 0 || count > ECP_WORLD_UNITS_MAX) {
        return 0u;
    }
    if (!EcpReadPtr(world + ECP_WORLD_UNITS_ARRAY, out_array)) return 0u;
    return count;
}

static uintptr_t EcpWorldUnitAt(uintptr_t array, uint32_t index)
{
    uintptr_t u = 0;
    return EcpReadPtr(array + (uintptr_t)index * sizeof(uintptr_t), &u) ? u : 0;
}

/* ---- Unoverwritten-Pose Guard (Zero Drift While Paused / Sub-Ticking) ------------------------------------------- */

static int EcpPoseMatches12(const float a[16], const float b[16])
{
    for (int i = 0; i < 12; i++) {
        if (!isfinite(a[i]) || !isfinite(b[i]) || fabsf(a[i] - b[i]) > 1e-5f) return 0;
    }
    return 1;
}

static int EcpWeaponPoseMatches(const float a[16], const float b[16])
{
    /* Scale is copied verbatim. Even a small change is a new animation sample. */
    return EcpPoseMatches12(a, b) && a[12] == b[12] && a[13] == b[13] && a[14] == b[14];
}

static int EcpSameCamera(const EcpCameraOwner* owner, uintptr_t world, uint32_t ref,
                         uintptr_t unit, uintptr_t graph, uintptr_t poses)
{
    return owner->world == world && owner->ref == ref && owner->unit == unit &&
           owner->graph == graph && owner->poses == poses;
}

/* The HUD can ask before this module's first render after a mission change.
 * Refuse stale handoffs before calling any engine function. Always resolve
 * the live unit first, never chase a pointer retained from a previous frame. */
static int EcpCameraStillOwned(const EcpCameraOwner* owner, uintptr_t world, uint32_t ref)
{
    if (!world || !ref || world != owner->world || ref != owner->ref ||
        !g_mainWorld || !g_lookupUnit ||
        InterlockedCompareExchange(&g_sessionEnded, 0, 0) ||
        InterlockedCompareExchange(&g_disarmed, 0, 0) ||
        g_rt.seen_epoch != InterlockedCompareExchange(&g_cacheEpoch, 0, 0)) return 0;
    if (g_mainWorld() != world) return 0;
    uintptr_t graph = EcpOwnedGraph(owner->unit, ref), poses = 0;
    return graph && graph == owner->graph && EcpReadPtr(graph + ECP_GRAPH_LOCAL_POSES, &poses) &&
           poses == owner->poses;
}

static void EcpRestoreBasePose(int invalidated_ray)
{
    if (!g_rt.has_last_written) return;
    const EcpCameraOwner owner = g_rt.last_owner;
    if (!g_setLocalPose || !g_updateUnit || !owner.world || !owner.ref || !g_mainWorld || !g_lookupUnit ||
        g_exeBase == 0 ||
        InterlockedCompareExchange(&g_sessionEnded, 0, 0) ||
        InterlockedCompareExchange(&g_disarmed, 0, 0) ||
        g_rt.seen_epoch != InterlockedCompareExchange(&g_cacheEpoch, 0, 0) ||
        g_mainWorld() != owner.world) {
        g_rt.has_last_written = 0;
        return;
    }
    uintptr_t unit = g_lookupUnit(owner.ref);
    if (!unit || unit != owner.unit) {
        g_rt.has_last_written = 0;
        return;
    }
    uintptr_t vtbl = 0, graph_fn = 0;
    uint32_t ref;
    if (!EcpRead(unit, &vtbl, sizeof(vtbl)) ||
        !EcpRead(unit + ECP_UNIT_REF_OFFSET, &ref, sizeof(ref))) return;
    if (vtbl != g_exeBase + ECP_EXE_UNIT_VTABLE || ref != owner.ref) {
        g_rt.has_last_written = 0;
        return;
    }
    if (!EcpRead(vtbl + ECP_UNIT_VTABLE_GRAPH, &graph_fn, sizeof(graph_fn))) return;
    if (graph_fn < 0x10000u) {
        g_rt.has_last_written = 0;
        return;
    }
    uintptr_t graph = ((EcpUnitGraphFn)graph_fn)(unit);
    if (!graph || graph != owner.graph) {
        g_rt.has_last_written = 0;
        return;
    }
    uintptr_t poses = 0;
    if (!EcpRead(graph + ECP_GRAPH_LOCAL_POSES, &poses, sizeof(poses))) return;
    if (poses != owner.poses) {
        g_rt.has_last_written = 0;
        return;
    }
    float cur_pose[16];
    if (!EcpRead(owner.poses, cur_pose, sizeof(cur_pose))) return;
    if (EcpWeaponPoseMatches(cur_pose, g_rt.last_written_pose)) {
        EcpGraphView view;
        if (!EcpReadGraphView(graph, &view)) return;
        int written = EcpWriteCamera(&owner, &view, g_rt.last_base_pose, 1);
        if (written <= 0) {
            if (invalidated_ray && written == 0) g_rt.has_last_written = 0;
            return;
        }
    }
    g_rt.has_last_written = 0;
}

static void EcpRestoreBasePoseIfNeeded(void)
{
    EcpRestoreBasePose(0);
}

/* Render thread only. Slots live in g_rt and belong to its world. A weapon
 * may still be on its old socket, or have just unlinked. Never undo a new
 * owner's pose, a new animation sample or a write in a replacement graph. */
static void EcpRestoreWeapons(void)
{
    InterlockedExchange(&g_aimWalker, 0);
    uint32_t count = g_rt.weapon_count;
    if (!count) return;
    g_rt.weapon_count = 0;
    /* A live mission disarm permits one final release, never a retry in a new epoch. */
    int disarmed = InterlockedCompareExchange(&g_disarmed, 0, 0);
    if ((!disarmed && g_rt.seen_epoch != InterlockedCompareExchange(&g_cacheEpoch, 0, 0)) ||
        !g_rt.world || !g_lookupUnit || !g_mainWorld || !g_setLocalPose || !g_updateUnit ||
        InterlockedCompareExchange(&g_sessionEnded, 0, 0) || !g_hf || !g_mod ||
        g_hf->size < offsetof(HfApi, game_state) + sizeof(g_hf->game_state) || !g_hf->game_state ||
        g_hf->game_state(g_mod) != HF_STATE_MISSION || g_mainWorld() != g_rt.world) return;

    for (uint32_t i = 0; i < count; ++i) {
        const EcpWeaponSlot* slot = &g_rt.weapons[i];
        uintptr_t u = g_lookupUnit(slot->weapon_ref);
        uintptr_t vtbl = 0, graph_fn = 0, res_ptr = 0, locals = 0, parent = 0, link = 0;
        uint32_t ref = 0, node_count = 0;
        uint64_t res_id = 0;
        float cur[16];
        if (!u || u != slot->weapon_unit) continue;
        if (!EcpRead(u, &vtbl, sizeof(vtbl)) ||
            !EcpRead(u + ECP_UNIT_REF_OFFSET, &ref, sizeof(ref)) ||
            !EcpRead(u + ECP_UNIT_RES_PTR_OFFSET, &res_ptr, sizeof(res_ptr))) {
            if (!disarmed) g_rt.weapons[g_rt.weapon_count++] = *slot;
            continue;
        }
        if (g_exeBase == 0 || vtbl != g_exeBase + ECP_EXE_UNIT_VTABLE ||
            ref != slot->weapon_ref || res_ptr < 0x10000u) continue;
        if (!EcpRead(vtbl + ECP_UNIT_VTABLE_GRAPH, &graph_fn, sizeof(graph_fn)) ||
            !EcpRead(res_ptr, &res_id, sizeof(res_id))) {
            if (!disarmed) g_rt.weapons[g_rt.weapon_count++] = *slot;
            continue;
        }
        if (graph_fn < 0x10000u || res_id != slot->resource ||
            ((EcpUnitGraphFn)graph_fn)(u) != slot->graph) continue;
        if (!EcpRead(slot->graph + ECP_GRAPH_NODE_COUNT, &node_count, sizeof(node_count))) {
            if (!disarmed) g_rt.weapons[g_rt.weapon_count++] = *slot;
            continue;
        }
        if (node_count == 0 || node_count > ECP_GRAPH_MAX_NODES) continue;
        if (!EcpRead(u + ECP_UNIT_PARENT_OFFSET, &parent, sizeof(parent)) ||
            !EcpRead(slot->graph + ECP_GRAPH_LINK_PARENT, &link, sizeof(link)) ||
            !EcpReadPtr(slot->graph + ECP_GRAPH_LOCAL_POSES, &locals)) {
            if (!disarmed) g_rt.weapons[g_rt.weapon_count++] = *slot;
            continue;
        }
        if ((parent && parent != slot->walker_unit) ||
            (link && link != slot->walker_poses) ||
            locals != slot->locals) continue;
        if (!EcpRead(locals, cur, sizeof(cur))) {
            if (!disarmed) g_rt.weapons[g_rt.weapon_count++] = *slot;
            continue;
        }
        if (!EcpWeaponPoseMatches(cur, slot->last_written_pose)) continue;
        if (EcpWriteWeapon(slot, slot->last_base_pose, 1))
            g_updateUnit(g_rt.world, u);
        else if (!disarmed)
            g_rt.weapons[g_rt.weapon_count++] = *slot;
    }
}

/* ---- Peer First-Person Walker HUD Coordination (titanfall-walker-hud -20 <-> empire-camera-pullback -10) -------- */

typedef int (*EcpPeerIsFirstPersonFn)(void);
#ifdef ECP_UNIT_TEST
static EcpPeerIsFirstPersonFn g_testPeerIsFpOverride = NULL;
#endif

static int EcpIsPeerFirstPersonActive(void)
{
    if (InterlockedCompareExchange(&g_sessionEnded, 0, 0) != 0) return 0;
#ifdef ECP_UNIT_TEST
    if (g_testPeerIsFpOverride) return g_testPeerIsFpOverride() != 0;
#endif
    HMODULE mod = NULL;
    if (!GetModuleHandleExA(0, "titanfall_walker_hud.dll", &mod)) return 0;
    EcpPeerIsFirstPersonFn query = (EcpPeerIsFirstPersonFn)(uintptr_t)
        GetProcAddress(mod, "hellforge_tfh_is_first_person_active");
    int active = query && !InterlockedCompareExchange(&g_sessionEnded, 0, 0) && query();
    FreeLibrary(mod);
    return active;
}

/* Exported for titanfall-walker-hud (-20) so on a 3P -> 1P toggle frame (where Ecp at -10 already wrote out_pose),
 * Tfh captures the true pre-pullback engine base_pose instead of Ecp's pulled-back pose, and clears Ecp's ownership
 * when consume != 0. */
HF_MOD_EXPORT int hellforge_ecp_query_base_pose(
    uintptr_t world,
    uint32_t cam_ref,
    const float raw_pose[16],
    float out_base[16],
    int consume)
{
    if (raw_pose == NULL || world == 0u || cam_ref == 0u) return 0;
    if (!g_rt.has_last_written || !EcpWeaponPoseMatches(raw_pose, g_rt.last_written_pose) ||
        !EcpCameraStillOwned(&g_rt.last_owner, world, cam_ref)) {
        return 0;
    }
    if (out_base != NULL) {
        memcpy(out_base, g_rt.last_base_pose, 16u * sizeof(float));
    }
    if (consume) {
        EcpRestoreWeapons();
        g_rt.has_last_written = 0;
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
    }
    return 1;
}

HF_MOD_EXPORT int hellforge_ecp_peek_base_pose(
    uintptr_t world,
    uint32_t cam_ref,
    const float raw_pose[16],
    float out_base[16])
{
    return hellforge_ecp_query_base_pose(world, cam_ref, raw_pose, out_base, 0);
}

/* Exported for titanfall-walker-hud (-20) so its WORLD_RENDER_POSE (+0x230920) re-validation knows the
 * displaced position Ecp (-10) rendered on Frame N (which 0x318150 wrote into +0x230920 at the end of Frame N),
 * even when Ecp wall-clamps or bypasses on Frame N+1 before Tfh (-20) executes. */
HF_MOD_EXPORT int hellforge_ecp_peek_last_written_pos(
    uintptr_t world,
    uint32_t cam_ref,
    float out_xyz[3])
{
    if (out_xyz == NULL || world == 0u || cam_ref == 0u) return 0;
    if (g_rt.had_prev_frame_written && EcpCameraStillOwned(&g_rt.prev_owner, world, cam_ref)) {
        out_xyz[0] = g_rt.prev_frame_written_pos[0];
        out_xyz[1] = g_rt.prev_frame_written_pos[1];
        out_xyz[2] = g_rt.prev_frame_written_pos[2];
        return 1;
    }
    if (g_rt.has_last_written && EcpCameraStillOwned(&g_rt.last_owner, world, cam_ref)) {
        out_xyz[0] = g_rt.last_written_pose[9];
        out_xyz[1] = g_rt.last_written_pose[10];
        out_xyz[2] = g_rt.last_written_pose[11];
        return 1;
    }
    return 0;
}

/* Called by the AT-ST writer on this thread after our -10 camera step.
 * A parked vehicle, stale avatar, cockpit view or unowned camera cannot
 * authorize steering a weapon. Keep the camera's unmodified base for HUD. */
HF_MOD_EXPORT int hellforge_ecp_atst_aim(uintptr_t world, uintptr_t walker, float target[3])
{
    if (!target || !walker || !g_rt.has_target || !g_rt.avatar_authoritative || g_rt.walker_unit != walker ||
        g_rt.target_thread != GetCurrentThreadId() || EcpNowMs() - g_rt.target_ms > 100u ||
        g_rt.active_profile != ECP_PROFILE_WALKER_ATST_SCALED || !g_rt.has_last_written ||
        g_rt.last_bypass != ECP_BYPASS_NONE || !EcpCameraStillOwned(&g_rt.last_owner, world, g_rt.cam_ref) ||
        !g_rt.walker_ref || g_lookupUnit(g_rt.walker_ref) != walker ||
        EcpUnitRef(walker) != g_rt.walker_ref || EcpUnitResource(walker) != g_rt.walker_res ||
        !g_rt.avatar_ref || !g_rt.avatar_unit || g_lookupUnit(g_rt.avatar_ref) != g_rt.avatar_unit ||
        EcpIsPeerFirstPersonActive()) return 0;
    uint32_t nodes;
    uintptr_t poses = EcpUnitWorldPosesPtr(walker, &nodes);
    if (!poses || nodes != 106u || EcpUnitLinkParentPoses(g_rt.avatar_unit) != poses) return 0;
    memcpy(target, g_rt.target, sizeof(g_rt.target));
    return 1;
}

/* ---- Bounded O(1) Engine Hash & EntityManager Lookups ----------------------------------------------------------- */

static int EcpHashLookupU32(uintptr_t map_header, uint32_t key, uint32_t* out_val)
{
    uint8_t hdr[20];
    /* Network ID zero is valid. Each map supplies its own empty key. */
    if (!EcpRead(map_header, hdr, sizeof(hdr))) return 0;
    uint64_t buckets = 0;
    uint32_t capacity = 0, empty = 0, mult = 0;
    memcpy(&buckets, hdr, 8);
    memcpy(&capacity, hdr + 8, 4);
    memcpy(&empty, hdr + 12, 4);
    memcpy(&mult, hdr + 16, 4);
    if (buckets < 0x10000u || capacity == 0 || capacity > 1048576u || key == empty) return 0;

    uint32_t start = key * mult;
    uint32_t max_probes = capacity < ECP_HASH_PROBE_MAX ? capacity : ECP_HASH_PROBE_MAX;
    int pow2 = (capacity & (capacity - 1u)) == 0u;

    for (uint32_t i = 0; i < max_probes; i++) {
        uint32_t slot = pow2 ? ((start + i) & (capacity - 1u)) : ((start + i) % capacity);
        /* All four maps store adjacent uint32_t key/value pairs. */
        uint32_t pair[2];
        if (!EcpRead(buckets + (uintptr_t)slot * sizeof(pair), pair, sizeof(pair))) return 0;
        if (pair[0] == key) {
            if (pair[1] == UINT32_MAX) return 0;
            *out_val = pair[1];
            return 1;
        }
        if (pair[0] == empty) return 0;
    }
    return 0;
}

#include "clonedivers_em_layout.h"

static CdEmLayout g_emLayout;
static int g_emLayoutResolved = 0;

static CdEmLayout EcpGetEmLayout(void)
{
    if (!g_emLayoutResolved) {
        CdEmLayout lay = cd_em_default_layout();
        if (g_gameBase != 0 && g_hf != NULL) {
            if (g_hf->read_code != NULL) {
                lay = cd_em_resolve_hf(g_gameBase, g_hf->read_code);
            }
            if (!lay.relocated && g_hf->read != NULL) {
                lay = cd_em_resolve_hf(g_gameBase, g_hf->read);
            }
            g_emLayout = lay;
            g_emLayoutResolved = 1;
        }
        return lay;
    }
    return g_emLayout;
}

static uintptr_t EcpGetEntityManager(void)
{
    uintptr_t em = g_mod != NULL ? (uintptr_t)hf_global_EntityManager(g_mod) : 0;
    if (em == 0 && g_gameBase != 0) {
        EcpReadPtr(g_gameBase + ECP_GAME_ENTITIES_GLOBAL, &em);
    }
    return em;
}

static int EcpReadDescriptorByNetwork(uintptr_t em, uint32_t net_id, EcpEntityDescriptor* out_desc)
{
    if (em == 0 || net_id >= ECP_NET_ID_NONE || !out_desc) return 0;
    CdEmLayout layout = EcpGetEmLayout();
    uint32_t idx = 0;
    if (!EcpHashLookupU32(em + ECP_EM_NETWORK_MAP, net_id, &idx) || idx >= layout.capacity) {
        return 0;
    }
    uintptr_t rec = cd_em_record_at(em, layout.records_offset, idx);
    EcpEntityDescriptor d;
    if (!rec || !EcpRead(rec, &d, sizeof(d))) {
        return 0;
    }
    if (d.entity == 0u || d.entity == 0xFFFFFFFFu || d.network != net_id) return 0;
    *out_desc = d;
    return 1;
}

static int EcpReadDescriptorByEntity(uintptr_t em, uint32_t entity_id, EcpEntityDescriptor* out_desc)
{
    if (em == 0 || entity_id == 0 || entity_id == 0xFFFFFFFFu || !out_desc) return 0;
    CdEmLayout layout = EcpGetEmLayout();
    uint32_t idx = 0;
    if (!EcpHashLookupU32(em + ECP_EM_ENTITY_MAP, entity_id, &idx) || idx >= layout.capacity) {
        return 0;
    }
    uintptr_t rec = cd_em_record_at(em, layout.records_offset, idx);
    EcpEntityDescriptor d;
    if (!rec || !EcpRead(rec, &d, sizeof(d))) {
        return 0;
    }
    if (d.entity != entity_id) return 0;
    *out_desc = d;
    return 1;
}

typedef int (*EcpPeerQueryCrashingShuttleFn)(uint32_t entity, float* out_elapsed_s,
                                              float* out_duration_s, float* out_spin_rad);
#ifdef ECP_UNIT_TEST
static EcpPeerQueryCrashingShuttleFn g_testPeerQueryCrashingShuttleOverride;
#endif

static int EcpQueryCrashingShuttle(uint32_t entity, float* elapsed, float* duration, float* spin,
                                   int* provider_present)
{
    *provider_present = 0;
    if (InterlockedCompareExchange(&g_sessionEnded, 0, 0) != 0) return 0;
#ifdef ECP_UNIT_TEST
    if (g_testPeerQueryCrashingShuttleOverride) {
        *provider_present = 1;
        return g_testPeerQueryCrashingShuttleOverride(entity, elapsed, duration, spin);
    }
#endif
    HMODULE mod = NULL;
    if (!GetModuleHandleExA(0, "heavy_seaf_presence.dll", &mod)) return 0;
    EcpPeerQueryCrashingShuttleFn query = (EcpPeerQueryCrashingShuttleFn)(uintptr_t)
        GetProcAddress(mod, "hellforge_hsp_query_crashing_shuttle");
    *provider_present = query && !InterlockedCompareExchange(&g_sessionEnded, 0, 0);
    int reported = *provider_present && query(entity, elapsed, duration, spin);
    FreeLibrary(mod);
    return reported;
}

/* Use the same per-transport beacon as Heavy SEAF. Its record may retire
 * before liftoff, so keep the last valid XYZ only for this spawn and unit. */
static int EcpLambdaHeight(uintptr_t anchors, const EcpSpawnSlot* slot, uint32_t ref,
                           EcpVec3 root, EcpLanding* landing, float* height)
{
    if (landing->generation != slot->generation || landing->ref != ref) {
        *landing = (EcpLanding){ .generation = slot->generation, .ref = ref,
                                .fold_t = 1.0f, .min_fold_t = 1.0f };
    }
    uint32_t index;
    uintptr_t records;
    if (anchors && EcpHashLookupU32(anchors + 0x30u, slot->entity, &index) &&
        index < 65536u && EcpReadPtr(anchors + offsetof(HfDropAnchors, records), &records)) {
        float p[3];
        if (EcpRead(records + (uintptr_t)index * 0x20u, p, sizeof(p)) &&
            isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]) && fabsf(root.z - p[2]) <= 10000.0f) {
            memcpy(landing->anchor_pos, p, sizeof(p));
            landing->valid = 1;
        }
    }
    if (!landing->valid) return 0;
    *height = root.z - landing->anchor_pos[2];
    return isfinite(*height) && fabsf(*height) <= 10000.0f;
}

static int EcpLambdaDescriptor(uintptr_t em, const EcpSpawnSlot* slot, EcpEntityDescriptor* d)
{
    return EcpReadDescriptorByEntity(em, slot->entity, d) && d->resource == slot->entity_res &&
           ecp_seaf_transport(d->resource) && (slot->network == ECP_NET_ID_NONE || slot->network == d->network) &&
           d->reference && d->reference != UINT32_MAX;
}

static void EcpUpdateLambdaWings(uintptr_t world, LONG epoch, LARGE_INTEGER frame_t0)
{
    /* GetTickCount64 can quantize several high-refresh frames to one tick. */
    uint64_t now = (uint64_t)frame_t0.QuadPart * 1000u / g_qpf;
#ifdef ECP_UNIT_TEST
    if (g_testTickMsOverride) now = g_testTickMsOverride;
#endif
    EcpSpawnSlot slots[ECP_MAX_TRACKED_WALKERS];
    AcquireSRWLockShared(&g_walkerLock);
    memcpy(slots, g_lambdaSlots, sizeof(slots));
    ReleaseSRWLockShared(&g_walkerLock);
    uintptr_t em = EcpGetEntityManager();
    uintptr_t anchors = g_hf->size >= offsetof(HfApi, global) + sizeof(g_hf->global) && g_hf->global
        ? (uintptr_t)hf_global_DropAnchors(g_mod) : 0;
    if (!anchors && g_gameBase) EcpReadPtr(g_gameBase + 0x3326658u, &anchors);
    for (uint32_t i = 0; i < ECP_MAX_TRACKED_WALKERS; ++i) {
        const EcpSpawnSlot* slot = &slots[i];
        EcpEntityDescriptor d;
        if (!slot->valid || !EcpLambdaDescriptor(em, slot, &d)) continue;
        uintptr_t u = g_lookupUnit(d.reference);
        EcpUnitHeader header;
        EcpGraphView view;
        uint64_t resource;
        if (!EcpReadOwner(u, &header) || header.ref != d.reference ||
            !EcpRead(header.resource, &resource, sizeof(resource)) || resource != ECP_LAMBDA_UNIT) continue;
        uintptr_t graph = EcpGraphFromOwner(u, &header);
        uint32_t pair[2];
        if (!EcpReadGraphView(graph, &view) || view.nodes != ECP_LAMBDA_NODES ||
            view.names < 0x10000u || view.names > UINTPTR_MAX - ECP_LAMBDA_NODES * 4u ||
            !EcpRead(view.names + ECP_LAMBDA_PORT * 4u, pair, sizeof(pair)) ||
            pair[0] != ECP_LAMBDA_PORT_ID || pair[1] != ECP_LAMBDA_STBD_ID ||
            view.locals < 0x10000u || view.locals > UINTPTR_MAX - ECP_LAMBDA_NODES * 64u) continue;
        uintptr_t locals = view.locals;
        float root_pose[16], poses[2][16], height = 0;
        EcpVec3 root;
        if (!EcpRead(view.world, root_pose, sizeof(root_pose)) || !ecp_world_pose_valid(root_pose, &root, NULL) ||
            !EcpRead(locals + ECP_LAMBDA_PORT * 64u, poses, sizeof(poses)) ||
            !ecp_lambda_hinges_valid(poses)) continue;
        EcpLanding* s = &g_rt.landings[i];
        int anchored = EcpLambdaHeight(anchors, slot, d.reference, root, s, &height);
        float elapsed = 0, duration = 0, spin = 0;
        int provider_present;
        int reported = EcpQueryCrashingShuttle(d.entity, &elapsed, &duration, &spin, &provider_present) &&
                       isfinite(elapsed) && elapsed >= 0 && isfinite(duration) && isfinite(spin);
        if (!anchored && !reported && !s->crashing_latched && !s->have_base_root_rot) continue;
        if (InterlockedCompareExchange(&g_cacheEpoch, 0, 0) != epoch ||
            InterlockedCompareExchange(&g_disarmed, 0, 0)) return;
        if (g_mainWorld() != world) return;
        if (g_lookupUnit(d.reference) != u || EcpUnitResource(u) != ECP_LAMBDA_UNIT ||
            EcpGraphNodeCount(graph) != ECP_LAMBDA_NODES) continue;
        int was_crashing = s->crashing_latched;
        /* Joiners load Heavy SEAF too, but only the host publishes crashes. */
        ecp_lambda_motion(s, root, now, height, !reported && anchored && !was_crashing);
        ecp_lambda_crash_clock(s, now, provider_present, reported, elapsed, duration, spin);

        /* Commit the saved basis only with a successful write. A blocked
         * restore can retry while this exact rotation is still held. */
        EcpLanding next = *s;
        int write_root = 0;
        if (s->crashing_latched) {
            write_root = EcpRead(locals, root_pose, sizeof(root_pose)) &&
                         ecp_lambda_crash_pose(&next, locals, root_pose);
        } else if (s->have_base_root_rot && EcpRead(locals, root_pose, sizeof(root_pose))) {
            /* Give back only our rotation. Position and scale belong to the mover. */
            write_root = ecp_lambda_root_held(s, locals, root_pose) && ecp_local_pose_valid(root_pose, NULL, NULL);
            if (write_root) memcpy(root_pose, s->base_root_rot, sizeof(s->base_root_rot));
            next.have_base_root_rot = 0;
        }

        /* The peer call can span an extraction reassignment or a recycled ref. */
        EcpEntityDescriptor live;
        if (!EcpLambdaDescriptor(EcpGetEntityManager(), slot, &live) || live.reference != d.reference) continue;
        if (write_root && !EcpTrySetLocalPose(u, d.reference, graph, locals, 0, root_pose)) continue;
        *s = next;

        int wings = 0;
        if (anchored || s->crashing_latched) {
            float xy = ecp_xy_dist(root, ecp_load3(s->anchor_pos));
            /* Check the lower pose first, then write the higher dirty bit first
             * so a short bitset cannot leave only one wing deployed. */
            wings = ecp_lambda_poses(ecp_lambda_fold(s, height, xy), poses) &&
                    EcpIsWritableSpan(locals + ECP_LAMBDA_PORT * 64u, 64u) &&
                    EcpTrySetLocalPose(u, d.reference, graph, locals, ECP_LAMBDA_STBD, poses[1]) &&
                    EcpTrySetLocalPose(u, d.reference, graph, locals, ECP_LAMBDA_PORT, poses[0]);
        }
        if (write_root || wings) g_updateUnit(world, u);
        if (write_root && !was_crashing && s->crashing_latched && g_hf->log) {
            g_hf->log(g_mod, "ECP_LAMBDA crash dive entity=%u source=%s height=%.2f",
                      d.entity, reported ? "heavy_seaf" : "descent", height);
        }
        if (wings && !g_rt.lambda_logged && g_hf->log) {
            g_rt.lambda_logged = 1;
            g_hf->log(g_mod, "ECP_LAMBDA wing pair active entity=%u height=%.2f", d.entity, height);
        }
    }
}

/* Also listed by HeavyVehicle (Heavy SEAF). Require its exact rider link
 * and full Patriot graph before accepting this alternate resource. */
#define ECP_ALT_PATRIOT 0x058E6DC1D55C0720ULL

static int EcpIsWalkerEntityResource(uint64_t res)
{
    if (res == 0ULL) return 0;
    if (ecp_is_walker_resource(res) || res == ECP_ALT_PATRIOT) return 1;
    int match = 0;
    AcquireSRWLockShared(&g_walkerLock);
    for (uint32_t i = 0; i < g_customWalkerCount && i < ECP_MAX_CUSTOM_WALKERS; i++) {
        if (g_customWalkerEntities[i] == res) {
            match = 1;
            break;
        }
    }
    ReleaseSRWLockShared(&g_walkerLock);
    return match;
}

static void EcpRefreshCustomWalkerEntities(HfMod* mod)
{
    uint64_t tmp[ECP_MAX_CUSTOM_WALKERS];
    EcpWeaponAlias aliases[ECP_MAX_WEAPON_ALIASES];
    uint32_t added = 0u, weapons = 0u;
    if (g_hf != NULL && mod != NULL &&
        g_hf->size >= offsetof(HfApi, content) + sizeof(void*) && g_hf->content != NULL) {
        /* Enumerate only at load / content changes. Mods can register the weapon
         * entities after the last custom chassis or unrelated projectile rows. */
        for (uint32_t idx = 0; idx < 65536u; ++idx) {
            HfContent c;
            memset(&c, 0, sizeof(c));
            c.size = (uint32_t)sizeof(c);
            if (!g_hf->content(mod, idx, &c)) break;
            if (c.kind != HF_KIND_ENTITY || !c.id) continue;
            if (added < ECP_MAX_CUSTOM_WALKERS && ecp_is_walker_resource(c.base)) {
                tmp[added++] = c.id;
            }
            const EcpWeaponPin* pin = ecp_weapon_pin(c.base);
            if (pin && weapons < ECP_MAX_WEAPON_ALIASES) {
                aliases[weapons++] = (EcpWeaponAlias){c.id, pin};
            }
        }
    }
    AcquireSRWLockExclusive(&g_walkerLock);
    g_weaponAliasCount = weapons;
    memcpy(g_weaponAliases, aliases, weapons * sizeof(*aliases));
    g_customWalkerCount = added;
    if (added > 0u) {
        memcpy(g_customWalkerEntities, tmp, (size_t)added * sizeof(uint64_t));
    }
    ReleaseSRWLockExclusive(&g_walkerLock);
}

/* Direct Stingray Unit child attachment walk (avatar + 0x1D8 -> child + 0x1E0, <= 32 children).
 * ZERO world->units scan: Helldiver armor garments attach directly on the avatar's child list. */
static int EcpAvatarHasCompactLegoTorso(uintptr_t avatar_unit, uintptr_t* out_first_child)
{
    if (out_first_child) *out_first_child = 0;
    if (avatar_unit == 0) return 0;

    uintptr_t first = 0;
    if (!EcpRead(avatar_unit + ECP_UNIT_CHILD_FIRST, &first, sizeof(first)) || first < 0x10000u) {
        return 0;
    }
    if (out_first_child) *out_first_child = first;

    uintptr_t visited[ECP_MAX_AVATAR_CHILDREN];
    uint32_t n_vis = 0;
    uintptr_t child = first;
    while (child >= 0x10000u && n_vis < ECP_MAX_AVATAR_CHILDREN) {
        for (uint32_t k = 0; k < n_vis; k++) {
            if (visited[k] == child) return 0;
        }
        visited[n_vis++] = child;

        uint64_t res = EcpUnitResource(child);
        if (res != 0ULL) {
            uintptr_t cgraph = EcpUnitGraph(child);
            uint32_t nodes = cgraph != 0 ? EcpGraphNodeCount(cgraph) : 0u;
            if (ecp_match_lego_torso(res, nodes)) return 1;
        }

        uintptr_t next = 0;
        if (!EcpRead(child + ECP_UNIT_CHILD_NEXT, &next, sizeof(next))) break;
        child = next;
    }
    return 0;
}

static void EcpBindAvatarUnit(uintptr_t u, uint32_t ref, uint64_t res)
{
    int same_unit = (u == g_rt.avatar_unit && ref == g_rt.avatar_ref && res == g_rt.avatar_res);
    g_rt.avatar_unit = u;
    g_rt.avatar_ref = ref;
    g_rt.avatar_res = res;

    if (!same_unit || g_rt.head_node < 0) {
        g_rt.head_node = EcpUnitFindNode(u, ECP_NODE_HASH_HEAD);
    }

    uintptr_t first_child = 0;
    EcpRead(u + ECP_UNIT_CHILD_FIRST, &first_child, sizeof(first_child));
    if (first_child < 0x10000u) first_child = 0;

    if (!same_unit || first_child != g_rt.last_first_child || (++g_rt.garment_recheck_tick >= 60u)) {
        g_rt.garment_recheck_tick = 0u;
        g_rt.has_lego_garment = EcpAvatarHasCompactLegoTorso(u, &first_child);
        g_rt.last_first_child = first_child;
    }
}

/* Verifies local player (slots 0..3) is alive AND resolves the local Helldiver avatar Unit* in O(1)
 * via EntityManager descriptor reference -> g_lookupUnit(reference).
 * Returns 1 if local player is alive (setting g_rt.avatar_unit when resolved), 0 if dead/downed/unspawned. */
static int EcpResolveLocalPlayerAndAvatar(
    uintptr_t world,
    EcpVec3 cam_pos,
    EcpVec3 cam_fwd,
    uint32_t game_state,
    LARGE_INTEGER frame_t0,
    int revalidate)
{
    g_rt.avatar_authoritative = 0;
    if (g_gameBase == 0 || g_lookupUnit == NULL) return 0;

    uintptr_t local_user = 0, pm = 0;
    if (g_mod != NULL) {
        local_user = (uintptr_t)hf_global_LocalUser(g_mod);
        pm = (uintptr_t)hf_global_PlayerManager(g_mod);
    }
    if (local_user == 0) EcpReadPtr(g_gameBase + ECP_GAME_LOCALUSER_GLOBAL, &local_user);
    if (pm == 0 && !EcpReadPtr(g_gameBase + ECP_GAME_PLAYERS_GLOBAL, &pm)) return 0;

    uint64_t local_peer = 0;
    if (local_user != 0) {
        EcpRead(local_user + ECP_LOCALUSER_PEER_OFFSET, &local_peer, sizeof(local_peer));
    }

    uint32_t count = 0;
    if (!EcpRead(pm + ECP_PLAYERS_COUNT_OFFSET, &count, sizeof(count)) || count == 0u || count > ECP_PLAYERS_MAX) {
        return 0;
    }

    /* Count is occupancy. A lone joiner can still live in slot 3. Copy the
     * four adjacent peer/life records once per authority check. */
    uint8_t players[ECP_PLAYERS_MAX * ECP_PLAYERS_SLOT_STRIDE];
    if (!EcpRead(pm + ECP_PLAYERS_PEER_OFFSET, players, sizeof(players))) return 0;
    for (uint32_t slot = 0; slot < ECP_PLAYERS_MAX; slot++) {
        const uint8_t* player = players + slot * ECP_PLAYERS_SLOT_STRIDE;
        uint64_t peer;
        uintptr_t pdesc;
        uint8_t local_flag;
        memcpy(&peer, player, sizeof(peer));
        if ((local_peer && peer != local_peer) ||
            !EcpReadPtr(pm + ECP_PLAYERS_DESC_OFFSET + slot * sizeof(uintptr_t), &pdesc) ||
            !EcpRead(pdesc + ECP_PLAYERS_LOCAL_FLAG, &local_flag, sizeof(local_flag)) || !(local_flag & 1u)) continue;

        uint32_t lifecycle;
        memcpy(&lifecycle, player + (ECP_PLAYERS_LIFE_OFFSET - ECP_PLAYERS_PEER_OFFSET), sizeof(lifecycle));
        if (lifecycle != ECP_PLAYER_LIFE_SPAWNED) {
            g_rt.avatar_unit = 0;
            return 0;
        }

        uint32_t net_id;
        uintptr_t em = EcpGetEntityManager();
        uint32_t avatar_entity = 0u;
        uint32_t avatar_unit_ref = 0u;

        if (EcpRead(pm + ECP_PLAYERS_NET_OFFSET + (uintptr_t)slot * ECP_PLAYERS_NET_STRIDE, &net_id, sizeof(net_id)) &&
            net_id < ECP_NET_ID_NONE) {
            EcpEntityDescriptor desc;
            if (EcpReadDescriptorByNetwork(em, net_id, &desc)) {
                avatar_entity = desc.entity;
                if (desc.resource == ECP_RES_HELLDIVER_AVATAR && (desc.flags & 1u)) {
                    avatar_unit_ref = desc.reference;
                }
            }
            if (avatar_entity == 0u && g_hf != NULL &&
                g_hf->size >= offsetof(HfApi, entity_of_network) + sizeof(void*) &&
                g_hf->entity_of_network != NULL && g_mod != NULL) {
                uint32_t ent = g_hf->entity_of_network(g_mod, net_id);
                if (ent != 0u && ent != 0xFFFFFFFFu) {
                    avatar_entity = ent;
                    EcpEntityDescriptor edesc;
                    if (EcpReadDescriptorByEntity(em, ent, &edesc) && edesc.network == net_id &&
                        edesc.resource == ECP_RES_HELLDIVER_AVATAR && (edesc.flags & 1u)) {
                        avatar_unit_ref = edesc.reference;
                    }
                }
            }
        }

        if (game_state == HF_STATE_MISSION) {
            if (avatar_entity == 0u) {
                g_rt.avatar_unit = 0;
                return 0;
            }
            uintptr_t hm = g_mod != NULL ? (uintptr_t)hf_global_HealthManager(g_mod) : 0;
            if (hm == 0 && !EcpReadPtr(g_gameBase + ECP_GAME_HEALTH_GLOBAL, &hm)) {
                g_rt.avatar_unit = 0;
                return 0;
            }

            uint32_t hm_count = 0, hm_index = 0;
            uintptr_t hm_records = 0;
            if (!EcpRead(hm + ECP_HM_COUNT_OFFSET, &hm_count, sizeof(hm_count)) ||
                !EcpHashLookupU32(hm + ECP_HM_ENTITY_MAP, avatar_entity, &hm_index) ||
                hm_index >= hm_count || !EcpReadPtr(hm + ECP_HM_RECORDS_PTR, &hm_records)) {
                g_rt.avatar_unit = 0;
                return 0;
            }

            int32_t health = 0;
            uint32_t hm_life = 99u;
            uintptr_t rec = hm_records + (uintptr_t)hm_index * ECP_HM_RECORD_STRIDE;
            if (!EcpRead(rec + ECP_HM_HEALTH_OFFSET, &health, sizeof(health)) ||
                !EcpRead(rec + ECP_HM_LIFE_OFFSET, &hm_life, sizeof(hm_life)) ||
                health <= 0 || hm_life != ECP_HM_LIFE_ALIVE) {
                g_rt.avatar_unit = 0;
                return 0;
            }
        }

        /* 1. Direct O(1) resolution from EntityManager descriptor's Stingray unit_ref. */
        if (avatar_unit_ref != 0u) {
            uintptr_t u = avatar_unit_ref != UINT32_MAX ? g_lookupUnit(avatar_unit_ref) : 0;
            EcpUnitHeader header;
            uint64_t res;
            if (EcpReadOwner(u, &header) && header.ref == avatar_unit_ref &&
                EcpRead(header.resource, &res, sizeof(res)) && res == ECP_RES_HELLDIVER_AVATAR) {
                if (revalidate) {
                    g_rt.avatar_authoritative = g_rt.avatar_unit == u && g_rt.avatar_ref == avatar_unit_ref &&
                        g_rt.avatar_entity == avatar_entity && g_rt.avatar_network == net_id &&
                        g_rt.local_slot == slot && g_rt.local_peer == local_peer &&
                        g_rt.slot_peer == peer && g_rt.player_desc == pdesc;
                    return g_rt.avatar_authoritative;
                }
                EcpBindAvatarUnit(u, avatar_unit_ref, res);
                g_rt.avatar_entity = avatar_entity;
                g_rt.avatar_network = net_id;
                g_rt.local_slot = slot;
                g_rt.local_peer = local_peer;
                g_rt.slot_peer = peer;
                g_rt.player_desc = pdesc;
                g_rt.avatar_authoritative = 1;
                return 1;
            }
            /* EntityManager is authoritative for the local player's avatar in missions; if its unit handle
             * is not currently live (e.g. mid-despawn), fail closed instead of scanning world units. */
            g_rt.avatar_unit = 0;
            return !revalidate;
        }

        if (revalidate) return 0;
        /* 2. Cached handle check (O(1)) when EntityManager has no network descriptor (e.g. solo ship walk
         *    or minimal unit test without EntityManager descriptors). */
        if (world != 0 && g_rt.avatar_ref != 0u) {
            uintptr_t u = g_lookupUnit(g_rt.avatar_ref);
            uint64_t res = u != 0 ? EcpUnitResource(u) : 0ULL;
            if (u != 0 && EcpUnitRef(u) == g_rt.avatar_ref && res != 0ULL &&
                (res == ECP_RES_HELLDIVER_AVATAR || game_state == HF_STATE_SHIP)) {
                EcpBindAvatarUnit(u, g_rt.avatar_ref, res);
                return 1;
            }
        }

        /* 3. Strictly bounded micro-slice (<= 16 units/frame, QPC < 35 us) ONLY when em == 0 or HF_STATE_SHIP. */
        if (world != 0 && (em == 0 || game_state == HF_STATE_SHIP)) {
            uintptr_t units = 0;
            uint32_t wcount = EcpWorldUnits(world, &units);
            if (wcount > 0u) {
                uint32_t limit = wcount < ECP_SHIP_SCAN_SLICE_MAX ? wcount : ECP_SHIP_SCAN_SLICE_MAX;
                for (uint32_t step = 0; step < limit; step++) {
                    if (step > 0u && EcpElapsedUs(frame_t0) >= ECP_SLICE_BUDGET_US) break;
                    uint32_t idx = (g_rt.ship_scan_cursor++) % wcount;
                    uintptr_t u = EcpWorldUnitAt(units, idx);
                    if (u == 0) continue;
                    uint64_t res = EcpUnitResource(u);
                    if (res == ECP_RES_HELLDIVER_AVATAR) {
                        float m[16];
                        EcpVec3 root;
                        if (EcpUnitWorldPose(u, 0, m) && ecp_world_pose_valid(m, &root, NULL)) {
                            EcpVec3 to = ecp_sub(root, cam_pos);
                            if (ecp_dot(to, to) <= 144.0f) {
                                uint32_t ref = EcpUnitRef(u);
                                if (ref != 0u) {
                                    EcpBindAvatarUnit(u, ref, res);
                                    return 1;
                                }
                            }
                        }
                    } else if (game_state == HF_STATE_SHIP && g_opts.ship_walk_enabled && EcpUnitCameraCount(u) == 0) {
                        uintptr_t fc = 0;
                        if (!EcpAvatarHasCompactLegoTorso(u, &fc)) continue;
                        int32_t head = EcpUnitFindNode(u, ECP_NODE_HASH_HEAD);
                        float m[16];
                        EcpVec3 hpos;
                        if (head >= 0 && EcpUnitWorldPose(u, head, m) && ecp_world_pose_valid(m, &hpos, NULL)) {
                            EcpVec3 to = ecp_sub(hpos, cam_pos);
                            float sq = ecp_dot(to, to);
                            if (sq >= 0.30f && sq <= 36.0f && ecp_dot(to, cam_fwd) > 0.0f) {
                                uint32_t ref = EcpUnitRef(u);
                                if (ref != 0u) {
                                    EcpBindAvatarUnit(u, ref, res);
                                    return 1;
                                }
                            }
                        }
                    }
                }
            }
        }

        g_rt.avatar_unit = 0;
        return 1;
    }

    g_rt.avatar_unit = 0;
    return 0;
}

static int EcpTerminalCameraIdle(void)
{
    if (g_hf == NULL || g_mod == NULL) return 0;
    if (g_hf->size < offsetof(HfApi, browse_state) + sizeof(void*) || g_hf->browse_state == NULL) {
        return 1;
    }
    HfBrowseState bs;
    memset(&bs, 0, sizeof(bs));
    bs.size = (uint32_t)sizeof(bs);
    g_hf->browse_state(g_mod, &bs);
    return (bs.camera == HF_BROWSE_CAMERA_NONE || bs.camera == HF_BROWSE_CAMERA_IDLE) ? 1 : 0;
}

/* ---- Synchronous Havok Raycast Verification --------------------------------------------------------------------- */

static int EcpEnsureRaycastReady(void)
{
    if (g_raycastState != 0) return g_raycastState == 1;
    if (g_exeBase == 0 || g_gameBase == 0 || g_hf == NULL) {
        g_raycastState = -1;
        return 0;
    }
    if (g_hf->size >= offsetof(HfApi, code_matches) + sizeof(void*) && g_hf->code_matches != NULL) {
        if (!g_hf->code_matches(g_exeBase + ECP_EXE_PHYSICS_RAYCAST, kEcpPinRaycast)) {
            g_raycastState = -1;
            if (g_hf->log) g_hf->log(g_mod, "raycast off: exe+0x%X bytes do not match build %s", ECP_EXE_PHYSICS_RAYCAST, ECP_EXPECTED_BUILD);
            return 0;
        }
    }
    uintptr_t phys = 0, slot_fn = 0;
    uint32_t query_hash = 0;
    if (!EcpReadPtr(g_gameBase + ECP_GAME_PHYSICS_GLOBAL, &phys) ||
        !EcpReadPtr(phys + ECP_PHYSICS_RAYCAST_SLOT, &slot_fn) ||
        slot_fn != g_exeBase + ECP_EXE_PHYSICS_RAYCAST ||
        !EcpRead(g_exeBase + ECP_EXE_RAYCAST_QUERIES + ECP_RAYCAST_QUERY_ROW * 20u + 12u, &query_hash, sizeof(query_hash)) ||
        query_hash != ECP_RAYCAST_QUERY_HASH) {
        if (phys != 0) {
            g_raycastState = -1;
            if (g_hf->log) g_hf->log(g_mod, "raycast off: physics slot or damage_los_query mismatch");
        }
        return 0;
    }
    g_raycast = (EcpRaycastFn)slot_fn;
    g_raycastState = 1;
    return 1;
}

/* ---- Bidirectional Time-Sliced Render Camera Discovery (<= 32 units/frame, QPC < 35 us) ------------------------- */

static int EcpProbeCameraUnitCandidate(uintptr_t units, uint32_t index, const float render_pose[16])
{
    uintptr_t u = EcpWorldUnitAt(units, index);
    if (u == 0 || EcpUnitCameraCount(u) <= 0) return 0;
    uintptr_t graph = EcpUnitGraph(u), local_poses = 0;
    float pose[12];
    if (graph == 0 || !EcpReadPtr(graph + ECP_GRAPH_LOCAL_POSES, &local_poses) ||
        !EcpRead(local_poses, pose, sizeof(pose))) {
        return 0;
    }
    float dx = pose[9] - render_pose[12];
    float dy = pose[10] - render_pose[13];
    float dz = pose[11] - render_pose[14];
    float sq = dx * dx + dy * dy + dz * dz;
    uint32_t ref = EcpUnitRef(u);
    if (ref != 0u && sq < g_rt.cam_best_sq) {
        g_rt.cam_best_sq = sq;
        g_rt.cam_best_ref = ref;
        return 1;
    }
    return 0;
}

static uint32_t EcpStepFindRenderCameraSliced(uintptr_t world, LARGE_INTEGER frame_t0)
{
    (void)frame_t0;
    uintptr_t units = 0;
    uint32_t count = EcpWorldUnits(world, &units);
    float render_pose[16];
    if (count == 0 || !EcpRead(world + ECP_WORLD_RENDER_POSE, render_pose, sizeof(render_pose))) return 0u;
    if (!isfinite(render_pose[12]) || !isfinite(render_pose[13]) || !isfinite(render_pose[14])) return 0u;

    /* Always probe the low-index hot prefix (units[0..7]) first: on build 25480438 the primary render
     * camera is typically unit index 0 (ref 0x00000001), which would otherwise be missed for minutes
     * if the scan cursor moved past index 0 during the Hellpod drop cutscene. */
    uint32_t hot_limit = count < ECP_CAM_HOT_PREFIX_COUNT ? count : ECP_CAM_HOT_PREFIX_COUNT;
    for (uint32_t h = 0u; h < hot_limit; h++) {
        EcpProbeCameraUnitCandidate(units, h, render_pose);
        if (g_rt.cam_best_ref != 0u && g_rt.cam_best_sq <= 0.25f) {
            uint32_t found = g_rt.cam_best_ref;
            g_rt.cam_best_ref = 0u;
            g_rt.cam_best_sq = 4.0f;
            return found;
        }
    }

    uint32_t half = (count + 1u) / 2u;
    if (g_rt.cam_scan_step >= half) {
        g_rt.cam_scan_step = 0u;
        g_rt.cam_best_ref = 0u;
        g_rt.cam_best_sq = 4.0f;
    }

    /* Measure slice budget locally so upstream O(1) avatar/health reads (~45-55 us) never starve discovery. */
    LARGE_INTEGER slice_t0 = EcpQpcStart();
    uint32_t probed = hot_limit;
    while (g_rt.cam_scan_step < half && probed < ECP_CAM_SCAN_SLICE_MAX) {
        if (probed > 0u && EcpElapsedUs(slice_t0) >= ECP_CAM_SLICE_BUDGET_US) break;

        uint32_t lo = g_rt.cam_scan_step;
        uint32_t hi = count - 1u - g_rt.cam_scan_step;
        g_rt.cam_scan_step++;

        if (lo >= hot_limit) {
            EcpProbeCameraUnitCandidate(units, lo, render_pose);
            probed++;
            if (g_rt.cam_best_ref != 0u && g_rt.cam_best_sq <= 0.25f) {
                break; /* Exact viewport camera match within 0.5m — done immediately. */
            }
        }

        if (hi > lo && hi >= hot_limit && probed < ECP_CAM_SCAN_SLICE_MAX) {
            EcpProbeCameraUnitCandidate(units, hi, render_pose);
            probed++;
            if (g_rt.cam_best_ref != 0u && g_rt.cam_best_sq <= 0.25f) {
                break;
            }
        }
    }

    if (g_rt.cam_best_ref != 0u) {
        uint32_t found = g_rt.cam_best_ref;
        g_rt.cam_best_ref = 0u;
        g_rt.cam_best_sq = 4.0f;
        return found;
    }

    if (g_rt.cam_scan_step >= half) {
        g_rt.cam_scan_step = 0u;
        g_rt.cam_best_sq = 4.0f;
        g_rt.cam_retry_wait = 15;
    }
    return 0u;
}

/* ---- O(1) Walker Subject Resolution (HF_ON_SPAWN + EntityManager + Micro-Sliced Fallback) ----------------------- */

static void EcpBindWalkerUnit(uintptr_t u, uint32_t ref, uint64_t res)
{
    int same = (u == g_rt.walker_unit && ref == g_rt.walker_ref && res == g_rt.walker_res);
    g_rt.walker_unit = u;
    g_rt.walker_ref = ref;
    g_rt.walker_res = res;
    if (!same || g_rt.walker_pelvis_node < 0) {
        int32_t pnode = EcpUnitFindNode(u, ECP_NODE_HASH_ATST_PELVIS);
        if (pnode < 0) {
            uintptr_t wg = EcpUnitGraph(u);
            uint32_t wnodes = wg != 0 ? EcpGraphNodeCount(wg) : 0u;
            if (wnodes >= 198u) pnode = 13;
            else if (wnodes == 106u) pnode = 12;
        }
        g_rt.walker_pelvis_node = pnode;
    }
}

#define ECP_ATST_SCALED_NODES       106u
#define ECP_ATST_SCALED_MAX_REL_Z   12.40f
#define ECP_ATST_SELF_SKIP_M        1.00f /* Small fallback only when !has_wroot; cylinder filter governs AT-ST */
#define ECP_ATST_SELF_CYL_R_M       3.20f
#define ECP_ATST_SELF_CYL_Z_M       9.50f
#define ECP_ATTE_NODES              198u
#define ECP_ATST_ZOOM_PULLBACK_MULT 0.82f

static int EcpScoreWalkerUnit(uintptr_t u, uint64_t res, EcpVec3 cam_pos, EcpVec3 cam_fwd, uintptr_t cur_link, float* inout_best_sq)
{
    if (u == 0) return 0;
    float m[16];
    EcpVec3 wroot;
    uint32_t nodes = 0;
    uintptr_t wwposes = EcpUnitWorldPosesPtr(u, &nodes);
    if (nodes != ECP_ATTE_NODES && nodes != ECP_ATST_SCALED_NODES) return 0;
    if (res == ECP_ALT_PATRIOT && (nodes != ECP_ATTE_NODES || wwposes != cur_link)) return 0;
    if (!wwposes || !EcpRead(wwposes, m, sizeof(m)) || !ecp_world_pose_valid(m, &wroot, NULL)) return 0;

    if (wwposes == cur_link) {
        *inout_best_sq = 0.0f;
        return 1; /* Exact parent scene-graph match always wins. */
    }
    /* A nearby parked vehicle would suppress the fallback scan indefinitely. */
    if (cur_link) return 0;

    EcpVec3 focus_low = ecp_add(wroot, ecp_v3(0.0f, 0.0f, 2.0f));
    EcpVec3 to_low = ecp_sub(focus_low, cam_pos);
    float sq_low = ecp_dot(to_low, to_low);
    EcpVec3 dir_low = to_low;
    int ok_low = (sq_low >= 1.44f && sq_low <= *inout_best_sq &&
                  ecp_normalize(&dir_low) && ecp_dot(dir_low, cam_fwd) >= 0.45f);

    /* Also score 2.28x film-scale AT-ST head cab focus (Z +6.5m) so raised cab cameras never fail look-up dot check. */
    EcpVec3 focus_cab = ecp_add(wroot, ecp_v3(0.0f, 0.0f, 6.5f));
    EcpVec3 to_cab = ecp_sub(focus_cab, cam_pos);
    float sq_cab = ecp_dot(to_cab, to_cab);
    EcpVec3 dir_cab = to_cab;
    int ok_cab = (sq_cab >= 0.64f && sq_cab <= *inout_best_sq &&
                  ecp_normalize(&dir_cab) && ecp_dot(dir_cab, cam_fwd) >= 0.35f);

    if (!ok_low && !ok_cab) return 0;
    float best = ok_low && ok_cab ? (sq_low < sq_cab ? sq_low : sq_cab) : (ok_low ? sq_low : sq_cab);
    *inout_best_sq = best;
    return 1;
}

static void EcpResolveWalkerSubject(
    uintptr_t world,
    EcpVec3 cam_pos,
    EcpVec3 cam_fwd,
    uintptr_t cur_link,
    LARGE_INTEGER frame_t0)
{
    if (!g_opts.walker_enabled || g_lookupUnit == NULL) {
        g_rt.walker_unit = 0;
        g_rt.walker_ref = 0u;
        return;
    }

    uintptr_t best_u = 0;
    uint32_t best_ref = 0u;
    uint64_t best_res = 0ULL;
    float best_sq = 26.0f * 26.0f;

    /* Tier 0: Re-verify currently cached walker handle in O(1). */
    if (g_rt.walker_ref != 0u) {
        uintptr_t u = g_lookupUnit(g_rt.walker_ref);
        uint64_t res = u != 0 ? EcpUnitResource(u) : 0ULL;
        if (u != 0 && EcpUnitRef(u) == g_rt.walker_ref && res == g_rt.walker_res &&
            EcpScoreWalkerUnit(u, res, cam_pos, cam_fwd, cur_link, &best_sq)) {
            best_u = u;
            best_ref = g_rt.walker_ref;
            best_res = res;
            if (best_sq == 0.0f) {
                EcpBindWalkerUnit(best_u, best_ref, best_res);
                return;
            }
        }
    }

    /* Tier 1: O(1) HF_ON_SPAWN walker table (SRWLOCK snapshot + render-thread-private unit_ref cache). */
    uintptr_t em = EcpGetEntityManager();
    EcpSpawnSlot slots_snap[ECP_MAX_TRACKED_WALKERS];
    AcquireSRWLockShared(&g_walkerLock);
    memcpy(slots_snap, g_walkerSlots, sizeof(slots_snap));
    ReleaseSRWLockShared(&g_walkerLock);

    for (uint32_t i = 0; i < ECP_MAX_TRACKED_WALKERS; i++) {
        if (!slots_snap[i].valid || slots_snap[i].entity == 0u) continue;
        uint32_t ent = slots_snap[i].entity;
        uint32_t net = slots_snap[i].network;
        uint32_t gen = slots_snap[i].generation;

        uint32_t uref = 0u;
        if (g_rt.walker_slot_cache[i].entity == ent && g_rt.walker_slot_cache[i].generation == gen) {
            uref = g_rt.walker_slot_cache[i].unit_ref;
        }

        uintptr_t u = uref != 0u ? g_lookupUnit(uref) : 0;
        if (u == 0 || EcpUnitRef(u) != uref) {
            EcpEntityDescriptor d;
            int ok = EcpReadDescriptorByEntity(em, ent, &d);
            if (!ok && net < ECP_NET_ID_NONE) {
                ok = EcpReadDescriptorByNetwork(em, net, &d) && d.entity == ent;
            }
            if (!ok || d.resource != slots_snap[i].entity_res ||
                (net < ECP_NET_ID_NONE && d.network != net)) {
                g_rt.walker_slot_cache[i].unit_ref = 0u;
                if (em != 0) {
                    AcquireSRWLockExclusive(&g_walkerLock);
                    if (g_walkerSlots[i].valid && g_walkerSlots[i].generation == gen && g_walkerSlots[i].entity == ent) {
                        g_walkerSlots[i].valid = 0;
                        g_walkerSlots[i].generation = ++g_walkerGeneration;
                    }
                    ReleaseSRWLockExclusive(&g_walkerLock);
                }
                continue;
            }
            uref = d.reference;
            g_rt.walker_slot_cache[i].entity = ent;
            g_rt.walker_slot_cache[i].generation = gen;
            g_rt.walker_slot_cache[i].unit_ref = uref;
            u = uref != 0u ? g_lookupUnit(uref) : 0;
        }
        if (u == 0 || uref == 0u || EcpUnitRef(u) != uref) continue;
        uint64_t ures = EcpUnitResource(u);
        if (!EcpIsWalkerEntityResource(ures)) continue;

        if (EcpScoreWalkerUnit(u, ures, cam_pos, cam_fwd, cur_link, &best_sq)) {
            best_u = u;
            best_ref = uref;
            best_res = ures;
            if (best_sq == 0.0f) break;
        }
    }

    /* A spawn can precede its descriptor or predate a live reload. The direct
     * parent plus the pose link can recover the pilot without a world sweep. */
    uintptr_t parent;
    if (!best_u && cur_link && g_rt.avatar_unit &&
        EcpReadPtr(g_rt.avatar_unit + ECP_UNIT_PARENT_OFFSET, &parent)) {
        uint32_t ref = EcpUnitRef(parent);
        if (ref && ref != UINT32_MAX && g_lookupUnit(ref) == parent) {
            uint64_t res = EcpUnitResource(parent);
            if (EcpIsWalkerEntityResource(res) &&
                EcpScoreWalkerUnit(parent, res, cam_pos, cam_fwd, cur_link, &best_sq)) {
                EcpBindWalkerUnit(parent, ref, res);
                return;
            }
        }
    }

    /* Tier 2: Bounded micro-sliced fallback (<= 16 units/frame, QPC < 35 us) for pre-existing walkers
     * on HF_LOAD_LIVE or synthetic test harnesses without HF_ON_SPAWN events. Never scans full world. */
    if (best_u == 0) {
        uintptr_t units = 0;
        uint32_t wcount = EcpWorldUnits(world, &units);
        int should_slice = (cur_link != 0) || (wcount > 0u && wcount <= ECP_WALKER_SCAN_SLICE_MAX) ||
                           (!g_rt.walker_bg_sweep_done && ((++g_rt.walker_bg_tick & 7u) == 0u));
        if (wcount > 0u && should_slice) {
            uint32_t max_slice = (cur_link != 0 || wcount <= ECP_WALKER_SCAN_SLICE_MAX) ? ECP_WALKER_SCAN_SLICE_MAX : 4u;
            uint32_t limit = wcount < max_slice ? wcount : max_slice;
            for (uint32_t step = 0; step < limit; step++) {
                if (step > 0u && EcpElapsedUs(frame_t0) >= ECP_SLICE_BUDGET_US) break;
                uint32_t idx = g_rt.walker_scan_cursor++;
                if (idx >= wcount) {
                    g_rt.walker_scan_cursor = 0u;
                    g_rt.walker_bg_sweep_done = 1;
                    idx = 0u;
                }
                uintptr_t u = EcpWorldUnitAt(units, idx);
                if (u == 0) continue;
                uint64_t ures = EcpUnitResource(u);
                if (!ecp_is_walker_resource(ures) && !(cur_link && EcpIsWalkerEntityResource(ures))) continue;
                uint32_t uref = EcpUnitRef(u);
                if (!uref || uref == UINT32_MAX || g_lookupUnit(uref) != u) continue;
                if (EcpScoreWalkerUnit(u, ures, cam_pos, cam_fwd, cur_link, &best_sq)) {
                    best_u = u;
                    best_ref = uref;
                    best_res = ures;
                    if (best_sq == 0.0f) break;
                }
            }
        }
    }

    if (best_u != 0) {
        EcpBindWalkerUnit(best_u, best_ref, best_res);
    } else {
        g_rt.walker_unit = 0;
        g_rt.walker_ref = 0u;
        g_rt.walker_pelvis_node = -1;
    }
}

static EcpProfileKind EcpSelectActiveProfile(
    uintptr_t world,
    EcpVec3 cam_pos,
    EcpVec3 cam_fwd,
    float cam_fov,
    uint32_t game_state,
    LARGE_INTEGER frame_t0,
    float* out_pullback,
    float* out_lift_z,
    float* out_shoulder_x,
    float* out_pitch_deg,
    EcpVec3* out_wroot,
    int* out_has_wroot,
    EcpBypassReason* out_bypass)
{
    *out_pullback = 0.0f;
    *out_lift_z = 0.0f;
    *out_shoulder_x = 0.0f;
    *out_pitch_deg = 0.0f;
    *out_wroot = ecp_v3(0.0f, 0.0f, 0.0f);
    *out_has_wroot = 0;
    *out_bypass = ECP_BYPASS_NO_SUBJECT;

    int avatar_ok = (g_rt.avatar_unit != 0);
    uintptr_t cur_link = 0;
    g_rt.pilot_graph = avatar_ok ? EcpUnitGraph(g_rt.avatar_unit) : 0;
    if (g_rt.pilot_graph) EcpReadPtr(g_rt.pilot_graph + ECP_GRAPH_LINK_PARENT, &cur_link);

    if (game_state == HF_STATE_MISSION && g_opts.walker_enabled) {
        EcpResolveWalkerSubject(world, cam_pos, cam_fwd, cur_link, frame_t0);
    } else {
        g_rt.walker_unit = 0;
        g_rt.walker_ref = 0u;
    }
    int walker_ok = (g_rt.walker_unit != 0);

    /* 1. Occupied Combat Walker Profile (EXO-45 / EXO-49 / EXO-51 / EXO-55 -> AT-TE & Film-Scale AT-ST).
     *    Requires avatar_ok so an unresolved local avatar can NEVER trigger on a parked or teammate walker,
     *    and requires cam_fov > 0.0f (fail-closed if Camera+0x34 cannot be read). */
    if (game_state == HF_STATE_MISSION && g_opts.walker_enabled && walker_ok && avatar_ok) {
        float wm[16];
        EcpVec3 wroot;
        EcpGraphView rig;
        g_rt.mounted_graph = EcpUnitGraph(g_rt.walker_unit);
        if (!EcpReadGraphView(g_rt.mounted_graph, &rig) ||
            (rig.nodes != ECP_ATTE_NODES && rig.nodes != ECP_ATST_SCALED_NODES) ||
            (g_rt.walker_res == ECP_ALT_PATRIOT && rig.nodes != ECP_ATTE_NODES)) return ECP_PROFILE_NONE;
        g_rt.mounted_rig = rig;
        uint32_t wnodes = rig.nodes;
        uintptr_t wwposes = rig.world;
        if (wwposes != 0 && EcpRead(wwposes, wm, sizeof(wm)) && ecp_world_pose_valid(wm, &wroot, NULL)) {
            /* Detect 106-node S2c AT-ST directly (empire-atst-writer scales 2.28x in private at_render48,
             * leaving shared world_poses at 1.0x), plus keep pelvis height > 3.50m fallback. */
            int film_scale_atst = (wnodes == ECP_ATST_SCALED_NODES) ? 1 : 0;
            if (!film_scale_atst && (uint32_t)g_rt.walker_pelvis_node < wnodes) {
                float pm[16];
                EcpVec3 ppos;
                if (EcpRead(wwposes + (uintptr_t)g_rt.walker_pelvis_node * sizeof(pm), pm, sizeof(pm)) &&
                    ecp_world_pose_valid(pm, &ppos, NULL) &&
                    (ppos.z - wroot.z) > 3.50f &&
                    GetModuleHandleW(L"empire_atst_writer.dll") != NULL) {
                    film_scale_atst = 1;
                }
            }

            int local_piloting = 0;
            if (cur_link != 0 && cur_link == wwposes) {
                /* Authoritative scene-graph mount link: never drop to no_subject when camera sits in lifted cab. */
                local_piloting = 1;
            } else if (cur_link == 0) {
                EcpVec3 focus = ecp_add(wroot, ecp_v3(0.0f, 0.0f, 2.0f));
                EcpVec3 to_focus = ecp_sub(focus, cam_pos);
                float dist_focus = ecp_len(to_focus);
                EcpVec3 dir_focus = to_focus;
                int in_front = dist_focus >= 1.20f && dist_focus <= 14.0f &&
                               ecp_normalize(&dir_focus) && ecp_dot(dir_focus, cam_fwd) >= 0.45f;
                if (!in_front && film_scale_atst) {
                    EcpVec3 cab_focus = ecp_add(wroot, ecp_v3(0.0f, 0.0f, 6.50f));
                    EcpVec3 to_cab = ecp_sub(cab_focus, cam_pos);
                    float dist_cab = ecp_len(to_cab);
                    EcpVec3 dir_cab = to_cab;
                    if (dist_cab >= 0.80f && dist_cab <= 26.0f &&
                        ecp_normalize(&dir_cab) && ecp_dot(dir_cab, cam_fwd) >= 0.30f) {
                        in_front = 1;
                    }
                }
                if (in_front) {
                    float am[16], hm[16];
                    EcpVec3 aroot;
                    if (EcpUnitWorldPose(g_rt.avatar_unit, 0, am) && ecp_world_pose_valid(am, &aroot, NULL)) {
                        int sights = 0;
                        if (g_rt.head_node >= 0 && EcpUnitWorldPose(g_rt.avatar_unit, g_rt.head_node, hm)) {
                            EcpVec3 hpos;
                            if (ecp_world_pose_valid(hm, &hpos, NULL) &&
                                ecp_len(ecp_sub(hpos, cam_pos)) < g_opts.sights_distance_min) {
                                sights = 1;
                            }
                        }
                        float xy = ecp_xy_dist(aroot, wroot);
                        float dz = aroot.z - wroot.z;
                        /* Without a mount link only the raised AT-ST cab is distinct
                         * from a diver standing uphill beside a parked chassis. */
                        if (film_scale_atst && !sights && xy <= 1.75f && dz > 4.80f && dz <= 7.50f) {
                            local_piloting = 1;
                        }
                    }
                }
            }

            if (local_piloting) {
                if (!EcpRead(g_rt.avatar_unit + ECP_UNIT_PARENT_OFFSET, &g_rt.pilot_parent, sizeof(uintptr_t)) ||
                    (g_rt.pilot_parent && g_rt.pilot_parent != g_rt.walker_unit)) return ECP_PROFILE_NONE;
                /* The linked Clones EXOs use the same narrow third-person aim
                 * zoom. Keep the lower cutoff exclusive to known mounts. */
                int linked_atte = wnodes == ECP_ATTE_NODES && cur_link == wwposes && g_rt.avatar_authoritative;
                float min_walker_fov = (film_scale_atst || linked_atte) ? ECP_MOUNTED_ZOOM_MIN :
                                         fmaxf(ECP_MOUNTED_ZOOM_MIN, g_opts.walker_fov_min);
                if (cam_fov <= 0.0f || cam_fov < min_walker_fov || cam_fov > g_opts.fov_max) {
                    *out_bypass = ECP_BYPASS_FOV;
                    return ECP_PROFILE_NONE;
                }
                if (fabsf(cam_fwd.z) > 0.94f) {
                    *out_bypass = ECP_BYPASS_SIGHTS_DISTANCE;
                    return ECP_PROFILE_NONE;
                }

                *out_bypass = ECP_BYPASS_NONE;
                g_rt.pilot_linked = cur_link == wwposes;
                if (film_scale_atst) {
                    float eff_pb = g_opts.atst_scaled_pullback_distance;
                    if (cam_fov < g_opts.walker_fov_min) {
                        eff_pb *= ECP_ATST_ZOOM_PULLBACK_MULT;
                    }
                    float eff_lift = g_opts.atst_scaled_lift_z;
                    float proj_rel_z = (cam_pos.z - wroot.z) - cam_fwd.z * eff_pb;
                    if (eff_lift > 0.0f && (proj_rel_z + eff_lift) > ECP_ATST_SCALED_MAX_REL_Z) {
                        float cap_lift = ECP_ATST_SCALED_MAX_REL_Z - proj_rel_z;
                        if (cap_lift < 0.0f) cap_lift = 0.0f;
                        eff_lift = cap_lift;
                    }
                    *out_pullback = eff_pb;
                    *out_lift_z = eff_lift;
                    *out_shoulder_x = g_opts.atst_scaled_shoulder_x;
                    *out_pitch_deg = g_opts.atst_scaled_pitch_deg;
                    *out_wroot = wroot;
                    *out_has_wroot = 1;
                    return ECP_PROFILE_WALKER_ATST_SCALED;
                }
                *out_pullback = g_opts.walker_pullback_distance;
                *out_lift_z = g_opts.walker_lift_z;
                *out_wroot = wroot;
                *out_has_wroot = 1;
                return ECP_PROFILE_WALKER;
            }
        }
    }

    /* 2. On-Foot Compact LEGO 3P Profile (20 verified Empire & Clone torso variants). */
    if (!g_opts.lego_enabled || !avatar_ok || !g_rt.has_lego_garment || g_rt.head_node < 0) {
        *out_bypass = ECP_BYPASS_NO_SUBJECT;
        return ECP_PROFILE_NONE;
    }
    if (fabsf(g_opts.lego_pullback_distance) <= 1e-4f && fabsf(g_opts.lego_lift_z) <= 1e-4f) {
        *out_bypass = ECP_BYPASS_NO_SUBJECT;
        return ECP_PROFILE_NONE;
    }
    if (cur_link != 0) {
        *out_bypass = ECP_BYPASS_PARENT_LINK;
        return ECP_PROFILE_NONE;
    }
    if (cam_fov <= 0.0f || cam_fov < g_opts.fov_min || cam_fov > g_opts.fov_max) {
        *out_bypass = ECP_BYPASS_FOV;
        return ECP_PROFILE_NONE;
    }

    float hm[16], rm[16];
    EcpVec3 head_pos, root_pos, body_facing;
    if (!EcpUnitWorldPose(g_rt.avatar_unit, g_rt.head_node, hm) ||
        !EcpUnitWorldPose(g_rt.avatar_unit, 0, rm) ||
        !ecp_world_pose_valid(hm, &head_pos, NULL) ||
        !ecp_world_pose_valid(rm, &root_pos, &body_facing)) {
        *out_bypass = ECP_BYPASS_SIGHTS_DISTANCE;
        return ECP_PROFILE_NONE;
    }

    EcpVec3 to_head = ecp_sub(head_pos, cam_pos);
    float dist_head = ecp_len(to_head);
    if (dist_head < g_opts.sights_distance_min || dist_head > g_opts.on_foot_distance_max) {
        *out_bypass = ECP_BYPASS_SIGHTS_DISTANCE;
        return ECP_PROFILE_NONE;
    }

    float head_above_root = head_pos.z - root_pos.z;
    if (head_above_root < 0.25f || head_above_root > 2.25f) {
        *out_bypass = ECP_BYPASS_SIGHTS_DISTANCE;
        return ECP_PROFILE_NONE;
    }

    EcpVec3 dir_head = to_head;
    if (!ecp_normalize(&dir_head) || ecp_dot(dir_head, cam_fwd) < 0.35f) {
        *out_bypass = ECP_BYPASS_SIGHTS_DISTANCE;
        return ECP_PROFILE_NONE;
    }

    if (game_state == HF_STATE_SHIP && dist_head < 2.20f &&
        ecp_dot(body_facing, body_facing) > 0.5f && ecp_dot(body_facing, cam_fwd) < -0.65f) {
        *out_bypass = ECP_BYPASS_ARMORY_PREVIEW;
        return ECP_PROFILE_NONE;
    }

    *out_bypass = ECP_BYPASS_NONE;
    *out_pullback = g_opts.lego_pullback_distance;
    *out_lift_z = g_opts.lego_lift_z;
    return ECP_PROFILE_LEGO;
}

static const EcpWeaponPin* EcpFindWeaponPin(uint64_t res)
{
    const EcpWeaponPin* pin = ecp_weapon_pin(res);
    if (!pin) {
        AcquireSRWLockShared(&g_walkerLock);
        for (uint32_t i = 0; i < g_weaponAliasCount; ++i) {
            if (g_weaponAliases[i].resource == res) {
                pin = g_weaponAliases[i].pin;
                break;
            }
        }
        ReleaseSRWLockShared(&g_walkerLock);
    }
    return pin;
}

static int EcpAimWeapon(uintptr_t child, const EcpGraphView* chassis,
                        const float target[3], EcpWeaponSlot* out, uint32_t kept, LONG epoch)
{
    uintptr_t wwposes = chassis->world;
    EcpUnitHeader header;
    uintptr_t parent, topo;
    EcpGraphView buffers;
    struct { uint16_t type, parent; } root;
    uint64_t resource;
    if (!EcpReadOwner(child, &header) || !EcpRead(header.resource, &resource, sizeof(resource)) ||
        !EcpReadPtr(child + ECP_UNIT_PARENT_OFFSET, &parent) || parent != g_rt.walker_unit) return 0;
    uint32_t ref = header.ref;
    const EcpWeaponPin* pin = EcpFindWeaponPin(resource);
    if (!pin) return 0;
    uintptr_t graph = EcpGraphFromOwner(child, &header);
    float raw[16], mount[16];
    if (!EcpReadGraphView(graph, &buffers) || buffers.link != wwposes || !EcpSeparateChassis(&buffers, chassis) ||
        !EcpReadPtr(child + ECP_UNIT_TOPO_OFFSET, &topo) || !EcpRead(topo, &root, sizeof(root)) ||
        root.type != 2 || root.parent >= chassis->nodes ||
        !EcpRead(buffers.locals, raw, sizeof(raw)) ||
        !EcpRead(wwposes + (uintptr_t)root.parent * sizeof(mount), mount, sizeof(mount))) return 0;

    EcpWeaponSlot* prev = NULL;
    const float* base = raw;
    for (uint32_t i = 0; i < g_rt.weapon_count; ++i) {
        EcpWeaponSlot* slot = &g_rt.weapons[i];
        if (slot->weapon_ref == ref && slot->weapon_unit == child && slot->resource == resource &&
            slot->graph == graph && slot->locals == buffers.locals && slot->walker_unit == parent &&
            slot->walker_poses == wwposes) {
            prev = slot;
            if (EcpWeaponPoseMatches(raw, slot->last_written_pose)) base = slot->last_base_pose;
            break;
        }
    }
    /* Reserve space for every pending restore before claiming a new weapon. */
    if (!prev && g_rt.weapon_count + kept >= ECP_MAX_WALKER_CHILDREN) return 0;
    memcpy(out->last_written_pose, base, sizeof(raw));
    if (!ecp_converge_weapon(pin->muzzle, mount, target, out->last_written_pose) ||
        InterlockedCompareExchange(&g_disarmed, 0, 0) ||
        InterlockedCompareExchange(&g_cacheEpoch, 0, 0) != epoch ||
        g_mainWorld() != g_rt.world) return 0;
    out->walker_unit = parent;
    out->walker_poses = wwposes;
    out->walker_ref = g_rt.walker_ref;
    out->chassis = *chassis;
    out->weapon_ref = ref;
    out->weapon_unit = child;
    out->resource = resource;
    out->graph = graph;
    out->locals = buffers.locals;
    memcpy(out->last_base_pose, base, sizeof(raw));
    if (!EcpWriteWeapon(out, out->last_written_pose, 0)) return 0;
    /* Remove matched slots from the pending restores in constant time. */
    if (prev) *prev = g_rt.weapons[--g_rt.weapon_count];
    g_updateUnit(g_rt.world, child);
    return 1;
}

static int EcpMountStillOwned(EcpGraphView* rig, LARGE_INTEGER frame_t0, int aiming)
{
    EcpVec3 zero = {0};
    uintptr_t walker = g_rt.walker_unit, link = 0, parent = 0;
    uintptr_t graph = EcpOwnedGraph(walker, g_rt.walker_ref);
    if (!graph || graph != g_rt.mounted_graph || EcpUnitResource(walker) != g_rt.walker_res ||
        !EcpReadGraphView(graph, rig) || !EcpSameRigBuffers(rig, &g_rt.mounted_rig) ||
        (aiming && (!g_rt.avatar_authoritative ||
                    !EcpResolveLocalPlayerAndAvatar(0, zero, zero, HF_STATE_MISSION, frame_t0, 1)))) return 0;
    uintptr_t pilot = EcpOwnedGraph(g_rt.avatar_unit, g_rt.avatar_ref);
    return pilot && pilot == g_rt.pilot_graph && EcpRead(pilot + ECP_GRAPH_LINK_PARENT, &link, sizeof(link)) &&
           link == (g_rt.pilot_linked ? rig->world : 0) &&
           EcpRead(g_rt.avatar_unit + ECP_UNIT_PARENT_OFFSET, &parent, sizeof(parent)) &&
           parent == g_rt.pilot_parent;
}

/* Same QPC time base as the harness's time.perf_counter_ns(). */
static unsigned long long EcpQpcNs(void)
{
    LARGE_INTEGER now, frequency;
    if (!QueryPerformanceCounter(&now) || !QueryPerformanceFrequency(&frequency) || !frequency.QuadPart) return 0;
    uint64_t ticks = (uint64_t)now.QuadPart, hz = (uint64_t)frequency.QuadPart;
    return (ticks / hz) * 1000000000ULL + (ticks % hz) * 1000000000ULL / hz;
}

static void EcpOnStat(HfMod* mod, const HfStatEvent* event, void* user)
{
    (void)user;
    uint32_t ref = (uint32_t)InterlockedCompareExchange(&g_aimWalker, 0, 0);
    if (!ref || !event || event->info.size < sizeof(*event) || event->stat != HF_STAT_SHOTS ||
        event->added <= 0 || event->count > HF_STAT_SOURCES || !g_hf || !g_hf->log ||
        InterlockedCompareExchange(&g_disarmed, 0, 0) || InterlockedCompareExchange(&g_sessionEnded, 0, 0)) return;
    for (uint32_t i = 0; i < event->count; ++i) {
        const HfStatSource* source = &event->sources[i];
        if (source->added <= 0 || source->added > event->added ||
            (!EcpFindWeaponPin(source->resource) && !EcpIsWalkerEntityResource(source->resource))) continue;
        g_hf->log(mod, "ECP_CAMERA AT-TE shots walker=0x%08X source=0x%016llX added=%d qpc_ns=%llu",
                  ref, (unsigned long long)source->resource, source->added, EcpQpcNs());
    }
}

static void EcpAimWalker(const float target[3], const EcpGraphView* chassis, float fov, LONG epoch)
{
    uintptr_t child;
    if (!EcpReadPtr(g_rt.walker_unit + ECP_UNIT_CHILD_FIRST, &child)) {
        EcpRestoreWeapons();
        return;
    }

    uintptr_t visited[ECP_MAX_WALKER_CHILDREN];
    EcpWeaponSlot next[ECP_MAX_WALKER_CHILDREN];
    uint32_t n = 0, kept = 0;
    while (child >= 0x10000u && n < ECP_MAX_WALKER_CHILDREN) {
        uint32_t j = 0;
        while (j < n && visited[j] != child) ++j;
        if (j < n) break;
        visited[n++] = child;
        uintptr_t sibling = 0;
        if (!EcpRead(child + ECP_UNIT_CHILD_NEXT, &sibling, sizeof(sibling))) sibling = 0;
        if (EcpAimWeapon(child, chassis, target, &next[kept], kept, epoch)) ++kept;
        child = sibling;
    }
    EcpRestoreWeapons(); /* Any unlinked child or rejected solution. */
    if (!kept) return;
    memcpy(g_rt.weapons + g_rt.weapon_count, next, kept * sizeof(*next));
    g_rt.weapon_count += kept;
    InterlockedExchange(&g_aimWalker, (LONG)g_rt.walker_ref);
    if (g_hf->log && (g_rt.logged_walker != g_rt.walker_ref || g_rt.last_tick_ms >= g_rt.next_aim_log_ms)) {
        g_rt.logged_walker = g_rt.walker_ref;
        g_rt.next_aim_log_ms = g_rt.last_tick_ms + 1000u;
        g_hf->log(g_mod, "ECP_CAMERA AT-TE convergence walker=0x%08X nodes=%u weapons=%u resource=0x%016llX frame=%u fov=%.6f qpc_ns=%llu",
                  g_rt.walker_ref, chassis->nodes, kept, (unsigned long long)g_rt.walker_res, g_rt.applied_frames,
                  fov, EcpQpcNs());
    }
}

/* ---- Optional Foreground-Safe Hotkey Poll ----------------------------------------------------------------------- */

static int EcpIsProcessForeground(void)
{
    HWND fg = GetForegroundWindow();
    if (!fg) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId() ? 1 : 0;
}

static void EcpPollToggleHotkey(void)
{
    if (g_opts.toggle_vk == 0u) return;
    if (!EcpIsProcessForeground()) {
        g_prevKeyDown = 0;
        return;
    }
    int down = (GetAsyncKeyState((int)g_opts.toggle_vk) & 0x8000) != 0;
    if (down && !g_prevKeyDown) {
        LONG next = InterlockedCompareExchange(&g_userToggledOff, 0, 0) ? 0 : 1;
        InterlockedExchange(&g_userToggledOff, next);
        if (g_hf && g_hf->log) {
            g_hf->log(g_mod, "ECP_CAMERA hotkey_toggle state=%s vk=0x%02X", next ? "paused" : "enabled", g_opts.toggle_vk);
        }
    }
    g_prevKeyDown = down;
}

/* ---- Health Telemetry & Hard Safety Watchdog -------------------------------------------------------------------- */

static void EcpFinishFrameTelemetry(LARGE_INTEGER frame_t0, EcpBypassReason bypass, const char* stage)
{
    if (bypass != ECP_BYPASS_NONE || g_rt.active_profile != ECP_PROFILE_WALKER) EcpRestoreWeapons();
    g_rt.last_bypass = bypass;

    if (g_rt.active_profile != g_rt.logged_profile) {
        if (g_hf && g_hf->log && g_mod && InterlockedIncrement(&g_transitionLogs) <= 128) {
            g_hf->log(
                g_mod,
                "ECP_CAMERA profile_change from=%s to=%s bypass_reason=%s",
                EcpProfileName(g_rt.logged_profile),
                EcpProfileName(g_rt.active_profile),
                EcpBypassReasonName(bypass));
        }
        g_rt.logged_profile = g_rt.active_profile;
    }

    uint64_t us = EcpElapsedThreadCpuUs(frame_t0, g_frameCycles0);
    g_health.tick_us_sum += us;
    g_health.tick_count++;
    if (us > g_health.tick_us_max) g_health.tick_us_max = us;

    if (us > ECP_WATCHDOG_WARN_US) {
        g_watchdog.slow_score += (us > ECP_WATCHDOG_SEVERE_US) ? 4u : 2u;
        g_watchdog.last_slow_us = us;
        if (g_watchdog.slow_score >= ECP_WATCHDOG_TRIP_SCORE) {
            InterlockedExchange(&g_watchdog.tripped, 1);
            g_watchdog.trip_count++;
            EcpRestoreWeapons();
            EcpRestoreBasePoseIfNeeded();
            g_rt.blend = 0.0f;
            g_rt.active_profile = ECP_PROFILE_NONE;
            g_rt.logged_profile = ECP_PROFILE_NONE;
            g_rt.last_bypass = ECP_BYPASS_WATCHDOG;
            if (g_hf && g_hf->log && g_mod) {
                g_hf->log(
                    g_mod,
                    "ECP_WATCHDOG FAIL-CLOSED: frame_us=%llu slow_score=%u stage=%s — disarmed for current mission",
                    (unsigned long long)us,
                    g_watchdog.slow_score,
                    stage ? stage : "unknown");
            }
        }
    } else if (us <= (ECP_WATCHDOG_WARN_US / 2ULL) && g_watchdog.slow_score > 0u) {
        g_watchdog.slow_score--;
    }

    ULONGLONG now_ms = EcpNowMs();
    if (g_health.next_log_ms == 0ULL) {
        g_health.next_log_ms = now_ms + ECP_HEALTH_FIRST_MS;
    } else if (now_ms >= g_health.next_log_ms && g_hf && g_hf->log && g_mod && g_health.row < ECP_HEALTH_MAX_ROWS) {
        g_health.next_log_ms = now_ms + ECP_HEALTH_INTERVAL_MS;
        g_health.row++;
        uint64_t avg_us = g_health.tick_count ? (g_health.tick_us_sum / g_health.tick_count) : 0ULL;
        uint64_t max_us = g_health.tick_us_max;
        g_health.tick_us_sum = 0ULL;
        g_health.tick_us_max = 0ULL;
        g_health.tick_count = 0ULL;

        g_hf->log(
            g_mod,
            "ECP_CAMERA health row=%u profile=%s cam_ok=%d avatar_ok=%d walker_ok=%d "
            "applied_frames=%u raycast_hits=%u bypass_reason=%s watchdog_trips=%u "
            "tick_us_avg=%llu tick_us_max=%llu",
            g_health.row,
            EcpProfileName(g_rt.active_profile),
            g_rt.cam_ref != 0u ? 1 : 0,
            g_rt.avatar_unit != 0 ? 1 : 0,
            g_rt.walker_unit != 0 ? 1 : 0,
            g_rt.applied_frames,
            g_rt.raycast_hits,
            EcpBypassReasonName(g_rt.last_bypass),
            g_watchdog.trip_count,
            (unsigned long long)avg_us,
            (unsigned long long)max_us);
    }
}

/* ---- Per-Frame Render-Step Filter & Engine Detour --------------------------------------------------------------- */

static int EcpStateAllowed(uint32_t state)
{
    if (state == HF_STATE_MISSION) return 1;
    if (state == HF_STATE_SHIP && g_opts.ship_walk_enabled) return 1;
    return 0;
}

static void EcpApplyFrame(void)
{
    g_rt.has_target = 0;
    g_rt.mounted_rig.nodes = 0;
    g_rt.avatar_authoritative = 0;
    if (!g_opts.enabled) {
        EcpRestoreWeapons();
        return;
    }
    LONG epoch = InterlockedCompareExchange(&g_cacheEpoch, 0, 0);
    if (InterlockedCompareExchange(&g_sessionEnded, 0, 0) != 0 ||
        InterlockedCompareExchange(&g_disarmed, 0, 0) != 0) {
        /* A mission disarm can precede the state change. Give back live
         * weapons here only while still in mission, never during teardown. */
        EcpRestoreWeapons();
        if (g_rt.seen_epoch != epoch || g_rt.world != 0 || g_rt.blend > 0.0f) {
            EcpSyncEpochOnRenderThread(epoch);
        }
        return;
    }
    if (g_rt.seen_epoch != epoch) {
        EcpSyncEpochOnRenderThread(epoch);
    }
    if (InterlockedCompareExchange(&g_watchdog.tripped, 0, 0) != 0) {
        EcpRestoreWeapons();
        EcpRestoreBasePoseIfNeeded();
        g_rt.had_prev_frame_written = 0;
        g_rt.last_bypass = ECP_BYPASS_WATCHDOG;
        return;
    }
    if (g_hf == NULL || g_mod == NULL || g_mainWorld == NULL || g_lookupUnit == NULL ||
        g_setLocalPose == NULL || g_updateUnit == NULL) {
        return;
    }

    /* Snapshot Frame N's rendered written pose BEFORE any Frame N+1 early-return, restore, or overwrite,
     * matching what helldivers2.exe+0x318150 (World::render) copied into world + 0x230920 at end of Frame N. */
    g_rt.had_prev_frame_written = g_rt.has_last_written;
    g_rt.prev_owner = g_rt.last_owner;
    g_rt.prev_frame_written_pos[0] = g_rt.last_written_pose[9];
    g_rt.prev_frame_written_pos[1] = g_rt.last_written_pose[10];
    g_rt.prev_frame_written_pos[2] = g_rt.last_written_pose[11];

    LARGE_INTEGER frame_t0 = EcpQpcStart();
    g_frameCycles0 = EcpThreadCyclesStart();

    /* Re-verify game_state inside StepDetour to close any race with 4 -> 5 mission-exit teardown (exe+0x1E6B3E). */
    uint32_t state = (g_hf->size >= offsetof(HfApi, game_state) + sizeof(void*) && g_hf->game_state != NULL)
                         ? g_hf->game_state(g_mod)
                         : HF_STATE_NONE;
    if (!EcpStateAllowed(state)) {
        InterlockedExchange(&g_disarmed, 1);
        EcpForgetRuntimeCache();
        return;
    }

    /* Wing articulation is independent of camera selection and the camera hotkey. */
    uintptr_t world = 0;
    if (state == HF_STATE_MISSION && InterlockedCompareExchange(&g_lambdaPresent, 0, 0)) {
        world = g_mainWorld();
        if (world && world != g_rt.world) {
            EcpForgetRuntimeCache();
            g_rt.world = world;
        }
        if (world) EcpUpdateLambdaWings(world, epoch, frame_t0);
    }
    EcpPollToggleHotkey();
    if (InterlockedCompareExchange(&g_userToggledOff, 0, 0) != 0) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_TOGGLED_OFF, "hotkey_paused");
        return;
    }

    if (!EcpTerminalCameraIdle()) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_TERMINAL_CAM, "terminal_cam");
        return;
    }

    if (EcpIsPeerFirstPersonActive()) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_PEER_FIRST_PERSON, "peer_1p_canopy");
        return;
    }

    if (!world) world = g_mainWorld();
    if (world == 0) {
        EcpForgetRuntimeCache();
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_NO_WORLD, "no_world");
        return;
    }
    if (world != g_rt.world) {
        EcpForgetRuntimeCache();
        g_rt.world = world;
    }

    if (!EcpEnsureRaycastReady()) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_RAYCAST_UNREADY, "raycast_unready");
        return;
    }

    int player_resolved_pre_cam = 0;
    if (g_rt.cam_ref == 0u) {
        /* Verify local player is alive BEFORE probing for the render camera so spectating/dead frames cost ~0. */
        EcpVec3 zero_v = ecp_v3(0.0f, 0.0f, 0.0f);
        if (!EcpResolveLocalPlayerAndAvatar(0, zero_v, zero_v, state, frame_t0, 0)) {
            g_rt.blend = 0.0f;
            g_rt.active_profile = ECP_PROFILE_NONE;
            EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_PLAYER_NOT_ALIVE, "player_not_alive");
            return;
        }
        player_resolved_pre_cam = 1;
        if (g_rt.cam_retry_wait > 0) {
            g_rt.cam_retry_wait--;
            EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_SEARCHING, "cam_retry_wait");
            return;
        }
        g_rt.cam_ref = EcpStepFindRenderCameraSliced(world, frame_t0);
        if (g_rt.cam_ref == 0u) {
            EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_SEARCHING, "cam_slice_scan");
            return;
        }
        if (!g_rt.cam_logged && g_hf->log) {
            g_rt.cam_logged = 1;
            g_hf->log(
                g_mod,
                "ECP_CAMERA camera_acquired world=0x%llX cam_ref=0x%08X scan_steps=%u",
                (unsigned long long)world,
                g_rt.cam_ref,
                g_rt.cam_scan_step);
        }
    }

    uintptr_t cam_unit = g_lookupUnit(g_rt.cam_ref);
    uintptr_t cam_graph = cam_unit != 0 ? EcpUnitGraph(cam_unit) : 0;
    uintptr_t local_poses = 0;
    float raw_pose[16];
    if (cam_graph == 0 || !EcpReadPtr(cam_graph + ECP_GRAPH_LOCAL_POSES, &local_poses) ||
        !EcpRead(local_poses, raw_pose, sizeof(raw_pose))) {
        EcpRestoreBasePoseIfNeeded();
        if (!g_rt.has_last_written) g_rt.cam_ref = 0u;
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_POSE_INVALID, "cam_read_failed");
        return;
    }

    float game_pose[16];
    if (g_rt.has_last_written &&
        EcpSameCamera(&g_rt.last_owner, world, g_rt.cam_ref, cam_unit, cam_graph, local_poses) &&
        EcpWeaponPoseMatches(raw_pose, g_rt.last_written_pose)) {
        memcpy(game_pose, g_rt.last_base_pose, sizeof(game_pose));
    } else {
        memcpy(game_pose, raw_pose, sizeof(game_pose));
        g_rt.has_last_written = 0;
    }

    /* Per-frame O(1) active-viewport camera re-validation against world + ECP_WORLD_RENDER_POSE (+0x230920).
     * helldivers2.exe+0x318150 (World::render, inside 0x689BC0 post-detour) writes cam->graph->world_poses[0]
     * (which is prev_frame_written_pos on displaced frames, or game_pose on un-displaced frames) into +0x230920.
     * Also compare the previous write for this world and camera. This permits a large offset
     * without relaxing the distance threshold for genuine viewport switches. */
    {
        float render_pose[16];
        if (EcpRead(world + ECP_WORLD_RENDER_POSE, render_pose, sizeof(render_pose)) &&
            isfinite(render_pose[12]) && isfinite(render_pose[13]) && isfinite(render_pose[14])) {
            float dxg = render_pose[12] - game_pose[9];
            float dyg = render_pose[13] - game_pose[10];
            float dzg = render_pose[14] - game_pose[11];
            float sq_game = dxg * dxg + dyg * dyg + dzg * dzg;

            float dxr = render_pose[12] - raw_pose[9];
            float dyr = render_pose[13] - raw_pose[10];
            float dzr = render_pose[14] - raw_pose[11];
            float sq_raw = dxr * dxr + dyr * dyr + dzr * dzr;

            float active_sq = fminf(sq_game, sq_raw);
            if (g_rt.had_prev_frame_written &&
                EcpSameCamera(&g_rt.prev_owner, world, g_rt.cam_ref, cam_unit, cam_graph, local_poses)) {
                float dxp = render_pose[12] - g_rt.prev_frame_written_pos[0];
                float dyp = render_pose[13] - g_rt.prev_frame_written_pos[1];
                float dzp = render_pose[14] - g_rt.prev_frame_written_pos[2];
                float sq_prev = dxp * dxp + dyp * dyp + dzp * dzp;
                if (isfinite(sq_prev)) {
                    active_sq = fminf(active_sq, sq_prev);
                }
            }

            if (active_sq > 1.0f) {
                g_rt.cam_mismatch_streak++;
            } else {
                g_rt.cam_mismatch_streak = 0u;
            }

            if (active_sq > 4.0f || g_rt.cam_mismatch_streak >= 2u) {
                uint32_t stale_ref = g_rt.cam_ref;
                g_rt.cam_scan_step = 0u;
                g_rt.cam_best_ref = 0u;
                g_rt.cam_best_sq = 4.0f;
                uint32_t new_ref = EcpStepFindRenderCameraSliced(world, frame_t0);

                int switching = new_ref != 0u && new_ref != stale_ref;
                if (switching || g_rt.cam_mismatch_streak >= 2u) {
                    EcpRestoreBasePoseIfNeeded();
                    if (g_rt.has_last_written) {
                        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_POSE_INVALID, "cam_restore_deferred");
                        return;
                    }
                }
                if (switching) {
                    g_rt.cam_ref = new_ref;
                    g_rt.cam_mismatch_streak = 0u;
                    g_rt.had_prev_frame_written = 0;
                    g_rt.blend = 0.0f;
                    g_rt.cam_retry_wait = 0;
                    if (g_hf->log && g_mod && InterlockedIncrement(&g_transitionLogs) <= 128) {
                        g_hf->log(
                            g_mod,
                            "ECP_CAMERA camera_reacquired world=0x%llX old_cam_ref=0x%08X cam_ref=0x%08X active_sq=%.2f",
                            (unsigned long long)world,
                            stale_ref,
                            g_rt.cam_ref,
                            active_sq);
                    }
                    cam_unit = g_lookupUnit(g_rt.cam_ref);
                    cam_graph = cam_unit != 0 ? EcpUnitGraph(cam_unit) : 0;
                    local_poses = 0;
                    if (cam_graph == 0 || !EcpReadPtr(cam_graph + ECP_GRAPH_LOCAL_POSES, &local_poses) ||
                        !EcpRead(local_poses, raw_pose, sizeof(raw_pose))) {
                        EcpRestoreBasePoseIfNeeded();
                        if (!g_rt.has_last_written) g_rt.cam_ref = 0u;
                        g_rt.blend = 0.0f;
                        g_rt.active_profile = ECP_PROFILE_NONE;
                        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_POSE_INVALID, "cam_reacquire_read_failed");
                        return;
                    }
                    memcpy(game_pose, raw_pose, sizeof(game_pose));
                } else if (g_rt.cam_mismatch_streak >= 2u) {
                    g_rt.cam_ref = 0u;
                    g_rt.cam_mismatch_streak = 0u;
                    g_rt.had_prev_frame_written = 0;
                    g_rt.blend = 0.0f;
                    g_rt.cam_retry_wait = 0;
                    g_rt.active_profile = ECP_PROFILE_NONE;
                    EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_SEARCHING, "cam_reacquire_scan");
                    return;
                }
            }
        }
    }

    EcpVec3 cam_pos, cam_fwd;
    if (!ecp_local_pose_valid(game_pose, &cam_pos, &cam_fwd)) {
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_POSE_INVALID, "cam_pose_invalid");
        return;
    }

    if (!(player_resolved_pre_cam && g_rt.avatar_unit != 0) &&
        !EcpResolveLocalPlayerAndAvatar(world, cam_pos, cam_fwd, state, frame_t0, 0)) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f;
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_PLAYER_NOT_ALIVE, "player_not_alive");
        return;
    }

    float cam_fov = 0.0f;
    uintptr_t cam_obj = EcpUnitCamera(cam_unit, 0);
    if (cam_obj != 0) {
        float f = 0.0f;
        if (EcpRead(cam_obj + ECP_CAMERA_VERTICAL_FOV, &f, sizeof(f)) && isfinite(f) && f > 0.05f && f < 3.10f) {
            cam_fov = f;
        }
    }

    ULONGLONG now_ms = EcpNowMs();
    float dt = (g_rt.last_tick_ms != 0ULL && now_ms >= g_rt.last_tick_ms)
                   ? (float)(now_ms - g_rt.last_tick_ms) * 0.001f
                   : 0.0f;
    g_rt.last_tick_ms = now_ms;

    float pullback = 0.0f, lift_z = 0.0f, shoulder_x = 0.0f, pitch_deg = 0.0f;
    EcpVec3 active_wroot = ecp_v3(0.0f, 0.0f, 0.0f);
    int has_wroot = 0;
    EcpBypassReason bypass = ECP_BYPASS_NONE;
    EcpProfileKind profile = EcpSelectActiveProfile(
        world,
        cam_pos,
        cam_fwd,
        cam_fov,
        state,
        frame_t0,
        &pullback,
        &lift_z,
        &shoulder_x,
        &pitch_deg,
        &active_wroot,
        &has_wroot,
        &bypass);

    if (profile == ECP_PROFILE_NONE) {
        EcpRestoreBasePoseIfNeeded();
        g_rt.blend = 0.0f; /* Instant 0.0f snap & unmodified engine pose restoration. */
        g_rt.active_profile = ECP_PROFILE_NONE;
        EcpFinishFrameTelemetry(frame_t0, bypass, "profile_bypass");
        return;
    }

    g_rt.blend = ecp_step_blend(g_rt.blend, 1, dt, g_opts.blend_in_seconds);
    g_rt.active_profile = profile;

    float out_pose[16];
    float applied_len = 0.0f;
    int ray_hit = 0;
    int is_atst_rig = (profile == ECP_PROFILE_WALKER_ATST_SCALED);
    float self_skip = is_atst_rig ? ECP_ATST_SELF_SKIP_M : 0.0f;
    const EcpVec3* self_wroot_ptr = (is_atst_rig && has_wroot) ? &active_wroot : NULL;
    float self_cyl_r = (is_atst_rig && has_wroot) ? ECP_ATST_SELF_CYL_R_M : 0.0f;
    float self_cyl_z = (is_atst_rig && has_wroot) ? ECP_ATST_SELF_CYL_Z_M : 0.0f;
    int clamped_ok = ecp_compute_clamped_pose_rig(
        game_pose,
        pullback,
        lift_z,
        shoulder_x,
        pitch_deg,
        g_rt.blend,
        g_opts.wall_safety_margin,
        self_skip,
        self_wroot_ptr,
        self_cyl_r,
        self_cyl_z,
        ECP_RAYCAST_QUERY_ID,
        g_raycast,
        out_pose,
        &applied_len,
        &ray_hit);
    /* Both synchronous queries run before either setter. The aim ray uses
     * exactly the post-clamp pose that will be committed below. */
    int aiming = has_wroot && g_rt.avatar_authoritative && g_rt.pilot_linked &&
                 g_rt.mounted_rig.nodes == (is_atst_rig ? ECP_ATST_SCALED_NODES : ECP_ATTE_NODES);
    EcpGraphView chassis;
    float target[3], live_pose[16], live_fov;
    EcpCameraOwner owner = {world, cam_unit, cam_graph, local_poses, g_rt.cam_ref};
    if (aiming && clamped_ok) {
        if (InterlockedCompareExchange(&g_disarmed, 0, 0) ||
            InterlockedCompareExchange(&g_sessionEnded, 0, 0) ||
            InterlockedCompareExchange(&g_cacheEpoch, 0, 0) != epoch || g_mainWorld() != world ||
            g_lookupUnit(g_rt.cam_ref) != cam_unit) goto invalidated;
        int ok = is_atst_rig ? ecp_atst_target(out_pose, active_wroot, ECP_RAYCAST_QUERY_ID, g_raycast, target) :
                               ecp_walker_target(out_pose, active_wroot, 2.5f, 6.0f, ECP_RAYCAST_QUERY_ID, g_raycast, target);
        if (!ok) goto invalidated;
    }
    if (InterlockedCompareExchange(&g_disarmed, 0, 0) ||
        InterlockedCompareExchange(&g_sessionEnded, 0, 0) ||
        InterlockedCompareExchange(&g_cacheEpoch, 0, 0) != epoch ||
        g_mainWorld() != world || g_lookupUnit(g_rt.cam_ref) != cam_unit ||
        g_hf->game_state(g_mod) != state ||
        (has_wroot && (!EcpMountStillOwned(&chassis, frame_t0, aiming) || EcpIsPeerFirstPersonActive() ||
                       !EcpTerminalCameraIdle() || EcpUnitCamera(cam_unit, 0) != cam_obj ||
                       !EcpRead(cam_obj + ECP_CAMERA_VERTICAL_FOV, &live_fov, sizeof(live_fov)) ||
                       live_fov != cam_fov || !EcpRead(local_poses, live_pose, sizeof(live_pose)) ||
                       !EcpWeaponPoseMatches(raw_pose, live_pose))) ||
        !EcpCameraStillOwned(&owner, world, g_rt.cam_ref)) goto invalidated;
    if (ray_hit) {
        g_rt.raycast_hits++;
    }
    if (!clamped_ok) {
        EcpRestoreBasePoseIfNeeded();
        EcpFinishFrameTelemetry(frame_t0, ray_hit ? ECP_BYPASS_WALL_BLOCKED : ECP_BYPASS_CAM_POSE_INVALID, "raycast_clamp");
        return;
    }

    EcpGraphView camera;
    if (!EcpReadGraphView(owner.graph, &camera) ||
        EcpWriteCamera(&owner, &camera, out_pose, 0) <= 0) goto invalidated;

    memcpy(g_rt.last_base_pose, game_pose, sizeof(g_rt.last_base_pose));
    memcpy(g_rt.last_written_pose, out_pose, sizeof(g_rt.last_written_pose));
    g_rt.last_owner = owner;
    g_rt.last_walker_unit = g_rt.walker_unit;
    g_rt.last_walker_ref = g_rt.walker_ref;
    g_rt.last_chassis = g_rt.mounted_rig;
    g_rt.has_last_written = 1;
    g_rt.applied_frames++;
    if (profile == ECP_PROFILE_WALKER) {
        if (aiming) EcpAimWalker(target, &chassis, cam_fov, epoch);
        else EcpRestoreWeapons();
    }
    if (is_atst_rig && aiming) {
        memcpy(g_rt.target, target, sizeof(target));
        g_rt.target_ms = EcpNowMs();
        g_rt.target_thread = GetCurrentThreadId();
        g_rt.has_target = 1;
    }

    EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_NONE, "applied");
    return;

invalidated:
    /* Unmounted viewport switches can still have a deferred restore. */
    EcpRestoreBasePose(has_wroot);
    g_rt.blend = 0.0f;
    g_rt.active_profile = ECP_PROFILE_NONE;
    g_rt.had_prev_frame_written = 0;
    EcpFinishFrameTelemetry(frame_t0, ECP_BYPASS_CAM_POSE_INVALID, "ray_invalidated");
}

static void EcpStepDetour(void* app)
{
    DWORD saved_err = GetLastError();
    unsigned int saved_csr = _mm_getcsr();

    EcpApplyFrame();

    _mm_setcsr(saved_csr);
    SetLastError(saved_err);

    if (g_origStep != NULL) {
        g_origStep(app);
    }
}

static uint64_t EcpSubStepDetourWithCaller(void* rcx, void* rdx, void* r8, uint64_t r9, void* arg5, uintptr_t caller_ret)
{
    if (caller_ret == g_exeBase + ECP_EXE_CAMERA_STEP_RET) {
        DWORD saved_err = GetLastError();
        unsigned int saved_csr = _mm_getcsr();

        EcpApplyFrame();

        _mm_setcsr(saved_csr);
        SetLastError(saved_err);
    }
    return g_origSubStep != NULL ? g_origSubStep(rcx, rdx, r8, r9, arg5) : 0ULL;
}

static uint64_t EcpSubStepDetour(void* rcx, void* rdx, void* r8, uint64_t r9, void* arg5)
{
    return EcpSubStepDetourWithCaller(rcx, rdx, r8, r9, arg5, (uintptr_t)__builtin_return_address(0));
}

/* ---- HellForge Lifecycle, Spawn & Teardown Event Callbacks ------------------------------------------------------ */

static void EcpOnSpawn(HfMod* mod, const HfSpawnEvent* ev, void* user)
{
    (void)mod;
    (void)user;
    if (!ev || !ev->entity || ev->entity == UINT32_MAX) return;
    int shuttle = ecp_seaf_transport(ev->resource);
    if (!shuttle && !EcpIsWalkerEntityResource(ev->resource)) return;

    AcquireSRWLockExclusive(&g_walkerLock);
    EcpSpawnSlot* slots = shuttle ? g_lambdaSlots : g_walkerSlots;
    uint32_t* cursor = shuttle ? &g_lambdaCursor : &g_walkerWriteCursor;
    uint32_t index = ECP_MAX_TRACKED_WALKERS;
    for (uint32_t i = 0; i < ECP_MAX_TRACKED_WALKERS; ++i) {
        if (slots[i].valid && slots[i].entity == ev->entity) {
            index = i;
            break;
        }
        if (!slots[i].valid && index == ECP_MAX_TRACKED_WALKERS) index = i;
    }
    if (index == ECP_MAX_TRACKED_WALKERS) index = (*cursor)++ % ECP_MAX_TRACKED_WALKERS;
    slots[index] = (EcpSpawnSlot){1, ++g_walkerGeneration, ev->entity, ev->network, ev->resource};
    if (shuttle) InterlockedExchange(&g_lambdaPresent, 1);
    ReleaseSRWLockExclusive(&g_walkerLock);
}

static void EcpUpdateArmForState(uint32_t to_state)
{
    if (InterlockedCompareExchange(&g_sessionEnded, 0, 0) != 0) {
        InterlockedExchange(&g_disarmed, 1);
        InterlockedIncrement(&g_cacheEpoch);
        return;
    }
    if (EcpStateAllowed(to_state)) {
        LONG was_disarmed = InterlockedCompareExchange(&g_disarmed, 0, 0);
        if (was_disarmed != 0) {
            InterlockedIncrement(&g_cacheEpoch);
            InterlockedExchange(&g_watchdog.tripped, 0);
            InterlockedExchange(&g_disarmed, 0);
            if (g_hf && g_hf->log && g_mod && InterlockedIncrement(&g_transitionLogs) <= 128) {
                g_hf->log(g_mod, "ECP_CAMERA armed state=%u", to_state);
            }
        }
    } else {
        /* Immediate atomic disarm on 4 -> 5 (MISSION -> PREPARE_SHIP) and any non-allowed state.
         * Never mutate g_rt/g_health/g_watchdog off the render thread; bump g_cacheEpoch instead! */
        LONG was_disarmed = InterlockedExchange(&g_disarmed, 1);
        InterlockedIncrement(&g_cacheEpoch);
        EcpClearWalkerSlots();
        if (was_disarmed == 0 && g_hf && g_hf->log && g_mod && InterlockedIncrement(&g_transitionLogs) <= 128) {
            g_hf->log(g_mod, "ECP_CAMERA disarmed state=%u", to_state);
        }
    }
}

static void EcpOnState(HfMod* mod, const HfStateEvent* ev, void* user)
{
    (void)mod;
    (void)user;
    if (!ev) return;
    EcpUpdateArmForState(ev->to);
}

static void EcpOnMissionStart(HfMod* mod, const HfStateEvent* ev, void* user)
{
    (void)mod;
    (void)ev;
    (void)user;
    EcpClearWalkerSlots();
    EcpUpdateArmForState(HF_STATE_MISSION);
}

static void EcpOnMissionEnd(HfMod* mod, const HfStateEvent* ev, void* user)
{
    (void)mod;
    (void)ev;
    (void)user;
    InterlockedExchange(&g_disarmed, 1);
    InterlockedIncrement(&g_cacheEpoch);
    EcpClearWalkerSlots();
}

static void EcpOnModsChanged(HfMod* mod, HfEvent event, void* user)
{
    (void)event;
    (void)user;
    EcpRefreshCustomWalkerEntities(mod);
}

static void EcpOnSessionEnd(HfMod* mod, HfEvent event, void* user)
{
    (void)mod;
    (void)event;
    (void)user;
    /* Keep HF_EVENT_SESSION_END strictly lock-free & engine-call-free per SDK 16 rules. */
    InterlockedExchange(&g_sessionEnded, 1);
    InterlockedExchange(&g_disarmed, 1);
}

static void EcpOnGameLoaded(HfMod* mod, HfEvent event, void* user)
{
    (void)event;
    (void)user;
    if (g_hookInstalled || g_hf == NULL) return;

    const char* build = g_hf->build_id ? g_hf->build_id() : "";
    if (!build || strcmp(build, ECP_EXPECTED_BUILD) != 0) {
        if (g_hf->log) g_hf->log(mod, "off: unsupported game build '%s' (expected %s)", build ? build : "?", ECP_EXPECTED_BUILD);
        EcpSetStatus("off: unsupported game build");
        return;
    }

    size_t exe_sz = 0, game_sz = 0;
    g_exeBase = g_hf->module_base("helldivers2.exe", &exe_sz);
    g_gameBase = g_hf->module_base("game.dll", &game_sz);
    g_emLayoutResolved = 0;
    if (g_exeBase == 0 || g_gameBase == 0) {
        if (g_hf->log) g_hf->log(mod, "off: helldivers2.exe or game.dll base unavailable");
        EcpSetStatus("off: module base unavailable");
        return;
    }

    if (g_hf->size < offsetof(HfApi, code_matches) + sizeof(void*) || g_hf->code_matches == NULL) {
        if (g_hf->log) g_hf->log(mod, "off: loader lacks SDK 13 code_matches");
        EcpSetStatus("off: loader too old");
        return;
    }

    if (!g_hf->code_matches(g_exeBase + ECP_EXE_CAMERA_STEP, kEcpPinCameraStep) ||
        !g_hf->code_matches(g_exeBase + ECP_EXE_SET_LOCAL_POSE, kEcpPinSetLocalPose) ||
        !g_hf->code_matches(g_exeBase + ECP_EXE_UPDATE_UNIT, kEcpPinUpdateUnit) ||
        !g_hf->code_matches(g_exeBase + ECP_EXE_LOOKUP_UNIT, kEcpPinLookupUnit) ||
        !g_hf->code_matches(g_exeBase + ECP_EXE_MAIN_WORLD, kEcpPinMainWorld) ||
        !g_hf->code_matches(g_exeBase + ECP_EXE_PHYSICS_RAYCAST, kEcpPinRaycast)) {
        if (g_hf->log) g_hf->log(mod, "off: engine instruction pins did not match build %s", ECP_EXPECTED_BUILD);
        EcpSetStatus("off: engine code mismatch");
        return;
    }

    EcpRefreshCustomWalkerEntities(mod);

    g_setLocalPose = (EcpSetLocalPoseFn)(g_exeBase + ECP_EXE_SET_LOCAL_POSE);
    g_updateUnit = (EcpUpdateUnitFn)(g_exeBase + ECP_EXE_UPDATE_UNIT);
    g_lookupUnit = (EcpLookupUnitFn)(g_exeBase + ECP_EXE_LOOKUP_UNIT);
    g_mainWorld = (EcpMainWorldFn)(g_exeBase + ECP_EXE_MAIN_WORLD);

    int rc = 1;
    uint32_t hooked_rva = ECP_EXE_CAMERA_STEP;
    if (g_hf->size >= offsetof(HfApi, hook_ex) + sizeof(void*) && g_hf->hook_ex != NULL) {
        rc = g_hf->hook_ex(mod, g_exeBase + ECP_EXE_CAMERA_STEP, (void*)EcpStepDetour, (void**)&g_origStep, -10);
    } else if (g_hf->hook != NULL) {
        rc = g_hf->hook(mod, g_exeBase + ECP_EXE_CAMERA_STEP, (void*)EcpStepDetour, (void**)&g_origStep);
    }
    if (rc != 0 && g_hf->code_matches(g_exeBase + ECP_EXE_CAMERA_SUB_STEP, kEcpPinCameraSubStep)) {
        /* Proton 11.0 fallback: exe+0x689BC0 sits at fixed 0x140689BC0 where ±2 GB MinHook buffer alloc returns
         * MH_ERROR_MEMORY_ALLOC (9) and the 14-byte FF 25 fallback hits lea r8,[rip+...] at byte +6.
         * exe+0x1C6900 has a 23-byte RIP-free prologue (15-byte clean boundary) called from exe+0x689BFB (ret +0x689C00). */
        if (g_hf->size >= offsetof(HfApi, hook_ex) + sizeof(void*) && g_hf->hook_ex != NULL) {
            rc = g_hf->hook_ex(mod, g_exeBase + ECP_EXE_CAMERA_SUB_STEP, (void*)EcpSubStepDetour, (void**)&g_origSubStep, -10);
        } else if (g_hf->hook != NULL) {
            rc = g_hf->hook(mod, g_exeBase + ECP_EXE_CAMERA_SUB_STEP, (void*)EcpSubStepDetour, (void**)&g_origSubStep);
        }
        if (rc == 0) {
            hooked_rva = ECP_EXE_CAMERA_SUB_STEP;
            if (g_hf->log) {
                g_hf->log(mod, "hooked Proton fallback exe+0x%X (caller ret exe+0x%X)",
                    ECP_EXE_CAMERA_SUB_STEP, ECP_EXE_CAMERA_STEP_RET);
            }
        }
    }
    if (rc != 0) {
        if (g_hf->log) g_hf->log(mod, "off: could not hook render step exe+0x%X or fallback exe+0x%X",
            ECP_EXE_CAMERA_STEP, ECP_EXE_CAMERA_SUB_STEP);
        EcpSetStatus("off: render step hook failed");
        return;
    }

    g_hookedRva = hooked_rva;
    g_hookInstalled = 1;
    uint32_t cur_state = (g_hf->size >= offsetof(HfApi, game_state) + sizeof(void*) && g_hf->game_state != NULL)
                             ? g_hf->game_state(mod)
                             : HF_STATE_NONE;
    EcpUpdateArmForState(cur_state);

    if (g_opts.allow_experimental_spring_arm && g_hf->log) {
        g_hf->log(mod, "note: allow_experimental_spring_arm is set, but raw game.dll .data spring-arm writes remain disabled in 0.1.16; using verified post-solve Havok raycast clamp");
    }
    if (g_hf->log) {
        g_hf->log(mod, "ready v0.1.16 (AT-TE convergence + AT-ST sight line + Lambda flight, watchdog=%lluus): walker=%.2fm/+%.2fm (AT-ST=%.2fm/+%.2fm/sh=%+.2fm/pitch=%+.1fdeg), lego=%s (%.2fm/%+.2fm), margin=%.2fm",
            (unsigned long long)ECP_WATCHDOG_WARN_US,
            g_opts.walker_pullback_distance, g_opts.walker_lift_z,
            g_opts.atst_scaled_pullback_distance, g_opts.atst_scaled_lift_z,
            g_opts.atst_scaled_shoulder_x, g_opts.atst_scaled_pitch_deg,
            g_opts.lego_enabled ? "on" : "off",
            g_opts.lego_pullback_distance, g_opts.lego_lift_z,
            g_opts.wall_safety_margin);
    }
    EcpSetStatus("active (per-player O(1) 3P walker & LEGO framing)");
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    if (api == NULL || mod == NULL || api->version < 13u) return 1;

    g_hf = api;
    g_mod = mod;
    g_emLayoutResolved = 0;
    g_hookInstalled = 0;
    g_hookedRva = 0u;
    g_origStep = NULL;
    g_origSubStep = NULL;
    g_raycastState = 0;
    g_raycast = NULL;
    memset(&g_watchdog, 0, sizeof(g_watchdog));
    memset(&g_health, 0, sizeof(g_health));
    InterlockedExchange(&g_sessionEnded, 0);
    InterlockedExchange(&g_disarmed, 1);
    InterlockedExchange(&g_cacheEpoch, 1);
    InterlockedExchange(&g_transitionLogs, 0);
    InterlockedExchange(&g_userToggledOff, 0);
    AcquireSRWLockExclusive(&g_walkerLock);
    g_customWalkerCount = 0u;
    g_weaponAliasCount = 0u;
    ReleaseSRWLockExclusive(&g_walkerLock);
    EcpClearWalkerSlots();
    g_rt.seen_epoch = 0;
    EcpForgetRuntimeCache();

    char ini_path[1024];
    ini_path[0] = '\0';
    const char* folder = api->mod_folder ? api->mod_folder(mod) : NULL;
    if (folder && *folder) {
        snprintf(ini_path, sizeof(ini_path), "%s\\options.ini", folder);
        ecp_options_load_file(&g_opts, ini_path);
    } else {
        ecp_options_defaults(&g_opts);
    }

    if (!g_opts.enabled) {
        if (api->log) api->log(mod, "disabled via options.ini");
        EcpSetStatus("disabled in options.ini");
        return 0;
    }

    if (api->version >= 16u) {
        api->on(mod, HF_EVENT_SESSION_END, EcpOnSessionEnd, NULL);
        api->on(mod, HF_EVENT_MODS_CHANGED, EcpOnModsChanged, NULL);
    }
    hf_on_state(mod, EcpOnState, NULL, 100);
    hf_on_mission_start(mod, EcpOnMissionStart, NULL, 100);
    hf_on_mission_end(mod, EcpOnMissionEnd, NULL, 100);
    hf_on_spawn(mod, EcpOnSpawn, NULL, 0);
    hf_on_stat(mod, EcpOnStat, NULL, 0);

    if (api->on(mod, HF_EVENT_GAME_LOADED, EcpOnGameLoaded, NULL) != 0) {
        return 1;
    }
    return 0;
}

HF_MOD_EXPORT int hellforge_mod_unload(const HfApi* api, HfMod* mod, uint32_t reason)
{
    (void)reason;
    InterlockedExchange(&g_sessionEnded, 1);
    InterlockedExchange(&g_disarmed, 1);
    InterlockedIncrement(&g_cacheEpoch);
    if (g_hookInstalled && api != NULL && api->size >= offsetof(HfApi, unhook) + sizeof(void*) && api->unhook != NULL) {
        api->unhook(mod, g_exeBase + (g_hookedRva ? g_hookedRva : ECP_EXE_CAMERA_STEP));
    }
    g_hookInstalled = 0;
    g_hookedRva = 0u;
    EcpClearWalkerSlots();
    return 0;
}

#ifdef ECP_UNIT_TEST
static void ecp_test_bind_engine_fns(
    uintptr_t exe_base,
    uintptr_t game_base,
    EcpStepFn orig_step,
    EcpSetLocalPoseFn set_pose,
    EcpUpdateUnitFn update_unit,
    EcpLookupUnitFn lookup_unit,
    EcpMainWorldFn main_world,
    EcpRaycastFn raycast,
    int raycast_ready)
{
    g_exeBase = exe_base;
    g_gameBase = game_base;
    g_emLayoutResolved = 0;
    EcpGetEmLayout();
    g_origStep = orig_step;
    g_setLocalPose = set_pose;
    g_updateUnit = update_unit;
    g_lookupUnit = lookup_unit;
    g_mainWorld = main_world;
    g_raycast = raycast;
    g_raycastState = raycast_ready ? 1 : -1;
}
#endif

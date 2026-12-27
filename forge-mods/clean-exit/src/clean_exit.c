/* Clonedivers Clean Exit v0.3.10, game build 25480438, SDK 20.
 *
 * SceneGraph transforms and linked-object pose syncs isolate invalid bone links without editing shared engine memory.
 * Short Bink streams fall back to native direct IO on alignment underflow.
 * The renderer shutdown poll may wake only verified, runnable shared work.
 * 1. Stingray Bikeshed Task Pool Guard & Bounds Validator (HF_EVENT_GAME_LOADED):
 *    - Verifies the build 25480438 prologue and witness pins before hooking. Fails open
 *      (preserving the 0.2.1 shutdown watchdog + teardown VEH) if any pin mismatches.
 *    - Prevents helldivers2.exe+0x626296 crashes during mid-mission host leave (#53), post-migration
 *      ship load (#50), mission load (#228), and native C++ Esc-menu Quit teardown (#51) via
 *      backpressure worker-wake / Channel-10 drain on 8,192-slot exhaustion, bypass of the unguarded
 *      inlined channel loop in TaskManager::create_tasks, and 0xFFFFFFFFu / bounds guards across
 *      Bikeshed_AddDependencies, Bikeshed_ReadyTasks, and TaskManager::is_task_complete.
 * 2. Non-Destructive 3s Main-Gameplay-Thread Stall Stack Sampler (#49 / #52 Diagnostics):
 *    - Captures a single read-only RIP + 16-slot exe/game stack-word sample per >= 3000 ms
 *      in-play main-thread stall episode without terminating or perturbing gameplay.
 * 3. Clean Shutdown Watchdog & Last-Resort Teardown VEH (0.2.1 preserved):
 *    - Lua stingray.Application.quit wrapper, native Esc-menu HWND destruction (!IsWindow) monitor,
 *      and top-level WM_CLOSE monitor with owned-popup & in-play fault guards.
 */
#include "bikeshed_guard.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <xmmintrin.h>

#define CLEAN_EXIT_VERSION "0.3.10"
#define TEARDOWN_FAULT_RVA 0x626296u
#define LOOP_STOPPED_MS 150u
/* Acknowledging the quit request does not prove that teardown completed.
 * Use the old timeout for diagnostics and allow pending work to finish. */
#define QUIT_SLOW_MS 3000u
#define QUIT_GRACE_MS 20000u
#define WINDOW_QUIT_GRACE_MS 12000u
#define STALL_SAMPLE_THRESHOLD_MS 3000ULL
#define STALL_MAX_RETURN_ADDRS 16u
#define STALL_RAW_STACK_WORDS 256u
#define WATCHDOG_POLL_MS 100u
#define WM_CLOSE_RESUME_TICKS 3
#define MAX_SHOWN_WINDOWS 16
#define MAX_HOOKED_THREADS 8
#define LUA_GLOBALSINDEX (-10002)
#define LUA_ORIGINAL_QUIT (LUA_GLOBALSINDEX - 1)
#define LUA_TTABLE 5
#define LUA_TNIL 0
#define LUA_TNUMBER 3
#define LUA_MULTRET (-1)

typedef struct lua_State lua_State;
typedef int (*LuaFunction)(lua_State* state);

static struct
{
    int (*gettop)(lua_State*);
    void (*settop)(lua_State*, int);
    void (*pushstring)(lua_State*, const char*);
    void (*rawget)(lua_State*, int);
    void (*rawset)(lua_State*, int);
    int (*type)(lua_State*, int);
    double (*tonumber)(lua_State*, int);
    LuaFunction (*tocfunction)(lua_State*, int);
    void (*pushvalue)(lua_State*, int);
    void (*pushcclosure)(lua_State*, LuaFunction, int);
    void (*insert)(lua_State*, int);
    void (*call)(lua_State*, int, int);
    int (*cpcall)(lua_State*, LuaFunction, void*);
} lua;
static int (*originalPcall)(lua_State*, int, int, int);

static volatile LONGLONG lastTickMs, quitMs, wmCloseMs, wmCloseTickSnap, tickCount, stallSampledTick = -1;
static volatile LONG lastState, gameThread, gameThreadHooked, enabled, wrapped, crashPassed, shownCount, windowClosed, ownedPopupsOpen, inplayFaultPending, hookCount;
static atomic_int renderWaitActive, renderAppDestructorActive;
static HWND volatile shownWindows[MAX_SHOWN_WINDOWS];
static volatile LONG incompleteWindowHistory;
static DWORD hookedThreads[MAX_HOOKED_THREADS];
static HHOOK callWndHooks[MAX_HOOKED_THREADS];
static HHOOK getMsgHooks[MAX_HOOKED_THREADS];
static SRWLOCK hookLock = SRWLOCK_INIT;
static uintptr_t exeBase, gameBase;
static size_t exeSize, gameSize;
static const HfApi* g_hf;
static HfMod* self;
static HANDLE logFile = INVALID_HANDLE_VALUE, quitEvent, stopEvent, worker;
static wchar_t normalLogPath[MAX_PATH];
static PVOID faultHandler;

/* Bikeshed / TaskManager guard state */
static BikeshedCreateTasksFn       g_orig_bikeshed_create;
static TaskManagerCreateTasksFn    g_orig_tm_create;
static BikeshedAddDependenciesFn   g_orig_add_dependencies;
static BikeshedReadyTasksFn        g_orig_ready_tasks;
static TaskManagerIsTaskCompleteFn g_orig_is_task_complete;
static TaskManagerWakeAllWorkersFn g_fn_wake_workers;
static BikeshedExecuteOneFn        g_fn_execute_one;
static uintptr_t                   g_tm_singleton_addr;
static DWORD                       g_drain_tls_index = TLS_OUT_OF_INDEXES;
static ULONGLONG                   g_drain_budget_override_ms;
static ULONGLONG                   g_direct_drain_delay_override_ms = BIKESHED_DIRECT_DRAIN_DELAY;
static volatile LONG               g_bikeshed_guard_installed;
static volatile LONG               g_pool_rescues;
static volatile LONG               g_pool_timeouts;
static volatile LONG               g_pool_reentrant_bails;
static volatile LONG               g_tm_invalid_calls;
static volatile LONG               g_rejected_task_ids;
static volatile LONG               g_stall_samples_taken;
static volatile LONG               g_pool_waiters, g_pressure_wakes, g_pressure_probes, g_dependency_cycles;
static volatile LONGLONG           g_last_pressure_wake, g_last_pressure_probe;

/* Fault reporting uses only Win32 and the pre-opened emergency handle. */
static void RecordInto(HANDLE file, const char* message)
{
    SYSTEMTIME time;
    char clipped[832];
    char line[1024];
    if (message == NULL) return;
    size_t mlen = strlen(message);
    if (mlen >= sizeof(clipped)) mlen = sizeof(clipped) - 1u;
    memcpy(clipped, message, mlen);
    clipped[mlen] = '\0';

    GetSystemTime(&time);
    int length = wsprintfA(line, "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ pid=%lu %s\r\n",
                           time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
                           time.wMilliseconds, GetCurrentProcessId(), clipped);
    DWORD written;
    if (file != INVALID_HANDLE_VALUE && length > 0) WriteFile(file, line, (DWORD)length, &written, NULL);
}

/* Forge collects *.log through an ordinary read handle while game teardown can
 * still hold the DLL open. Only keep the writer alive for a single append. */
static void Record(const char* message)
{
    if (!normalLogPath[0]) return;
    HANDLE file = CreateFileW(normalLogPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        RecordInto(logFile, message);
        return;
    }
    RecordInto(file, message);
    CloseHandle(file);
}

static void LogBoth(const char* message)
{
    Record(message);
    const HfApi* hf = g_hf;
    HfMod* mod = self;
    if (hf == NULL && mod != NULL) hf = HF_API(mod);
    if (hf != NULL && hf->log != NULL && mod != NULL)
    {
        hf->log(mod, "%s", message);
    }
}

static int IsPowerOfTwoOrSmall(LONG count)
{
    if (count <= 8) return 1;
    uint32_t u = (uint32_t)count;
    return (u & (u - 1u)) == 0u;
}

/* ---- Lock-Free 16-Slot Atomic Co-Op Flight-Recorder Ring Buffer (#49-#53 / #6a) ----------------------------------
 *
 * Wait-free multi-producer ring buffer recording phase transitions, co-op role/host/peer/world changes,
 * sampled guard hits (SceneGraph, PoseOutput, Cloth, Bikeshed, RenderWait), thread IDs, and monotonic ms
 * timestamps with zero heap allocations, zero locks, and zero syscalls on hot paths:
 *   - FlightCurrentTidFast() reads Win64 TEB ClientId.UniqueThread (gs:[0x48]) in user mode.
 *   - FlightNowMsFast() reads GetTickCount64() (KUSER_SHARED_DATA) in user mode.
 *   - FormatFlightRecorderSummary() uses pure-C integer formatting on a caller stack buffer (zero CRT
 *     snprintf, zero locale/heap locks, 100% safe inside Vectored Exception Handler Fault() & loader lock)
 *     and emits <= 216-byte single-line summaries with zero paths, usernames, IPs, or Steam/peer IDs. */
#define FLIGHT_REC_SLOTS       16u
#define FLIGHT_REC_MASK        (FLIGHT_REC_SLOTS - 1u)
#define FLIGHT_REC_MAX_LINE    206u
#define FLIGHT_GUARD_RING_MS   1000ULL
#define FLIGHT_DROP_EMIT_MS    2000ULL
#define FLIGHT_FAULT_EMIT_MS   1000ULL

enum FlightEventCode {
    FR_NONE     = 0,
    FR_BOOT     = 1,  /* BT: mod initialized */
    FR_LOAD     = 2,  /* LD: GAME_LOADED guards installed (arg0=guard_mask) */
    FR_STATE    = 3,  /* ST: game state transition (arg0=from, arg1=to) */
    FR_ROLE     = 4,  /* RL: HfSession.role transition (arg0=from, arg1=to) */
    FR_HOST     = 5,  /* HS: LocalUser.host_peer kind transition (arg0=from, arg1=to) */
    FR_PEERS    = 6,  /* PR: PlayerManager.count transition (arg0=from, arg1=to) */
    FR_WORLD    = 7,  /* WL: Game.level / GameMode world mask transition (arg0=from, arg1=to) */
    FR_LOBBY    = 8,  /* LB: lobby browse/sync transition (arg0=source, arg1=state) */
    FR_DROP     = 9,  /* DR: co-op lobby drop / host departure (arg0=why_mask, arg1=peers) */
    FR_SCENE    = 10, /* SG: SceneGraph bounds guard hit (arg0=action, arg1=node_clamped) */
    FR_POSE     = 11, /* PO: PoseOutput bounds guard hit (arg0=action, arg1=node_clamped) */
    FR_CLOTH    = 12, /* CL: Cloth pool guard hit (arg0=action, arg1=tag_hi16) */
    FR_BIKESHED = 13, /* BK: Bikeshed pool guard hit (arg0=action, arg1=count_clamped) */
    FR_RENDER   = 14, /* RW: RenderWait barrier / wakes (arg0=action, arg1=ms_or_wakes) */
    FR_QUIT     = 15, /* QT: quit / WM_CLOSE / window destroy / session end (arg0=kind, arg1=code) */
    FR_STALL    = 16, /* FZ: 3s main-thread stall (arg0=state, arg1=gap_ms_clamped) */
    FR_TEARDOWN = 17, /* TD: abnormal teardown intervention (arg0=kind, arg1=ms_or_rva) */
    FR_FAULT    = 18  /* FL: severe fault observed in VEH (arg0=exc_kind, arg1=rva_shr4) */
};

enum FlightHostKind {
    FR_HOST_NONE     = 0u,
    FR_HOST_SELF     = 1u,
    FR_HOST_REMOTE   = 2u,
    FR_HOST_MIGRATED = 3u,
    FR_HOST_UNKNOWN  = 0xFFu
};

enum FlightGuardKind {
    FR_GK_SCENE    = 0u,
    FR_GK_POSE     = 1u,
    FR_GK_CLOTH    = 2u,
    FR_GK_BIKESHED = 3u,
    FR_GK_RENDER   = 4u,
    FR_GK_COUNT    = 5u
};

enum FlightExcTag {
    FR_EXC_OTHER    = 0u,
    FR_EXC_AV       = 1u,
    FR_EXC_INPAGE   = 2u,
    FR_EXC_ILL      = 3u,
    FR_EXC_STKOVF   = 4u,
    FR_EXC_DIV0     = 5u,
    FR_EXC_HEAP     = 6u,
    FR_EXC_FASTFAIL = 7u
};

typedef struct FlightSlot {
    _Atomic uint64_t claim_seq; /* monotonic max seq owning this slot; never regresses */
    _Atomic uint64_t stamp_seq; /* monotonic max committed 1-based seq; never cleared to 0 */
    _Atomic uint64_t rel_word;  /* monotonic (seq32 << 32) | rel_ms32 */
    _Atomic uint64_t tid_word;  /* monotonic (seq32 << 32) | tid32 */
    _Atomic uint64_t payload;   /* monotonic (seq32 << 32) | (arg1_16 << 16) | (arg0_8 << 8) | code8 */
} FlightSlot;

static FlightSlot       g_flight_ring[FLIGHT_REC_SLOTS];
static _Atomic uint32_t g_flight_seq;
static _Atomic uint64_t g_flight_boot_ms;
static _Atomic uint64_t g_flight_last_guard_ms[FR_GK_COUNT];
static _Atomic uint32_t g_flight_last_guard_act[FR_GK_COUNT];
static _Atomic uint32_t g_flight_cur_role;
static _Atomic uint32_t g_flight_cur_peers;
static _Atomic uint32_t g_flight_cur_world;
static _Atomic uint32_t g_flight_lobby_drops;
static _Atomic uint32_t g_flight_teardown_hits;
static _Atomic uint64_t g_flight_last_drop_emit_ms;
static _Atomic uint32_t g_flight_last_drop_emit_why;
static _Atomic uint64_t g_flight_last_fault_emit_ms;

/* Game-thread-only co-op/world transition tracking (no raw peer IDs or usernames stored). */
static uintptr_t g_flight_pm_cell;
static uintptr_t g_flight_lu_cell;
static uintptr_t g_flight_game_cell;
static uintptr_t g_flight_gm_cell;
static uint64_t  g_flight_peer_salt;
static uint64_t  g_flight_last_remote_cookie;
static uint32_t  g_flight_prev_state    = 0xFFFFFFFFu;
static uint32_t  g_flight_prev_sess_ver = 0u;
static uint8_t   g_flight_prev_role     = 0xFFu;
static uint8_t   g_flight_prev_host     = 0xFFu;
static uint8_t   g_flight_prev_peers    = 0xFFu;
static uint8_t   g_flight_prev_world    = 0xFFu;
static uint8_t   g_flight_prev_browse   = 0u;
static uint8_t   g_flight_prev_sync     = 0u;
static uint8_t   g_flight_remote_none_ticks = 0u;
static LONGLONG  g_flight_last_lobby_poll_ms;

static atomic_uint      g_scene_repairs;
static atomic_uint      g_pose_repairs;
static atomic_uint      g_cloth_repairs;
static _Atomic uint64_t g_render_wake_state;

static inline uint32_t FlightCurrentTidFast(void)
{
    const uint8_t *teb = (const uint8_t *)NtCurrentTeb();
    uint32_t tid = 0u;
    if (teb != NULL) memcpy(&tid, teb + 0x48u, sizeof(tid));
    return tid;
}

static inline uint64_t FlightNowMsFast(void)
{
    return (uint64_t)GetTickCount64();
}

static inline uint32_t FlightRelMs(uint64_t now_ms)
{
    uint64_t boot = atomic_load_explicit(&g_flight_boot_ms, memory_order_relaxed);
    if (boot == 0ULL) {
        uint64_t expected = 0ULL;
        if (atomic_compare_exchange_strong_explicit(&g_flight_boot_ms, &expected,
                                                    now_ms ? now_ms : 1ULL,
                                                    memory_order_relaxed, memory_order_relaxed)) {
            boot = now_ms ? now_ms : 1ULL;
        } else {
            boot = expected;
        }
    }
    if (now_ms <= boot) return 0u;
    uint64_t diff = now_ms - boot;
    return (diff > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (uint32_t)diff;
}

/* Strictly monotonic 64-bit CAS helper: advances *cell to new_val ONLY while its upper-32-bit
 * generation is < seq (or full 64-bit value < seq for sequence counters). A writer paused at ANY
 * instruction and lapped by 16+ newer events fails the CAS and bails without touching newer data. */
static inline int FlightAdvanceCounterMonotonic(_Atomic uint64_t *cell, uint64_t seq64)
{
    uint64_t cur = atomic_load_explicit(cell, memory_order_acquire);
    for (;;) {
        if (cur >= seq64) return 0;
        if (atomic_compare_exchange_weak_explicit(cell, &cur, seq64,
                                                  memory_order_acq_rel, memory_order_acquire)) {
            return 1;
        }
    }
}

static inline int FlightAdvanceTaggedWordMonotonic(_Atomic uint64_t *cell, uint32_t seq, uint64_t new_val)
{
    uint64_t cur = atomic_load_explicit(cell, memory_order_acquire);
    for (;;) {
        if ((uint32_t)(cur >> 32) >= seq) return 0;
        if (atomic_compare_exchange_weak_explicit(cell, &cur, new_val,
                                                  memory_order_acq_rel, memory_order_acquire)) {
            return 1;
        }
    }
}

static void FlightRecordPublishClaimed(FlightSlot *s, uint32_t seq, uint32_t rel_ms, uint32_t tid,
                                       uint8_t code, uint8_t arg0, uint16_t arg1)
{
    uint64_t seq64 = (uint64_t)seq;
    if (atomic_load_explicit(&s->claim_seq, memory_order_acquire) != seq64) return;
    if (!FlightAdvanceTaggedWordMonotonic(&s->rel_word, seq, (seq64 << 32) | (uint64_t)rel_ms)) return;
    if (!FlightAdvanceTaggedWordMonotonic(&s->tid_word, seq, (seq64 << 32) | (uint64_t)tid)) return;
    if (!FlightAdvanceTaggedWordMonotonic(&s->payload, seq,
                                          (seq64 << 32) | ((uint64_t)arg1 << 16) | ((uint64_t)arg0 << 8) | (uint64_t)code)) {
        return;
    }
    if (atomic_load_explicit(&s->claim_seq, memory_order_acquire) != seq64) return;
    (void)FlightAdvanceCounterMonotonic(&s->stamp_seq, seq64);
}

static void FlightRecordSeqAt(uint32_t seq, uint64_t now_ms, uint8_t code, uint8_t arg0, uint16_t arg1)
{
    if (seq == 0u) return;
    uint32_t rel_ms = FlightRelMs(now_ms);
    uint32_t tid = FlightCurrentTidFast();
    FlightSlot *s = &g_flight_ring[(seq - 1u) & FLIGHT_REC_MASK];
    if (!FlightAdvanceCounterMonotonic(&s->claim_seq, (uint64_t)seq)) return;
    FlightRecordPublishClaimed(s, seq, rel_ms, tid, code, arg0, arg1);
}

static void FlightRecordAt(uint64_t now_ms, uint8_t code, uint8_t arg0, uint16_t arg1)
{
    uint32_t seq = atomic_fetch_add_explicit(&g_flight_seq, 1u, memory_order_relaxed) + 1u;
    if (seq == 0u) seq = atomic_fetch_add_explicit(&g_flight_seq, 1u, memory_order_relaxed) + 1u;
    FlightRecordSeqAt(seq, now_ms, code, arg0, arg1);
}

static inline void FlightRecord(uint8_t code, uint8_t arg0, uint16_t arg1)
{
    FlightRecordAt(FlightNowMsFast(), code, arg0, arg1);
}

/* Record first hit, any action change, or >= 1 s throttled milestone so 10,000/s OOB bone
 * loops never evict phase/lobby/peer transitions from the 16-slot ring buffer. */
static void FlightRecordGuardHit(enum FlightGuardKind gk, uint8_t code, uint8_t action, uint16_t detail)
{
    unsigned idx = (unsigned)gk;
    if (idx >= (unsigned)FR_GK_COUNT) return;
    uint64_t now_ms = FlightNowMsFast();
    uint64_t prev_ms = atomic_load_explicit(&g_flight_last_guard_ms[idx], memory_order_relaxed);
    uint32_t prev_act = atomic_load_explicit(&g_flight_last_guard_act[idx], memory_order_relaxed);
    if (prev_ms != 0ULL && prev_act == (uint32_t)action &&
        now_ms >= prev_ms && (now_ms - prev_ms) < FLIGHT_GUARD_RING_MS) {
        return;
    }
    atomic_store_explicit(&g_flight_last_guard_ms[idx], now_ms ? now_ms : 1ULL, memory_order_relaxed);
    atomic_store_explicit(&g_flight_last_guard_act[idx], (uint32_t)action, memory_order_relaxed);
    FlightRecordAt(now_ms, code, action, detail);
}

static inline void FrBufPutChar(char *buf, size_t cap, size_t *pos, char c)
{
    if (*pos + 1u < cap) {
        buf[(*pos)++] = c;
        buf[*pos] = '\0';
    }
}

static void FrBufPutStr(char *buf, size_t cap, size_t *pos, const char *s)
{
    if (!s) return;
    while (*s != '\0' && *pos + 1u < cap) {
        buf[(*pos)++] = *s++;
    }
    if (cap > 0u) buf[*pos] = '\0';
}

static void FrBufPutU64(char *buf, size_t cap, size_t *pos, uint64_t val)
{
    char rev[24];
    unsigned n = 0u;
    do {
        rev[n++] = (char)('0' + (unsigned)(val % 10ULL));
        val /= 10ULL;
    } while (val != 0ULL && n < sizeof(rev));
    while (n > 0u && *pos + 1u < cap) {
        buf[(*pos)++] = rev[--n];
    }
    if (cap > 0u) buf[*pos] = '\0';
}

static void FrBufPutHex32(char *buf, size_t cap, size_t *pos, uint32_t val)
{
    static const char kHex[] = "0123456789ABCDEF";
    char rev[10];
    unsigned n = 0u;
    do {
        rev[n++] = kHex[val & 0xFu];
        val >>= 4u;
    } while (val != 0u && n < sizeof(rev));
    while (n > 0u && *pos + 1u < cap) {
        buf[(*pos)++] = rev[--n];
    }
    if (cap > 0u) buf[*pos] = '\0';
}

static const char *FlightStateShort(uint32_t st)
{
    switch (st) {
        case HF_STATE_NONE:            return "N";
        case HF_STATE_SPLASH:          return "SP";
        case HF_STATE_TITLE:           return "TL";
        case HF_STATE_SHIP:            return "SH";
        case HF_STATE_MISSION:         return "MN";
        case HF_STATE_PREPARE_SHIP:    return "PS";
        case HF_STATE_PREPARE_MISSION: return "PM";
        default:                       return "U";
    }
}

static const char *FlightRoleShort(uint32_t role)
{
    switch (role) {
        case HF_SESSION_SOLO:   return "S";
        case HF_SESSION_HOST:   return "H";
        case HF_SESSION_JOINER: return "J";
        default:                return "U";
    }
}

static const char *FlightHostShort(uint32_t hk)
{
    switch (hk) {
        case FR_HOST_NONE:     return "N";
        case FR_HOST_SELF:     return "S";
        case FR_HOST_REMOTE:   return "R";
        case FR_HOST_MIGRATED: return "M";
        default:               return "U";
    }
}

static uint8_t FlightExcTagFromCode(DWORD code)
{
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:    return FR_EXC_AV;
        case EXCEPTION_IN_PAGE_ERROR:       return FR_EXC_INPAGE;
        case EXCEPTION_ILLEGAL_INSTRUCTION: return FR_EXC_ILL;
        case EXCEPTION_STACK_OVERFLOW:      return FR_EXC_STKOVF;
        case EXCEPTION_INT_DIVIDE_BY_ZERO:  return FR_EXC_DIV0;
        case 0xC0000374u:                   return FR_EXC_HEAP;
        case 0xC0000409u:                   return FR_EXC_FASTFAIL;
        default:                            return FR_EXC_OTHER;
    }
}

static const char *FlightExcShort(uint8_t tag)
{
    switch (tag) {
        case FR_EXC_AV:       return "AV";
        case FR_EXC_INPAGE:   return "INP";
        case FR_EXC_ILL:      return "ILL";
        case FR_EXC_STKOVF:   return "STK";
        case FR_EXC_DIV0:     return "DIV0";
        case FR_EXC_HEAP:     return "HEAP";
        case FR_EXC_FASTFAIL: return "FF";
        default:              return "EXC";
    }
}

/* Resolve an instruction address to a privacy-safe module-relative tag (+0xRVA in exe, g+0xRVA in game.dll,
 * or 0 when outside both modules — never raw user/system DLL paths or raw heap/ASLR pointers!). */
static void FrBufPutModuleRva(char *buf, size_t cap, size_t *pos, uintptr_t addr)
{
    if (addr != 0u && exeBase != 0u && addr >= exeBase && addr < exeBase + exeSize) {
        FrBufPutStr(buf, cap, pos, "+0x");
        FrBufPutHex32(buf, cap, pos, (uint32_t)(addr - exeBase));
    } else if (addr != 0u && gameBase != 0u && addr >= gameBase && addr < gameBase + gameSize) {
        FrBufPutStr(buf, cap, pos, "g+0x");
        FrBufPutHex32(buf, cap, pos, (uint32_t)(addr - gameBase));
    } else {
        FrBufPutStr(buf, cap, pos, "ext");
    }
}

static void FormatOneFlightSlot(char *out, size_t cap, uint8_t code, uint8_t arg0, uint16_t arg1,
                                uint32_t delta_ms, uint32_t tid, uint32_t g_tid)
{
    size_t p = 0u;
    out[0] = '\0';
    switch (code) {
        case FR_BOOT:
            FrBufPutStr(out, cap, &p, "BT");
            break;
        case FR_LOAD:
            FrBufPutStr(out, cap, &p, "LD(");
            FrBufPutHex32(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_STATE:
            FrBufPutStr(out, cap, &p, "ST(");
            if (arg0 != 0xFFu) {
                FrBufPutStr(out, cap, &p, FlightStateShort(arg0));
                FrBufPutChar(out, cap, &p, '>');
            }
            FrBufPutStr(out, cap, &p, FlightStateShort(arg1));
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_ROLE:
            FrBufPutStr(out, cap, &p, "RL(");
            FrBufPutStr(out, cap, &p, FlightRoleShort(arg0));
            FrBufPutChar(out, cap, &p, '>');
            FrBufPutStr(out, cap, &p, FlightRoleShort(arg1 & 0xFFu));
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_HOST:
            FrBufPutStr(out, cap, &p, "HS(");
            FrBufPutStr(out, cap, &p, FlightHostShort(arg0));
            FrBufPutChar(out, cap, &p, '>');
            FrBufPutStr(out, cap, &p, FlightHostShort(arg1));
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_PEERS:
            FrBufPutStr(out, cap, &p, "PR(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, '>');
            FrBufPutU64(out, cap, &p, arg1);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_WORLD:
            FrBufPutStr(out, cap, &p, "WL(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, '>');
            FrBufPutU64(out, cap, &p, arg1);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_LOBBY:
            FrBufPutStr(out, cap, &p, arg0 == 2u ? "SY(" : "LB(");
            FrBufPutU64(out, cap, &p, arg1);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_DROP:
            FrBufPutStr(out, cap, &p, "DR(");
            FrBufPutHex32(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_SCENE:
            FrBufPutStr(out, cap, &p, "SG(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_POSE:
            FrBufPutStr(out, cap, &p, "PO(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_CLOTH:
            FrBufPutStr(out, cap, &p, "CL(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_BIKESHED:
            FrBufPutStr(out, cap, &p, "BK(");
            FrBufPutChar(out, cap, &p, arg0 == 2u ? 'T' : (arg0 == 3u ? 'X' : 'R'));
            FrBufPutU64(out, cap, &p, arg1);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_RENDER:
            FrBufPutStr(out, cap, &p, "RW(");
            FrBufPutU64(out, cap, &p, arg1);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_QUIT:
            FrBufPutStr(out, cap, &p, "QT(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_STALL:
            FrBufPutStr(out, cap, &p, "FZ(");
            FrBufPutStr(out, cap, &p, FlightStateShort(arg0));
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_TEARDOWN:
            FrBufPutStr(out, cap, &p, "TD(");
            FrBufPutU64(out, cap, &p, arg0);
            FrBufPutChar(out, cap, &p, ')');
            break;
        case FR_FAULT:
            FrBufPutStr(out, cap, &p, "FL(");
            FrBufPutStr(out, cap, &p, FlightExcShort(arg0));
            FrBufPutChar(out, cap, &p, ')');
            break;
        default:
            FrBufPutStr(out, cap, &p, "EV");
            break;
    }
    FrBufPutChar(out, cap, &p, '-');
    FrBufPutU64(out, cap, &p, delta_ms);
    FrBufPutStr(out, cap, &p, "ms");
    if (g_tid == 0u || tid != g_tid) {
        FrBufPutStr(out, cap, &p, "@t");
        FrBufPutU64(out, cap, &p, tid);
    }
}

static void FormatFlightRecorderSummary(char *out, size_t cap, const char *trig,
                                        const char *detail_tag, uintptr_t code_addr, uint32_t extra_ms)
{
    if (!out || cap < 32u) return;
    size_t max_len = cap - 1u;
    if (max_len > FLIGHT_REC_MAX_LINE) max_len = FLIGHT_REC_MAX_LINE;
    out[0] = '\0';
    size_t p = 0u;

    uint64_t now_ms = FlightNowMsFast();
    uint32_t now_rel = FlightRelMs(now_ms);
    uint32_t cur_tid = FlightCurrentTidFast();
    uint32_t g_tid = (uint32_t)InterlockedCompareExchange(&gameThread, 0, 0);
    uint32_t st = (uint32_t)InterlockedCompareExchange(&lastState, 0, 0);
    uint32_t role = atomic_load_explicit(&g_flight_cur_role, memory_order_relaxed);
    uint32_t peers = atomic_load_explicit(&g_flight_cur_peers, memory_order_relaxed);
    uint32_t world = atomic_load_explicit(&g_flight_cur_world, memory_order_relaxed);

    uint32_t sg_hits = atomic_load_explicit(&g_scene_repairs, memory_order_relaxed);
    uint32_t po_hits = atomic_load_explicit(&g_pose_repairs, memory_order_relaxed);
    uint32_t cl_hits = atomic_load_explicit(&g_cloth_repairs, memory_order_relaxed);
    uint32_t bk_hits = (uint32_t)InterlockedCompareExchange(&g_pool_rescues, 0, 0) +
                       (uint32_t)InterlockedCompareExchange(&g_pool_timeouts, 0, 0) +
                       (uint32_t)InterlockedCompareExchange(&g_tm_invalid_calls, 0, 0);
    uint32_t rw_wakes = (uint32_t)(atomic_load_explicit(&g_render_wake_state, memory_order_relaxed) & 0xFFFFFFFFULL);
    uint32_t td_hits = atomic_load_explicit(&g_flight_teardown_hits, memory_order_relaxed) + rw_wakes;
    uint32_t head = atomic_load_explicit(&g_flight_seq, memory_order_acquire);

    FrBufPutStr(out, max_len + 1u, &p, "clean-exit flight_recorder: trig=");
    FrBufPutStr(out, max_len + 1u, &p, trig ? trig : "unknown");
    if (detail_tag || code_addr != 0u || extra_ms != 0u) {
        FrBufPutChar(out, max_len + 1u, &p, '(');
        int need_comma = 0;
        if (detail_tag && detail_tag[0] != '\0') {
            FrBufPutStr(out, max_len + 1u, &p, detail_tag);
            need_comma = 1;
        }
        if (extra_ms != 0u) {
            if (need_comma) FrBufPutChar(out, max_len + 1u, &p, ',');
            FrBufPutU64(out, max_len + 1u, &p, extra_ms);
            FrBufPutStr(out, max_len + 1u, &p, "ms");
            need_comma = 1;
        }
        if (code_addr != 0u) {
            if (need_comma) FrBufPutChar(out, max_len + 1u, &p, ',');
            FrBufPutModuleRva(out, max_len + 1u, &p, code_addr);
        }
        FrBufPutChar(out, max_len + 1u, &p, ')');
    }

    FrBufPutStr(out, max_len + 1u, &p, " ph=");
    FrBufPutStr(out, max_len + 1u, &p, FlightStateShort(st));
    if (world != 0u) {
        FrBufPutChar(out, max_len + 1u, &p, 'w');
        FrBufPutU64(out, max_len + 1u, &p, world);
    }
    FrBufPutChar(out, max_len + 1u, &p, ',');
    FrBufPutStr(out, max_len + 1u, &p, FlightRoleShort(role));
    FrBufPutStr(out, max_len + 1u, &p, ",p");
    FrBufPutU64(out, max_len + 1u, &p, peers);
    FrBufPutStr(out, max_len + 1u, &p, " gt=");
    FrBufPutU64(out, max_len + 1u, &p, g_tid);
    FrBufPutStr(out, max_len + 1u, &p, " t=");
    FrBufPutU64(out, max_len + 1u, &p, cur_tid);
    FrBufPutStr(out, max_len + 1u, &p, " g=");
    if ((sg_hits | po_hits | cl_hits | bk_hits | td_hits) == 0u) {
        FrBufPutChar(out, max_len + 1u, &p, '0');
    } else {
        int g_sep = 0;
        const struct { const char *tag; uint32_t v; } g_items[5] = {
            { "sg", sg_hits }, { "po", po_hits }, { "cl", cl_hits }, { "bk", bk_hits }, { "td", td_hits }
        };
        for (unsigned gi = 0u; gi < 5u; ++gi) {
            if (g_items[gi].v == 0u) continue;
            if (g_sep) FrBufPutChar(out, max_len + 1u, &p, ',');
            FrBufPutStr(out, max_len + 1u, &p, g_items[gi].tag);
            FrBufPutU64(out, max_len + 1u, &p, g_items[gi].v);
            g_sep = 1;
        }
    }
    FrBufPutStr(out, max_len + 1u, &p, " bc=");

    if (head == 0u) {
        FrBufPutStr(out, max_len + 1u, &p, "none");
        return;
    }

    char tokens[FLIGHT_REC_SLOTS][40];
    size_t tok_lens[FLIGHT_REC_SLOTS];
    unsigned count = 0u;
    uint32_t start_seq = (head > FLIGHT_REC_SLOTS) ? (head - FLIGHT_REC_SLOTS + 1u) : 1u;
    for (uint32_t seq = start_seq; seq <= head && count < FLIGHT_REC_SLOTS; ++seq) {
        const FlightSlot *s = &g_flight_ring[(seq - 1u) & FLIGHT_REC_MASK];
        uint64_t seq64 = (uint64_t)seq;
        uint64_t s1 = atomic_load_explicit(&s->stamp_seq, memory_order_acquire);
        if (s1 != seq64) continue;
        uint64_t pay = atomic_load_explicit(&s->payload, memory_order_acquire);
        uint64_t rel_w = atomic_load_explicit(&s->rel_word, memory_order_acquire);
        uint64_t tid_w = atomic_load_explicit(&s->tid_word, memory_order_acquire);
        atomic_thread_fence(memory_order_acq_rel);
        uint64_t s2 = atomic_load_explicit(&s->stamp_seq, memory_order_acquire);
        uint64_t claim = atomic_load_explicit(&s->claim_seq, memory_order_acquire);
        if (s2 != seq64 || claim != seq64 ||
            (uint32_t)(pay >> 32) != seq ||
            (uint32_t)(rel_w >> 32) != seq ||
            (uint32_t)(tid_w >> 32) != seq) {
            continue;
        }

        uint32_t slot_rel = (uint32_t)(rel_w & 0xFFFFFFFFULL);
        uint32_t slot_tid = (uint32_t)(tid_w & 0xFFFFFFFFULL);
        uint32_t delta = (now_rel >= slot_rel) ? (now_rel - slot_rel) : 0u;
        uint8_t code = (uint8_t)(pay & 0xFFULL);
        uint8_t arg0 = (uint8_t)((pay >> 8) & 0xFFULL);
        uint16_t arg1 = (uint16_t)((pay >> 16) & 0xFFFFULL);
        FormatOneFlightSlot(tokens[count], sizeof(tokens[count]), code, arg0, arg1, delta, slot_tid, g_tid);
        tok_lens[count] = strlen(tokens[count]);
        ++count;
        if (seq == UINT32_MAX) break;
    }

    if (count == 0u) {
        FrBufPutStr(out, max_len + 1u, &p, "none");
        return;
    }

    /* Select the longest newest suffix [first .. count-1] that fits completely inside max_len
     * so /crash uploads (220-char line limit) never truncate the most recent transitions! */
    size_t budget = (p < max_len) ? (max_len - p) : 0u;
    unsigned first = count;
    size_t used = 0u;
    while (first > 0u) {
        size_t add = tok_lens[first - 1u] + (first < count ? 1u : 0u);
        if (used + add > budget) break;
        used += add;
        --first;
    }
    if (first == count) {
        FrBufPutStr(out, max_len + 1u, &p, tokens[count - 1u]);
        return;
    }
    for (unsigned i = first; i < count; ++i) {
        if (i > first) FrBufPutChar(out, max_len + 1u, &p, '|');
        FrBufPutStr(out, max_len + 1u, &p, tokens[i]);
    }
}

static BOOL WasShownWindow(HWND window)
{
    LONG count = InterlockedCompareExchange(&shownCount, 0, 0);
    for (LONG i = 0; i < count; i++)
    {
        HWND known = (HWND)InterlockedCompareExchangePointer((PVOID volatile*)&shownWindows[i], NULL, NULL);
        if (known == window) return TRUE;
    }
    return FALSE;
}

static void RememberShownWindow(HWND window)
{
    if (window == NULL || WasShownWindow(window)) return;
    LONG count = InterlockedCompareExchange(&shownCount, 0, 0);
    if (count < 0) return;
    if (count >= MAX_SHOWN_WINDOWS) {
        for (LONG i = 0; i < MAX_SHOWN_WINDOWS; ++i) {
            if (!IsWindow(shownWindows[i])) {
                InterlockedExchangePointer((PVOID volatile*)&shownWindows[i], window);
                return;
            }
        }
        /* An untracked window could later be hidden. Destruction alone can
         * no longer prove shutdown, but explicit quit signals still work. */
        InterlockedExchange(&incompleteWindowHistory, 1);
        return;
    }
    InterlockedExchangePointer((PVOID volatile*)&shownWindows[count], window);
    InterlockedExchange(&shownCount, count + 1);
}

/* Lock-free check safe inside the vectored exception handler: true only when at least one top-level unowned game
 * window was previously shown and every shown HWND has been destroyed by DestroyWindow (!IsWindow). Minimized,
 * hidden (SW_HIDE), and Windows "Not Responding" ghosted windows keep IsWindow == TRUE and never trip this check. */
static BOOL AllShownWindowsDestroyed(void)
{
    if (InterlockedCompareExchange(&incompleteWindowHistory, 0, 0)) return FALSE;
    LONG count = InterlockedCompareExchange(&shownCount, 0, 0);
    if (count <= 0) return FALSE;
    for (LONG i = 0; i < count; i++)
    {
        HWND known = (HWND)InterlockedCompareExchangePointer((PVOID volatile*)&shownWindows[i], NULL, NULL);
        if (known != NULL && IsWindow(known)) return FALSE;
    }
    return TRUE;
}

static BOOL IsCleanExitQuitting(void)
{
    if (atomic_load_explicit(&renderAppDestructorActive, memory_order_relaxed)) return TRUE;
    if (InterlockedCompareExchange64(&quitMs, 0, 0) != 0) return TRUE;
    if (InterlockedCompareExchange64(&wmCloseMs, 0, 0) != 0) return TRUE;
    if (InterlockedCompareExchange(&windowClosed, 0, 0) != 0) return TRUE;
    return AllShownWindowsDestroyed();
}

static inline int IsRenderWaitOrShutdownActive(void)
{
    return atomic_load_explicit(&renderWaitActive, memory_order_relaxed) != 0 ||
           IsCleanExitQuitting();
}

static inline int IsLiveWorkerWakeState(LONG st)
{
    return st == HF_STATE_SHIP || st == HF_STATE_PREPARE_SHIP ||
           st == HF_STATE_PREPARE_MISSION || st == HF_STATE_MISSION;
}

/* ---- Stingray Bikeshed / TaskManager Detours (Build 25480438) --------------------------------------------------- */

static int IsReadableSpan(uintptr_t start, size_t bytes)
{
    return BikeshedIsReadableSpan(start, bytes);
}

static int IsWritableSpan(uintptr_t start, size_t bytes)
{
    if (start < 0x10000u || !bytes || bytes > UINTPTR_MAX - start) return 0;
    DWORD saved_err = GetLastError();
    uintptr_t end = start + bytes;
    int ok = 1;
    while (start < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void*)start, &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) ||
            !(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY |
                             PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) {
            ok = 0;
            break;
        }
        uintptr_t next = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (next <= start) {
            ok = 0;
            break;
        }
        start = next;
    }
    SetLastError(saved_err);
    return ok;
}

/* Per-thread VirtualQuery region cache with NT_TIB current-thread stack fast-path,
 * whole-AllocationBase arena coalescing, and synchronous VM free/protect/unmap
 * epoch + in-flight seqlock invalidation. Eliminates multi-million/sec kernel
 * VmWorkingSetLock contention across 16 Stingray worker threads while failing
 * closed to a stack-local intra-call cache whenever VM hooks are absent, a VM
 * unmap/reprotect is in flight, or teardown begins. */
#define MBI_SPAN_CACHE_SLOTS     64u
#define MBI_SPAN_CACHE_HOT_SLOTS 32u
typedef struct MbiCachedSpan {
    uintptr_t base;
    uintptr_t end;
    DWORD     protect;
} MbiCachedSpan;

typedef struct MbiSpanCache {
    uint64_t      epoch;
    unsigned      count;
    unsigned      next;
    MbiCachedSpan slots[MBI_SPAN_CACHE_SLOTS];
} MbiSpanCache;

enum MbiVmInvKind {
    MBI_INV_FREE       = 0,
    MBI_INV_PROTECT    = 1,
    MBI_INV_UNMAP      = 2,
    MBI_INV_ALLOC      = 3,
    MBI_INV_KIND_COUNT = 4
};

static _Thread_local MbiSpanCache g_tls_mbi_cache;
static _Atomic uint64_t g_mbi_cache_epoch = 1ULL;
static _Atomic uint32_t g_mbi_vm_inflight;
static _Atomic uint64_t g_mbi_vm_inv_by_kind[MBI_INV_KIND_COUNT];
static _Atomic int      g_mbi_tls_cache_enabled;
static volatile LONG    g_mbi_vm_installed;
static volatile LONGLONG g_last_mbi_tick_refresh_ms;
static volatile LONGLONG g_last_mbi_stats_log_ms;
static const char      *g_mbi_vm_backend = "none";

static inline int IsCurrentThreadStackSpan(uintptr_t start, uintptr_t end)
{
    const NT_TIB *tib = (const NT_TIB *)NtCurrentTeb();
    if (!tib) return 0;
    uintptr_t stack_hi = (uintptr_t)tib->StackBase;
    uintptr_t stack_lo = (uintptr_t)tib->StackLimit;
    return stack_lo >= 0x10000u && stack_hi > stack_lo && start >= stack_lo && end <= stack_hi;
}

static inline MbiSpanCache *AcquireMbiCache(MbiSpanCache *local_fallback)
{
    if (atomic_load_explicit(&g_mbi_tls_cache_enabled, memory_order_acquire) &&
        !atomic_load_explicit(&renderAppDestructorActive, memory_order_relaxed) &&
        quitMs == 0 && wmCloseMs == 0 && windowClosed == 0 &&
        atomic_load_explicit(&g_mbi_vm_inflight, memory_order_acquire) == 0u) {
        MbiSpanCache *tls = &g_tls_mbi_cache;
        uint64_t ep = atomic_load_explicit(&g_mbi_cache_epoch, memory_order_acquire);
        if (tls->epoch != ep) {
            tls->count = 0u;
            tls->next  = 0u;
            tls->epoch = ep;
        }
        return tls;
    }
    local_fallback->epoch = 0ULL;
    local_fallback->count = 0u;
    local_fallback->next  = 0u;
    return local_fallback;
}

static int IsSpanValidCached(MbiSpanCache *cache, uintptr_t start, size_t bytes, int need_write)
{
    if (start < 0x10000u || !bytes || bytes > UINTPTR_MAX - start) return 0;
    uintptr_t end = start + bytes;
    if (IsCurrentThreadStackSpan(start, end)) return 1;
    if (!cache) return need_write ? IsWritableSpan(start, bytes) : IsReadableSpan(start, bytes);
    const DWORD mask = need_write
        ? (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)
        : (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
           PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY);
    const int is_tls = (cache->epoch != 0ULL);
    DWORD saved_err = 0;
    int err_saved = 0;
    while (start < end) {
        int hit = 0;
        for (unsigned i = 0; i < cache->count; ++i) {
            if (start >= cache->slots[i].base && start < cache->slots[i].end) {
                if ((cache->slots[i].protect & mask) == 0u) {
                    if (!is_tls) {
                        if (err_saved) SetLastError(saved_err);
                        return 0;
                    }
                    break; /* Re-probe via VirtualQuery in case protection was upgraded in place. */
                }
                start = cache->slots[i].end;
                if (i > 0u) {
                    unsigned p = (i - 1u) >> 1;
                    MbiCachedSpan tmp = cache->slots[p];
                    cache->slots[p] = cache->slots[i];
                    cache->slots[i] = tmp;
                }
                hit = 1;
                break;
            }
        }
        if (hit) continue;
        if (!err_saved) {
            saved_err = GetLastError();
            err_saved = 1;
        }
        uint64_t ep_before = is_tls ? atomic_load_explicit(&g_mbi_cache_epoch, memory_order_acquire) : 0ULL;
        uint32_t inf_before = is_tls ? atomic_load_explicit(&g_mbi_vm_inflight, memory_order_acquire) : 0u;
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void *)start, &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD)) {
            if (is_tls) cache->count = 0u;
            SetLastError(saved_err);
            return 0;
        }
        uintptr_t reg_base = (uintptr_t)mbi.BaseAddress;
        uintptr_t reg_end  = reg_base + mbi.RegionSize;
        if (reg_end <= start) {
            SetLastError(saved_err);
            return 0;
        }
        uintptr_t alloc_base = (uintptr_t)mbi.AllocationBase;
        if (is_tls && alloc_base >= 0x10000u && alloc_base < reg_base) {
            MEMORY_BASIC_INFORMATION mbi_full;
            if (VirtualQuery((const void *)alloc_base, &mbi_full, sizeof(mbi_full)) == sizeof(mbi_full) &&
                mbi_full.State == MEM_COMMIT &&
                mbi_full.Protect == mbi.Protect &&
                (uintptr_t)mbi_full.BaseAddress == alloc_base) {
                uintptr_t full_end = alloc_base + mbi_full.RegionSize;
                if (full_end >= reg_end && full_end > alloc_base) {
                    reg_base = alloc_base;
                    reg_end  = full_end;
                }
            }
        }
        int can_store = 1;
        if (is_tls) {
            uint32_t inf_after = atomic_load_explicit(&g_mbi_vm_inflight, memory_order_acquire);
            uint64_t ep_after  = atomic_load_explicit(&g_mbi_cache_epoch, memory_order_acquire);
            if (inf_before != 0u || inf_after != 0u || ep_before != ep_after || ep_after != cache->epoch) {
                cache->count = 0u;
                can_store = 0;
            }
        }
        if (can_store) {
            int merged = 0;
            for (unsigned j = 0; j < cache->count; ++j) {
                if (cache->slots[j].protect == mbi.Protect &&
                    reg_base <= cache->slots[j].end && reg_end >= cache->slots[j].base) {
                    if (reg_base < cache->slots[j].base) cache->slots[j].base = reg_base;
                    if (reg_end > cache->slots[j].end)   cache->slots[j].end  = reg_end;
                    merged = 1;
                    break;
                }
                if (start >= cache->slots[j].base && start < cache->slots[j].end) {
                    cache->slots[j] = (MbiCachedSpan){ reg_base, reg_end, mbi.Protect };
                    merged = 1;
                    break;
                }
            }
            if (!merged) {
                if (cache->count < MBI_SPAN_CACHE_SLOTS) {
                    cache->slots[cache->count++] = (MbiCachedSpan){ reg_base, reg_end, mbi.Protect };
                } else {
                    unsigned ev = MBI_SPAN_CACHE_HOT_SLOTS +
                                  (cache->next++ & (MBI_SPAN_CACHE_SLOTS - MBI_SPAN_CACHE_HOT_SLOTS - 1u));
                    cache->slots[ev] = (MbiCachedSpan){ reg_base, reg_end, mbi.Protect };
                }
            }
        }
        if ((mbi.Protect & mask) == 0u) {
            SetLastError(saved_err);
            return 0;
        }
        start = reg_end;
    }
    if (err_saved) SetLastError(saved_err);
    return 1;
}

typedef LONG (NTAPI *NtFreeVirtualMemoryFn)(HANDLE, PVOID *, PSIZE_T, ULONG);
typedef LONG (NTAPI *NtProtectVirtualMemoryFn)(HANDLE, PVOID *, PSIZE_T, ULONG, PULONG);
typedef LONG (NTAPI *NtUnmapViewOfSectionFn)(HANDLE, PVOID);
typedef LONG (NTAPI *NtUnmapViewOfSectionExFn)(HANDLE, PVOID, ULONG);
typedef LONG (NTAPI *NtAllocateVirtualMemoryFn)(HANDLE, PVOID *, ULONG_PTR, PSIZE_T, ULONG, ULONG);
typedef LONG (NTAPI *NtAllocateVirtualMemoryExFn)(HANDLE, PVOID *, PSIZE_T, ULONG, ULONG, PVOID, ULONG);
typedef BOOL (WINAPI *Win32VirtualFreeFn)(LPVOID, SIZE_T, DWORD);
typedef BOOL (WINAPI *Win32VirtualFreeExFn)(HANDLE, LPVOID, SIZE_T, DWORD);
typedef BOOL (WINAPI *Win32VirtualProtectFn)(LPVOID, SIZE_T, DWORD, PDWORD);
typedef BOOL (WINAPI *Win32VirtualProtectExFn)(HANDLE, LPVOID, SIZE_T, DWORD, PDWORD);
typedef BOOL (WINAPI *Win32UnmapViewOfFileFn)(LPCVOID);
typedef BOOL (WINAPI *Win32UnmapViewOfFileExFn)(PVOID, ULONG);

static NtFreeVirtualMemoryFn       g_orig_nt_free_vm;
static NtProtectVirtualMemoryFn    g_orig_nt_protect_vm;
static NtUnmapViewOfSectionFn      g_orig_nt_unmap_sec;
static NtUnmapViewOfSectionExFn    g_orig_nt_unmap_sec_ex;
static NtAllocateVirtualMemoryFn   g_orig_nt_alloc_vm;
static NtAllocateVirtualMemoryExFn g_orig_nt_alloc_vm_ex;
static Win32VirtualFreeFn          g_orig_virtual_free;
static Win32VirtualFreeExFn        g_orig_virtual_free_ex;
static Win32VirtualProtectFn       g_orig_virtual_protect;
static Win32VirtualProtectExFn     g_orig_virtual_protect_ex;
static Win32UnmapViewOfFileFn      g_orig_unmap_view;
static Win32UnmapViewOfFileExFn    g_orig_unmap_view_ex;

typedef VOID (NTAPI *NtRtlExitUserProcessFn)(ULONG exit_status);
typedef void (*CleanFastExitSinkFn)(ULONG exit_status);
static NtRtlExitUserProcessFn      g_orig_rtl_exit_user_process;
static CleanFastExitSinkFn         g_test_fast_exit_sink;
static volatile LONG               g_render_close_clean_ok;
static volatile LONG               g_rtl_exit_hook_installed;

static int ShouldBypassPostQuitLdrShutdown(ULONG exit_status)
{
    if (exit_status != 0u) return 0;
    if (!InterlockedCompareExchange(&enabled, 0, 0)) return 0;
    if (InterlockedCompareExchange(&crashPassed, 0, 0) != 0) return 0;
    if (InterlockedCompareExchange(&inplayFaultPending, 0, 0) != 0) return 0;
    if (InterlockedCompareExchange(&g_render_close_clean_ok, 0, 0) == 0) return 0;
    if (InterlockedCompareExchange64(&quitMs, 0, 0) == 0 &&
        InterlockedCompareExchange64(&wmCloseMs, 0, 0) == 0)
        return 0;
    return 1;
}

static VOID NTAPI Detour_RtlExitUserProcess(ULONG exit_status)
{
    if (ShouldBypassPostQuitLdrShutdown(exit_status)) {
        if (stopEvent != NULL) SetEvent(stopEvent);
        if (g_test_fast_exit_sink != NULL) {
            g_test_fast_exit_sink(exit_status);
            return;
        }
        TerminateProcess(GetCurrentProcess(), 0u);
    }
    if (g_orig_rtl_exit_user_process != NULL) {
        g_orig_rtl_exit_user_process(exit_status);
    }
}

static inline void MbiBeginVmInvalidation(enum MbiVmInvKind kind)
{
    atomic_fetch_add_explicit(&g_mbi_vm_inflight, 1u, memory_order_acq_rel);
    atomic_fetch_add_explicit(&g_mbi_cache_epoch, 1ULL, memory_order_acq_rel);
    atomic_fetch_add_explicit(&g_mbi_vm_inv_by_kind[(unsigned)kind & 3u], 1ULL, memory_order_relaxed);
}

static inline void MbiEndVmInvalidation(void)
{
    atomic_fetch_add_explicit(&g_mbi_cache_epoch, 1ULL, memory_order_acq_rel);
    atomic_fetch_sub_explicit(&g_mbi_vm_inflight, 1u, memory_order_acq_rel);
}

static inline int MbiProtectMayRestrictReadWrite(ULONG prot)
{
    const ULONG rw_mask = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (prot & (PAGE_GUARD | PAGE_NOACCESS)) != 0u || (prot & rw_mask) == 0u;
}

static LONG NTAPI Detour_NtFreeVirtualMemory(HANDLE proc, PVOID *base, PSIZE_T size, ULONG free_type)
{
    MbiBeginVmInvalidation(MBI_INV_FREE);
    LONG st = g_orig_nt_free_vm(proc, base, size, free_type);
    MbiEndVmInvalidation();
    return st;
}

static LONG NTAPI Detour_NtProtectVirtualMemory(HANDLE proc, PVOID *base, PSIZE_T size, ULONG new_prot, PULONG old_prot)
{
    if (!MbiProtectMayRestrictReadWrite(new_prot))
        return g_orig_nt_protect_vm(proc, base, size, new_prot, old_prot);
    MbiBeginVmInvalidation(MBI_INV_PROTECT);
    LONG st = g_orig_nt_protect_vm(proc, base, size, new_prot, old_prot);
    MbiEndVmInvalidation();
    return st;
}

static LONG NTAPI Detour_NtUnmapViewOfSection(HANDLE proc, PVOID base)
{
    MbiBeginVmInvalidation(MBI_INV_UNMAP);
    LONG st = g_orig_nt_unmap_sec(proc, base);
    MbiEndVmInvalidation();
    return st;
}

static LONG NTAPI Detour_NtUnmapViewOfSectionEx(HANDLE proc, PVOID base, ULONG flags)
{
    MbiBeginVmInvalidation(MBI_INV_UNMAP);
    LONG st = g_orig_nt_unmap_sec_ex(proc, base, flags);
    MbiEndVmInvalidation();
    return st;
}

static LONG NTAPI Detour_NtAllocateVirtualMemory(HANDLE proc, PVOID *base, ULONG_PTR zero_bits,
                                                 PSIZE_T size, ULONG alloc_type, ULONG prot)
{
    if ((alloc_type & MEM_COMMIT) == 0u || !MbiProtectMayRestrictReadWrite(prot))
        return g_orig_nt_alloc_vm(proc, base, zero_bits, size, alloc_type, prot);
    MbiBeginVmInvalidation(MBI_INV_ALLOC);
    LONG st = g_orig_nt_alloc_vm(proc, base, zero_bits, size, alloc_type, prot);
    MbiEndVmInvalidation();
    return st;
}

static LONG NTAPI Detour_NtAllocateVirtualMemoryEx(HANDLE proc, PVOID *base, PSIZE_T size,
                                                   ULONG alloc_type, ULONG prot, PVOID ext, ULONG ext_cnt)
{
    if ((alloc_type & MEM_COMMIT) == 0u || !MbiProtectMayRestrictReadWrite(prot))
        return g_orig_nt_alloc_vm_ex(proc, base, size, alloc_type, prot, ext, ext_cnt);
    MbiBeginVmInvalidation(MBI_INV_ALLOC);
    LONG st = g_orig_nt_alloc_vm_ex(proc, base, size, alloc_type, prot, ext, ext_cnt);
    MbiEndVmInvalidation();
    return st;
}

static BOOL WINAPI Detour_VirtualFree(LPVOID addr, SIZE_T size, DWORD free_type)
{
    MbiBeginVmInvalidation(MBI_INV_FREE);
    BOOL ok = g_orig_virtual_free(addr, size, free_type);
    MbiEndVmInvalidation();
    return ok;
}

static BOOL WINAPI Detour_VirtualFreeEx(HANDLE proc, LPVOID addr, SIZE_T size, DWORD free_type)
{
    MbiBeginVmInvalidation(MBI_INV_FREE);
    BOOL ok = g_orig_virtual_free_ex(proc, addr, size, free_type);
    MbiEndVmInvalidation();
    return ok;
}

static BOOL WINAPI Detour_VirtualProtect(LPVOID addr, SIZE_T size, DWORD new_prot, PDWORD old_prot)
{
    if (!MbiProtectMayRestrictReadWrite(new_prot))
        return g_orig_virtual_protect(addr, size, new_prot, old_prot);
    MbiBeginVmInvalidation(MBI_INV_PROTECT);
    BOOL ok = g_orig_virtual_protect(addr, size, new_prot, old_prot);
    MbiEndVmInvalidation();
    return ok;
}

static BOOL WINAPI Detour_VirtualProtectEx(HANDLE proc, LPVOID addr, SIZE_T size, DWORD new_prot, PDWORD old_prot)
{
    if (!MbiProtectMayRestrictReadWrite(new_prot))
        return g_orig_virtual_protect_ex(proc, addr, size, new_prot, old_prot);
    MbiBeginVmInvalidation(MBI_INV_PROTECT);
    BOOL ok = g_orig_virtual_protect_ex(proc, addr, size, new_prot, old_prot);
    MbiEndVmInvalidation();
    return ok;
}

static BOOL WINAPI Detour_UnmapViewOfFile(LPCVOID addr)
{
    MbiBeginVmInvalidation(MBI_INV_UNMAP);
    BOOL ok = g_orig_unmap_view(addr);
    MbiEndVmInvalidation();
    return ok;
}

static BOOL WINAPI Detour_UnmapViewOfFileEx(PVOID addr, ULONG flags)
{
    MbiBeginVmInvalidation(MBI_INV_UNMAP);
    BOOL ok = g_orig_unmap_view_ex(addr, flags);
    MbiEndVmInvalidation();
    return ok;
}

typedef struct VmHookSpec {
    const char *name;
    int         required;
    void       *detour;
    void      **orig;
} VmHookSpec;

static int TryInstallVmHookGroup(const HfApi *hf, HfMod *mod, HMODULE primary, HMODULE secondary,
                                 const VmHookSpec *specs, size_t spec_count, size_t *out_installed)
{
    uintptr_t hooked_targets[8];
    size_t hooked = 0u;
    for (size_t i = 0u; i < spec_count; ++i) {
        uintptr_t target = primary ? (uintptr_t)GetProcAddress(primary, specs[i].name) : 0u;
        if (!target && secondary) target = (uintptr_t)GetProcAddress(secondary, specs[i].name);
        if (!target) {
            if (!specs[i].required) continue;
            while (hooked) (void)hf->unhook(mod, hooked_targets[--hooked]);
            return 0;
        }
        int dup = 0;
        for (size_t j = 0u; j < hooked; ++j) {
            if (hooked_targets[j] == target) { dup = 1; break; }
        }
        if (dup) continue;
        if (hooked >= ARRAYSIZE(hooked_targets) ||
            hf->hook(mod, target, specs[i].detour, specs[i].orig) != 0) {
            while (hooked) (void)hf->unhook(mod, hooked_targets[--hooked]);
            return 0;
        }
        hooked_targets[hooked++] = target;
    }
    if (out_installed) *out_installed = hooked;
    return hooked > 0u;
}

static void InstallCleanProcessExitHook(const HfApi *hf, HfMod *mod)
{
    if (!hf || !mod || !hf->hook || !hf->module_base) return;
    if (InterlockedCompareExchange(&g_rtl_exit_hook_installed, -1, 0) != 0) return;

    size_t mod_size = 0u;
    HMODULE h_ntdll = (HMODULE)hf->module_base("ntdll.dll", &mod_size);
    uintptr_t target = h_ntdll ? (uintptr_t)GetProcAddress(h_ntdll, "RtlExitUserProcess") : 0u;
    if (target != 0u &&
        hf->hook(mod, target, (void *)(uintptr_t)Detour_RtlExitUserProcess,
                 (void **)(void *)&g_orig_rtl_exit_user_process) == 0) {
        InterlockedExchange(&g_rtl_exit_hook_installed, 1);
        return;
    }

    HMODULE h_k32 = (HMODULE)hf->module_base("kernel32.dll", &mod_size);
    target = h_k32 ? (uintptr_t)GetProcAddress(h_k32, "ExitProcess") : 0u;
    if (target != 0u &&
        hf->hook(mod, target, (void *)(uintptr_t)Detour_RtlExitUserProcess,
                 (void **)(void *)&g_orig_rtl_exit_user_process) == 0) {
        InterlockedExchange(&g_rtl_exit_hook_installed, 1);
        return;
    }

    InterlockedExchange(&g_rtl_exit_hook_installed, 0);
}

static void InstallMbiVmInvalidationHooks(const HfApi *hf, HfMod *mod)
{
    if (!hf || !mod || hf->version < 20u ||
        hf->size < offsetof(HfApi, unhook) + sizeof(hf->unhook) ||
        !hf->hook || !hf->unhook || !hf->module_base) return;
    if (InterlockedCompareExchange(&g_mbi_vm_installed, -1, 0) != 0) return;

    static const VmHookSpec kNtSpecs[] = {
        { "NtFreeVirtualMemory",       1, (void *)(uintptr_t)Detour_NtFreeVirtualMemory,       (void **)(void *)&g_orig_nt_free_vm },
        { "NtProtectVirtualMemory",    1, (void *)(uintptr_t)Detour_NtProtectVirtualMemory,    (void **)(void *)&g_orig_nt_protect_vm },
        { "NtUnmapViewOfSection",      1, (void *)(uintptr_t)Detour_NtUnmapViewOfSection,      (void **)(void *)&g_orig_nt_unmap_sec },
        { "NtUnmapViewOfSectionEx",    0, (void *)(uintptr_t)Detour_NtUnmapViewOfSectionEx,    (void **)(void *)&g_orig_nt_unmap_sec_ex },
        { "NtAllocateVirtualMemory",   1, (void *)(uintptr_t)Detour_NtAllocateVirtualMemory,   (void **)(void *)&g_orig_nt_alloc_vm },
        { "NtAllocateVirtualMemoryEx", 0, (void *)(uintptr_t)Detour_NtAllocateVirtualMemoryEx, (void **)(void *)&g_orig_nt_alloc_vm_ex }
    };
    static const VmHookSpec kWin32Specs[] = {
        { "VirtualFree",       1, (void *)(uintptr_t)Detour_VirtualFree,       (void **)(void *)&g_orig_virtual_free },
        { "VirtualFreeEx",     1, (void *)(uintptr_t)Detour_VirtualFreeEx,     (void **)(void *)&g_orig_virtual_free_ex },
        { "VirtualProtect",    1, (void *)(uintptr_t)Detour_VirtualProtect,    (void **)(void *)&g_orig_virtual_protect },
        { "VirtualProtectEx",  1, (void *)(uintptr_t)Detour_VirtualProtectEx,  (void **)(void *)&g_orig_virtual_protect_ex },
        { "UnmapViewOfFile",   1, (void *)(uintptr_t)Detour_UnmapViewOfFile,   (void **)(void *)&g_orig_unmap_view },
        { "UnmapViewOfFileEx", 0, (void *)(uintptr_t)Detour_UnmapViewOfFileEx, (void **)(void *)&g_orig_unmap_view_ex }
    };

    size_t ntdll_size = 0u, kb_size = 0u, k32_size = 0u, installed = 0u;
    HMODULE h_ntdll = (HMODULE)hf->module_base("ntdll.dll", &ntdll_size);
    HMODULE h_kb    = (HMODULE)hf->module_base("kernelbase.dll", &kb_size);
    HMODULE h_k32   = (HMODULE)hf->module_base("kernel32.dll", &k32_size);
    const char *backend = "none";

    if (h_ntdll && TryInstallVmHookGroup(hf, mod, h_ntdll, NULL, kNtSpecs, ARRAYSIZE(kNtSpecs), &installed)) {
        backend = "ntdll";
    } else if ((h_kb || h_k32) &&
               TryInstallVmHookGroup(hf, mod, h_kb, h_k32, kWin32Specs, ARRAYSIZE(kWin32Specs), &installed)) {
        backend = h_kb ? "kernelbase" : "kernel32";
    }

    if (installed > 0u) {
        g_mbi_vm_backend = backend;
        atomic_fetch_add_explicit(&g_mbi_cache_epoch, 1ULL, memory_order_acq_rel);
        atomic_store_explicit(&g_mbi_tls_cache_enabled, 1, memory_order_release);
        InterlockedExchange(&g_mbi_vm_installed, 1);
        char msg[160];
        snprintf(msg, sizeof(msg), "MBI_VM_CACHE: installed=1 backend=%s hooks=%u slots=%u",
                 backend, (unsigned)installed, (unsigned)MBI_SPAN_CACHE_SLOTS);
        LogBoth(msg);
        return;
    }

    g_mbi_vm_backend = "none";
    atomic_store_explicit(&g_mbi_tls_cache_enabled, 0, memory_order_release);
    InterlockedExchange(&g_mbi_vm_installed, 0);
    if (h_ntdll || h_kb || h_k32) {
        LogBoth("MBI_VM_CACHE: installed=0 backend=none fallback=intra_call_stack_cache");
    }
}

static inline int IsReadableSpanCached(MbiSpanCache *cache, uintptr_t start, size_t bytes)
{
    return IsSpanValidCached(cache, start, bytes, 0);
}

static inline int IsWritableSpanCached(MbiSpanCache *cache, uintptr_t start, size_t bytes)
{
    return IsSpanValidCached(cache, start, bytes, 1);
}

/* Identity hint for engine hook paths only, where the native call is about to
 * use the same manager. Nothing is woken without ReadVerifiedActiveShed. */
static inline void* ReadTaskManagerForShed(const void* shed)
{
    uintptr_t cell = g_tm_singleton_addr;
    if (cell == 0u || shed == NULL) return NULL;
    void* tm = *(void* volatile const*)cell;
    if (tm == NULL) return NULL;
    if (*(void* volatile const*)((uintptr_t)tm + 0xF8u) != shed) return NULL;
    return tm;
}

/* The low 23 bits of the cache-line head are a one-based slot. Head
 * values are only hints. ExecuteOne still owns the actual atomic pop. */
static const uint8_t kSafeDrainChannels[4] = {10u,0u,1u,2u};

static int ReadyChannelHasWork(const void *shed, uint8_t channel, uint32_t cap)
{
    if (!shed || !IsReadableSpan((uintptr_t)shed, 0x150u)) return 0;
    uintptr_t heads=*(const uintptr_t*)((uintptr_t)shed+0x140u);
    uintptr_t end=*(const uintptr_t*)((uintptr_t)shed+0x148u);
    uintptr_t offset=(uintptr_t)channel<<6;
    if (!heads || end<=heads || end-heads<offset+sizeof(uint32_t) ||
        !IsReadableSpan(heads+offset, sizeof(uint32_t))) return 0;
    uint32_t slot=*(volatile const uint32_t*)(heads+offset) & BIKESHED_TASK_INDEX_MASK;
    return slot && slot<=cap;
}

/* Copy and verify the singleton -> tm -> shed -> ready_heads chain via
 * ReadProcessMemory so concurrent teardown unmapping never faults. */
static int ReadVerifiedActiveShed(void *expected_tm, void **out_shed, uint32_t *out_cap, uint32_t *out_free_slot)
{
    if (!expected_tm || !g_tm_singleton_addr) return 0;
    DWORD saved_err = GetLastError();
    HANDLE proc = GetCurrentProcess();
    uintptr_t singleton_tm = 0, check_tm = 0, shed = 0, check_shed = 0;
    int32_t active = 0;
    uintptr_t header[0x170u / sizeof(uintptr_t)];
    uint32_t cap = 0;
    if (!ReadProcessMemory(proc, (const void *)g_tm_singleton_addr, &singleton_tm, sizeof(singleton_tm), NULL) ||
        singleton_tm != (uintptr_t)expected_tm ||
        !ReadProcessMemory(proc, (const void *)(singleton_tm + 0xF4u), &active, sizeof(active), NULL) ||
        active <= 0 ||
        !ReadProcessMemory(proc, (const void *)(singleton_tm + 0xF8u), &shed, sizeof(shed), NULL) ||
        !shed ||
        !ReadProcessMemory(proc, (const void *)shed, header, sizeof(header), NULL) ||
        !BikeshedValidateAndGetMaxTasks(header, &cap, NULL)) {
        SetLastError(saved_err);
        return 0;
    }
    uintptr_t heads = header[0x140u / sizeof(uintptr_t)];
    uintptr_t end   = header[0x148u / sizeof(uintptr_t)];
    int has_work = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uintptr_t off = (uintptr_t)kSafeDrainChannels[i] << 6;
        uint32_t raw_head = 0;
        if (!heads || end <= heads || end - heads < off + sizeof(uint32_t) ||
            !ReadProcessMemory(proc, (const void *)(heads + off), &raw_head, sizeof(raw_head), NULL)) {
            SetLastError(saved_err);
            return 0;
        }
        uint32_t slot = raw_head & BIKESHED_TASK_INDEX_MASK;
        if (slot && slot <= cap) {
            has_work = 1;
            break;
        }
    }
    if (!has_work ||
        !ReadProcessMemory(proc, (const void *)g_tm_singleton_addr, &check_tm, sizeof(check_tm), NULL) ||
        check_tm != singleton_tm ||
        !ReadProcessMemory(proc, (const void *)(singleton_tm + 0xF8u), &check_shed, sizeof(check_shed), NULL) ||
        check_shed != shed ||
        !ReadProcessMemory(proc, (const void *)(singleton_tm + 0xF4u), &active, sizeof(active), NULL) ||
        active <= 0) {
        SetLastError(saved_err);
        return 0;
    }
    if (out_shed) *out_shed = (void *)shed;
    if (out_cap)  *out_cap  = cap;
    if (out_free_slot) *out_free_slot = (uint32_t)header[0x40u / sizeof(uintptr_t)] & BIKESHED_TASK_INDEX_MASK;
    SetLastError(saved_err);
    return 1;
}

/* High 32 bits: render wait generation (odd = active RenderWait, even = idle);
 * low 32 bits: reserved wakes for that generation. Atomic 64-bit CAS prevents
 * delayed refunds from an earlier generation ever decrementing a newer wait. */
static _Atomic(void*) g_render_device; /* identity only, never dereferenced */

/* A failed allocation is not the only way to strand runnable work.
 * A thread can already be polling completion when the final task is
 * readied. Only inside an engine call, on the matching active manager,
 * give its own workers a bounded nudge. Never execute a job from a wait
 * predicate or the watchdog, signal a fence, or manufacture completion.
 * Cheap checks run first: engine hooks call this on hot paths. The render
 * poll passes its manager, wait generation and device, and reads the shed
 * only through ReadVerifiedActiveShed copies. */
static int WakeStalledWorkers(void *shed, uint32_t cap, int shutdown_poll,
                              void *expected_tm, uint32_t expected_gen, void *expected_device)
{
    int render_wait_or_shutdown = IsRenderWaitOrShutdownActive();
    if (!g_fn_wake_workers || !g_tm_singleton_addr || !shed ||
        (shutdown_poll ? !render_wait_or_shutdown :
         (render_wait_or_shutdown || !IsLiveWorkerWakeState(lastState)))) return 0;
    LONGLONG now=(LONGLONG)GetTickCount64(), last=lastTickMs, previous=g_last_pressure_wake;
    if (now-previous<50) return 0;
    int main_ticking = (!last || now-last<250) && !g_pool_waiters;
    /* An engine hook caller's shed is in use by the native call. */
    if (!shutdown_poll && main_ticking &&
        (*(volatile const uint32_t*)((uintptr_t)shed+0x40u)&BIKESHED_TASK_INDEX_MASK)) return 0;
    if (expected_tm && !shutdown_poll) {
        LONGLONG prev_probe = g_last_pressure_probe;
        if (prev_probe && now - prev_probe < 10) return 0;
        g_last_pressure_probe = now;
        InterlockedIncrement(&g_pressure_probes);
    }
    void *tm = expected_tm ? expected_tm : ReadTaskManagerForShed(shed);
    if (!tm) return 0;
    void *verified_shed = NULL;
    uint32_t verified_cap = 0, free_slot = 0;
    if (!ReadVerifiedActiveShed(tm, &verified_shed, &verified_cap, &free_slot) ||
        verified_shed != shed || verified_cap != cap) return 0;
    if (main_ticking && free_slot) return 0;
    if (InterlockedCompareExchange64(&g_last_pressure_wake,now,previous)!=previous) return 0;
    if (!ReadVerifiedActiveShed(tm, &verified_shed, &verified_cap, NULL) || verified_shed != shed) return 0;
    if (expected_gen && ((uint32_t)(atomic_load(&g_render_wake_state) >> 32) != expected_gen ||
                         g_render_device != expected_device)) return 0;
    DWORD error=GetLastError();
    unsigned int csr=_mm_getcsr();
    g_fn_wake_workers(tm);
    InterlockedIncrement(&g_pressure_wakes);
    _mm_setcsr(csr);
    SetLastError(error);
    return 1;
}

/* +5B546B passes SceneGraph + 0x10. TransformNode reads the 0x30-byte prefix;
 * TransformBatch (+596F80) also reads +0x40/+0x48 (dirty BitArray) and clears
 * it on exit (+1A4370) even when count == 0. */
#define SCENE_NODE_LIMIT        4096u
#define SCENE_MATRIX_BYTES      64u
#define SCENE_MAX_ANCESTRY_HOPS 128u
#define SCENE_MAX_DIRTY_BITS    65536u
typedef struct SceneEntry { uint16_t type, parent; } SceneEntry;
typedef struct SceneGraphCore {
    uint32_t count, pad;
    uintptr_t linked, local, world, previous;
    const SceneEntry *topology;
} SceneGraphCore;
typedef struct SceneBitArray {
    uint32_t *words;
    uint32_t  num_bits, pad0C;
    uintptr_t allocator;
} SceneBitArray;
typedef struct SceneGraphBatchCore {
    SceneGraphCore base;
    uintptr_t      extra30, extra38;
    uint32_t      *dirty_words;
    uint32_t       dirty_num_bits, dirty_pad;
} SceneGraphBatchCore;
typedef struct SceneBlendPose {
    uint32_t  count, pad;
    uintptr_t quats;
    uintptr_t trans;
    uintptr_t scales;
} SceneBlendPose;
HF_ASSERT_SIZE(SceneEntry, 4);
HF_ASSERT_OFFSET(SceneGraphCore, linked, 0x08);
HF_ASSERT_OFFSET(SceneGraphCore, local, 0x10);
HF_ASSERT_OFFSET(SceneGraphCore, topology, 0x28);
HF_ASSERT_SIZE(SceneGraphCore, 0x30);
HF_ASSERT_SIZE(SceneBitArray, 0x18);
HF_ASSERT_OFFSET(SceneGraphBatchCore, dirty_words, 0x40);
HF_ASSERT_OFFSET(SceneGraphBatchCore, dirty_num_bits, 0x48);
HF_ASSERT_SIZE(SceneGraphBatchCore, 0x50);
HF_ASSERT_SIZE(SceneBlendPose, 0x20);
typedef float *(__fastcall *SceneTransformFn)(float*, const void*, uint32_t, const int32_t*, const void*);
typedef void (__fastcall *SceneBatchFn)(void*, const void*, const SceneEntry*, float*, void*);
static SceneTransformFn g_orig_scene_transform;
static SceneBatchFn g_orig_scene_batch;

#define UNIT_VTABLE_RVA       0x1676D80u
#define UNIT_INLINE_SG_OFFSET 0x70u
#define UNIT_WORLD_OFFSET     0x88u
#define UNIT_PARENT_OFFSET    0x1D0u

/* Workers publish a single coherent sample. Leave formatting, file IO and
 * host callbacks to Tick, even for a swarm of identical broken links. */
enum SceneRepair { SCENE_IDENTITY = 1, SCENE_INTERNAL, SCENE_EXTERNAL, SCENE_DETACH, SCENE_UNKNOWN };
static _Atomic uint64_t g_scene_sample;
_Static_assert(ATOMIC_LLONG_LOCK_FREE == 2 && ATOMIC_INT_LOCK_FREE == 2, "worker diagnostics require lock-free atomics");

static void NoteSceneRepair(uint32_t node, uint16_t parent, enum SceneRepair action)
{
    unsigned n = atomic_fetch_add_explicit(&g_scene_repairs, 1, memory_order_relaxed) + 1;
    if (n <= 8 || !(n & (n - 1)))
        atomic_store(&g_scene_sample, ((uint64_t)node << 32) | ((uint32_t)action << 16) | parent);
    FlightRecordGuardHit(FR_GK_SCENE, FR_SCENE, (uint8_t)action, (uint16_t)(node > 0xFFFFu ? 0xFFFFu : node));
}

static void LogSceneRepair(void)
{
    if (!atomic_load_explicit(&g_scene_sample, memory_order_relaxed)) return;
    uint64_t sample = atomic_exchange(&g_scene_sample, 0);
    if (!sample) return;
    static const char *const actions[] = {
        "", "invalid_input_identity", "internal_to_local", "external_to_parent_root",
        "external_to_local", "unknown_to_local"
    };
    char msg[160];
    snprintf(msg, sizeof(msg), "SCENEGRAPH_BOUNDS_GUARD: total=%u node=%u parent=0x%04X action=%s",
             atomic_load(&g_scene_repairs), (unsigned)(sample >> 32), (unsigned)(sample & 0xffffu),
             actions[(sample >> 16) & 0xffffu]);
    LogBoth(msg);
}

/* Require a verified inline Unit + matching parent Unit (vtable +0x1676D80,
 * parent->world == linked) to authorize indexed external attachments > 0.
 * Check the Unit vtable FIRST so a confirmed Unit with an inaccessible/split
 * +0x1D0 parent field detaches locally (0u) rather than falling through.
 * Unverified/non-Unit graphs lack a proven allocation bound beyond root matrix
 * 0 (1u when a single matrix span is readable), so stale indices > 0 clamp to
 * parent root 0 instead of reading adjacent memory on the same page. */
static uint32_t ResolveExternalNodeLimit(MbiSpanCache *cache, const void *core_addr, uintptr_t linked)
{
    if (!linked) return 0u;
    if (exeBase && core_addr && (uintptr_t)core_addr >= 0x10000u + UNIT_INLINE_SG_OFFSET) {
        uintptr_t unit = (uintptr_t)core_addr - UNIT_INLINE_SG_OFFSET;
        uintptr_t vtable = exeBase + UNIT_VTABLE_RVA;
        if (IsReadableSpanCached(cache, unit, sizeof(uintptr_t)) && *(const uintptr_t *)unit == vtable) {
            if (!IsReadableSpanCached(cache, unit, UNIT_PARENT_OFFSET + sizeof(uintptr_t))) return 0u;
            uintptr_t parent = *(const uintptr_t *)(unit + UNIT_PARENT_OFFSET);
            if (!IsReadableSpanCached(cache, parent, UNIT_WORLD_OFFSET + sizeof(uintptr_t)) ||
                *(const uintptr_t *)parent != vtable ||
                *(const uintptr_t *)(parent + UNIT_WORLD_OFFSET) != linked) return 0u;
            uint32_t parent_nodes = *(const uint32_t *)(parent + UNIT_INLINE_SG_OFFSET);
            return (parent_nodes > 0u && parent_nodes <= SCENE_NODE_LIMIT) ? parent_nodes : 0u;
        }
    }
    return IsReadableSpanCached(cache, linked, SCENE_MATRIX_BYTES) ? 1u : 0u;
}

/* Walk an internal type==1 chain for up to max_hops edges, rejecting OOB
 * indices, cycles (via tortoise-hare + start revisit), >max_hops chains,
 * and unknown terminal types. O(1) stack space. */
static int SceneInternalChainSafe(const SceneEntry *topo, uint32_t count, uint32_t start,
                                  uint32_t first_parent, unsigned max_hops)
{
    if (!max_hops || first_parent >= count || first_parent == start) return 0;
    uint32_t cur = first_parent;
    int advance_slow = 0;
    uint32_t slow = start;
    for (unsigned hops = 1; hops <= max_hops; ++hops) {
        if (cur >= count || cur == start) return 0;
        SceneEntry entry = topo[cur];
        if (entry.type != 1) return entry.type <= 2;
        if (hops == max_hops || entry.parent >= count || entry.parent == cur) return 0;
        cur = entry.parent;
        if (advance_slow) {
            SceneEntry se = topo[slow];
            if (se.type == 1 && se.parent < count) slow = se.parent;
        }
        advance_slow = !advance_slow;
        if (cur == slow) return 0;
    }
    return 0;
}

static int SceneBlendIndexValid(MbiSpanCache *cache, const SceneBlendPose *bp, int has_bp, int32_t idx)
{
    if (idx == 0 || idx == -1) return 1;
    if (!has_bp || idx < 0) return 0;
    uint32_t u = (uint32_t)idx;
    if (bp->count == 0u || bp->count > SCENE_NODE_LIMIT || u >= bp->count) return 0;
    size_t need = (size_t)u + 1u;
    return bp->quats != 0u && bp->trans != 0u && bp->scales != 0u &&
           IsReadableSpanCached(cache, bp->quats, need * 16u) &&
           IsReadableSpanCached(cache, bp->trans, need * 12u) &&
           IsReadableSpanCached(cache, bp->scales, need * 12u);
}

typedef struct SceneNodeScratch {
    _Alignas(16) uint8_t local_sg[0x60];
    SceneEntry topo[SCENE_NODE_LIMIT];
    int32_t remap[SCENE_NODE_LIMIT];
    SceneBlendPose bp;
    const void *orig_core;
    const void *blend; /* &bp when the caller's pose header was readable, else NULL */
    struct SceneNodeScratch *prev;
    uint32_t count;
    int busy;
} SceneNodeScratch;

static _Thread_local SceneNodeScratch g_tls_node_scratch;
static _Thread_local SceneNodeScratch *g_tls_active_scratch;
static _Thread_local SceneEntry g_tls_batch_topo[SCENE_NODE_LIMIT];
static _Thread_local uint8_t    g_tls_batch_depth[SCENE_NODE_LIMIT];
static _Thread_local int g_tls_batch_busy;

static float *__fastcall Detour_SceneGraph_TransformNode(float *out, const void *core, uint32_t node,
                                                          const int32_t *remap, const void *blend)
{
    /* Fast O(1) pass-through for native recursion (+5B36AB) on active TLS or nested heap snapshots. */
    const void *owner_core = core;
    for (SceneNodeScratch *act = g_tls_active_scratch; act != NULL; act = act->prev) {
        if (core == (const void *)act->local_sg) {
            if (remap == act->remap && blend == act->blend) {
                if (!out || node >= act->count) return out;
                return g_orig_scene_transform(out, core, node, remap, blend);
            }
            owner_core = act->orig_core;
            break;
        }
    }

    DWORD error = GetLastError();
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!out || !IsWritableSpanCached(cache, (uintptr_t)out, SCENE_MATRIX_BYTES)) {
        SetLastError(error);
        NoteSceneRepair(node, 0, SCENE_IDENTITY);
        return out;
    }
    if (!core || !remap || !IsReadableSpanCached(cache, (uintptr_t)core, sizeof(SceneGraphCore))) {
        static const float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        memcpy(out, identity, sizeof(identity));
        SetLastError(error);
        NoteSceneRepair(node, 0, SCENE_IDENTITY);
        return out;
    }

    SceneGraphCore snap;
    memcpy(&snap, core, sizeof(snap));
    uint32_t count = snap.count;
    if (!count || count > SCENE_NODE_LIMIT || node >= count || !snap.local || !snap.topology ||
        !IsReadableSpanCached(cache, (uintptr_t)snap.topology, (size_t)count * sizeof(SceneEntry)) ||
        !IsReadableSpanCached(cache, (uintptr_t)remap, (size_t)count * sizeof(int32_t)) ||
        !IsReadableSpanCached(cache, snap.local, (size_t)count * SCENE_MATRIX_BYTES)) {
        static const float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        memcpy(out, identity, sizeof(identity));
        SetLastError(error);
        NoteSceneRepair(node, 0, SCENE_IDENTITY);
        return out;
    }

    SceneNodeScratch *scratch = NULL;
    int heap_owned = 0;
    if (!g_tls_node_scratch.busy) {
        scratch = &g_tls_node_scratch;
        scratch->busy = 1;
    } else {
        scratch = (SceneNodeScratch *)HeapAlloc(GetProcessHeap(), 0, sizeof(SceneNodeScratch));
        if (!scratch) {
            static const float identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
            memcpy(out, identity, sizeof(identity));
            SetLastError(error);
            NoteSceneRepair(node, 0, SCENE_IDENTITY);
            return out;
        }
        scratch->busy = 1;
        heap_owned = 1;
    }

    /* Snapshot topology and remap once so concurrent worker mutations cannot
     * invalidate our bounds/depth/cycle/blend proof before recursion finishes. */
    memcpy(scratch->topo, snap.topology, (size_t)count * sizeof(SceneEntry));
    memcpy(scratch->remap, remap, (size_t)count * sizeof(int32_t));
    scratch->count = count;
    scratch->orig_core = owner_core;
    /* +5B3170 reads only blend+0x08/+0x10/+0x18. Native gets the private copy. */
    int has_bp = blend && IsReadableSpanCached(cache, (uintptr_t)blend, sizeof(SceneBlendPose));
    if (has_bp) memcpy(&scratch->bp, blend, sizeof(scratch->bp));
    else memset(&scratch->bp, 0, sizeof(scratch->bp));
    scratch->blend = has_bp ? (const void *)&scratch->bp : NULL;

    uint32_t cur = node;
    for (unsigned hops = 0; hops <= SCENE_MAX_ANCESTRY_HOPS; ++hops) {
        int32_t r_idx = scratch->remap[cur];
        if (!SceneBlendIndexValid(cache, &scratch->bp, has_bp, r_idx)) {
            scratch->remap[cur] = -1;
            NoteSceneRepair(cur, (uint16_t)(uint32_t)r_idx, SCENE_INTERNAL);
        }
        SceneEntry e = scratch->topo[cur];
        if (e.type == 0) {
            break;
        } else if (e.type == 2) {
            uint32_t limit = ResolveExternalNodeLimit(cache, owner_core, snap.linked);
            if (e.parent < limit &&
                IsReadableSpanCached(cache, snap.linked, (e.parent + 1u) * SCENE_MATRIX_BYTES)) {
                break;
            }
            int root_ok = limit > 0u && IsReadableSpanCached(cache, snap.linked, SCENE_MATRIX_BYTES);
            scratch->topo[cur] = (SceneEntry){root_ok ? 2u : 0u, 0u};
            NoteSceneRepair(cur, e.parent, root_ok ? SCENE_EXTERNAL : SCENE_DETACH);
            break;
        } else if (e.type == 1) {
            unsigned rem = SCENE_MAX_ANCESTRY_HOPS - hops;
            if (!rem || e.parent >= count || e.parent == cur ||
                (e.parent > cur && !SceneInternalChainSafe(scratch->topo, count, cur, e.parent, rem))) {
                scratch->topo[cur] = (SceneEntry){0u, 0u};
                NoteSceneRepair(cur, e.parent, SCENE_INTERNAL);
                break;
            }
            cur = e.parent;
        } else {
            scratch->topo[cur] = (SceneEntry){0u, 0u};
            NoteSceneRepair(cur, e.parent, SCENE_UNKNOWN);
            break;
        }
    }

    memset(scratch->local_sg, 0, sizeof(scratch->local_sg));
    snap.topology = scratch->topo;
    memcpy(scratch->local_sg, &snap, sizeof(snap));
    scratch->prev = g_tls_active_scratch;
    g_tls_active_scratch = scratch;
    SetLastError(error);
    float *res = g_orig_scene_transform(out, scratch->local_sg, node, scratch->remap, scratch->blend);
    DWORD post_err = GetLastError();
    unsigned int post_csr = _mm_getcsr();
    g_tls_active_scratch = scratch->prev;
    if (heap_owned) HeapFree(GetProcessHeap(), 0, scratch);
    else scratch->busy = 0;
    _mm_setcsr(post_csr);
    SetLastError(post_err);
    return res;
}

static void *ValidateSceneBatchListener(MbiSpanCache *cache, void *listener, uint32_t count)
{
    if (!listener || !IsWritableSpanCached(cache, (uintptr_t)listener, 0x10u)) return NULL;
    if (!count) return listener;
    uint32_t num_bits = *(const uint32_t *)((uintptr_t)listener + 0x08u);
    uintptr_t words = *(const uintptr_t *)listener;
    if (num_bits > count) {
        uint32_t dst_words = num_bits >> 5;
        uint32_t src_words = (count >> 5) + 1u;
        uint32_t or_words = dst_words < src_words ? dst_words : src_words;
        if (or_words == 0u || (words != 0u && IsWritableSpanCached(cache, words, (size_t)or_words * sizeof(uint32_t))))
            return listener;
        return NULL;
    }
    if (!IsWritableSpanCached(cache, (uintptr_t)listener, sizeof(SceneBitArray))) return NULL;
    SceneBitArray ba;
    memcpy(&ba, listener, sizeof(ba));
    uint32_t old_words = ba.num_bits >> 5;
    if (old_words > 0u && (!ba.words || !IsWritableSpanCached(cache, (uintptr_t)ba.words, (size_t)old_words * sizeof(uint32_t))))
        return NULL;
    if (!ba.allocator || !IsReadableSpanCached(cache, ba.allocator, sizeof(uintptr_t))) return NULL;
    uintptr_t vtbl = *(const uintptr_t *)ba.allocator;
    if (!IsReadableSpanCached(cache, vtbl, 0x48u)) return NULL;
    return listener;
}

/* Companion batch evaluator (+596F80 -> +5970C8..+597EB8): snapshots the full
 * 0x50-byte core header (preventing live count/linked TOCTOU races), validates
 * writable dirty BitArray (+0x40/+0x48) and optional listener BitArray, marks
 * repaired nodes dirty so native recomputes worlds[i] and descendants, and
 * delegates &local_sg + safe_topo. */
static void __fastcall Detour_SceneGraph_TransformBatch(void *core, const void *locals, const SceneEntry *topo,
                                                        float *worlds, void *listener)
{
    DWORD error = GetLastError();
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!core || !IsReadableSpanCached(cache, (uintptr_t)core, sizeof(SceneGraphBatchCore))) {
        SetLastError(error);
        NoteSceneRepair(0, 0, SCENE_IDENTITY);
        return;
    }
    _Alignas(16) SceneGraphBatchCore local_sg;
    memcpy(&local_sg, core, sizeof(local_sg));
    uint32_t count = local_sg.base.count;
    uint32_t clear_words = local_sg.dirty_num_bits >> 5;
    uint32_t need_words = count ? ((count >> 5) + 1u) : 0u;
    uint32_t dirty_span_words = clear_words > need_words ? clear_words : need_words;
    int dirty_ok = (local_sg.dirty_num_bits <= SCENE_MAX_DIRTY_BITS) &&
                   (clear_words >= need_words) &&
                   (dirty_span_words == 0u ||
                    (local_sg.dirty_words != NULL &&
                     IsWritableSpanCached(cache, (uintptr_t)local_sg.dirty_words,
                                          (size_t)dirty_span_words * sizeof(uint32_t))));

    void *safe_listener = ValidateSceneBatchListener(cache, listener, count);
    if (listener && !safe_listener) NoteSceneRepair(0, 0, SCENE_IDENTITY);

    if (!count) {
        if (!dirty_ok) {
            SetLastError(error);
            NoteSceneRepair(0, 0, SCENE_IDENTITY);
            return;
        }
        SetLastError(error);
        g_orig_scene_batch(&local_sg, locals, topo, worlds, safe_listener);
        return;
    }
    if (count > SCENE_NODE_LIMIT || !dirty_ok || !locals || !topo || !worlds ||
        !IsWritableSpanCached(cache, (uintptr_t)worlds, (size_t)count * SCENE_MATRIX_BYTES) ||
        !IsReadableSpanCached(cache, (uintptr_t)topo, (size_t)count * sizeof(SceneEntry)) ||
        !IsReadableSpanCached(cache, (uintptr_t)locals, (size_t)count * SCENE_MATRIX_BYTES)) {
        SetLastError(error);
        NoteSceneRepair(0, 0, SCENE_IDENTITY);
        return;
    }

    SceneEntry *safe_topo = NULL;
    uint8_t    *depth     = NULL;
    int heap_owned = 0;
    if (!g_tls_batch_busy) {
        safe_topo = g_tls_batch_topo;
        depth     = g_tls_batch_depth;
        g_tls_batch_busy = 1;
    } else {
        safe_topo = (SceneEntry *)HeapAlloc(GetProcessHeap(), 0,
                                            (size_t)count * (sizeof(SceneEntry) + sizeof(uint8_t)));
        if (!safe_topo) {
            SetLastError(error);
            NoteSceneRepair(0, 0, SCENE_IDENTITY);
            return;
        }
        depth = (uint8_t *)(safe_topo + count);
        heap_owned = 1;
    }

    /* Native +596F80 reads safe_topo[0 .. count - 1], and every internal parent
     * index is clamped < i < count below. Because all j < i are already verified
     * acyclic with terminal type in {0, 2}, depth[e.parent] + 1 is O(1) and
     * mathematically identical to SceneInternalChainSafe(..., SCENE_MAX_ANCESTRY_HOPS). */
    memcpy(safe_topo, topo, (size_t)count * sizeof(SceneEntry));

    int has_ext = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (safe_topo[i].type == 2) { has_ext = 1; break; }
    }
    uint32_t limit = has_ext ? ResolveExternalNodeLimit(cache, core, local_sg.base.linked) : 0u;
    int root_ok = has_ext && limit > 0u && IsReadableSpanCached(cache, local_sg.base.linked, SCENE_MATRIX_BYTES);
    uint32_t verified_readable_ext = 0u;

    for (uint32_t i = 0; i < count; ++i) {
        SceneEntry e = safe_topo[i];
        int repaired = 0;
        if (e.type == 0) {
            depth[i] = 0u;
            continue;
        } else if (e.type == 1) {
            if (e.parent >= i || depth[e.parent] >= SCENE_MAX_ANCESTRY_HOPS) {
                safe_topo[i] = (SceneEntry){0u, 0u};
                depth[i] = 0u;
                NoteSceneRepair(i, e.parent, SCENE_INTERNAL);
                repaired = 1;
            } else {
                depth[i] = (uint8_t)(depth[e.parent] + 1u);
            }
        } else if (e.type == 2) {
            uint32_t need = (uint32_t)e.parent + 1u;
            int span_ok = (e.parent < limit) &&
                          (need <= verified_readable_ext ||
                           IsReadableSpanCached(cache, local_sg.base.linked, (size_t)need * SCENE_MATRIX_BYTES));
            if (span_ok) {
                if (need > verified_readable_ext) verified_readable_ext = need;
            } else {
                safe_topo[i] = (SceneEntry){root_ok ? 2u : 0u, 0u};
                NoteSceneRepair(i, e.parent, root_ok ? SCENE_EXTERNAL : SCENE_DETACH);
                repaired = 1;
            }
            depth[i] = 0u;
        } else {
            safe_topo[i] = (SceneEntry){0u, 0u};
            depth[i] = 0u;
            NoteSceneRepair(i, e.parent, SCENE_UNKNOWN);
            repaired = 1;
        }
        if (repaired) {
            local_sg.dirty_words[(i + 1u) >> 5] |= 1u << ((i + 1u) & 31u);
            local_sg.dirty_words[0] |= 1u;
        }
    }

    local_sg.base.topology = safe_topo;
    SetLastError(error);
    g_orig_scene_batch(&local_sg, locals, safe_topo, worlds, safe_listener);
    DWORD post_err = GetLastError();
    unsigned int post_csr = _mm_getcsr();
    if (heap_owned) HeapFree(GetProcessHeap(), 0, safe_topo);
    else g_tls_batch_busy = 0;
    _mm_setcsr(post_csr);
    SetLastError(post_err);
}

/* Linked world attachment pose sync (+0x58E9E0, dispatched for all six world attachment
 * subsystems at +0x1E86FD..+0x1E877A) tests dirty_words[(item->node_index + 1) >> 5] and
 * indexes sqt_poses[item->node_index] (48 bytes/bone) without checking item->node_index < pose->count.
 * When native damage/effect logic attaches vanilla high bone indices (e.g. 186 / 196 from a
 * 198-node tank) to a 106-node modded skeleton (dirty_num_bits = 128), the unguarded bit test
 * reads past dirty_words into adjacent heap memory and faults across page boundaries at +0x58EB98
 * (use_sqt != 0) or +0x58EDFC (use_sqt == 0). Pass a private PoseOutputContainer header backed by
 * a private zero-extended dirty_words snapshot with bits > pose->count masked to 0 so all valid
 * bones [0 .. count - 1] update normally while out-of-range bones cleanly take native jnb skip,
 * with zero writes to shared engine memory. */
#define POSE_GUARD_MAX_BITS   65536u
#define POSE_GUARD_MAX_WORDS  (POSE_GUARD_MAX_BITS >> 5)
#define POSE_SQT_STRIDE_BYTES 48u
#define POSE_INLINE_ITEMS     256u
#define POSE_SUBSYS_BYTES     0x1F0u
#define POSE_HASH_CHAIN_END   0x7FFFFFFF
#define POSE_HASH_EMPTY_SLOT  (-2)

typedef struct PoseOutputContainer {
    uintptr_t vtable;          /* +0x00 */
    uint64_t  flags08;         /* +0x08 */
    uint32_t  count;           /* +0x10 */
    uint32_t  capacity;        /* +0x14 */
    uintptr_t sqt_poses;       /* +0x18 */
    uintptr_t sqt_alloc;       /* +0x20 */
    uint32_t  aux_count;       /* +0x28 */
    uint32_t  aux_capacity;    /* +0x2C */
    uintptr_t aux_poses;       /* +0x30 */
    uintptr_t aux_alloc;       /* +0x38 */
    uint64_t  extra40;         /* +0x40 */
    uint64_t  extra48;         /* +0x48 */
    uint32_t *dirty_words;     /* +0x50 */
    uint32_t  dirty_num_bits;  /* +0x58 */
    uint32_t  dirty_pad5C;     /* +0x5C */
    uintptr_t dirty_alloc;     /* +0x60 */
} PoseOutputContainer;

typedef struct PoseSubsysHashEntry {
    uint32_t key;              /* +0x00 */
    uint32_t pad04;            /* +0x04 */
    union {
        uint32_t  inline_handles[2];
        uintptr_t handles_ptr;
    } u;                       /* +0x08 */
    uint32_t count;            /* +0x10 */
    uint32_t capacity;         /* +0x14 */
    int32_t  next;             /* +0x18 */
    uint32_t hash_cache;       /* +0x1C */
} PoseSubsysHashEntry;

typedef struct PoseOutputScratch {
    _Alignas(16) PoseOutputContainer local_pose;
    _Alignas(16) uint8_t local_subsys[POSE_SUBSYS_BYTES];
    PoseSubsysHashEntry local_entry;
    uint32_t inline_handles[POSE_INLINE_ITEMS];
    uint8_t  inline_items[POSE_INLINE_ITEMS * 16u];
    uint32_t dirty_words[POSE_GUARD_MAX_WORDS];
    uint32_t nonzero_words;
    int busy;
} PoseOutputScratch;

HF_ASSERT_OFFSET(PoseOutputContainer, count, 0x10);
HF_ASSERT_OFFSET(PoseOutputContainer, sqt_poses, 0x18);
HF_ASSERT_OFFSET(PoseOutputContainer, dirty_words, 0x50);
HF_ASSERT_OFFSET(PoseOutputContainer, dirty_num_bits, 0x58);
HF_ASSERT_SIZE(PoseOutputContainer, 0x68);
HF_ASSERT_OFFSET(PoseSubsysHashEntry, u, 0x08);
HF_ASSERT_OFFSET(PoseSubsysHashEntry, count, 0x10);
HF_ASSERT_OFFSET(PoseSubsysHashEntry, next, 0x18);
HF_ASSERT_SIZE(PoseSubsysHashEntry, 0x20);

typedef void (__fastcall *PoseOutputSyncFn)(void *, uint32_t, const void *, uint8_t);
static PoseOutputSyncFn g_orig_pose_output_sync;
static _Thread_local PoseOutputScratch g_tls_pose_scratch;

enum PoseRepair { POSE_INVALID = 1, POSE_OOB_SKIPPED, POSE_UNREPRESENTABLE };
static _Atomic uint64_t g_pose_sample;

static void NotePoseRepair(uint32_t node, uint16_t count, enum PoseRepair action)
{
    unsigned n = atomic_fetch_add_explicit(&g_pose_repairs, 1, memory_order_relaxed) + 1;
    if (n <= 8 || !(n & (n - 1)))
        atomic_store(&g_pose_sample, ((uint64_t)node << 32) | ((uint32_t)action << 16) | count);
    FlightRecordGuardHit(FR_GK_POSE, FR_POSE, (uint8_t)action, (uint16_t)(node > 0xFFFFu ? 0xFFFFu : node));
}

static void LogPoseRepair(void)
{
    if (!atomic_load_explicit(&g_pose_sample, memory_order_relaxed)) return;
    uint64_t sample = atomic_exchange(&g_pose_sample, 0);
    if (!sample) return;
    static const char *const actions[] = {
        "unknown", "invalid_pose_or_subsys", "oob_bone_masked_clean", "unrepresentable_bone_skipped"
    };
    unsigned act = (unsigned)((sample >> 16) & 0xffffu);
    if (act >= ARRAYSIZE(actions)) act = 0u;
    char msg[176];
    snprintf(msg, sizeof(msg), "POSE_BOUNDS_GUARD: total=%u node=%u count=%u action=%s",
             atomic_load(&g_pose_repairs), (unsigned)(sample >> 32), (unsigned)(sample & 0xffffu),
             actions[act]);
    LogBoth(msg);
}

static void __fastcall Detour_PoseOutput_SyncUnit(void *subsys, uint32_t unit_key, const void *pose, uint8_t use_sqt)
{
    DWORD error = GetLastError();
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!subsys || !IsReadableSpanCached(cache, (uintptr_t)subsys, POSE_SUBSYS_BYTES)) {
        SetLastError(error);
        NotePoseRepair(0, 0, POSE_INVALID);
        return;
    }
    const uint8_t *subsys_bytes = (const uint8_t *)subsys;
    uint32_t active_cnt = 0u;
    memcpy(&active_cnt, subsys_bytes + 0x1E8u, sizeof(active_cnt));
    if (active_cnt == 0u) {
        SetLastError(error);
        return;
    }
    if (!pose || !IsReadableSpanCached(cache, (uintptr_t)pose, sizeof(PoseOutputContainer))) {
        SetLastError(error);
        NotePoseRepair(0, 0, POSE_INVALID);
        return;
    }

    PoseOutputContainer snap;
    memcpy(&snap, pose, sizeof(snap));
    if (snap.dirty_num_bits == 0u) {
        SetLastError(error);
        return;
    }
    if (snap.dirty_num_bits > SCENE_MAX_DIRTY_BITS || snap.count > SCENE_NODE_LIMIT) {
        SetLastError(error);
        NotePoseRepair(snap.count, 0, POSE_INVALID);
        return;
    }
    uint32_t src_words = (snap.dirty_num_bits + 31u) >> 5;
    if (!src_words || !snap.dirty_words ||
        !IsReadableSpanCached(cache, (uintptr_t)snap.dirty_words, (size_t)src_words * sizeof(uint32_t))) {
        SetLastError(error);
        NotePoseRepair(snap.count, 0, POSE_INVALID);
        return;
    }
    /* Settled corpses and idle skeletons exit here before touching hash tables or sqt_poses. */
    if ((snap.dirty_words[0] & 1u) == 0u || snap.count == 0u) {
        SetLastError(error);
        return;
    }

    /* Snapshot the 496-byte subsystem header once so hash metadata and SOA pointers cannot race. */
    _Alignas(16) uint8_t subsys_snap[POSE_SUBSYS_BYTES];
    memcpy(subsys_snap, subsys_bytes, POSE_SUBSYS_BYTES);

    uint32_t mod = 0u, cap = 0u, mask = 0u, items_count = 0u;
    uintptr_t table = 0u, items_base = 0u;
    memcpy(&mask,        subsys_snap + 0x38u,  sizeof(mask));
    memcpy(&items_count, subsys_snap + 0x1B8u, sizeof(items_count));
    memcpy(&items_base,  subsys_snap + 0x1C0u, sizeof(items_base));
    memcpy(&cap,         subsys_snap + 0x1D0u, sizeof(cap));
    memcpy(&table,       subsys_snap + 0x1D8u, sizeof(table));
    memcpy(&mod,         subsys_snap + 0x1ECu, sizeof(mod));
    if (!mod || !cap || cap > 0x100000u || !table ||
        !IsReadableSpanCached(cache, table, (size_t)cap * sizeof(PoseSubsysHashEntry))) {
        SetLastError(error);
        NotePoseRepair(0, (uint16_t)snap.count, POSE_INVALID);
        return;
    }

    uint32_t h1 = unit_key * 0x5BD1E995u;
    uint32_t h2 = (h1 ^ (h1 >> 24)) * 0x5BD1E995u;
    uint32_t idx = h2 % mod;
    if (idx == (uint32_t)POSE_HASH_CHAIN_END) {
        SetLastError(error);
        return;
    }
    if (idx >= cap) {
        SetLastError(error);
        NotePoseRepair(idx, (uint16_t)snap.count, POSE_INVALID);
        return;
    }

    const PoseSubsysHashEntry *entries = (const PoseSubsysHashEntry *)table;
    if (entries[idx].next == POSE_HASH_EMPTY_SLOT) {
        SetLastError(error);
        return;
    }

    int found = 0;
    for (uint32_t hops = 0; hops <= cap; ++hops) {
        if (idx >= cap) {
            SetLastError(error);
            NotePoseRepair(idx, (uint16_t)snap.count, POSE_INVALID);
            return;
        }
        if (entries[idx].key == unit_key) {
            found = 1;
            break;
        }
        int32_t nxt = entries[idx].next;
        if (nxt == POSE_HASH_CHAIN_END) {
            SetLastError(error);
            return;
        }
        if (nxt < 0) {
            SetLastError(error);
            NotePoseRepair((uint32_t)nxt, (uint16_t)snap.count, POSE_INVALID);
            return;
        }
        idx = (uint32_t)nxt;
    }
    if (!found) {
        SetLastError(error);
        NotePoseRepair(unit_key, (uint16_t)snap.count, POSE_INVALID);
        return;
    }
    PoseSubsysHashEntry entry;
    memcpy(&entry, &entries[idx], sizeof(entry));
    if (entry.key != unit_key || entry.next < 0) {
        SetLastError(error);
        NotePoseRepair((uint32_t)entry.next, (uint16_t)snap.count, POSE_INVALID);
        return;
    }
    if (entry.count == 0u) {
        SetLastError(error);
        return;
    }
    if (entry.count > POSE_GUARD_MAX_BITS) {
        SetLastError(error);
        NotePoseRepair(entry.count, (uint16_t)snap.count, POSE_INVALID);
        return;
    }
    if (!snap.sqt_poses || !IsReadableSpanCached(cache, snap.sqt_poses, (size_t)snap.count * POSE_SQT_STRIDE_BYTES)) {
        SetLastError(error);
        NotePoseRepair(snap.count, 0, POSE_INVALID);
        return;
    }

    const uint32_t *handles = (entry.count <= 2u)
        ? entry.u.inline_handles
        : (const uint32_t *)entry.u.handles_ptr;
    if (entry.count > 2u && (!handles || !IsReadableSpanCached(cache, (uintptr_t)handles, (size_t)entry.count * sizeof(uint32_t)))) {
        SetLastError(error);
        NotePoseRepair(entry.count, (uint16_t)snap.count, POSE_INVALID);
        return;
    }
    if (!items_base || !items_count) {
        SetLastError(error);
        NotePoseRepair(0, (uint16_t)snap.count, POSE_INVALID);
        return;
    }

    PoseOutputScratch *scratch = NULL;
    int heap_owned = 0;
    if (!g_tls_pose_scratch.busy) {
        scratch = &g_tls_pose_scratch;
        scratch->busy = 1;
    } else {
        scratch = (PoseOutputScratch *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(PoseOutputScratch));
        if (!scratch) {
            SetLastError(error);
            NotePoseRepair(0, (uint16_t)snap.count, POSE_INVALID);
            return;
        }
        scratch->busy = 1;
        heap_owned = 1;
    }

    uint32_t *out_handles = scratch->inline_handles;
    uint8_t  *out_items   = scratch->inline_items;
    void     *dyn_items   = NULL;
    if (entry.count > POSE_INLINE_ITEMS) {
        dyn_items = HeapAlloc(GetProcessHeap(), 0, (size_t)entry.count * (sizeof(uint32_t) + 16u));
        if (!dyn_items) {
            if (heap_owned) HeapFree(GetProcessHeap(), 0, scratch);
            else scratch->busy = 0;
            SetLastError(error);
            NotePoseRepair(entry.count, (uint16_t)snap.count, POSE_INVALID);
            return;
        }
        out_handles = (uint32_t *)dyn_items;
        out_items   = (uint8_t *)(out_handles + entry.count);
    }

    uint32_t first_oob = 0u;
    int has_oob = 0;
    for (uint32_t i = 0; i < entry.count; ++i) {
        uint32_t h_raw = 0u;
        memcpy(&h_raw, &handles[i], sizeof(h_raw));
        uint32_t slot = h_raw & mask;
        uintptr_t item_addr = items_base + (size_t)slot * 16u;
        if (slot >= items_count || !IsReadableSpanCached(cache, item_addr, 16u)) {
            if (dyn_items) HeapFree(GetProcessHeap(), 0, dyn_items);
            if (heap_owned) HeapFree(GetProcessHeap(), 0, scratch);
            else scratch->busy = 0;
            SetLastError(error);
            NotePoseRepair(slot, (uint16_t)snap.count, POSE_INVALID);
            return;
        }
        uint8_t *dst_item = out_items + (size_t)i * 16u;
        memcpy(dst_item, (const void *)item_addr, 16u);
        uint32_t node_idx = *(const uint32_t *)(dst_item + 4u);
        if (node_idx >= POSE_GUARD_MAX_BITS - 1u) {
            uint32_t parked = snap.count;
            NotePoseRepair(node_idx, (uint16_t)snap.count, POSE_UNREPRESENTABLE);
            memcpy(dst_item + 4u, &parked, sizeof(parked));
        } else if (node_idx >= snap.count && !has_oob) {
            has_oob = 1;
            first_oob = node_idx;
        }
        out_handles[i] = i;
    }

    uint32_t valid_bits = snap.count + 1u;
    uint32_t valid_words = (valid_bits + 31u) >> 5;
    uint32_t copy_words = src_words < valid_words ? src_words : valid_words;

    /* Both static C11 _Thread_local storage and the HEAP_ZERO_MEMORY fallback start with
     * dirty_words[0..POSE_GUARD_MAX_WORDS-1] == 0 and nonzero_words == 0; clearing any
     * words between copy_words and prior nonzero_words preserves the zero-tail invariant. */
    memcpy(scratch->dirty_words, snap.dirty_words, (size_t)copy_words * sizeof(uint32_t));
    if (scratch->nonzero_words > copy_words) {
        memset(scratch->dirty_words + copy_words, 0,
               (size_t)(scratch->nonzero_words - copy_words) * sizeof(uint32_t));
    }
    uint32_t tail_bits = valid_bits & 31u;
    if (tail_bits != 0u && valid_words > 0u && copy_words == valid_words)
        scratch->dirty_words[valid_words - 1u] &= (1u << tail_bits) - 1u;
    scratch->nonzero_words = copy_words;

    if (has_oob) NotePoseRepair(first_oob, (uint16_t)snap.count, POSE_OOB_SKIPPED);

    /* Freeze a single-bucket private subsystem header backed by our immutable item copies
     * while preserving all snapshotted SOA output buffer pointers (+0x70..+0x1A8), so concurrent
     * mutations to live table/handles/items[slot].node_idx (including 0xFFFFFFFF) cannot race. */
    memcpy(scratch->local_subsys, subsys_snap, POSE_SUBSYS_BYTES);
    memset(&scratch->local_entry, 0, sizeof(scratch->local_entry));
    scratch->local_entry.key = unit_key;
    scratch->local_entry.count = entry.count;
    scratch->local_entry.capacity = entry.count;
    scratch->local_entry.next = POSE_HASH_CHAIN_END;
    scratch->local_entry.hash_cache = h2;
    if (entry.count <= 2u) {
        scratch->local_entry.u.inline_handles[0] = 0u;
        scratch->local_entry.u.inline_handles[1] = 1u;
    } else {
        scratch->local_entry.u.handles_ptr = (uintptr_t)out_handles;
    }
    uint32_t one = 1u, full_mask = 0xFFFFFFFFu, snap_items_cnt = entry.count;
    uintptr_t entry_ptr = (uintptr_t)&scratch->local_entry;
    uintptr_t items_ptr = (uintptr_t)out_items;
    memcpy(scratch->local_subsys + 0x38u,  &full_mask, sizeof(full_mask));
    memcpy(scratch->local_subsys + 0x1B8u, &snap_items_cnt, sizeof(snap_items_cnt));
    memcpy(scratch->local_subsys + 0x1C0u, &items_ptr, sizeof(items_ptr));
    memcpy(scratch->local_subsys + 0x1D0u, &one, sizeof(one));
    memcpy(scratch->local_subsys + 0x1D8u, &entry_ptr, sizeof(entry_ptr));
    memcpy(scratch->local_subsys + 0x1ECu, &one, sizeof(one));
    memcpy(scratch->local_subsys + 0x1E8u, &one, sizeof(one));

    scratch->local_pose = snap;
    scratch->local_pose.dirty_words = scratch->dirty_words;
    scratch->local_pose.dirty_num_bits = POSE_GUARD_MAX_BITS;

    SetLastError(error);
    g_orig_pose_output_sync(scratch->local_subsys, unit_key, &scratch->local_pose, use_sqt);
    DWORD post_err = GetLastError();
    unsigned int post_csr = _mm_getcsr();
    if (dyn_items) HeapFree(GetProcessHeap(), 0, dyn_items);
    if (heap_owned) HeapFree(GetProcessHeap(), 0, scratch);
    else scratch->busy = 0;
    _mm_setcsr(post_csr);
    SetLastError(post_err);
}

/* ---- Stingray Cloth / Garment Handle Pool Expansion & Null-Handle Guard (Build 25480438, +0x801B03 Crash Fix) ----
 *
 * Root cause of live Clonedivers D12 crash-23744.dmp (+0x801B03 reading 0x0000000000000006):
 *   1. HellForge's Havok physics pool expander enlarges [cfg + 0x20..0x3C] before +0x789F80, leaving
 *      Stingray's 13 cloth handle pools at [cfg + 0x70..0x84] ([+0x27C6080]) at vanilla capacity 72
 *      (caps[3]+caps[4]+caps[5] = 32+32+8 = 72). Heavy Clone/SEAF + cape + corpse load hits 72/72.
 *   2. On pool exhaustion, Pool_Alloc (+0x075230 -> +0x0752F4) writes *out_handle = 0x00000000 and
 *      returns -1, but ClothAlloc_0E0 (+0x7FE9D0), ClothAlloc_130 (+0x7FEB70), ClothAlloc_190 (+0x7FED40),
 *      and ClothAlloc_1F0_A/B/C (+0x7FF400/+0x7FF470/+0x7FF4E0) return *out_handle (0x00000000) instead
 *      of 0xFFFFFFFF! Subsequent calls to +0x801AE0(0, ...) bypass `cmp ecx, -1`, `fn_7fe1f0(0)` returns
 *      NULL, and `test byte ptr [rax + 6], 1` at +0x801B03 faults reading 0x6 (and +0x801BA0 even has an
 *      inverted null check `test rax, rax; jne exit; mov rax, [8]`!).
 *   Fix:
 *   1. Hook +0x789F80 and +0x7FE250 to raise [cfg + 0x70..0x84] minimum floors to
 *      { 1024, 1024, 1024, 1024, 512, 512 } (pool1F0 = 2,048 x 4 = 8,192 handles, ~2.3 MiB total).
 *   2. Hook all 7 cloth handle allocators to pre-validate parent handles and translate exhausted 0 -> 0xFFFFFFFFu.
 *   3. Hook all 11 cloth handle consumers/releasers to pre-validate active pool handles (including chained
 *      p130->h0e0 at +0x58) so stale, zero, or retired handles fail closed without faulting. */
#define CLOTH_RVA_MGR_SINGLETON 0x27C6080u
#define CLOTH_CFG_MIN_BYTES     0x8Cu
#define CLOTH_CFG_CAPS_OFFSET   0x70u
#define CLOTH_CAP_MAX_SAFE      65536u

enum ClothPoolKind {
    CLOTH_POOL_0E0 = 0,
    CLOTH_POOL_130 = 1,
    CLOTH_POOL_190 = 2,
    CLOTH_POOL_1F0 = 3
};

enum ClothRepairAction {
    CLOTH_ALLOC_EXHAUSTED = 1,
    CLOTH_STALE_HANDLE    = 2,
    CLOTH_INVALID_ARG     = 3
};

typedef void     (__fastcall *ClothWorldInitFn)(void *, void *, void *);
typedef uint32_t (__fastcall *ClothCalcBytesFn)(const uint32_t *);
typedef uint32_t (__fastcall *ClothAlloc0E0Fn)(void *, void *);
typedef uint32_t (__fastcall *ClothAlloc130Fn)(uint32_t, uint32_t);
typedef void     (__fastcall *ClothFree130Fn)(uint32_t);
typedef uint32_t (__fastcall *ClothAlloc190Fn)(uint32_t, const void *);
typedef uint8_t  (__fastcall *ClothTryAlloc1F0Fn)(uint32_t *, uint32_t *, uint32_t);
typedef uint32_t (__fastcall *ClothAlloc1F0TagFn)(uint32_t);
typedef uint32_t (__fastcall *ClothAlloc1F0DescFn)(uint32_t, const void *);
typedef void     (__fastcall *ClothFree1901F0Fn)(uint32_t);
typedef float    (__fastcall *ClothStep800430Fn)(uint32_t, uint32_t, const void *, float, void *);
typedef void     (__fastcall *ClothStepFloatFn)(uint32_t, uint32_t, const void *, float, void *);
typedef void     (__fastcall *ClothStep800BF0Fn)(uint32_t, uint32_t, const void *, uint64_t, void *);
typedef void     (__fastcall *ClothStepBatchFn)(uint32_t, void *, uint32_t, void *);
typedef uint8_t  (__fastcall *ClothQuery801A00Fn)(uint32_t, uint32_t, void *);
typedef uint8_t  (__fastcall *ClothUpdate801AE0Fn)(uint32_t, uint32_t, const void *);
typedef uint32_t (__fastcall *ClothQuery801BA0Fn)(uint32_t, void *, void *, void *);

static ClothWorldInitFn    g_orig_cloth_world_init;
static ClothCalcBytesFn    g_orig_cloth_calc_bytes;
static ClothAlloc0E0Fn     g_orig_cloth_alloc_0e0;
static ClothAlloc130Fn     g_orig_cloth_alloc_130;
static ClothFree130Fn      g_orig_cloth_free_130;
static ClothAlloc190Fn     g_orig_cloth_alloc_190;
static ClothTryAlloc1F0Fn  g_orig_cloth_try_alloc_1f0;
static ClothAlloc1F0TagFn  g_orig_cloth_alloc_1f0_a;
static ClothAlloc1F0TagFn  g_orig_cloth_alloc_1f0_b;
static ClothAlloc1F0DescFn g_orig_cloth_alloc_1f0_c;
static ClothFree1901F0Fn   g_orig_cloth_free_190_1f0;
static ClothStep800430Fn   g_orig_cloth_800430;
static ClothStepFloatFn    g_orig_cloth_8008a0;
static ClothStep800BF0Fn   g_orig_cloth_800bf0;
static ClothStepFloatFn    g_orig_cloth_800e10;
static ClothStepBatchFn    g_orig_cloth_8010f0;
static ClothStepBatchFn    g_orig_cloth_801530;
static ClothQuery801A00Fn  g_orig_cloth_801a00;
static ClothUpdate801AE0Fn g_orig_cloth_801ae0;
static ClothQuery801BA0Fn  g_orig_cloth_801ba0;

static uintptr_t   g_cloth_mgr_cell;
static atomic_uint g_cloth_expanded_pool1f0;
static _Atomic uint64_t g_cloth_sample;

static void NoteClothRepair(uint32_t handle, enum ClothRepairAction action)
{
    unsigned n = atomic_fetch_add_explicit(&g_cloth_repairs, 1, memory_order_relaxed) + 1;
    if (n <= 8 || !(n & (n - 1)))
        atomic_store(&g_cloth_sample, ((uint64_t)handle << 32) | (uint32_t)action);
    FlightRecordGuardHit(FR_GK_CLOTH, FR_CLOTH, (uint8_t)action, (uint16_t)(handle >> 16));
}

static void LogClothRepair(void)
{
    if (!atomic_load_explicit(&g_cloth_sample, memory_order_relaxed)) return;
    uint64_t sample = atomic_exchange(&g_cloth_sample, 0);
    if (!sample) return;
    static const char *const actions[] = {
        "unknown", "pool_exhausted_zero_to_invalid", "stale_or_zero_handle_skipped", "invalid_argument_skipped"
    };
    unsigned act = (unsigned)(sample & 0xffffu);
    if (act >= ARRAYSIZE(actions)) act = 0u;
    char msg[176];
    snprintf(msg, sizeof(msg), "CLOTH_POOL_GUARD: total=%u handle=0x%08X action=%s",
             atomic_load(&g_cloth_repairs), (unsigned)(sample >> 32), actions[act]);
    LogBoth(msg);
}

static void ClothApplyCapFloors(const uint32_t in_caps[6], uint32_t out_caps[6])
{
    static const uint32_t kFloors[6] = { 1024u, 1024u, 1024u, 1024u, 512u, 512u };
    for (unsigned i = 0; i < 6u; ++i) {
        uint32_t v = in_caps[i];
        if (v < kFloors[i]) v = kFloors[i];
        if (v > CLOTH_CAP_MAX_SAFE) v = CLOTH_CAP_MAX_SAFE;
        out_caps[i] = v;
    }
}

static inline uintptr_t ClothReadManagerCached(MbiSpanCache *cache)
{
    uintptr_t cell = g_cloth_mgr_cell;
    if (cell < 0x10000u || !IsReadableSpanCached(cache, cell, sizeof(uintptr_t))) return 0u;
    uintptr_t mgr = __atomic_load_n((const uintptr_t *)cell, __ATOMIC_ACQUIRE);
    return (mgr >= 0x10000u) ? mgr : 0u;
}

/* Replicates +0x7FE0E0 / +0x7FE130 / +0x7FE190 / +0x7FE1F0 with span-verified manager,
 * sub-pool, and data_base reads so teardown/free races cannot fault. Handle 0 always fails. */
static uintptr_t ClothLookupSlotCached(MbiSpanCache *cache, enum ClothPoolKind kind, uint32_t handle)
{
    if (handle == 0u || handle == 0xFFFFFFFFu) return 0u;
    uintptr_t mgr = ClothReadManagerCached(cache);
    if (!mgr) return 0u;
    size_t pool_off = (kind == CLOTH_POOL_0E0)
        ? 0x20u
        : (((kind == CLOTH_POOL_130) ? 0x28u : ((kind == CLOTH_POOL_190) ? 0x48u : 0x68u)) +
           (size_t)(handle >> 30) * sizeof(uintptr_t));
    if (!IsReadableSpanCached(cache, mgr + pool_off, sizeof(uintptr_t))) return 0u;
    uintptr_t pool = *(const uintptr_t *)(mgr + pool_off);
    if (pool < 0x10000u || !IsReadableSpanCached(cache, pool, 0x38u)) return 0u;
    uint32_t cap = *(const uint32_t *)(pool + 0x24u);
    uint32_t idx = handle & *(const uint32_t *)(pool + 0x28u);
    if (idx >= cap || (*(const uint32_t *)(pool + 0x34u) & handle) == 0u) return 0u;
    uint32_t layout = *(const uint32_t *)(pool + 0x1Cu);
    uintptr_t data_base = *(const uintptr_t *)pool;
    uint32_t stride = layout & 0xFFFFu;
    uint32_t tag_off = (layout >> 16) & 0xFFu;
    uint32_t payload_off = layout >> 24;
    if (data_base < 0x10000u || stride == 0u ||
        tag_off + sizeof(uint32_t) > stride || payload_off > stride) return 0u;
    uintptr_t entry = data_base + (size_t)idx * (size_t)stride;
    if (!IsReadableSpanCached(cache, entry, (size_t)stride)) return 0u;
    if (*(const uint32_t *)(entry + tag_off) != handle) return 0u;
    return entry + payload_off;
}

static inline __attribute__((unused)) uintptr_t ClothLookupSlot(enum ClothPoolKind kind, uint32_t handle)
{
    MbiSpanCache local_cache;
    return ClothLookupSlotCached(AcquireMbiCache(&local_cache), kind, handle);
}

/* +0x7FED40 and +0x800430..+0x801530 resolve p130 = fn_130(h130) and immediately
 * chain p0e0 = fn_0e0(*(uint32_t*)(p130 + 0x58)), dereferencing *(uintptr_t*)(p0e0 + 8). */
static inline int ClothChain130ValidCached(MbiSpanCache *cache, uint32_t h130)
{
    uintptr_t p130 = ClothLookupSlotCached(cache, CLOTH_POOL_130, h130);
    if (!p130 || !IsReadableSpanCached(cache, p130 + 0x58u, sizeof(uint32_t))) return 0;
    uint32_t h0e0 = *(const uint32_t *)(p130 + 0x58u);
    uintptr_t p0e0 = ClothLookupSlotCached(cache, CLOTH_POOL_0E0, h0e0);
    if (!p0e0 || !IsReadableSpanCached(cache, p0e0 + 8u, sizeof(uintptr_t))) return 0;
    return *(const uintptr_t *)(p0e0 + 8u) != 0u;
}

static inline __attribute__((unused)) int ClothChain130Valid(uint32_t h130)
{
    MbiSpanCache local_cache;
    return ClothChain130ValidCached(AcquireMbiCache(&local_cache), h130);
}

static inline int ClothGuard130AndChild(uint32_t h130, enum ClothPoolKind child_kind,
                                        uint32_t h_child, const void *req_ptr)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache) || h130 == 0xFFFFFFFFu || h_child == 0xFFFFFFFFu) return 0;
    if (!req_ptr) {
        NoteClothRepair(h130, CLOTH_INVALID_ARG);
        return 0;
    }
    int child_ok = ClothLookupSlotCached(cache, child_kind, h_child) != 0u;
    if (!child_ok || !ClothChain130ValidCached(cache, h130)) {
        NoteClothRepair(child_ok ? h130 : h_child, CLOTH_STALE_HANDLE);
        return 0;
    }
    return 1;
}

static inline int ClothGuardSingle(enum ClothPoolKind kind, uint32_t h, int chain130,
                                   int need_ptr, const void *req_ptr)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache) || h == 0xFFFFFFFFu) return 0;
    if (need_ptr && !req_ptr) {
        NoteClothRepair(h, CLOTH_INVALID_ARG);
        return 0;
    }
    int ok = chain130 ? ClothChain130ValidCached(cache, h)
                      : (ClothLookupSlotCached(cache, kind, h) != 0u);
    if (!ok) {
        NoteClothRepair(h, CLOTH_STALE_HANDLE);
        return 0;
    }
    return 1;
}

static void __fastcall Detour_ClothWorld_InitPools(void *engine, void *alloc, void *cfg)
{
    DWORD err = GetLastError();
    unsigned int csr = _mm_getcsr();
    if (cfg && IsReadableSpan((uintptr_t)cfg, CLOTH_CFG_MIN_BYTES)) {
        uint32_t orig_caps[6], new_caps[6];
        memcpy(orig_caps, (const uint8_t *)cfg + CLOTH_CFG_CAPS_OFFSET, sizeof(orig_caps));
        ClothApplyCapFloors(orig_caps, new_caps);
        uint32_t pool1f0 = new_caps[3] + new_caps[4] + new_caps[5];
        atomic_store(&g_cloth_expanded_pool1f0, pool1f0);
        char msg[208];
        snprintf(msg, sizeof(msg),
                 "CLOTH_POOL_GUARD: expanded=1 orig=%u,%u,%u,%u,%u,%u caps=%u,%u,%u,%u,%u,%u pool1f0_per_shard=%u",
                 orig_caps[0], orig_caps[1], orig_caps[2], orig_caps[3], orig_caps[4], orig_caps[5],
                 new_caps[0], new_caps[1], new_caps[2], new_caps[3], new_caps[4], new_caps[5], pool1f0);
        LogBoth(msg);
        if (IsWritableSpan((uintptr_t)cfg + CLOTH_CFG_CAPS_OFFSET, sizeof(new_caps))) {
            memcpy((uint8_t *)cfg + CLOTH_CFG_CAPS_OFFSET, new_caps, sizeof(new_caps));
            _mm_setcsr(csr);
            SetLastError(err);
            g_orig_cloth_world_init(engine, alloc, cfg);
            return;
        }
        _Alignas(16) uint8_t local_cfg[0x90];
        memset(local_cfg, 0, sizeof(local_cfg));
        memcpy(local_cfg, cfg, CLOTH_CFG_MIN_BYTES);
        memcpy(local_cfg + CLOTH_CFG_CAPS_OFFSET, new_caps, sizeof(new_caps));
        _mm_setcsr(csr);
        SetLastError(err);
        g_orig_cloth_world_init(engine, alloc, local_cfg);
        return;
    }
    _mm_setcsr(csr);
    SetLastError(err);
    g_orig_cloth_world_init(engine, alloc, cfg);
}

static uint32_t __fastcall Detour_ClothPools_CalcBytes(const uint32_t *caps)
{
    DWORD err = GetLastError();
    if (!caps || !IsReadableSpan((uintptr_t)caps, 6u * sizeof(uint32_t))) {
        SetLastError(err);
        NoteClothRepair(0u, CLOTH_INVALID_ARG);
        return 0u;
    }
    uint32_t orig_caps[6], new_caps[6];
    memcpy(orig_caps, caps, sizeof(orig_caps));
    ClothApplyCapFloors(orig_caps, new_caps);
    SetLastError(err);
    return g_orig_cloth_calc_bytes(new_caps);
}

static uint32_t __fastcall Detour_ClothAlloc_0E0(void *resource, void *arg2)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache)) return 0xFFFFFFFFu;
    if (!resource) {
        NoteClothRepair(0u, CLOTH_INVALID_ARG);
        return 0xFFFFFFFFu;
    }
    uint32_t h = g_orig_cloth_alloc_0e0(resource, arg2);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(0u, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static uint32_t __fastcall Detour_ClothAlloc_130(uint32_t pool_idx, uint32_t h0e0)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache)) return 0xFFFFFFFFu;
    uintptr_t p0e0 = (pool_idx < 4u) ? ClothLookupSlotCached(cache, CLOTH_POOL_0E0, h0e0) : 0u;
    if (!p0e0 || !IsReadableSpanCached(cache, p0e0 + 8u, sizeof(uintptr_t)) ||
        *(const uintptr_t *)(p0e0 + 8u) == 0u) {
        NoteClothRepair(h0e0, (pool_idx >= 4u) ? CLOTH_INVALID_ARG : CLOTH_STALE_HANDLE);
        return 0xFFFFFFFFu;
    }
    uint32_t h = g_orig_cloth_alloc_130(pool_idx, h0e0);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(h0e0, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static void __fastcall Detour_ClothFree_130(uint32_t h130)
{
    if (!ClothGuardSingle(CLOTH_POOL_130, h130, 0, 0, NULL)) return;
    g_orig_cloth_free_130(h130);
}

static uint32_t __fastcall Detour_ClothAlloc_190(uint32_t h130, const void *desc)
{
    if (!ClothGuardSingle(CLOTH_POOL_130, h130, 1, 1, desc)) return 0xFFFFFFFFu;
    uint32_t h = g_orig_cloth_alloc_190(h130, desc);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(h130, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static uint8_t __fastcall Detour_ClothTryAlloc_1F0(uint32_t *out_handle, uint32_t *out_index, uint32_t pool_idx)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!out_handle || !out_index) {
        NoteClothRepair(pool_idx, CLOTH_INVALID_ARG);
        return 0u;
    }
    if (!ClothReadManagerCached(cache) || pool_idx >= 4u) {
        *out_handle = 0xFFFFFFFFu;
        *out_index  = 0xFFFFFFFFu;
        if (pool_idx >= 4u) NoteClothRepair(pool_idx, CLOTH_INVALID_ARG);
        return 0u;
    }
    uint8_t ok = g_orig_cloth_try_alloc_1f0(out_handle, out_index, pool_idx);
    if (!ok || *out_handle == 0u || *out_handle == 0xFFFFFFFFu) {
        if (*out_handle == 0u) NoteClothRepair(pool_idx, CLOTH_ALLOC_EXHAUSTED);
        *out_handle = 0xFFFFFFFFu;
        *out_index  = 0xFFFFFFFFu;
        return 0u;
    }
    return ok;
}

static uint32_t __fastcall Detour_ClothAlloc_1F0_A(uint32_t h_tag)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache) || h_tag == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    uint32_t h = g_orig_cloth_alloc_1f0_a(h_tag);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(h_tag, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static uint32_t __fastcall Detour_ClothAlloc_1F0_B(uint32_t h_tag)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache) || h_tag == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    uint32_t h = g_orig_cloth_alloc_1f0_b(h_tag);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(h_tag, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static uint32_t __fastcall Detour_ClothAlloc_1F0_C(uint32_t h_tag, const void *desc)
{
    MbiSpanCache local_cache;
    MbiSpanCache *cache = AcquireMbiCache(&local_cache);
    if (!ClothReadManagerCached(cache) || h_tag == 0xFFFFFFFFu) return 0xFFFFFFFFu;
    if (!desc) {
        NoteClothRepair(h_tag, CLOTH_INVALID_ARG);
        return 0xFFFFFFFFu;
    }
    uint32_t h = g_orig_cloth_alloc_1f0_c(h_tag, desc);
    if (h == 0u || h == 0xFFFFFFFFu) {
        if (h == 0u) NoteClothRepair(h_tag, CLOTH_ALLOC_EXHAUSTED);
        return 0xFFFFFFFFu;
    }
    return h;
}

static void __fastcall Detour_ClothFree_190_1F0(uint32_t h)
{
    enum ClothPoolKind kind = (h & (1u << 24)) ? CLOTH_POOL_1F0 : CLOTH_POOL_190;
    if (!ClothGuardSingle(kind, h, 0, 0, NULL)) return;
    g_orig_cloth_free_190_1f0(h);
}

static float __fastcall Detour_ClothStep_800430(uint32_t h130, uint32_t h190, const void *arg3, float arg4, void *arg5)
{
    if (!ClothGuard130AndChild(h130, CLOTH_POOL_190, h190, arg3)) return 0.0f;
    return g_orig_cloth_800430(h130, h190, arg3, arg4, arg5);
}

static void __fastcall Detour_ClothStep_8008A0(uint32_t h130, uint32_t h1f0, const void *arg3, float arg4, void *arg5)
{
    if (!ClothGuard130AndChild(h130, CLOTH_POOL_1F0, h1f0, arg3)) return;
    g_orig_cloth_8008a0(h130, h1f0, arg3, arg4, arg5);
}

static void __fastcall Detour_ClothStep_800BF0(uint32_t h130, uint32_t h1f0, const void *arg3, uint64_t arg4, void *arg5)
{
    if (!ClothGuard130AndChild(h130, CLOTH_POOL_1F0, h1f0, arg3)) return;
    g_orig_cloth_800bf0(h130, h1f0, arg3, arg4, arg5);
}

static void __fastcall Detour_ClothStep_800E10(uint32_t h130, uint32_t h1f0, const void *arg3, float arg4, void *arg5)
{
    if (!ClothGuard130AndChild(h130, CLOTH_POOL_1F0, h1f0, arg3)) return;
    g_orig_cloth_800e10(h130, h1f0, arg3, arg4, arg5);
}

static void __fastcall Detour_ClothStep_8010F0(uint32_t h130, void *arg2, uint32_t arg3, void *arg4)
{
    if (!ClothGuardSingle(CLOTH_POOL_130, h130, 1, 0, NULL)) return;
    g_orig_cloth_8010f0(h130, arg2, arg3, arg4);
}

static void __fastcall Detour_ClothStep_801530(uint32_t h130, void *arg2, uint32_t arg3, void *arg4)
{
    if (!ClothGuardSingle(CLOTH_POOL_130, h130, 1, 0, NULL)) return;
    g_orig_cloth_801530(h130, arg2, arg3, arg4);
}

static uint8_t __fastcall Detour_ClothQuery_801A00(uint32_t h1f0, uint32_t key, void *arg3)
{
    if (!ClothGuardSingle(CLOTH_POOL_1F0, h1f0, 0, 1, arg3)) return 0u;
    return g_orig_cloth_801a00(h1f0, key, arg3);
}

static uint8_t __fastcall Detour_ClothUpdate_801AE0(uint32_t h1f0, uint32_t key, const void *mtx)
{
    if (!ClothGuardSingle(CLOTH_POOL_1F0, h1f0, 0, 1, mtx)) return 0u;
    return g_orig_cloth_801ae0(h1f0, key, mtx);
}

static uint32_t __fastcall Detour_ClothQuery_801BA0(uint32_t h190, void *out_pos, void *out_rad, void *out_opt)
{
    if (!ClothGuardSingle(CLOTH_POOL_190, h190, 0, 0, NULL)) return 0u;
    return g_orig_cloth_801ba0(h190, out_pos, out_rad, out_opt);
}

/* Bink calls SetInfo with either an allocation or the (NULL,0) direct
 * read mode. For the 2,408-byte logos Bink caps its allocation at 2,416.
 * The game subtracts the leading 4 KiB alignment gap BEFORE rounding
 * down to 128 KiB blocks. If the gap exceeds the allocation the ring
 * ends one block BEFORE its start. Use the native empty ring instead.
 * Do not edit the movie, the Bink instance or any plane tasks. */
typedef void (__fastcall *BinkSetInfoFn)(void*, void*, uint64_t, uint64_t, uint32_t);
static BinkSetInfoFn g_orig_bink_set_info;
static volatile LONG g_bink_direct_reads;

static void __fastcall Detour_BinkSetInfo(void *io, void *buffer, uint64_t bytes,
                                         uint64_t file_bytes, uint32_t simulate)
{
    uintptr_t padding = (0u - (uintptr_t)buffer) & 0xfffu;
    if (padding <= bytes) {
        g_orig_bink_set_info(io, buffer, bytes, file_bytes, simulate);
        return;
    }
    g_orig_bink_set_info(io, NULL, 0, file_bytes, simulate);
    DWORD error = GetLastError();
    unsigned int csr = _mm_getcsr();
    if (InterlockedIncrement(&g_bink_direct_reads) <= 4) {
        char msg[176];
        snprintf(msg, sizeof(msg), "BINK_IO_GUARD: direct=1 file_bytes=%llu allocation=%llu alignment_gap=%llu",
                 (unsigned long long)file_bytes, (unsigned long long)bytes, (unsigned long long)padding);
        LogBoth(msg);
    }
    _mm_setcsr(csr);
    SetLastError(error);
}

/* +87AD0 is reached from the application destructor after the loop ends.
 * Its two waits bracket subsystem disposal. +FBCD0 has other callers, so
 * its own barriers alone identify only the duration of the individual wait.
 * +630086 is allocator residue in the raw stack scan, not a wait caller. */
#define RENDER_APP_BEGIN_RETURN 0x87B06u
#define RENDER_APP_END_RETURN   0x88417u
#define RENDER_FLUSH_RETURN     0xFBE98u
#define RENDER_CLOSE_RETURN     0xFBF42u
#define RENDER_PUMP_RETURN      0x1060D0u
#define RENDER_POLL_RETURN      0x10BB9Au
#define RENDER_WAKE_LIMIT       4u
typedef uint8_t (__fastcall *RenderWaitFn)(void*, uint32_t);
typedef uint8_t (__fastcall *RenderPollFn)(void*, void*);
typedef void (__fastcall *WindowPumpFn)(void*);
static RenderWaitFn g_orig_render_wait;
static RenderPollFn g_orig_render_poll;
static WindowPumpFn g_orig_window_pump;
static const void *g_wait_renderer; /* game thread only, borrowed during RenderWait */
static _Atomic ULONGLONG g_render_next;
static atomic_uint g_render_idle_poll;
static void (*g_test_wake_refund_hook)(void);

static inline uint32_t RenderWakeGen(uint64_t s)   { return (uint32_t)(s >> 32); }
static inline uint32_t RenderWakeCount(uint64_t s) { return (uint32_t)(s & 0xFFFFFFFFu); }
static inline uint64_t MakeRenderWakeState(uint32_t gen, uint32_t wakes)
{
    return ((uint64_t)gen << 32) | (uint64_t)wakes;
}

static uint8_t RenderWait(void *renderer, uint32_t ticket, uintptr_t caller)
{
    uintptr_t site = caller - exeBase;
    int app = site == RENDER_APP_BEGIN_RETURN || site == RENDER_APP_END_RETURN;
    int renderShutdownActive = IsCleanExitQuitting();
    if ((!app && site != RENDER_FLUSH_RETURN && site != RENDER_CLOSE_RETURN) ||
        !renderer || (DWORD)gameThread != GetCurrentThreadId() || g_wait_renderer ||
        (!app && !renderShutdownActive && lastState != HF_STATE_SHIP) || crashPassed || inplayFaultPending ||
        !IsReadableSpan((uintptr_t)renderer, 0x1238u))
        return g_orig_render_wait(renderer, ticket);

    uint64_t prev_state = atomic_load(&g_render_wake_state);
    uint32_t active_gen;
    for (;;) {
        active_gen = (RenderWakeGen(prev_state) + 1u) | 1u;
        if (atomic_compare_exchange_weak(&g_render_wake_state, &prev_state,
                                         MakeRenderWakeState(active_gen, 0u)))
            break;
    }
    if (app) atomic_store_explicit(&renderAppDestructorActive, 1, memory_order_relaxed);
    atomic_store_explicit(&renderWaitActive, 1, memory_order_relaxed);
    g_wait_renderer = renderer;
    ULONGLONG start = GetTickCount64();
    g_render_next = start + 250;
    g_render_idle_poll = 0;
    g_render_device = *(void *const *)((uintptr_t)renderer + 0x1168u);
    uint8_t result = g_orig_render_wait(renderer, ticket);
    DWORD error = GetLastError();
    unsigned int csr = _mm_getcsr();
    g_render_device = NULL;
    g_wait_renderer = NULL;
    atomic_store_explicit(&renderWaitActive, 0, memory_order_relaxed);
    if (site == RENDER_CLOSE_RETURN && result != 0u) {
        InterlockedExchange(&g_render_close_clean_ok, 1);
    }
    uint64_t end_state = atomic_load(&g_render_wake_state);
    uint32_t final_wakes = 0u;
    for (;;) {
        final_wakes = (RenderWakeGen(end_state) == active_gen) ? RenderWakeCount(end_state) : 0u;
        if (atomic_compare_exchange_weak(&g_render_wake_state, &end_state,
                                         MakeRenderWakeState(active_gen + 1u, final_wakes)))
            break;
    }
    ULONGLONG elapsed = GetTickCount64() - start;
    if (elapsed >= 250) {
        FlightRecordGuardHit(FR_GK_RENDER, FR_RENDER, 1u,
                             (uint16_t)(elapsed > 0xFFFFULL ? 0xFFFFu : (uint32_t)elapsed));
        char msg[176];
        snprintf(msg, sizeof(msg),
                 "RENDER_CLOSE_WAIT: ticket=%u elapsed_ms=%llu idle_poll=%u shared_wakes=%u native_result=%u caller=+0x%X",
                 ticket, (unsigned long long)elapsed, g_render_idle_poll, final_wakes, (unsigned)result, (unsigned)site);
        LogBoth(msg);
        if (final_wakes > 0u || result == 0u) {
            atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
            char fr_line[256];
            FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "render_wait",
                                        exeBase + site, (uint32_t)elapsed);
            LogBoth(fr_line);
        }
    }
    _mm_setcsr(csr);
    SetLastError(error);
    return result;
}

static uint8_t __fastcall Detour_RenderWait(void *renderer, uint32_t ticket)
{
    return RenderWait(renderer, ticket, (uintptr_t)__builtin_return_address(0));
}

/* Both sides of the same event share a single wake budget. Reserve and refund
 * inside one generation-tagged 64-bit word, and copy/verify the complete
 * singleton -> tm -> shed -> ready_heads chain via ReadProcessMemory. */
static void WakeRenderWorkers(void *device, void *tm)
{
    uint64_t state = atomic_load(&g_render_wake_state);
    uint32_t gen = RenderWakeGen(state);
    if (!IsRenderWaitOrShutdownActive() || (gen & 1u) == 0u || !device || device != g_render_device || !tm ||
        RenderWakeCount(state) >= RENDER_WAKE_LIMIT || crashPassed || inplayFaultPending ||
        g_bikeshed_guard_installed != 1 || !g_tm_singleton_addr) return;

    DWORD error = GetLastError();
    unsigned int csr = _mm_getcsr();
    uintptr_t singleton_tm = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (const void *)g_tm_singleton_addr,
                           &singleton_tm, sizeof(singleton_tm), NULL) ||
        singleton_tm != (uintptr_t)tm) {
        _mm_setcsr(csr);
        SetLastError(error);
        return;
    }

    ULONGLONG due = g_render_next, now = GetTickCount64();
    if (now < due || !atomic_compare_exchange_strong(&g_render_next, &due, now + 50)) {
        _mm_setcsr(csr);
        SetLastError(error);
        return;
    }

    state = atomic_load(&g_render_wake_state);
    for (;;) {
        if (RenderWakeGen(state) != gen || RenderWakeCount(state) >= RENDER_WAKE_LIMIT) {
            _mm_setcsr(csr);
            SetLastError(error);
            return;
        }
        if (atomic_compare_exchange_weak(&g_render_wake_state, &state,
                                         MakeRenderWakeState(gen, RenderWakeCount(state) + 1u)))
            break;
    }

    int woke = 0;
    void *shed = NULL;
    uint32_t cap = 0;
    if (RenderWakeGen(atomic_load(&g_render_wake_state)) == gen &&
        device == g_render_device &&
        ReadVerifiedActiveShed(tm, &shed, &cap, NULL) &&
        WakeStalledWorkers(shed, cap, 1, tm, gen, device)) {
        woke = 1;
    }
    if (!woke) {
        if (g_test_wake_refund_hook) g_test_wake_refund_hook();
        uint64_t cur = atomic_load(&g_render_wake_state);
        while (RenderWakeGen(cur) == gen && RenderWakeCount(cur) > 0u) {
            if (atomic_compare_exchange_weak(&g_render_wake_state, &cur,
                                             MakeRenderWakeState(gen, RenderWakeCount(cur) - 1u)))
                break;
        }
    }
    _mm_setcsr(csr);
    SetLastError(error);
}

static uint8_t RenderPoll(void *device, void *tm, uintptr_t caller)
{
    uint8_t progressed = g_orig_render_poll(device, tm);
    if (!progressed && caller == exeBase + RENDER_POLL_RETURN && device && device == g_render_device) {
        DWORD error = GetLastError();
        unsigned int csr = _mm_getcsr();
        if (!g_render_idle_poll) g_render_idle_poll = 1;
        WakeRenderWorkers(device, tm); /* +52827F already released the queue lock */
        _mm_setcsr(csr);
        SetLastError(error);
    }
    return progressed;
}

static uint8_t __fastcall Detour_RenderPoll(void *device, void *tm)
{
    return RenderPoll(device, tm, (uintptr_t)__builtin_return_address(0));
}

/* A consumer can stall before the device poll ever runs. The game thread
 * pumps windows after an unsignalled 1 ms wait. Copy the renderer and owner
 * pointers safely before handing tm to WakeRenderWorkers. */
static void WindowPump(void *window, uintptr_t caller)
{
    g_orig_window_pump(window);
    uint64_t state = atomic_load(&g_render_wake_state);
    if (caller != exeBase + RENDER_PUMP_RETURN || !IsRenderWaitOrShutdownActive() ||
        (RenderWakeGen(state) & 1u) == 0u ||
        (DWORD)gameThread != GetCurrentThreadId() || !g_wait_renderer ||
        !g_render_device || RenderWakeCount(state) >= RENDER_WAKE_LIMIT ||
        crashPassed || inplayFaultPending || GetTickCount64() < g_render_next) return;
    DWORD error = GetLastError();
    unsigned int csr = _mm_getcsr();
    uintptr_t renderer = (uintptr_t)g_wait_renderer;
    void *tm = NULL;
    void *device = NULL;
    uintptr_t owner = 0;
    HANDLE proc = GetCurrentProcess();
    if (IsReadableSpan(renderer, 0x1238u) &&
        ReadProcessMemory(proc, (const void *)(renderer + 0x1168u), &device, sizeof(device), NULL) &&
        device == g_render_device &&
        ReadProcessMemory(proc, (const void *)(renderer + 0x1230u), &owner, sizeof(owner), NULL) &&
        owner != 0u && IsReadableSpan(owner, 0x88u)) {
        (void)ReadProcessMemory(proc, (const void *)(owner + 0x80u), &tm, sizeof(tm), NULL);
    }
    if (tm) WakeRenderWorkers(device, tm);
    _mm_setcsr(csr);
    SetLastError(error);
}

static void __fastcall Detour_WindowPump(void *window)
{
    WindowPump(window, (uintptr_t)__builtin_return_address(0));
}

/* Remember a successful one-to-one dependency at BOTH endpoints. Reusing
 * either slot invalidates that proof, even on a nine-bit generation wrap.
 * Overlapping links may evict this hint. Never infer a dependency from an
 * address, a task name or a wait duration. No graph lock in engine hooks. */
static _Atomic uint64_t g_last_link[BIKESHED_TRACKED_SLOTS];
static volatile LONG g_reciprocal_cycles;

static void ForgetTaskLinks(const uint32_t *ids, uint32_t count)
{
    if (!ids || count>BIKESHED_TASK_INDEX_MASK) return;
    for (uint32_t i=0;i<count;++i) {
        uint32_t k=(ids[i]&BIKESHED_TASK_INDEX_MASK)-1u;
        if (k<BIKESHED_TRACKED_SLOTS && atomic_load_explicit(g_last_link+k,memory_order_relaxed))
            atomic_store_explicit(g_last_link+k,0,memory_order_relaxed);
    }
}

static int __fastcall Detour_Bikeshed_CreateTasks(
    void* shed, uint32_t count, BikeshedTaskFunc* fns, void** ctxs, const char** names, uint32_t* out_ids)
{
    int ok = g_orig_bikeshed_create(shed, count, fns, ctxs, names, out_ids);
    if (ok != 0) {
        ForgetTaskLinks(out_ids,count);
        return ok;
    }

    DWORD saved_err = GetLastError();
    unsigned int saved_csr = _mm_getcsr();
    if (count == 0u || out_ids == NULL)
    {
        SetLastError(saved_err);
        return 0;
    }

    uint32_t max_tasks = 0u;
    if (shed == NULL || fns == NULL || ctxs == NULL || names == NULL ||
        !BikeshedValidateAndGetMaxTasks(shed, &max_tasks, NULL) || count > max_tasks)
    {
        if (count <= BIKESHED_MAX_SAFE_INVALID_FILL)
        {
            for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
        }
        SetLastError(saved_err);
        return 0;
    }

    /* Per-thread recursion guard via Win32 TlsAlloc/TlsGetValue/TlsSetValue (Proton/Wine dynamic-DLL safe). */
    if (g_drain_tls_index == TLS_OUT_OF_INDEXES || TlsGetValue(g_drain_tls_index) != NULL ||
        !TlsSetValue(g_drain_tls_index, (LPVOID)(uintptr_t)1u))
    {
        for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
        InterlockedIncrement(&g_pool_reentrant_bails);
        SetLastError(saved_err);
        return 0;
    }
    void *owner=ReadTaskManagerForShed(shed);
    InterlockedIncrement(&g_pool_waiters);

    ULONGLONG budget_ms = g_drain_budget_override_ms != 0ULL
                              ? g_drain_budget_override_ms
                              : (IsCleanExitQuitting() ? BIKESHED_DRAIN_QUIT_MS : BIKESHED_DRAIN_LIVE_MS);
    ULONGLONG direct_delay_ms = g_direct_drain_delay_override_ms;
    ULONGLONG start_ms = GetTickCount64();
    uint32_t spins = 0u;
    uint32_t direct_drained = 0u;
    /* Strict Stingray TLS[0x1D8] thread-affinity safety:
     *   - Do not run dedicated Main-only (15..17) or Render-only (18..20) channels
     *     re-entrantly inside CreateTasks.
     *   - Restrict direct Bikeshed_ExecuteOne draining strictly to Channel 10 (D3D12 async resource
     *     context release, whose submitters +0x108FCC/+0x10BF7F/+0x10C05F do not hold [ctx+0x3C8]
     *     during create_tasks) and Stingray's any-thread shared channels {0, 1, 2}. Never touch
     *     role-restricted channels 3..8, 9, 11, or 12..20. */
    uint32_t cursor=0;
    ULONGLONG next_wake=0;
    for (;;)
    {
        ++spins;
        if (ReadTaskManagerForShed(shed)!=owner) break;
        int32_t active=owner ? *(volatile int32_t*)((uintptr_t)owner+0xF4u) : 0;
        ULONGLONG elapsed=GetTickCount64()-start_ms;
        if (budget_ms>BIKESHED_DRAIN_QUIT_MS && IsCleanExitQuitting())
            budget_ms=BIKESHED_DRAIN_QUIT_MS;
        if (elapsed>=budget_ms) break;
        /* The destructor retires the semaphores before clearing the
         * singleton. Never signal a manager with no active workers. */
        if (active>0 && g_fn_wake_workers && elapsed>=next_wake) {
            next_wake=elapsed+10;
            g_fn_wake_workers(owner);
            if (ReadTaskManagerForShed(shed)!=owner) break;
        }
        /* Retry under the caller's FP and error state; keep what native leaves. */
        _mm_setcsr(saved_csr);
        SetLastError(saved_err);
        ok=g_orig_bikeshed_create(shed,count,fns,ctxs,names,out_ids);
        saved_err=GetLastError();
        saved_csr=_mm_getcsr();
        if (ok) break;
        if (owner && g_fn_execute_one && (elapsed>=direct_delay_ms || active<=0)) {
            /* Rotate after each attempt. A continuous stream of resource
             * releases must not starve a shared job which unblocks them. */
            unsigned empty=0, drained=0;
            while (empty<4 && drained<BIKESHED_DIRECT_DRAIN_BATCH) {
                uint8_t ch=kSafeDrainChannels[cursor++ & 3u];
                if (ReadTaskManagerForShed(shed)!=owner || GetTickCount64()-start_ms>=budget_ms) break;
                if (!ReadyChannelHasWork(shed,ch,max_tasks) || !g_fn_execute_one(shed,ch)) {
                    ++empty;
                    continue;
                }
                empty=0;
                ++drained;
                ++direct_drained;
            }
            if (drained) {
                if (ReadTaskManagerForShed(shed)!=owner) break;
                _mm_setcsr(saved_csr);
                SetLastError(saved_err);
                ok=g_orig_bikeshed_create(shed,count,fns,ctxs,names,out_ids);
                saved_err=GetLastError();
                saved_csr=_mm_getcsr();
                if (ok) break;
            }
        }
        if (spins<=16u) (void)SwitchToThread();
        else Sleep(1);
    }

    InterlockedDecrement(&g_pool_waiters);
    TlsSetValue(g_drain_tls_index,NULL);
    if (ok) {
        ForgetTaskLinks(out_ids,count);
        LONG rescues=InterlockedIncrement(&g_pool_rescues);
        FlightRecordGuardHit(FR_GK_BIKESHED, FR_BIKESHED, 1u,
                             (uint16_t)(count > 0xFFFFu ? 0xFFFFu : count));
        if (IsPowerOfTwoOrSmall(rescues)) {
            char msg[256];
            snprintf(msg,sizeof(msg),
                     "BIKESHED_POOL_GUARD: action=rescued rescues=%ld count=%u spins=%u direct_drained=%u elapsed_ms=%lu",
                     (long)rescues,(unsigned)count,(unsigned)spins,(unsigned)direct_drained,
                     (unsigned long)(GetTickCount64()-start_ms));
            LogBoth(msg);
        }
        _mm_setcsr(saved_csr);
        SetLastError(saved_err);
        return ok;
    }

    /* No task was allocated. Callers ignoring failure may enqueue the sentinel:
     * ReadyTasks rejects it and IsTaskComplete treats it as retired. Existing
     * Main/Render jobs remain queued for their owner, never run recursively. */
    for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
    LONG timeouts = InterlockedIncrement(&g_pool_timeouts);
    FlightRecord(FR_BIKESHED, 2u, (uint16_t)(count > 0xFFFFu ? 0xFFFFu : count));
    if (IsPowerOfTwoOrSmall(timeouts))
    {
        ULONGLONG elapsed_ms = GetTickCount64() - start_ms;
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "BIKESHED_POOL_GUARD: action=timeout_fail_closed timeouts=%ld count=%u spins=%u direct_drained=%u elapsed_ms=%lu",
                 (long)timeouts, (unsigned)count, (unsigned)spins, (unsigned)direct_drained, (unsigned long)elapsed_ms);
        LogBoth(msg);
        char fr_line[256];
        FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "pool_timeout",
                                    0u, (uint32_t)elapsed_ms);
        LogBoth(fr_line);
    }
    _mm_setcsr(saved_csr);
    SetLastError(saved_err);
    return 0;
}

static int __fastcall Detour_TaskManager_CreateTasks(
    void* tm, const TaskSpec* specs, uint32_t count, uint32_t queue_group, uint8_t priority, uint32_t* out_ids)
{
    if (count == 0u)
    {
        if (tm == NULL) return 0;
        return g_orig_tm_create(tm, specs, 0u, 0u, 0u, out_ids);
    }

    if (tm == NULL || specs == NULL || out_ids == NULL)
    {
        if (out_ids != NULL && count <= BIKESHED_MAX_SAFE_INVALID_FILL)
        {
            for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
        }
        LONG inv = InterlockedIncrement(&g_tm_invalid_calls);
        if (IsPowerOfTwoOrSmall(inv))
        {
            char msg[192];
            snprintf(msg, sizeof(msg), "BIKESHED_POOL_GUARD: action=tm_create_rejected reason=null_arg count=%u", (unsigned)count);
            LogBoth(msg);
        }
        return 0;
    }

    void* shed = *(void* const*)((uintptr_t)tm + 0xF8u);
    uint32_t max_tasks = 0u;
    if (!BikeshedValidateAndGetMaxTasks(shed, &max_tasks, NULL) || count > max_tasks)
    {
        if (count <= BIKESHED_MAX_SAFE_INVALID_FILL)
        {
            for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
        }
        LONG inv = InterlockedIncrement(&g_tm_invalid_calls);
        if (IsPowerOfTwoOrSmall(inv))
        {
            char msg[192];
            snprintf(msg, sizeof(msg),
                     "BIKESHED_POOL_GUARD: action=tm_create_rejected reason=invalid_shed count=%u max_tasks=%u",
                     (unsigned)count, (unsigned)max_tasks);
            LogBoth(msg);
        }
        return 0;
    }

    for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;

    /* Pass queue_group = 0u, priority = 0u so +0x6261d8 (je +0x6262f9) unconditionally skips +0x626296! */
    int ok = g_orig_tm_create(tm, specs, count, 0u, 0u, out_ids);
    if (!ok)
    {
        for (uint32_t i = 0u; i < count; ++i) out_ids[i] = BIKESHED_INVALID_TASK_ID;
        return 0;
    }

    uint32_t ch32 = queue_group + (uint32_t)priority * 3u;
    if (ch32 != 0u && ch32 < 256u)
    {
        shed = *(void* const*)((uintptr_t)tm + 0xF8u);
        BikeshedTask* tasks = NULL;
        max_tasks = 0u;
        if (BikeshedValidateAndGetMaxTasks(shed, &max_tasks, &tasks))
        {
            uint8_t ch = (uint8_t)ch32;
            uintptr_t ready_heads = *(const uintptr_t*)((uintptr_t)shed + 0x140u);
            uintptr_t ready_idx   = *(const uintptr_t*)((uintptr_t)shed + 0x148u);
            if (ready_heads != 0u && ready_idx > ready_heads && ((uintptr_t)ch << 6) < (ready_idx - ready_heads))
            {
                for (uint32_t t = 0u; t < count; ++t)
                {
                    BikeshedTask* task = BikeshedResolveValidTaskFast(tasks, max_tasks, out_ids[t]);
                    if (task != NULL && task->child_dep_count < BIKESHED_READY_BIAS)
                    {
                        task->channel = ch;
                    }
                }
            }
        }
    }
    return ok;
}

/* IDs have already passed the live generation check. Large batches
 * use one bit per slot, local to this check (no allocation in a hook).
 * An absent second list means check for repeats within the first. */
static __declspec(noinline) int LargeBatchOverlap(const uint32_t *a, uint32_t n,
                                                 const uint32_t *b, uint32_t m,
                                                 uint32_t cap)
{
    uint64_t bits[BIKESHED_TRACKED_SLOTS/64u];
    if (cap>BIKESHED_TRACKED_SLOTS) return 1;
    memset(bits,0,((cap+63u)/64u)*sizeof(bits[0]));
    for (uint32_t i=0;i<n;++i) {
        uint32_t k=(a[i]&BIKESHED_TASK_INDEX_MASK)-1u;
        if (k>=cap) return 1;
        uint64_t bit=1ULL<<(k&63u);
        if (!b && (bits[k>>6]&bit)) return 1;
        bits[k>>6]|=bit;
    }
    for (uint32_t i=0;i<m;++i) {
        uint32_t k=(b[i]&BIKESHED_TASK_INDEX_MASK)-1u;
        if (k>=cap || (bits[k>>6]&(1ULL<<(k&63u)))) return 1;
    }
    return 0;
}

static int SharesTaskSlot(const uint32_t *a, uint32_t n,
                          const uint32_t *b, uint32_t m, uint32_t cap)
{
    /* The usual single-task call should not probe a 4 KiB stack page. */
    if (n>8u && (!b || m>8u) && cap<=BIKESHED_TRACKED_SLOTS)
        return LargeBatchOverlap(a,n,b,m,cap);
    const uint32_t *other=b ? b : a;
    for (uint32_t i=0;i<n;++i)
        for (uint32_t j=0;j<(b ? m : i);++j)
            if (a[i]==other[j]) return 1;
    return 0;
}

static int __fastcall Detour_Bikeshed_AddDependencies(
    void* shed, uint32_t count, const uint32_t* ids, uint32_t dep_count, const uint32_t* dep_ids)
{
    if (shed == NULL || count == 0u || ids == NULL || dep_count == 0u || dep_ids == NULL)
        return 0;

    uint32_t max_tasks = 0u;
    BikeshedTask* tasks = NULL;
    if (!BikeshedValidateAndGetMaxTasks(shed, &max_tasks, &tasks) ||
        count>max_tasks || dep_count>max_tasks || count>UINT32_MAX/dep_count)
        return 0;

    /* Native AddDependencies forms the cross product. A single shared
     * full ID creates a self-edge, permanently consuming the task and
     * blocking every parent. Refuse the transaction before the first
     * link. */
    for (uint32_t i=0;i<count;++i) {
        if (!BikeshedResolveValidTaskFast(tasks,max_tasks,ids[i])) {
            InterlockedIncrement(&g_rejected_task_ids);
            return 0;
        }
    }
    for (uint32_t j=0;j<dep_count;++j) {
        uint32_t dep=dep_ids[j];
        if (!BikeshedResolveValidTaskFast(tasks,max_tasks,dep)) {
            InterlockedIncrement(&g_rejected_task_ids);
            return 0;
        }
    }
    if (SharesTaskSlot(ids,count,dep_ids,dep_count,max_tasks)) {
        InterlockedIncrement(&g_dependency_cycles);
        return 0;
    }
    void *owner=NULL;
    if (count!=1 || dep_count!=1 || max_tasks>BIKESHED_TRACKED_SLOTS ||
        !(owner=ReadTaskManagerForShed(shed)))
        return g_orig_add_dependencies(shed,count,ids,dep_count,dep_ids);

    uint32_t parent=ids[0], child=dep_ids[0];
    uint32_t p=(parent&BIKESHED_TASK_INDEX_MASK)-1u, c=(child&BIKESHED_TASK_INDEX_MASK)-1u;
    if (p>=max_tasks || c>=max_tasks) return 0;
    uint64_t reverse=((uint64_t)child<<32)|parent;
    if (atomic_load_explicit(g_last_link+c,memory_order_acquire)==reverse &&
        atomic_load_explicit(g_last_link+p,memory_order_acquire)==reverse) {
        uint32_t pending=tasks[c].child_dep_count;
        if ((pending & (BIKESHED_READY_BIAS - 1u)) != 0u &&
            tasks[c].task_id==child && tasks[p].task_id==parent) {
            InterlockedIncrement(&g_reciprocal_cycles);
            return 0;
        }
    }
    int added=g_orig_add_dependencies(shed,count,ids,dep_count,dep_ids);
    if (added && ReadTaskManagerForShed(shed)==owner && tasks[p].task_id==parent && tasks[c].task_id==child &&
        (tasks[p].child_dep_count & (BIKESHED_READY_BIAS - 1u)) != 0u) {
        uint64_t edge=((uint64_t)parent<<32)|child;
        atomic_store_explicit(g_last_link+p,edge,memory_order_release);
        atomic_store_explicit(g_last_link+c,edge,memory_order_release);
    }
    return added;
}

static void __fastcall Detour_Bikeshed_ReadyTasks(void* shed, uint32_t count, const uint32_t* ids)
{
    if (shed == NULL || count == 0u || ids == NULL)
        return;

    uint32_t max_tasks = 0u;
    BikeshedTask* tasks = NULL;
    if (!BikeshedValidateAndGetMaxTasks(shed, &max_tasks, &tasks) || count>max_tasks) return;

    /* ReadyTasks subtracts the initial dependency exactly once. Repeating
     * that operation can strand a ready task. Preserve the single native
     * batch for the normal, distinct-ID path. */
    uint32_t i=0;
    for (;i<count;++i) {
        BikeshedTask *t=BikeshedResolveValidTaskFast(tasks,max_tasks,ids[i]);
        if (!t || t->child_dep_count>=BIKESHED_READY_BIAS) break;
    }
    if (i==count && (count==1u || !SharesTaskSlot(ids,count,NULL,0,max_tasks)))
        g_orig_ready_tasks(shed,count,ids);
    else {
        for (i=0;i<count;++i) {
            uint32_t id=ids[i];
            BikeshedTask *t=BikeshedResolveValidTask(shed,id);
            if (t && t->child_dep_count<BIKESHED_READY_BIAS)
                g_orig_ready_tasks(shed,1u,&id);
            else InterlockedIncrement(&g_rejected_task_ids);
        }
    }
    WakeStalledWorkers(shed,max_tasks,0,NULL,0,NULL);
}

static uint8_t __fastcall Detour_TaskManager_IsTaskComplete(void* tm, uint32_t task_id)
{
    if (tm == NULL) return 1u;
    void* shed=*(void* const*)((uintptr_t)tm+0xF8u);
    uint32_t cap=0;
    BikeshedTask *tasks=NULL;
    if (!BikeshedValidateAndGetMaxTasks(shed,&cap,&tasks) ||
        !BikeshedResolveValidTaskFast(tasks,cap,task_id)) {
        if (task_id == BIKESHED_INVALID_TASK_ID || task_id == 0u)
            InterlockedIncrement(&g_rejected_task_ids);
        return 1u;
    }
    uint8_t done=g_orig_is_task_complete(tm,task_id);
    if (!done) WakeStalledWorkers(shed,cap,0,tm,0,NULL);
    return done;
}

/* Install as a unit. A load callback can re-enter while a registration is in flight.
 * Refuse a host without rollback support before installing any task callbacks. */
static void TryInstallBikeshedPoolGuard(const HfApi* hf, HfMod* mod)
{
    if (hf == NULL || mod == NULL || exeBase == 0u)
    {
        LogBoth("ERROR BIKESHED_POOL_GUARD: installed=0 reason=missing_host_or_executable");
        return;
    }
    if (hf->version < 20u || hf->size < offsetof(HfApi, unhook) + sizeof(hf->unhook) ||
        hf->hook == NULL || hf->unhook == NULL)
    {
        LogBoth("ERROR BIKESHED_POOL_GUARD: installed=0 reason=incomplete_api");
        return;
    }

    if (gameBase == 0u && hf->module_base != NULL)
    {
        gameBase = hf->module_base("game.dll", &gameSize);
    }

    if (exeSize < (size_t)BIKESHED_RVA_TM_SINGLETON + sizeof(uintptr_t))
    {
        char msg[224];
        snprintf(msg, sizeof(msg),
                 "ERROR BIKESHED_POOL_GUARD: installed=0 reason=exe_size_too_small size=0x%lX need_rva=+0x%06X",
                 (unsigned long)exeSize, (unsigned)BIKESHED_RVA_TM_SINGLETON);
        LogBoth(msg);
        return;
    }

    const BikeshedPinSpec* failed_pin = NULL;
    if (!BikeshedVerifyAllPins(hf, exeBase, exeSize, &failed_pin))
    {
        char msg[224];
        snprintf(msg, sizeof(msg),
                 "ERROR BIKESHED_POOL_GUARD: installed=0 reason=pin_mismatch symbol=%s rva=+0x%06X",
                 (failed_pin != NULL && failed_pin->symbol != NULL) ? failed_pin->symbol : "unknown",
                 (failed_pin != NULL) ? (unsigned)failed_pin->rva : 0u);
        LogBoth(msg);
        return;
    }

    if (g_drain_tls_index == TLS_OUT_OF_INDEXES)
    {
        g_drain_tls_index = TlsAlloc();
        if (g_drain_tls_index == TLS_OUT_OF_INDEXES)
        {
            LogBoth("ERROR BIKESHED_POOL_GUARD: installed=0 reason=tls_alloc_failed");
            return;
        }
    }

    g_fn_wake_workers   = (TaskManagerWakeAllWorkersFn)(exeBase + (uintptr_t)BIKESHED_RVA_WAKE_WORKERS);
    g_fn_execute_one    = (BikeshedExecuteOneFn)(exeBase + (uintptr_t)BIKESHED_RVA_EXECUTE_ONE);
    g_tm_singleton_addr = exeBase + (uintptr_t)BIKESHED_RVA_TM_SINGLETON;

    typedef struct HookEntry
    {
        const char* symbol;
        uint32_t    rva;
        void*       detour;
        void**      orig;
    } HookEntry;

    const HookEntry required_hooks[] = {
        { "Bikeshed_CreateTasks",          BIKESHED_RVA_CREATE_TASKS,     (void*)(uintptr_t)Detour_Bikeshed_CreateTasks,        (void**)(void*)&g_orig_bikeshed_create },
        { "TaskManager::create_tasks",     BIKESHED_RVA_TM_CREATE_TASKS,  (void*)(uintptr_t)Detour_TaskManager_CreateTasks,     (void**)(void*)&g_orig_tm_create },
        { "Bikeshed_AddDependencies",      BIKESHED_RVA_ADD_DEPENDENCIES, (void*)(uintptr_t)Detour_Bikeshed_AddDependencies,    (void**)(void*)&g_orig_add_dependencies },
        { "Bikeshed_ReadyTasks",           BIKESHED_RVA_READY_TASKS,      (void*)(uintptr_t)Detour_Bikeshed_ReadyTasks,         (void**)(void*)&g_orig_ready_tasks },
        { "TaskManager::is_task_complete", BIKESHED_RVA_TM_IS_COMPLETE,   (void*)(uintptr_t)Detour_TaskManager_IsTaskComplete,  (void**)(void*)&g_orig_is_task_complete }
    };

    for (size_t i = 0u; i < ARRAYSIZE(required_hooks); ++i)
    {
        if (hf->hook(mod, exeBase + (uintptr_t)required_hooks[i].rva, required_hooks[i].detour, required_hooks[i].orig) != 0)
        {
            for (size_t j = i; j > 0u; --j)
                (void)hf->unhook(mod, exeBase + (uintptr_t)required_hooks[j - 1].rva);
            char msg[224];
            snprintf(msg, sizeof(msg),
                     "ERROR BIKESHED_POOL_GUARD: installed=0 reason=hook_failed symbol=%s rva=+0x%06X",
                     required_hooks[i].symbol, (unsigned)required_hooks[i].rva);
            LogBoth(msg);
            return;
        }
    }

    /* Off-hook diagnostic: copy the chain so an unmapped pointer cannot fault. */
    HANDLE proc = GetCurrentProcess();
    uintptr_t tm_ptr = 0u, shed_ptr = 0u;
    uintptr_t header[0x170u / sizeof(uintptr_t)];
    uint32_t initial_max_tasks = 0u;
    if (!ReadProcessMemory(proc, (const void*)g_tm_singleton_addr, &tm_ptr, sizeof(tm_ptr), NULL)) tm_ptr = 0u;
    if (tm_ptr && ReadProcessMemory(proc, (const void*)(tm_ptr + 0xF8u), &shed_ptr, sizeof(shed_ptr), NULL) && shed_ptr &&
        ReadProcessMemory(proc, (const void*)shed_ptr, header, sizeof(header), NULL))
        (void)BikeshedValidateAndGetMaxTasks(header, &initial_max_tasks, NULL);
    InterlockedExchange(&g_bikeshed_guard_installed, 1);
    char msg[224];
    snprintf(msg, sizeof(msg),
             "BIKESHED_POOL_GUARD: installed=1 pins=%u hooks=%u tm_present=%d initial_max_tasks=%u",
             (unsigned)ARRAYSIZE(kBikeshedPins), (unsigned)ARRAYSIZE(required_hooks),
             tm_ptr != 0u, (unsigned)initial_max_tasks);
    LogBoth(msg);
}

static void InstallBikeshedPoolGuard(const HfApi* hf, HfMod* mod)
{
    /* 0 = idle, -1 = installing, 1 = installed. Only a failed attempt may be retried. */
    if (InterlockedCompareExchange(&g_bikeshed_guard_installed, -1, 0) != 0) return;
    TryInstallBikeshedPoolGuard(hf, mod);
    (void)InterlockedCompareExchange(&g_bikeshed_guard_installed, 0, -1);
}

/* Each group installs independently. Its first pins are the hook targets,
 * followed by the witnesses for that build's arguments and branches. */
static const BikeshedPinSpec kScenePins[] = {
    { "SceneGraph",     0x5B3170, "40 55 53 56 57 41 56 48 8D AC 24 00 FF FF FF 48 81 EC 00 02 00 00" },
    { "SceneBatch",     0x596F80, "48 8B C4 4C 89 48 20 4C 89 40 18 55 41 57 48 8D A8 D8 FD FF FF 48 81 EC 18 03 00 00" },
    { "TransformArgs",  0x5B3186, "48 8B BD 50 01 00 00 48 8B D9 45 8B D0 48 8B F2 4E 8D 34 95 00 00 00 00 4B 63 0C 0E" },
    { "LocalPose",      0x5B3223, "48 8B 42 10 49 C1 E2 06 41 0F 10 04 02" },
    { "Topology",       0x5B324C, "48 8B 4E 28" },
    { "NodeType",       0x5B3269, "42 0F B7 04 31" },
    { "ExternalType",   0x5B32B7, "66 83 F8 02 0F 85 CE 03 00 00" },
    { "ExternalIndex",  0x5B32C9, "42 0F B7 44 31 02" },
    { "LinkedPose",     0x5B332C, "48 C1 E0 06 48 03 46 08 F3 0F 59 E0 F3 0F 59 D8 F3 0F 10 44 24 64 0F 28 CC F3 0F 59 48 20" },
    { "LinkedRows",     0x5B334A, "F3 44 0F 59 C0 0F 28 D3 F3 0F 59 50 10" },
    { "InternalType",   0x5B368F, "66 83 F8 01 0F 85 D0 04 00 00 46 0F B7 44 31 02" },
    { "Recurse",        0x5B369F, "48 8B D6 48 8D 4D 00 48 89 7C 24 20 E8 C0 FA FF FF 0F 28 05 99 A0 35 01" },
    { "LocalRoot",      0x5B3B69, "48 8D 54 24 30 48 8B CB E8 3A AD AE FF" },
    { "BatchArgs",      0x596FA0, "4C 8B F9 49 8B D9 48 89 78 E0 4D 8B C8 48 8B FA 44 8B 01 45 85 C0" },
    { "BatchType2",     0x597048, "66 41 83 F9 02 0F 85 E4 05 00 00" },
    { "BatchExtIndex",  0x5970C8, "41 0F B7 42 02 0F 28 C7 F3 41 0F 59 44 38 0C 48 C1 E0 06 49 03 47 08" },
    { "BatchExtLoad",   0x5970F6, "F3 44 0F 59 40 10 F3 44 0F 10 70 08 F3 44 0F 10 78 28" },
    { "InlineGraph",    0x2BD870, "48 8D 41 60 C3" },
    { "LinkParentMap",  0x1AF3EB, "00 48 89 48 18 48 8B 48 38 66 89 14 A9 48 8B 48 38 0F B7 84 24 C0 00 00 00 66 89 44 A9 02" },
};
static const BikeshedPinSpec kBinkPins[] = {
    { "BinkSetInfo",    0x13F5770, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20" },
    { "AlignBuffer",    0x13F579B, "48 8D 87 FF 0F 00 00 33 C9 48 25 00 F0 FF FF 48 89 83 08 01 00 00 48 2B F8" },
    { "RingSize",       0x13F57BB, "48 03 FD 48 89 83 40 01 00 00 48 81 E7 00 00 FE FF 48 03 C7 48 89 83 10 01 00 00" },
    { "IdleCapacity",   0x13F597D, "48 3D 00 00 02 00 0F 82 59 02 00 00" },
    { "DirectRead",     0x13F55DB, "48 8B 8B F8 00 00 00 4C 8D 4C 24 20 4D 8B C4 49 8B D5 E8 3E FA FF FF" }
};
static const BikeshedPinSpec kRenderPins[] = {
    { "RenderWait",    0x106030, "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 20" },
    { "RenderPoll",    0x528210, "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20" },
    { "WindowPump",     0x6156F0, "48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 48 83 EC 70 44 0F B6 71 41" },
    { "WindowFocus",    0x61570E, "FF 15 04 1D DE 00 48 8B F0" },
    { "LoopExit",       0x5A3D0, "48 8B CB E8 D8 F3 02 00 84 C0 75 F4 8B B3 64 04 00 00 48 8B CB E8 E6 BE 01 00" },
    { "AppTeardown",    0x762DF, "48 8B D9 E8 E9 17 01 00" },
    { "BeginBarrier",   RENDER_APP_BEGIN_RETURN - 28, "B2 01 48 8B 89 38 03 00 00 E8 48 E3 07 00 48 8B 8B 38 03 00 00 8B D0 E8 2A E5 07 00" },
    { "EndBarrier",     RENDER_APP_END_RETURN - 24, "B2 01 48 8B CF E8 37 DA 07 00 48 8B 8B 38 03 00 00 8B D0 E8 19 DC 07 00" },
    { "RendererClose",  0x88417, "48 8B BB 38 03 00 00 48 85 FF 74 18 48 8B CF E8 A5 38 07 00" },
    { "FlushBarrier",   RENDER_FLUSH_RETURN - 20, "B2 01 48 8B CB E8 B2 9F 00 00 8B D0 48 8B CB E8 98 A1 00 00" },
    { "WaitTicket",     0x106064, "48 8B 87 E0 14 00 00 48 8D 8F F0 14 00 00 4C 8B 34 F0 48 C7 04 F0 00 00 00 00" },
    { "WaitStart",      0x106098, "83 BF B0 13 00 00 00 74 49 BA 01 00 00 00 FF 15 4C 06 2F 01 85 C0 74 5A 40 B5 01" },
    { "WaitPump",       RENDER_PUMP_RETURN - 16, "48 8B 8F B8 13 00 00 48 8B 0C D9 E8 20 F6 50 00 FF C3 3B DE 75 EA" },
    { "WaitEvent",      0x1060D6, "49 8B 0E BA 01 00 00 00 FF 15 14 06 2F 01 85 C0 75 CB" },
    { "CloseBarrier",  RENDER_CLOSE_RETURN - 17, "B2 01 E8 08 9F 00 00 8B D0 48 8B CB E8 EE A0 00 00" },
    { "BarrierDrain",  0x1132E6, "49 8B 18 80 7B 48 00 74 08 49 8B CE E8 39 88 FF FF 48 8B CB E8 61 67 51 00" },
    { "DrainPoll",     RENDER_POLL_RETURN - 26, "48 8B 95 30 12 00 00 48 8B 8D 68 11 00 00 48 8B 92 80 00 00 00 E8 76 C6 41 00 84 C0 75 12" },
    { "PollUnlock",    0x52827F, "FF 15 C3 E4 EC 00 48 8B 6C 24 40 0F B6 C3 48 8B 5C 24 38 48 8B 74 24 48 48 83 C4 20 5F C3" }
};
static const BikeshedPinSpec kPosePins[] = {
    { "PoseOutput",    0x58E9E0, "40 55 57 41 56 48 8D 6C 24 D0 48 81 EC 30 01 00 00 83 B9 E8 01 00 00 00 4D 8B F0" },
    { "PoseHashTable", 0x58EA21, "F7 B1 EC 01 00 00 48 8B 89 D8 01 00 00 8B C2 48 C1 E0 05 83 7C 08 18 FE" },
    { "PoseDirtyGate", 0x58EAA9, "41 39 5E 58 76 0B 49 8B 46 50 8B 08 83 E1 01" },
    { "PoseSqtBit",    0x58EB6F, "45 8B 48 04 41 8D 49 01 8B D1 48 C1 E9 05 83 E2 1F 8B 0C 88 0F A3 D1" },
    { "PoseSqtLoad",   0x58EB8C, "4B 8D 0C 49 48 C1 E1 04 49 03 4E 18 0F 10 59" },
    { "PoseMatBit",    0x58EDCF, "45 8B 41 04 41 8D 48 01 8B D1 48 C1 E9 05 83 E2 1F 8B 0C 88 0F A3 D1" },
    { "PoseMatLoad",   0x58EDEC, "4B 8D 0C 40 48 C1 E1 04 49 03 4E 18" },
    { "PoseDispatch",  0x1E8726, "48 8B 8E 90 02 00 00 41 B1 01 4D 8B C7 41 8B D4 E8 A5 62 3A 00" }
};
static const BikeshedPinSpec kClothPins[] = {
    { "ClothWorldInit",    0x789F80, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57" },
    { "ClothCalcBytes",    0x7FE250, "8B 41 14 03 41 10 03 41 0C 8D 14 C0 6B 41 08 54" },
    { "ClothAlloc0E0",     0x7FE9D0, "48 89 5C 24 18 48 89 54 24 10 56 48 83 EC 30 48" },
    { "ClothAlloc130",     0x7FEB70, "40 56 48 83 EC 20 4C 8B 05 03 75 FC 01 8B F2 4D" },
    { "ClothFree130",      0x7FECC0, "40 57 48 83 EC 20 48 83 3D B2 73 FC 01 00 8B F9" },
    { "ClothAlloc190",     0x7FED40, "48 89 5C 24 10 55 56 41 56 48 8D AC 24 10 FF FF FF" },
    { "ClothTryAlloc1F0",  0x7FF3C0, "40 53 48 83 EC 20 48 8B 05 B3 6C FC 01 48 8B DA" },
    { "ClothAlloc1F0A",    0x7FF400, "48 83 EC 28 4C 8B 0D 75 6C FC 01 4D 85 C9 74 53" },
    { "ClothAlloc1F0B",    0x7FF470, "48 83 EC 28 4C 8B 0D 05 6C FC 01 4D 85 C9 74 53" },
    { "ClothAlloc1F0C",    0x7FF4E0, "40 57 48 83 EC 20 4C 8B 0D 93 6B FC 01 48 8B FA" },
    { "ClothFree1901F0",   0x7FF5E0, "48 89 5C 24 10 57 48 83 EC 20 48 8B 3D 8F 6A FC 01" },
    { "ClothStep800430",   0x800430, "48 8B C4 F3 0F 11 58 20 55 53 56 41 56 48 8D A8 B8 FE FF FF" },
    { "ClothStep8008A0",   0x8008A0, "48 8B C4 F3 0F 11 58 20 55 53 56 57 48 8D A8 08 FF FF FF" },
    { "ClothStep800BF0",   0x800BF0, "48 8B C4 48 89 58 20 55 56 57 48 8D 68 A8 48 81 EC 40 01 00 00" },
    { "ClothStep800E10",   0x800E10, "48 8B C4 F3 0F 11 58 20 55 53 56 57 48 8D 68 D8" },
    { "ClothStep8010F0",   0x8010F0, "48 8B C4 48 89 50 10 55 53 57 41 55 41 56 48 8D 68 B8" },
    { "ClothStep801530",   0x801530, "48 8B C4 48 89 50 10 55 53 57 41 56 41 57 48 8D 68 C8" },
    { "ClothQuery801A00",  0x801A00, "48 89 5C 24 08 57 48 83 EC 30 48 83 3D 6E 46 FC 01 00" },
    { "ClothUpdate801AE0", 0x801AE0, "48 89 5C 24 08 57 48 83 EC 20 48 83 3D 8E 45 FC 01 00" },
    { "ClothQuery801BA0",  0x801BA0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48" },
    { "ClothInitCaps",     0x78A491, "41 8B 87 84 00 00 00 41 03 87 80 00 00 00 41 03 47 7C 41 B8" },
    { "ClothPoolExhaust",  0x0752F4, "41 C7 06 00 00 00 00 B8 FF FF FF FF" },
    { "ClothLookup0E0",    0x7FE0E0, "48 8B 05 99 7F FC 01 44 8B C9 4C 8B 40 20 8B C1 41 23" },
    { "ClothLookup130",    0x7FE130, "48 8B 05 49 7F FC 01 8B D1 48 C1 EA 1E 44 8B C9 4C 8B 44 D0 28" },
    { "ClothLookup190",    0x7FE190, "48 8B 05 E9 7E FC 01 8B D1 48 C1 EA 1E 44 8B C9 4C 8B 44 D0 48" },
    { "ClothLookup1F0",    0x7FE1F0, "48 8B 05 89 7E FC 01 8B D1 48 C1 EA 1E 44 8B C9 4C 8B 44 D0 68" },
    { "ClothFault801B03",  0x801AFE, "E8 ED C6 FF FF F6 40 06 01 74 62" },
    { "ClothFault801BD4",  0x801BCF, "E8 BC C5 FF FF 48 85 C0 0F 85 AF 00 00 00 48 8B 04 25" }
};
static volatile LONG g_bink_installed, g_scene_installed, g_render_installed, g_pose_installed, g_cloth_installed;

typedef struct GuardHook {
    void *detour;
    void **original;
} GuardHook;

static void InstallGuard(const HfApi *hf, HfMod *mod, volatile LONG *state,
                         const BikeshedPinSpec *pins, size_t count,
                         const GuardHook *hooks, size_t hook_count)
{
    if (InterlockedCompareExchange(state, -1, 0) != 0) return;
    const char *failed = NULL;
    for (size_t i = 0; i < count; ++i) {
        if (!BikeshedPinMatches(hf, exeBase, exeSize, &pins[i])) {
            failed = pins[i].symbol;
            break;
        }
    }
    for (size_t i = 0; !failed && i < hook_count; ++i) {
        if (hf->hook(mod, exeBase + pins[i].rva, hooks[i].detour, hooks[i].original)) {
            failed = pins[i].symbol;
            while (i) hf->unhook(mod, exeBase + pins[--i].rva);
        }
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "%s guard installed=%d pins=%u failed=%s",
             pins[0].symbol, !failed, (unsigned)count, failed ? failed : "none");
    LogBoth(msg);
    InterlockedExchange(state, failed ? 0 : 1);
}

static void OnGameLoaded(HfMod* mod, HfEvent event, void* user)
{
    (void)event;
    (void)user;
    const HfApi* hf = g_hf != NULL ? g_hf : (mod != NULL ? HF_API(mod) : NULL);
    InstallBikeshedPoolGuard(hf, mod);
    if (!hf || !mod || hf->version < 20 || hf->size < offsetof(HfApi, unhook) + sizeof(hf->unhook) ||
        !hf->hook || !hf->unhook) return;
    static const GuardHook bink[] = {
        { (void*)Detour_BinkSetInfo, (void**)&g_orig_bink_set_info }
    };
    static const GuardHook scene[] = {
        { (void*)Detour_SceneGraph_TransformNode, (void**)&g_orig_scene_transform },
        { (void*)Detour_SceneGraph_TransformBatch, (void**)&g_orig_scene_batch }
    };
    static const GuardHook render[] = {
        { (void*)Detour_RenderWait, (void**)&g_orig_render_wait },
        { (void*)Detour_RenderPoll, (void**)&g_orig_render_poll },
        { (void*)Detour_WindowPump, (void**)&g_orig_window_pump }
    };
    static const GuardHook pose[] = {
        { (void*)Detour_PoseOutput_SyncUnit, (void**)&g_orig_pose_output_sync }
    };
    static const GuardHook cloth[] = {
        { (void*)Detour_ClothWorld_InitPools, (void**)&g_orig_cloth_world_init },
        { (void*)Detour_ClothPools_CalcBytes, (void**)&g_orig_cloth_calc_bytes },
        { (void*)Detour_ClothAlloc_0E0,       (void**)&g_orig_cloth_alloc_0e0 },
        { (void*)Detour_ClothAlloc_130,       (void**)&g_orig_cloth_alloc_130 },
        { (void*)Detour_ClothFree_130,        (void**)&g_orig_cloth_free_130 },
        { (void*)Detour_ClothAlloc_190,       (void**)&g_orig_cloth_alloc_190 },
        { (void*)Detour_ClothTryAlloc_1F0,    (void**)&g_orig_cloth_try_alloc_1f0 },
        { (void*)Detour_ClothAlloc_1F0_A,     (void**)&g_orig_cloth_alloc_1f0_a },
        { (void*)Detour_ClothAlloc_1F0_B,     (void**)&g_orig_cloth_alloc_1f0_b },
        { (void*)Detour_ClothAlloc_1F0_C,     (void**)&g_orig_cloth_alloc_1f0_c },
        { (void*)Detour_ClothFree_190_1F0,    (void**)&g_orig_cloth_free_190_1f0 },
        { (void*)Detour_ClothStep_800430,     (void**)&g_orig_cloth_800430 },
        { (void*)Detour_ClothStep_8008A0,     (void**)&g_orig_cloth_8008a0 },
        { (void*)Detour_ClothStep_800BF0,     (void**)&g_orig_cloth_800bf0 },
        { (void*)Detour_ClothStep_800E10,     (void**)&g_orig_cloth_800e10 },
        { (void*)Detour_ClothStep_8010F0,     (void**)&g_orig_cloth_8010f0 },
        { (void*)Detour_ClothStep_801530,     (void**)&g_orig_cloth_801530 },
        { (void*)Detour_ClothQuery_801A00,    (void**)&g_orig_cloth_801a00 },
        { (void*)Detour_ClothUpdate_801AE0,   (void**)&g_orig_cloth_801ae0 },
        { (void*)Detour_ClothQuery_801BA0,    (void**)&g_orig_cloth_801ba0 }
    };
    InstallGuard(hf, mod, &g_bink_installed, kBinkPins, ARRAYSIZE(kBinkPins), bink, ARRAYSIZE(bink));
    InstallGuard(hf, mod, &g_scene_installed, kScenePins, ARRAYSIZE(kScenePins), scene, ARRAYSIZE(scene));
    InstallGuard(hf, mod, &g_render_installed, kRenderPins, ARRAYSIZE(kRenderPins), render, ARRAYSIZE(render));
    InstallGuard(hf, mod, &g_pose_installed, kPosePins, ARRAYSIZE(kPosePins), pose, ARRAYSIZE(pose));
    if (exeSize >= (size_t)CLOTH_RVA_MGR_SINGLETON + sizeof(uintptr_t)) {
        g_cloth_mgr_cell = exeBase + (uintptr_t)CLOTH_RVA_MGR_SINGLETON;
        InstallGuard(hf, mod, &g_cloth_installed, kClothPins, ARRAYSIZE(kClothPins), cloth, ARRAYSIZE(cloth));
    }
    if (hf->size >= offsetof(HfApi, global) + sizeof(hf->global) && hf->global != NULL) {
        g_flight_pm_cell   = hf->global(mod, "PlayerManager");
        g_flight_lu_cell   = hf->global(mod, "LocalUser");
        g_flight_game_cell = hf->global(mod, "Game");
        g_flight_gm_cell   = hf->global(mod, "GameMode");
    }
    uint8_t guard_mask = (uint8_t)(((g_bikeshed_guard_installed == 1) ? 0x01u : 0u) |
                                   ((g_bink_installed == 1) ? 0x02u : 0u) |
                                   ((g_scene_installed == 1) ? 0x04u : 0u) |
                                   ((g_render_installed == 1) ? 0x08u : 0u) |
                                   ((g_pose_installed == 1) ? 0x10u : 0u) |
                                   ((g_cloth_installed == 1) ? 0x20u : 0u));
    FlightRecord(FR_LOAD, guard_mask, 0u);
}

/* ---- Non-Destructive 3s Main-Gameplay-Thread Stall Stack Sampler (#49 / #52 Diagnostics) ------------------------ */

static int IsExecutableAddress(uintptr_t addr)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) != sizeof(mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    DWORD prot = mbi.Protect & 0xFFu;
    return prot == PAGE_EXECUTE || prot == PAGE_EXECUTE_READ ||
           prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_WRITECOPY;
}

static void FormatCodeAddress(uintptr_t addr, char* out, size_t cap)
{
    if (exeBase != 0u && addr >= exeBase && addr < exeBase + exeSize)
    {
        snprintf(out, cap, "exe+0x%lX", (unsigned long)(addr - exeBase));
        return;
    }
    if (gameBase != 0u && addr >= gameBase && addr < gameBase + gameSize)
    {
        snprintf(out, cap, "game+0x%lX", (unsigned long)(addr - gameBase));
        return;
    }
    HMODULE mod = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)addr, &mod) && mod != NULL)
    {
        char path[MAX_PATH];
        DWORD len = GetModuleFileNameA(mod, path, (DWORD)sizeof(path));
        if (len > 0u && len < (DWORD)sizeof(path))
        {
            const char* base_name = path;
            for (const char* p = path; *p != '\0'; ++p)
            {
                if (*p == '\\' || *p == '/') base_name = p + 1;
            }
            snprintf(out, cap, "%s+0x%lX", base_name, (unsigned long)(addr - (uintptr_t)mod));
            return;
        }
    }
    snprintf(out, cap, "0x%" PRIxPTR, addr);
}

/* The watchdog has no engine lifetime guarantee. Read copies only,
 * after resuming the sampled thread, and discard a torn owner. Neither
 * the list head nor its ABA tag is a count of free slots. */
static int SnapshotBikeshed(char *msg, size_t size)
{
    if (g_bikeshed_guard_installed!=1 || !g_tm_singleton_addr) return 0;
    HANDLE proc=GetCurrentProcess();
    uintptr_t tm=0, check=0, shed=0;
    uintptr_t header[0x170u/sizeof(uintptr_t)];
    int32_t active=0;
    uint32_t cap=0, mask=0;
    if (!ReadProcessMemory(proc,(void*)g_tm_singleton_addr,&tm,sizeof(tm),NULL) || !tm ||
        !ReadProcessMemory(proc,(void*)(tm+0xF4u),&active,sizeof(active),NULL) ||
        !ReadProcessMemory(proc,(void*)(tm+0xF8u),&shed,sizeof(shed),NULL) || !shed ||
        !ReadProcessMemory(proc,(void*)shed,header,sizeof(header),NULL) ||
        !BikeshedValidateAndGetMaxTasks(header,&cap,NULL)) return 0;
    uintptr_t heads=header[0x140u/sizeof(uintptr_t)], end=header[0x148u/sizeof(uintptr_t)];
    uint32_t ready[21u*16u];
    if (end-heads<sizeof(ready) ||
        !ReadProcessMemory(proc,(void*)heads,ready,sizeof(ready),NULL)) return 0;
    for (uint32_t i=0;i<21u;++i)
        if (ready[16u*i]&BIKESHED_TASK_INDEX_MASK) mask|=1u<<i;
    if (!ReadProcessMemory(proc,(void*)g_tm_singleton_addr,&check,sizeof(check),NULL) || check!=tm ||
        !ReadProcessMemory(proc,(void*)(tm+0xF8u),&check,sizeof(check),NULL) || check!=shed) return 0;
    snprintf(msg,size,"BIKESHED_STALL: cap=%u free_head=%u dep_head=%u ready_mask=0x%X workers=%d "
             "waiters=%ld wakes=%ld rescues=%ld timeouts=%ld self_edges=%ld rejected=%ld reciprocal=%ld",
             cap,(uint32_t)header[0x40u/sizeof(uintptr_t)]&BIKESHED_TASK_INDEX_MASK,
             (uint32_t)header[0x80u/sizeof(uintptr_t)]&BIKESHED_TASK_INDEX_MASK,
             mask,active,g_pool_waiters,g_pressure_wakes,g_pool_rescues,g_pool_timeouts,
             g_dependency_cycles,g_rejected_task_ids,g_reciprocal_cycles);
    return 1;
}

static void SampleMainThreadStall(DWORD tid, ULONGLONG gap_ms, LONG state)
{
    if (tid == 0u || tid == GetCurrentThreadId()) return;

    if (gameBase == 0u && g_hf != NULL && g_hf->module_base != NULL)
    {
        gameBase = g_hf->module_base("game.dll", &gameSize);
    }

    HANDLE hThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (hThread == NULL)
    {
        hThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, tid);
        if (hThread == NULL) return;
    }

    _Alignas(16) CONTEXT ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    uint64_t raw_stack[STALL_RAW_STACK_WORDS];
    SIZE_T bytes_read = 0u;
    BOOL got_ctx = FALSE;

    /* Suspend strictly around kernel context + stack copy; zero heap/CRT/locks/logging while suspended. */
    if (IsCleanExitQuitting() || SuspendThread(hThread) == (DWORD)-1)
    {
        CloseHandle(hThread);
        return;
    }

    got_ctx = GetThreadContext(hThread, &ctx);
    if (got_ctx && ctx.Rsp != 0ULL)
    {
        uintptr_t rsp_aligned = (uintptr_t)(ctx.Rsp & ~(DWORD64)7u);
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((LPCVOID)rsp_aligned, &mbi, sizeof(mbi)) == sizeof(mbi) && mbi.State == MEM_COMMIT)
        {
            uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
            if (region_end > rsp_aligned)
            {
                SIZE_T avail = region_end - rsp_aligned;
                if (avail > sizeof(raw_stack)) avail = sizeof(raw_stack);
                avail &= ~(SIZE_T)7u;
                if (avail > 0u)
                {
                    (void)ReadProcessMemory(GetCurrentProcess(), (LPCVOID)rsp_aligned, raw_stack, avail, &bytes_read);
                }
            }
        }
    }

    (void)ResumeThread(hThread);
    CloseHandle(hThread);

    if (!got_ctx) return;

    char rip_buf[96];
    FormatCodeAddress((uintptr_t)ctx.Rip, rip_buf, sizeof(rip_buf));

    char stack_buf[448];
    size_t pos = 0u;
    uint32_t found = 0u;
    uintptr_t stall_pc = (uintptr_t)ctx.Rip;
    int rip_in_mod = (exeBase != 0u && stall_pc >= exeBase && stall_pc < exeBase + exeSize) ||
                     (gameBase != 0u && stall_pc >= gameBase && stall_pc < gameBase + gameSize);
    size_t words = bytes_read / sizeof(uint64_t);
    for (size_t i = 0u; i < words && found < STALL_MAX_RETURN_ADDRS; ++i)
    {
        uintptr_t w = (uintptr_t)raw_stack[i];
        int in_exe  = (exeBase != 0u && w >= exeBase && w < exeBase + exeSize);
        int in_game = (!in_exe && gameBase != 0u && w >= gameBase && w < gameBase + gameSize);
        if (!in_exe && !in_game) continue;
        if (!IsExecutableAddress(w)) continue;
        if (!rip_in_mod && found == 0u) stall_pc = w;

        int n = snprintf(stack_buf + pos, sizeof(stack_buf) - pos,
                         "%s%s+0x%lX",
                         found > 0u ? " " : "",
                         in_exe ? "exe" : "game",
                         (unsigned long)(in_exe ? (w - exeBase) : (w - gameBase)));
        if (n <= 0 || (size_t)n >= sizeof(stack_buf) - pos) break;
        pos += (size_t)n;
        ++found;
    }
    if (found == 0u)
    {
        snprintf(stack_buf, sizeof(stack_buf), "none");
    }

    InterlockedIncrement(&g_stall_samples_taken);
    FlightRecord(FR_STALL, (uint8_t)(state >= 0 && state <= 255 ? state : 0),
                 (uint16_t)(gap_ms > 0xFFFFULL ? 0xFFFFu : (uint32_t)gap_ms));
    char msg[640];
    if (SnapshotBikeshed(msg,sizeof(msg))) LogBoth(msg);
    char fr_line[256];
    FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "watchdog_freeze", NULL,
                                stall_pc,
                                (uint32_t)(gap_ms > 0xFFFFFFFFULL ? 0xFFFFFFFFu : gap_ms));
    LogBoth(fr_line);
    snprintf(msg, sizeof(msg),
             "MAIN_THREAD_STALL_SAMPLE: gap_ms=%lu state=%ld tid=%lu rip=%s stack=%s",
             (unsigned long)gap_ms, (long)state, (unsigned long)tid, rip_buf, stack_buf);
    LogBoth(msg);
}

/* ---- 0.2.1 Window, WM_CLOSE, Lua Quit, Watchdog & Teardown VEH -------------------------------------------------- */

typedef struct WindowPoll
{
    DWORD pid;
    int ownedPopupCount;
} WindowPoll;

static BOOL HasNonEmptyRectAndActivatableStyle(HWND hwnd)
{
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) != 0) return FALSE;
    if (!IsIconic(hwnd))
    {
        RECT rc = {0};
        if (!GetWindowRect(hwnd, &rc) || rc.right <= rc.left || rc.bottom <= rc.top) return FALSE;
    }
    return TRUE;
}

static BOOL IsTopLevelGameWindow(HWND hwnd)
{
    return hwnd != NULL && IsWindowVisible(hwnd) &&
           GetAncestor(hwnd, GA_ROOT) == hwnd && GetWindow(hwnd, GW_OWNER) == NULL &&
           HasNonEmptyRectAndActivatableStyle(hwnd);
}

static BOOL IsVisibleOwnedDialogPopup(HWND hwnd)
{
    return hwnd != NULL && IsWindowVisible(hwnd) &&
           GetAncestor(hwnd, GA_ROOT) == hwnd && GetWindow(hwnd, GW_OWNER) != NULL &&
           HasNonEmptyRectAndActivatableStyle(hwnd);
}

static void CancelWatchdogForPriorFault(const char* message)
{
    if (InterlockedExchange(&crashPassed, 1) == 0)
    {
        InterlockedExchange64(&wmCloseMs, 0);
        SetEvent(stopEvent);
        RecordInto(logFile, message);
    }
}

static void NoteWmClose(const char* reason)
{
    if (!InterlockedCompareExchange(&enabled, 0, 0) || InterlockedCompareExchange(&crashPassed, 0, 0)) return;
    if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
    {
        CancelWatchdogForPriorFault("passed on: unhandled fault preceded WM_CLOSE; watchdog cancelled");
        return;
    }
    if (InterlockedCompareExchange64(&wmCloseMs, 0, 0) != 0) return;
    LONGLONG snap = InterlockedCompareExchange64(&tickCount, 0, 0);
    ULONGLONG now = GetTickCount64();
    if (now == 0) now = 1;
    InterlockedExchange64(&wmCloseTickSnap, snap);
    if (InterlockedCompareExchange64(&wmCloseMs, (LONGLONG)now, 0) == 0)
    {
        FlightRecord(FR_QUIT, 2u, 0u);
        Record(reason);
    }
}

static LRESULT CALLBACK InspectCallWndProc(int code, WPARAM wParam, LPARAM lParam)
{
    (void)wParam;
    if (code == HC_ACTION && lParam != 0)
    {
        const CWPSTRUCT* msg = (const CWPSTRUCT*)lParam;
        if (msg->message == WM_CLOSE && IsTopLevelGameWindow(msg->hwnd))
            NoteWmClose("close requested: sent WM_CLOSE on top-level game window; waiting for loop stop (grace 20000 ms)");
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

static LRESULT CALLBACK InspectGetMsgProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HC_ACTION && wParam == PM_REMOVE && lParam != 0)
    {
        const MSG* msg = (const MSG*)lParam;
        if (msg->message == WM_CLOSE && IsTopLevelGameWindow(msg->hwnd))
            NoteWmClose("close requested: posted WM_CLOSE retrieved for top-level game window; waiting for loop stop (grace 20000 ms)");
    }
    return CallNextHookEx(NULL, code, wParam, lParam);
}

static void EnsureThreadCloseHook(DWORD tid)
{
    if (tid == 0) return;
    AcquireSRWLockExclusive(&hookLock);
    LONG n = hookCount;
    for (LONG i = 0; i < n; i++)
    {
        if (hookedThreads[i] == tid)
        {
            ReleaseSRWLockExclusive(&hookLock);
            return;
        }
    }
    if (n < MAX_HOOKED_THREADS)
    {
        HHOOK hc = SetWindowsHookExW(WH_CALLWNDPROC, InspectCallWndProc, NULL, tid);
        HHOOK hg = SetWindowsHookExW(WH_GETMESSAGE, InspectGetMsgProc, NULL, tid);
        if (hc != NULL || hg != NULL)
        {
            hookedThreads[n] = tid;
            callWndHooks[n] = hc;
            getMsgHooks[n] = hg;
            hookCount = n + 1;
        }
    }
    ReleaseSRWLockExclusive(&hookLock);
}

static BOOL CALLBACK InspectWindowCallback(HWND window, LPARAM param)
{
    WindowPoll* poll = (WindowPoll*)param;
    DWORD pid = 0;
    DWORD wndTid = GetWindowThreadProcessId(window, &pid);
    if (wndTid == 0 || pid != poll->pid) return TRUE;
    if (IsTopLevelGameWindow(window))
    {
        RememberShownWindow(window);
        EnsureThreadCloseHook(wndTid);
    }
    else if (IsVisibleOwnedDialogPopup(window))
    {
        poll->ownedPopupCount++;
    }
    return TRUE;
}

static BOOL PollAllShownWindowsDestroyed(int* ownedPopupsOut)
{
    WindowPoll poll;
    poll.pid = GetCurrentProcessId();
    poll.ownedPopupCount = 0;
    if (!EnumWindows(InspectWindowCallback, (LPARAM)&poll))
        InterlockedExchange(&incompleteWindowHistory, 1);
    InterlockedExchange(&ownedPopupsOpen, (LONG)poll.ownedPopupCount);
    if (ownedPopupsOut != NULL) *ownedPopupsOut = poll.ownedPopupCount;
    BOOL allDestroyed = AllShownWindowsDestroyed();
    InterlockedExchange(&windowClosed, (allDestroyed && poll.ownedPopupCount == 0) ? 1 : 0);
    return allDestroyed;
}

static BOOL IsSevereFault(DWORD code)
{
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_IN_PAGE_ERROR ||
           code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_STACK_OVERFLOW ||
           code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == 0xC0000374u || code == 0xC0000409u;
}

static void CommitQuit(void)
{
    if (!InterlockedCompareExchange(&enabled, 0, 0) || InterlockedCompareExchange(&crashPassed, 0, 0)) return;
    if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
    {
        CancelWatchdogForPriorFault("passed on: unhandled fault preceded Application.quit; watchdog cancelled");
        return;
    }
    ULONGLONG now = GetTickCount64();
    if (now == 0) now = 1;
    if (InterlockedCompareExchange64(&quitMs, (LONGLONG)now, 0) != 0) return;
    FlightRecord(FR_QUIT, 1u, 0u);
    SetEvent(quitEvent);
    Record("quit committed: stingray.Application.quit returned; grace 20000 ms");
}

static int FlightSafeRead(const HfApi *hf, uintptr_t address, void *out_buf, size_t bytes)
{
    if (address < 0x10000u || out_buf == NULL || bytes == 0u || bytes > UINTPTR_MAX - address)
        return 0;
    if (hf != NULL &&
        hf->size >= offsetof(HfApi, read) + sizeof(hf->read) &&
        hf->read != NULL) {
        return hf->read(address, out_buf, bytes) == 0;
    }
    DWORD saved_err = GetLastError();
    SIZE_T nread = 0u;
    BOOL ok = ReadProcessMemory(GetCurrentProcess(), (const void *)address, out_buf, bytes, &nread);
    SetLastError(saved_err);
    return ok && nread == bytes;
}

static void FormatLobbyDropDetailTag(char *out, size_t cap, uint32_t drop_why,
                                     uint32_t cur_state, uint32_t cur_role, uint32_t peers_now)
{
    if (!out || cap == 0u) return;
    out[0] = '\0';
    size_t p = 0u;
    FrBufPutChar(out, cap, &p, 'w');
    FrBufPutHex32(out, cap, &p, drop_why);
    FrBufPutChar(out, cap, &p, ',');
    FrBufPutStr(out, cap, &p, FlightStateShort(cur_state));
    FrBufPutChar(out, cap, &p, ',');
    FrBufPutStr(out, cap, &p, FlightRoleShort(cur_role));
    FrBufPutStr(out, cap, &p, ",p");
    FrBufPutU64(out, cap, &p, peers_now);
    uint32_t bk_hits = (uint32_t)InterlockedCompareExchange(&g_pool_rescues, 0, 0) +
                       (uint32_t)InterlockedCompareExchange(&g_pool_timeouts, 0, 0) +
                       (uint32_t)InterlockedCompareExchange(&g_tm_invalid_calls, 0, 0);
    if (bk_hits > 0u) {
        if (bk_hits > 999999u) bk_hits = 999999u;
        FrBufPutStr(out, cap, &p, ",bk");
        FrBufPutU64(out, cap, &p, bk_hits);
    }
}

static void PollFlightCoopAndWorldState(HfMod *mod, const HfApi *hf, uint32_t cur_state, LONGLONG now_ms)
{
    if (cur_state != g_flight_prev_state) {
        uint8_t prev_st = (g_flight_prev_state == 0xFFFFFFFFu) ? 0xFFu : (uint8_t)(g_flight_prev_state & 0xFFu);
        g_flight_prev_state = cur_state;
        FlightRecord(FR_STATE, prev_st, (uint16_t)(cur_state & 0xFFFFu));
    }

    uint32_t drop_why = 0u;
    uint8_t old_role_in_tick = g_flight_prev_role;
    uint8_t cur_role = (old_role_in_tick == 0xFFu) ? (uint8_t)HF_SESSION_SOLO : old_role_in_tick;

    if (hf != NULL && mod != NULL &&
        hf->size >= offsetof(HfApi, session) + sizeof(hf->session) &&
        hf->session != NULL) {
        HfSession sess;
        memset(&sess, 0, sizeof(sess));
        hf->session(mod, &sess); /* Ignore sess.host completely for strict player privacy. */
        cur_role = (uint8_t)(sess.role <= 2u ? sess.role : 3u);
        atomic_store_explicit(&g_flight_cur_role, (uint32_t)cur_role, memory_order_relaxed);
        if (g_flight_prev_role == 0xFFu) {
            g_flight_prev_role = cur_role;
            g_flight_prev_sess_ver = sess.version;
            if (cur_role != HF_SESSION_SOLO) {
                FlightRecord(FR_ROLE, (uint8_t)HF_SESSION_SOLO, (uint16_t)cur_role);
            }
        } else if (cur_role != g_flight_prev_role || sess.version != g_flight_prev_sess_ver) {
            uint8_t prev_r = g_flight_prev_role;
            g_flight_prev_role = cur_role;
            g_flight_prev_sess_ver = sess.version;
            FlightRecord(FR_ROLE, prev_r, (uint16_t)cur_role);
            if (prev_r == HF_SESSION_JOINER && cur_role != HF_SESSION_JOINER) {
                drop_why |= 1u;
            }
        }
    }

    if (hf != NULL && mod != NULL && (!g_flight_last_lobby_poll_ms || now_ms - g_flight_last_lobby_poll_ms >= 250)) {
        g_flight_last_lobby_poll_ms = now_ms;
        if (hf->size >= offsetof(HfApi, browse_state) + sizeof(hf->browse_state) && hf->browse_state != NULL) {
            HfBrowseState bs;
            memset(&bs, 0, sizeof(bs));
            bs.size = sizeof(bs);
            (void)hf->browse_state(mod, &bs);
            uint8_t bst = (uint8_t)(bs.state & 0xFFu);
            if (bst != g_flight_prev_browse) {
                if (bst == HF_BROWSE_INVITED || bst == HF_BROWSE_FAILED || g_flight_prev_browse == HF_BROWSE_INVITED) {
                    FlightRecord(FR_LOBBY, 1u, (uint16_t)bst);
                }
                g_flight_prev_browse = bst;
            }
        }
        if (hf->size >= offsetof(HfApi, sync_state) + sizeof(hf->sync_state) && hf->sync_state != NULL) {
            HfSyncState ss;
            memset(&ss, 0, sizeof(ss));
            ss.size = sizeof(ss);
            if (hf->sync_state(mod, &ss)) {
                uint8_t sst = (uint8_t)(ss.state & 0xFFu);
                if (sst != g_flight_prev_sync) {
                    FlightRecord(FR_LOBBY, 2u, (uint16_t)sst);
                    g_flight_prev_sync = sst;
                }
            }
        }
    }

    if (g_flight_pm_cell || g_flight_lu_cell || g_flight_game_cell || g_flight_gm_cell) {
        uint8_t world_mask = (g_flight_prev_world == 0xFFu) ? 0u : g_flight_prev_world;
        int saw_world_cell = 0;
        uint8_t new_world = 0u;
        uintptr_t gm_obj = 0u;
        if (g_flight_game_cell >= 0x10000u &&
            FlightSafeRead(hf, g_flight_game_cell, &gm_obj, sizeof(gm_obj))) {
            saw_world_cell = 1;
            uintptr_t lvl_ptr = 0u;
            if (gm_obj >= 0x10000u &&
                FlightSafeRead(hf, gm_obj + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr)) &&
                lvl_ptr != 0u) {
                new_world |= 1u;
            }
        }
        uintptr_t mode_obj = 0u;
        if (g_flight_gm_cell >= 0x10000u &&
            FlightSafeRead(hf, g_flight_gm_cell, &mode_obj, sizeof(mode_obj))) {
            saw_world_cell = 1;
            uint8_t gm_buf[0x38u];
            if (mode_obj >= 0x10000u &&
                FlightSafeRead(hf, mode_obj + 0x08u, gm_buf, sizeof(gm_buf))) {
                uint32_t m_active = 0u;
                uintptr_t m_ptr = 0u;
                memcpy(&m_active, gm_buf, sizeof(m_active));
                memcpy(&m_ptr, gm_buf + 0x30u, sizeof(m_ptr));
                if (m_active == 1u || m_ptr != 0u) new_world |= 2u;
            }
        }
        if (saw_world_cell) {
            world_mask = new_world;
            atomic_store_explicit(&g_flight_cur_world, (uint32_t)world_mask, memory_order_relaxed);
            if (g_flight_prev_world == 0xFFu) {
                g_flight_prev_world = world_mask;
                if (world_mask != 0u) FlightRecord(FR_WORLD, 0u, (uint16_t)world_mask);
            } else if (world_mask != g_flight_prev_world) {
                uint8_t old_w = g_flight_prev_world;
                g_flight_prev_world = world_mask;
                FlightRecord(FR_WORLD, old_w, (uint16_t)world_mask);
            }
            if (world_mask == 0u) {
                g_flight_last_remote_cookie = 0ULL;
                g_flight_remote_none_ticks = 0u;
            }
        }

        uintptr_t lu = 0u;
        if (g_flight_lu_cell >= 0x10000u &&
            FlightSafeRead(hf, g_flight_lu_cell, &lu, sizeof(lu))) {
            uint8_t lu_peers[0x18u];
            if (lu >= 0x10000u &&
                FlightSafeRead(hf, lu + 0xB398u, lu_peers, sizeof(lu_peers))) {
                uint64_t self_peer = 0ULL, host_peer = 0ULL;
                memcpy(&self_peer, lu_peers, sizeof(self_peer));
                memcpy(&host_peer, lu_peers + 0x10u, sizeof(host_peer));
                uint8_t hkind = (host_peer == 0ULL)
                    ? (uint8_t)FR_HOST_NONE
                    : ((host_peer == self_peer) ? (uint8_t)FR_HOST_SELF : (uint8_t)FR_HOST_REMOTE);
                if (g_flight_peer_salt == 0ULL) {
                    g_flight_peer_salt = ((uint64_t)now_ms ^ (uint64_t)(uintptr_t)&g_flight_seq) | 0x9E3779B97F4A7C15ULL;
                }
                uint64_t hcookie = (hkind == FR_HOST_REMOTE) ? ((host_peer ^ g_flight_peer_salt) | 1ULL) : 0ULL;
                if (g_flight_prev_host == 0xFFu) {
                    g_flight_prev_host = hkind;
                    if (hkind != FR_HOST_NONE) {
                        FlightRecord(FR_HOST, (uint8_t)FR_HOST_NONE, (uint16_t)hkind);
                    }
                } else if (hkind == FR_HOST_REMOTE &&
                           (g_flight_prev_host == FR_HOST_REMOTE ||
                            (g_flight_prev_host == FR_HOST_NONE && world_mask != 0u)) &&
                           g_flight_last_remote_cookie != 0ULL &&
                           hcookie != g_flight_last_remote_cookie) {
                    g_flight_prev_host = FR_HOST_REMOTE;
                    FlightRecord(FR_HOST, (uint8_t)FR_HOST_REMOTE, (uint16_t)FR_HOST_MIGRATED);
                    drop_why |= 4u;
                } else if (hkind != g_flight_prev_host) {
                    uint8_t old_h = g_flight_prev_host;
                    g_flight_prev_host = hkind;
                    FlightRecord(FR_HOST, old_h, (uint16_t)hkind);
                    if (old_h == FR_HOST_REMOTE && hkind != FR_HOST_REMOTE) {
                        drop_why |= 8u;
                    }
                }
                if (hcookie != 0ULL) {
                    g_flight_last_remote_cookie = hcookie;
                    g_flight_remote_none_ticks = 0u;
                } else if (hkind == FR_HOST_SELF || world_mask == 0u) {
                    g_flight_last_remote_cookie = 0ULL;
                    g_flight_remote_none_ticks = 0u;
                } else if (hkind == FR_HOST_NONE && g_flight_last_remote_cookie != 0ULL) {
                    if (g_flight_remote_none_ticks < 255u) ++g_flight_remote_none_ticks;
                    if (g_flight_remote_none_ticks > 8u) {
                        g_flight_last_remote_cookie = 0ULL;
                    }
                }
            }
        }

        uintptr_t pm = 0u;
        if (g_flight_pm_cell >= 0x10000u &&
            FlightSafeRead(hf, g_flight_pm_cell, &pm, sizeof(pm))) {
            uint32_t pcnt = 0u;
            if (pm >= 0x10000u &&
                FlightSafeRead(hf, pm + 0x84u, &pcnt, sizeof(pcnt)) &&
                pcnt <= 16u) {
                atomic_store_explicit(&g_flight_cur_peers, pcnt, memory_order_relaxed);
                if (g_flight_prev_peers == 0xFFu) {
                    g_flight_prev_peers = (uint8_t)pcnt;
                    if (pcnt >= 2u) FlightRecord(FR_PEERS, 0u, (uint16_t)pcnt);
                } else if ((uint8_t)pcnt != g_flight_prev_peers) {
                    uint8_t old_p = g_flight_prev_peers;
                    g_flight_prev_peers = (uint8_t)pcnt;
                    FlightRecord(FR_PEERS, old_p, (uint16_t)pcnt);
                    if (old_p >= 2u && pcnt <= 1u &&
                        (cur_role == HF_SESSION_JOINER || old_role_in_tick == HF_SESSION_JOINER ||
                         g_flight_prev_host == FR_HOST_REMOTE || (drop_why & 8u) != 0u)) {
                        drop_why |= 2u;
                    }
                }
            }
        }
    }

    if (drop_why != 0u) {
        atomic_fetch_add_explicit(&g_flight_lobby_drops, 1u, memory_order_relaxed);
        uint32_t peers_now = atomic_load_explicit(&g_flight_cur_peers, memory_order_relaxed);
        FlightRecord(FR_DROP, (uint8_t)drop_why, (uint16_t)(peers_now & 0xFFu));
        uint64_t unow = (uint64_t)now_ms;
        uint64_t prev_emit = atomic_load_explicit(&g_flight_last_drop_emit_ms, memory_order_relaxed);
        uint32_t prev_why = atomic_load_explicit(&g_flight_last_drop_emit_why, memory_order_relaxed);
        int window_expired = (prev_emit == 0ULL || unow < prev_emit || (unow - prev_emit) >= FLIGHT_DROP_EMIT_MS);
        int new_migration = ((drop_why & ~prev_why) & 4u) != 0u;
        if (window_expired || new_migration) {
            atomic_store_explicit(&g_flight_last_drop_emit_ms, unow ? unow : 1ULL, memory_order_relaxed);
            atomic_store_explicit(&g_flight_last_drop_emit_why,
                                  window_expired ? drop_why : (prev_why | drop_why),
                                  memory_order_relaxed);
            char drop_detail[40];
            FormatLobbyDropDetailTag(drop_detail, sizeof(drop_detail), drop_why, cur_state, cur_role, peers_now);
            char fr_line[256];
            FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "lobby_drop", drop_detail, 0u, 0u);
            LogBoth(fr_line);
        }
    }
}

static void Tick(HfMod* mod, float dt, void* user)
{
    (void)dt;
    (void)user;
    DWORD tid = GetCurrentThreadId();
    InterlockedCompareExchange(&gameThread, (LONG)tid, 0);
    if (InterlockedCompareExchange(&enabled, 0, 0) &&
        (DWORD)InterlockedCompareExchange(&gameThread, 0, 0) == tid &&
        InterlockedCompareExchange(&gameThreadHooked, 1, 0) == 0)
    {
        EnsureThreadCloseHook(tid);
    }
    LONGLONG curTicks = InterlockedIncrement64(&tickCount);
    LONGLONG nowMs = (LONGLONG)GetTickCount64();
    InterlockedExchange64(&lastTickMs, nowMs);
    const HfApi *hf = mod != NULL ? HF_API(mod) : g_hf;
    uint32_t curState = (hf != NULL && hf->game_state != NULL) ? hf->game_state(mod) : 0u;
    InterlockedExchange(&lastState, (LONG)curState);
    PollFlightCoopAndWorldState(mod, hf, curState, nowMs);
    if (atomic_load_explicit(&g_mbi_tls_cache_enabled, memory_order_relaxed)) {
        LONGLONG prevRefresh = g_last_mbi_tick_refresh_ms;
        if (!prevRefresh || nowMs - prevRefresh >= 250) {
            g_last_mbi_tick_refresh_ms = nowMs;
            atomic_fetch_add_explicit(&g_mbi_cache_epoch, 1ULL, memory_order_release);
        }
        LONGLONG prevStats = g_last_mbi_stats_log_ms;
        if (!prevStats || nowMs - prevStats >= 30000) {
            g_last_mbi_stats_log_ms = nowMs;
            uint64_t inv_free  = atomic_load_explicit(&g_mbi_vm_inv_by_kind[MBI_INV_FREE], memory_order_relaxed);
            uint64_t inv_prot  = atomic_load_explicit(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT], memory_order_relaxed);
            uint64_t inv_unmap = atomic_load_explicit(&g_mbi_vm_inv_by_kind[MBI_INV_UNMAP], memory_order_relaxed);
            uint64_t inv_alloc = atomic_load_explicit(&g_mbi_vm_inv_by_kind[MBI_INV_ALLOC], memory_order_relaxed);
            uint64_t inv_total = inv_free + inv_prot + inv_unmap + inv_alloc;
            char stats_msg[256];
            snprintf(stats_msg, sizeof(stats_msg),
                     "MBI_VM_CACHE: backend=%s epoch=%llu invalidations=%llu free=%llu protect=%llu unmap=%llu alloc=%llu",
                     g_mbi_vm_backend,
                     (unsigned long long)atomic_load_explicit(&g_mbi_cache_epoch, memory_order_relaxed),
                     (unsigned long long)inv_total,
                     (unsigned long long)inv_free, (unsigned long long)inv_prot,
                     (unsigned long long)inv_unmap, (unsigned long long)inv_alloc);
            LogBoth(stats_msg);
        }
    }
    if (atomic_load_explicit(&renderAppDestructorActive, memory_order_relaxed) &&
        tid == (DWORD)gameThread && !g_wait_renderer)
        atomic_store_explicit(&renderAppDestructorActive, 0, memory_order_relaxed); /* resumed after native teardown */
    InterlockedExchange(&inplayFaultPending, 0);
    LogSceneRepair();
    LogPoseRepair();
    LogClothRepair();

    if (InterlockedCompareExchange64(&wmCloseMs, 0, 0) != 0)
    {
        LONGLONG snap = InterlockedCompareExchange64(&wmCloseTickSnap, 0, 0);
        if (curTicks - snap >= WM_CLOSE_RESUME_TICKS && !AllShownWindowsDestroyed())
        {
            if (InterlockedExchange64(&wmCloseMs, 0) != 0)
            {
                FlightRecord(FR_QUIT, 3u, 0u);
                Record("disarmed: gameplay ticks continued after WM_CLOSE; close request not accepted");
            }
        }
    }
}

static int Quit(lua_State* state)
{
    int arguments = lua.gettop(state);
    int type = arguments == 0 ? LUA_TNIL : lua.type(state, 1);
    BOOL clean = type == LUA_TNIL || (type == LUA_TNUMBER && lua.tonumber(state, 1) == 0.0);
    lua.pushvalue(state, LUA_ORIGINAL_QUIT);
    lua.insert(state, 1);
    lua.call(state, arguments, LUA_MULTRET); /* a Lua error propagates without arming the watchdog */
    if (clean) CommitQuit();
    else
    {
        InterlockedExchange(&crashPassed, 1);
        SetEvent(stopEvent);
        atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
        FlightRecord(FR_QUIT, 9u, 1u);
        Record("passed on: Application.quit requested a nonzero or unsupported exit code; watchdog cancelled");
        char fr_line[256];
        FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "nonzero_quit", 0u, 0u);
        LogBoth(fr_line);
    }
    return lua.gettop(state);
}

/* Called inside lua_cpcall, so even an allocation failure while finding the table is a protected Lua error. */
static int WrapQuit(lua_State* state)
{
    lua.pushstring(state, "stingray");
    lua.rawget(state, LUA_GLOBALSINDEX);
    if (lua.type(state, -1) != LUA_TTABLE) return 0;
    lua.pushstring(state, "Application");
    lua.rawget(state, -2);
    if (lua.type(state, -1) != LUA_TTABLE) return 0;
    int application = lua.gettop(state);
    lua.pushstring(state, "quit");
    lua.rawget(state, application);
    uintptr_t native = (uintptr_t)lua.tocfunction(state, -1);
    if (native < exeBase || native - exeBase >= exeSize) return 0;
    /* Keep the original closure as an upvalue, including any engine upvalues of its own. */
    lua.pushstring(state, "quit");
    lua.pushvalue(state, -2);
    lua.pushcclosure(state, Quit, 1);
    lua.rawset(state, application);
    InterlockedExchange(&wrapped, 1);
    Record("ready: wrapped native stingray.Application.quit");
    HF_API(self)->log(self, "quit binding wrapped; watchdog monitors Application.quit (20000 ms), WM_CLOSE teardown (20000 ms), and window destruction (12000 ms)");
    return 0;
}

static int Pcall(lua_State* state, int arguments, int results, int errorFunction)
{
    int result = originalPcall(state, arguments, results, errorFunction);
    if (result != 0 || !InterlockedCompareExchange(&enabled, 0, 0) || InterlockedCompareExchange(&wrapped, 0, 0) != 0 ||
        (DWORD)InterlockedCompareExchange(&gameThread, 0, 0) != GetCurrentThreadId()) return result;
    int top = lua.gettop(state);
    int failed = lua.cpcall(state, WrapQuit, NULL);
    lua.settop(state, top);
    if (failed)
    {
        InterlockedExchange(&wrapped, -1);
        Record("off: protected quit-binding discovery failed");
        HF_API(self)->log(self, "quit-binding discovery failed; window-destruction teardown monitor stays active");
    }
    return result;
}

static void CheckAndSampleMainThreadStall(ULONGLONG now, LONGLONG last, BOOL allDestroyed)
{
    if (last == 0 || now < (ULONGLONG)last || (now - (ULONGLONG)last) < STALL_SAMPLE_THRESHOLD_MS)
        return;

    LONG state = InterlockedCompareExchange(&lastState, 0, 0);
    uint32_t ustate = (uint32_t)state;
    if (ustate != HF_STATE_SHIP && ustate != HF_STATE_PREPARE_SHIP && ustate != HF_STATE_MISSION)
        return;

    if (allDestroyed || IsCleanExitQuitting() ||
        InterlockedCompareExchange(&inplayFaultPending, 0, 0) != 0 ||
        InterlockedCompareExchange(&crashPassed, 0, 0) != 0)
        return;

    DWORD tid = (DWORD)InterlockedCompareExchange(&gameThread, 0, 0);
    if (tid == 0u) return;

    LONGLONG curSnap = InterlockedCompareExchange64(&tickCount, 0, 0);
    LONGLONG prevSampled = InterlockedCompareExchange64(&stallSampledTick, 0, 0);
    if (curSnap == prevSampled) return;
    if (InterlockedCompareExchange64(&stallSampledTick, curSnap, prevSampled) != prevSampled) return;

    SampleMainThreadStall(tid, now - (ULONGLONG)last, state);
}

static DWORD WINAPI Watchdog(void* user)
{
    (void)user;
    HANDLE events[2] = {stopEvent, quitEvent};
    ULONGLONG windowGoneSince = 0;

    for (;;)
    {
        DWORD wait = WaitForMultipleObjects(2, events, FALSE, WATCHDOG_POLL_MS);
        if (wait == WAIT_OBJECT_0) return 0;
        if (wait == WAIT_OBJECT_0 + 1)
        {
            ULONGLONG started = (ULONGLONG)InterlockedCompareExchange64(&quitMs, 0, 0);
            ULONGLONG elapsed = GetTickCount64() - started;
            if (elapsed < QUIT_SLOW_MS &&
                WaitForSingleObject(stopEvent, QUIT_SLOW_MS - (DWORD)elapsed) != WAIT_TIMEOUT) return 0;
            if (InterlockedCompareExchange(&crashPassed, 0, 0)) return 0;
            Record("slow quit: acknowledged 3000 ms ago; waiting for normal teardown; guard_intervention=0");
            FlightRecord(FR_QUIT, 6u, (uint16_t)QUIT_SLOW_MS);
            elapsed = GetTickCount64() - started;
            DWORD remaining = elapsed < QUIT_GRACE_MS ? QUIT_GRACE_MS - (DWORD)elapsed : 0;
            if (WaitForSingleObject(stopEvent, remaining) != WAIT_TIMEOUT || InterlockedCompareExchange(&crashPassed, 0, 0)) return 0;
            if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
            {
                CancelWatchdogForPriorFault("passed on: unhandled fault preceded committed quit; watchdog cancelled");
                return 0;
            }
            atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
            FlightRecord(FR_TEARDOWN, 1u, (uint16_t)QUIT_GRACE_MS);
            {
                char fr_line[256];
                FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "committed_quit", 0u, QUIT_GRACE_MS);
                Record(fr_line);
            }
            Record("guard_intervention=1 reason=committed_quit timeout_ms=20000 TerminateProcess(0)");
            TerminateProcess(GetCurrentProcess(), 0);
            return 0;
        }
        if (wait != WAIT_TIMEOUT) return 0;
        if (!InterlockedCompareExchange(&enabled, 0, 0) || InterlockedCompareExchange(&crashPassed, 0, 0)) continue;

        int ownedPopups = 0;
        BOOL allDestroyed = PollAllShownWindowsDestroyed(&ownedPopups);
        LONGLONG last = InterlockedCompareExchange64(&lastTickMs, 0, 0);
        ULONGLONG now = GetTickCount64();
        BOOL loopStopped = last != 0 && (now - (ULONGLONG)last) >= LOOP_STOPPED_MS;

        CheckAndSampleMainThreadStall(now, last, allDestroyed);

        LONGLONG closeStart = InterlockedCompareExchange64(&wmCloseMs, 0, 0);
        if (closeStart != 0)
        {
            if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
            {
                CancelWatchdogForPriorFault("passed on: unhandled fault preceded WM_CLOSE teardown; watchdog cancelled");
                return 0;
            }
            LONGLONG curTicks = InterlockedCompareExchange64(&tickCount, 0, 0);
            LONGLONG snap = InterlockedCompareExchange64(&wmCloseTickSnap, 0, 0);
            if (curTicks - snap >= WM_CLOSE_RESUME_TICKS && !allDestroyed)
            {
                if (InterlockedExchange64(&wmCloseMs, 0) != 0)
                    Record("disarmed: gameplay ticks continued after WM_CLOSE; close request not accepted");
            }
            else if (ownedPopups > 0)
            {
                /* An owned modal/dialog popup is open; postpone the WM_CLOSE timer until all owned popups close. */
                ULONGLONG resetNow = now == 0 ? 1 : now;
                InterlockedExchange64(&wmCloseMs, (LONGLONG)resetNow);
            }
            else if (ownedPopups == 0 && (loopStopped || allDestroyed) && now >= (ULONGLONG)closeStart &&
                     (now - (ULONGLONG)closeStart) >= QUIT_GRACE_MS && !InterlockedCompareExchange(&crashPassed, 0, 0))
            {
                atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
                FlightRecord(FR_TEARDOWN, 2u, (uint16_t)QUIT_GRACE_MS);
                {
                    char fr_line[256];
                    FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "wm_close", 0u, QUIT_GRACE_MS);
                    Record(fr_line);
                }
                Record("guard_intervention=1 reason=wm_close timeout_ms=20000 TerminateProcess(0)");
                TerminateProcess(GetCurrentProcess(), 0);
                return 0;
            }
        }

        if (allDestroyed && loopStopped && ownedPopups == 0)
        {
            if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
            {
                CancelWatchdogForPriorFault("passed on: unhandled fault preceded window destruction; watchdog cancelled");
                return 0;
            }
            if (windowGoneSince == 0)
            {
                windowGoneSince = now;
                FlightRecord(FR_QUIT, 4u, 0u);
                Record("window destroyed and game loop stopped: teardown grace 12000 ms");
            }
            else if (now - windowGoneSince >= WINDOW_QUIT_GRACE_MS && !InterlockedCompareExchange(&crashPassed, 0, 0))
            {
                atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
                FlightRecord(FR_TEARDOWN, 3u, (uint16_t)WINDOW_QUIT_GRACE_MS);
                {
                    char fr_line[256];
                    FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "abnormal_teardown", "window_destroyed", 0u, WINDOW_QUIT_GRACE_MS);
                    Record(fr_line);
                }
                Record("guard_intervention=1 reason=window_destroyed timeout_ms=12000 TerminateProcess(0)");
                TerminateProcess(GetCurrentProcess(), 0);
                return 0;
            }
        }
        else
        {
            windowGoneSince = 0;
        }
    }
}

static void RecordFaultFlightSummary(const EXCEPTION_RECORD *record, const char *trig)
{
    uint8_t exc_tag = FlightExcTagFromCode(record->ExceptionCode);
    uintptr_t faddr = (uintptr_t)record->ExceptionAddress;
    uint16_t rva_tag = 0u;
    if (exeBase != 0u && faddr >= exeBase && faddr < exeBase + exeSize) {
        rva_tag = (uint16_t)(((faddr - exeBase) >> 4) & 0xFFFFu);
    }
    uint64_t now_ms = FlightNowMsFast();
    FlightRecordAt(now_ms, FR_FAULT, exc_tag, rva_tag);
    uint64_t prev_ms = atomic_load_explicit(&g_flight_last_fault_emit_ms, memory_order_relaxed);
    if (prev_ms != 0ULL && now_ms >= prev_ms && (now_ms - prev_ms) < FLIGHT_FAULT_EMIT_MS &&
        trig != NULL && trig[0] == 'f') {
        return;
    }
    atomic_store_explicit(&g_flight_last_fault_emit_ms, now_ms ? now_ms : 1ULL, memory_order_relaxed);
    char fr_line[256];
    FormatFlightRecorderSummary(fr_line, sizeof(fr_line), trig ? trig : "fault",
                                FlightExcShort(exc_tag), faddr, 0u);
    RecordInto(logFile, fr_line);
}

static LONG CALLBACK Fault(EXCEPTION_POINTERS* info)
{
    if (!InterlockedCompareExchange(&enabled, 0, 0)) return EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD* record = info->ExceptionRecord;
    BOOL committedQuit = InterlockedCompareExchange64(&quitMs, 0, 0) != 0;
    BOOL wmCloseActive = InterlockedCompareExchange64(&wmCloseMs, 0, 0) != 0;
    BOOL hasOwnedPopups = InterlockedCompareExchange(&ownedPopupsOpen, 0, 0) > 0;
    BOOL destroyedWindow = !hasOwnedPopups &&
                           (InterlockedCompareExchange(&windowClosed, 0, 0) != 0 || AllShownWindowsDestroyed());

    if (!committedQuit && (!wmCloseActive || hasOwnedPopups) && !destroyedWindow)
    {
        /* Latch an in-play severe fault without disarming caught SEH probes (the next game Tick clears it);
         * if a real crash destroys or closes the window before Tick ever runs again, Watchdog & Fault cancel cleanly. */
        if (IsSevereFault(record->ExceptionCode))
        {
            InterlockedExchange(&inplayFaultPending, 1);
            RecordFaultFlightSummary(record, "fault");
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }

    if (InterlockedCompareExchange(&inplayFaultPending, 0, 0))
    {
        CancelWatchdogForPriorFault("passed on: unhandled fault preceded quit/window close; watchdog cancelled");
        return EXCEPTION_CONTINUE_SEARCH;
    }

    LONGLONG last = InterlockedCompareExchange64(&lastTickMs, 0, 0);
    ULONGLONG idle = last == 0 ? 0 : GetTickCount64() - (ULONGLONG)last;
    LONG state = InterlockedCompareExchange(&lastState, 0, 0);
    uint32_t ustate = (uint32_t)state;
    BOOL validTeardownState = idle >= LOOP_STOPPED_MS || destroyedWindow ||
                              (committedQuit && (ustate == HF_STATE_TITLE || ustate == HF_STATE_SHIP));

    if (!committedQuit && !validTeardownState)
    {
        /* WM_CLOSE was observed < 150 ms ago while ticks are still running and the window is still alive;
         * treat any severe fault here as an in-play crash rather than a teardown fault. */
        if (IsSevereFault(record->ExceptionCode))
        {
            InterlockedExchange(&inplayFaultPending, 1);
            RecordFaultFlightSummary(record, "fault");
            CancelWatchdogForPriorFault("passed on: severe fault occurred while gameplay ticks were still active; watchdog cancelled");
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }

    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        (uintptr_t)record->ExceptionAddress == exeBase + TEARDOWN_FAULT_RVA && last != 0 &&
        validTeardownState && !InterlockedCompareExchange(&crashPassed, 0, 0))
    {
        atomic_fetch_add_explicit(&g_flight_teardown_hits, 1u, memory_order_relaxed);
        RecordFaultFlightSummary(record, "abnormal_teardown");
        const char* kind = committedQuit ? "committed" : (wmCloseActive ? "wm-close" : "window-destroyed");
        char line[224];
        wsprintfA(line, "guard_intervention=1 reason=%s teardown fault at +0x%X; idle %lu ms, state %ld; TerminateProcess(0)",
                  kind, TEARDOWN_FAULT_RVA, (unsigned long)idle, state);
        RecordInto(logFile, line);
        TerminateProcess(GetCurrentProcess(), 0);
    }
    else if (IsSevereFault(record->ExceptionCode))
    {
        InterlockedExchange(&crashPassed, 1);
        InterlockedExchange64(&wmCloseMs, 0);
        SetEvent(stopEvent);
        RecordFaultFlightSummary(record, "fault");
        char line[192];
        wsprintfA(line, "passed on: exception 0x%X after quit; watchdog cancelled", record->ExceptionCode);
        RecordInto(logFile, line);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static int OpenLog(void)
{
    wchar_t path[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH - 40);
    if (n == 0 || n >= MAX_PATH - 40) return 1;
    lstrcatW(path, L"\\Clonedivers");
    CreateDirectoryW(path, NULL);
    lstrcpyW(normalLogPath, path);
    lstrcatW(normalLogPath, L"\\clean-exit.log");
    lstrcatW(path, L"\\clean-exit.journal");
    logFile = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                          OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return logFile == INVALID_HANDLE_VALUE;
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (hf->version < 20 || hf->size < offsetof(HfApi, game_state) + sizeof hf->game_state) return 1;
    if (hf->build_id() == NULL || lstrcmpA(hf->build_id(), "25480438") != 0) return 1;
    g_hf = hf;
    self = mod;
    exeBase = hf->module_base("helldivers2.exe", &exeSize);
    if (exeBase == 0 || exeSize == 0 || OpenLog()) return 1;
    HMODULE module = GetModuleHandleW(L"lua51.dll");
#define LUA_API(field, name) do { *(FARPROC*)(void*)&lua.field = GetProcAddress(module, name); if (!lua.field) goto failed; } while (0)
    if (module == NULL) goto failed;
    LUA_API(gettop, "lua_gettop");
    LUA_API(settop, "lua_settop");
    LUA_API(pushstring, "lua_pushstring");
    LUA_API(rawget, "lua_rawget");
    LUA_API(rawset, "lua_rawset");
    LUA_API(type, "lua_type");
    LUA_API(tonumber, "lua_tonumber");
    LUA_API(tocfunction, "lua_tocfunction");
    LUA_API(pushvalue, "lua_pushvalue");
    LUA_API(pushcclosure, "lua_pushcclosure");
    LUA_API(insert, "lua_insert");
    LUA_API(call, "lua_call");
    LUA_API(cpcall, "lua_cpcall");
#undef LUA_API
    uintptr_t pcall = (uintptr_t)GetProcAddress(module, "lua_pcall");
    if (pcall == 0) goto failed;
    quitEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (quitEvent == NULL || stopEvent == NULL) goto failed;
    worker = CreateThread(NULL, 0, Watchdog, NULL, 0, NULL);
    if (worker == NULL) goto failed;
    faultHandler = AddVectoredExceptionHandler(1, Fault);
    if (faultHandler == NULL || hf_on_game_thread(mod, Tick, NULL) != 0) goto failed;
    if (hf->hook(mod, pcall, (void*)(uintptr_t)Pcall, (void**)(void*)&originalPcall) != 0) goto failed;
    {
        uint64_t boot_now = FlightNowMsFast();
        atomic_store_explicit(&g_flight_boot_ms, boot_now ? boot_now : 1ULL, memory_order_relaxed);
        g_flight_peer_salt = (boot_now ^ (uint64_t)(uintptr_t)&g_flight_seq) | 0x9E3779B97F4A7C15ULL;
        FlightRecordAt(boot_now, FR_BOOT, 0u, 0u);
    }
    if (hf->on != NULL)
    {
        InstallMbiVmInvalidationHooks(hf, mod);
        InstallCleanProcessExitHook(hf, mod);
        if (hf->on(mod, HF_EVENT_GAME_LOADED, OnGameLoaded, NULL) != 0)
        {
            LogBoth("ERROR BIKESHED_POOL_GUARD: installed=0 reason=on_game_loaded_refused");
        }
    }
    InterlockedExchange(&enabled, 1);
    Record("loaded v" CLEAN_EXIT_VERSION ": ClothPool, SceneGraph, PoseOutput, Bikeshed guards and lock-free co-op flight recorder armed for GAME_LOADED; monitoring quit binding, WM_CLOSE, window destruction, and 3s stalls");
    hf->log(mod, "clean exit " CLEAN_EXIT_VERSION " loaded; ClothPool, SceneGraph, PoseOutput, Bikeshed guards and lock-free co-op flight recorder armed for HF_EVENT_GAME_LOADED + shutdown watchdog & 3s stall sampler active");
    return 0;

failed:
    Record("off: initialization failed");
    if (faultHandler != NULL) RemoveVectoredExceptionHandler(faultHandler);
    if (worker != NULL) { SetEvent(stopEvent); WaitForSingleObject(worker, INFINITE); CloseHandle(worker); }
    if (stopEvent != NULL) CloseHandle(stopEvent);
    if (quitEvent != NULL) CloseHandle(quitEvent);
    CloseHandle(logFile);
    logFile = INVALID_HANDLE_VALUE;
    hf->log(mod, "clean exit initialization failed; no recovery armed");
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    (void)hinstDLL;
    if (fdwReason == DLL_PROCESS_DETACH && lpvReserved == NULL)
    {
        DWORD tls = (DWORD)InterlockedExchange((volatile LONG*)&g_drain_tls_index, (LONG)TLS_OUT_OF_INDEXES);
        if (tls != TLS_OUT_OF_INDEXES)
        {
            TlsFree(tls);
        }
    }
    return TRUE;
}

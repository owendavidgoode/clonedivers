/* C11 unit & binary-capture verification suite for Clonedivers Clean Exit v0.3.10:
 *   1. Fast path + channel calculation (queue_group + priority * 3, e.g. 1 + 3*3 = 10) + OOB channel safety.
 *   2. Transient 8,192-slot Bikeshed exhaustion rescued via worker wake (+0x625F80) + Channel 10 ExecuteOne
 *      drain (+0x624D00), both live (active_workers > 0 after 15 ms) and teardown (active_workers == 0
 *      immediate drain), plus Win32 TlsAlloc per-thread recursion guard.
 *   3. Hard unrecoverable exhaustion (0xFFFFFFFFu fail-closed) + exact #53 / #50 stack garbage TaskIDs
 *      (0x0798ab90, 0x6c7102e0) rejected safely by create_tasks (+0x626296 100% bypassed), ReadyTasks,
 *      AddDependencies, and is_task_complete.
 *   4. Prologue & singleton witness pin verification against unpacked Build 25480438
 *      capture-helldivers2.exe-00001000.bin (both SDK 13+ code_matches and hf->read fallback), fail-open
 *      single-byte mismatch checks, rollback on failed registration, and stall sampler verification.
 *   5. SceneGraph recursion, read-only topology, invalid links, native close waits and window pumps.
 *
 * Build with:
 *   zig cc -std=c11 -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -I <sdk> -I src tests/test_bikeshed_guard.c -o build/test_bikeshed_guard.exe -luser32
 */
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/clean_exit.c"

struct HfMod
{
    const HfApi* api;
};

#define MOCK_MAX_TASKS       8192u
#define MOCK_NUM_CHANNELS    192u
#define MOCK_MAX_DEPS        32768u
#define MOCK_HD2_IMAGE_SIZE  0x039E8000u
#define ISSUE_53_GARBAGE_ID  0x0798AB90u
#define ISSUE_50_GARBAGE_ID  0x6C7102E0u

typedef struct MockDepLink
{
    uint32_t parent_idx0;
    uint32_t next_dep_idx1;
} MockDepLink;

/* Contiguous Stingray Bikeshed block matching Bikeshed_Create (+0x623b50 / +0x6256cc):
 *   +0x00000: header (0x180 bytes)
 *   +0x00180: m_ReadyHeads (192 * 64-byte cache-line heads = 0x3000 / 0x2FC4 bytes)
 *   +0x03144: m_ReadyIndexes (max_tasks * 4)
 *   +0x0B144: m_FreeNextIndexes (max_tasks * 4)
 *   +0x13144: m_DependencyFreeNextIndexes (32768 * 4 = 0x20000)
 *   +0x33144: m_Tasks (max_tasks * 40)   <-- exact 0x0e1a31c4 - 0x0e170080 in Issue #53!
 *   +0x83144: m_DependencyIndexes (32768 * 8) */
typedef struct MockBikeshedArena
{
    uint8_t*      raw;
    size_t        raw_bytes;
    uint8_t*      shed;
    uint32_t*     ready_heads_base;
    uint32_t*     ready_indexes;
    uint32_t*     free_next_indexes;
    uint32_t*     dep_free_next;
    BikeshedTask* tasks;
    MockDepLink*  dep_links;
    uint32_t      max_tasks;
    uint32_t      generation;
} MockBikeshedArena;

typedef struct MockTaskManager
{
    uint8_t          pad00[0xF4];
    volatile int32_t active_workers; /* +0xF4 */
    void*            bikeshed;       /* +0xF8 */
} MockTaskManager;

HF_ASSERT_OFFSET(MockTaskManager, active_workers, 0xF4);
HF_ASSERT_OFFSET(MockTaskManager, bikeshed, 0xF8);

static MockBikeshedArena g_arena;
static MockTaskManager   g_mock_tm;
static void*             g_mock_tm_singleton;

static atomic_uint g_mock_orig_create_calls;
static atomic_uint g_mock_wake_calls;
static atomic_uint g_mock_execute_one_calls;
static atomic_uint g_mock_execute_one_channel_mask;
static atomic_uint g_mock_executed_tasks;
static atomic_uint g_mock_ready_calls;
static atomic_uint g_mock_add_dep_calls;
static atomic_uint g_mock_force_fail_creates;

static char        g_last_hf_log[1024];
static char        g_hf_log_ring[16][512];
static atomic_uint g_hf_log_count;

static void MockHfLog(HfMod* mod, const char* fmt, ...)
{
    (void)mod;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_last_hf_log, sizeof(g_last_hf_log), fmt, ap);
    va_end(ap);
    unsigned idx = atomic_fetch_add(&g_hf_log_count, 1u);
    snprintf(g_hf_log_ring[idx & 15u], sizeof(g_hf_log_ring[0]), "%s", g_last_hf_log);
}

static uint32_t* ChannelHeadPtr(MockBikeshedArena* a, uint8_t ch)
{
    return (uint32_t*)((uintptr_t)a->ready_heads_base + ((uintptr_t)ch << 6));
}

static uint32_t ReadMockHead(const uint8_t* bytes)
{
    uint32_t value;
    memcpy(&value, bytes, sizeof value);
    return value;
}

static void WriteMockHead(uint8_t* bytes, uint32_t value)
{
    memcpy(bytes, &value, sizeof value);
}

static void PutMockAddress(uint8_t* bytes, uintptr_t value)
{
    memcpy(bytes, &value, sizeof value);
}

static void MockBikeshedInit(MockBikeshedArena* a, uint32_t max_tasks)
{
    memset(a, 0, sizeof(*a));
    a->max_tasks = max_tasks;
    a->generation = 1u;
    size_t off_ready_heads = 0x180u;
    size_t off_ready_idx   = 0x3144u;
    size_t off_free_next   = off_ready_idx + (size_t)max_tasks * sizeof(uint32_t);
    size_t off_dep_free    = off_free_next + (size_t)max_tasks * sizeof(uint32_t);
    size_t off_tasks       = off_dep_free + (size_t)MOCK_MAX_DEPS * sizeof(uint32_t);
    size_t off_deps        = off_tasks + (size_t)max_tasks * sizeof(BikeshedTask);
    a->raw_bytes           = off_deps + (size_t)MOCK_MAX_DEPS * sizeof(MockDepLink);

    if (max_tasks == 8192u)
    {
        /* Exact #50 / #53 offset check: 0x23144 + 8192*8 == 0x33144 */
        assert(off_tasks == 0x33144u);
    }

    a->raw = (uint8_t*)calloc(1u, a->raw_bytes);
    assert(a->raw != NULL);
    a->shed              = a->raw;
    a->ready_heads_base  = (uint32_t*)(a->shed + off_ready_heads);
    a->ready_indexes     = (uint32_t*)(a->shed + off_ready_idx);
    a->free_next_indexes = (uint32_t*)(a->shed + off_free_next);
    a->dep_free_next     = (uint32_t*)(a->shed + off_dep_free);
    a->tasks             = (BikeshedTask*)(a->shed + off_tasks);
    a->dep_links         = (MockDepLink*)(a->shed + off_deps);

    PutMockAddress(a->shed + 0x140u, (uintptr_t)a->ready_heads_base);
    PutMockAddress(a->shed + 0x148u, (uintptr_t)a->ready_indexes);
    PutMockAddress(a->shed + 0x150u, (uintptr_t)a->free_next_indexes);
    PutMockAddress(a->shed + 0x158u, (uintptr_t)a->dep_free_next);
    PutMockAddress(a->shed + 0x160u, (uintptr_t)a->tasks);
    PutMockAddress(a->shed + 0x168u, (uintptr_t)a->dep_links);

    /* Populate 1-based free task list [1 .. max_tasks], terminating in 0 (EMPTY). */
    for (uint32_t i = 0u; i < max_tasks; ++i)
    {
        a->free_next_indexes[i] = (i + 1u < max_tasks) ? (i + 2u) : 0u;
        a->tasks[i].task_id = ((a->generation & 0x1FFu) << 23) | (i + 1u);
        a->tasks[i].child_dep_count = 0u;
    }
    WriteMockHead(a->shed + 0x40u, 1u); /* m_FreeTaskHead = slot 1 */

    for (uint32_t d = 0u; d < MOCK_MAX_DEPS; ++d)
    {
        a->dep_free_next[d] = (d + 1u < MOCK_MAX_DEPS) ? (d + 2u) : 0u;
    }
    WriteMockHead(a->shed + 0x80u, 1u); /* m_FreeDependencyHead = 1 */
}

static void MockBikeshedFree(MockBikeshedArena* a)
{
    free(a->raw);
    memset(a, 0, sizeof(*a));
}

/* Mock of native Bikeshed_CreateTasks (+0x623E50): pops freelist or returns 0 WITHOUT writing out_ids! */
static int __fastcall MockOrig_Bikeshed_CreateTasks(
    void* shed, uint32_t count, BikeshedTaskFunc* fns, void** ctxs, const char** names, uint32_t* out_ids)
{
    atomic_fetch_add(&g_mock_orig_create_calls, 1u);
    if (shed == NULL || count == 0u || fns == NULL || ctxs == NULL || names == NULL || out_ids == NULL)
        return 0;
    if (atomic_load(&g_mock_force_fail_creates))
        return 0;

    assert(shed == g_arena.shed);
    /* Verify enough free slots exist before popping, matching Bikeshed's multi-pop transaction. */
    uint32_t cur = ReadMockHead(g_arena.shed + 0x40u) & BIKESHED_TASK_INDEX_MASK;
    uint32_t avail = 0u;
    while (cur != 0u && avail < count)
    {
        ++avail;
        cur = g_arena.free_next_indexes[cur - 1u] & BIKESHED_TASK_INDEX_MASK;
    }
    if (avail < count)
    {
        /* Exact +0x623fc8 bug trigger: returns 0 WITHOUT writing out_ids! */
        return 0;
    }

    for (uint32_t i = 0u; i < count; ++i)
    {
        uint32_t head = ReadMockHead(g_arena.shed + 0x40u) & BIKESHED_TASK_INDEX_MASK;
        assert(head >= 1u && head <= g_arena.max_tasks);
        uint32_t next = g_arena.free_next_indexes[head - 1u] & BIKESHED_TASK_INDEX_MASK;
        WriteMockHead(g_arena.shed + 0x40u, next);

        BikeshedTask* t = &g_arena.tasks[head - 1u];
        /* Match helldivers2.exe+0x62403d: mov [r9], ebp (0u pending child dependencies on creation). */
        t->child_dep_count = 0u;
        t->channel = 0u;
        t->parent_dep_hi[0] = 0u;
        t->parent_dep_hi[1] = 0u;
        t->parent_dep_hi[2] = 0u;
        t->fn = fns[i];
        t->ctx = ctxs[i];
        t->name = names[i];
        out_ids[i] = t->task_id;
    }
    return 1;
}

/* Mock of native TaskManager::create_tasks (+0x626020),INCLUDING the exact +0x6261c9..+0x626296 bug!
 * If Hook #2 ever failed to pass queue_group==0 && priority==0, any 0 return or OOB ID would abort here! */
static int __fastcall MockOrig_TaskManager_CreateTasks(
    void* tm, const TaskSpec* specs, uint32_t count, uint32_t queue_group, uint8_t priority, uint32_t* out_ids)
{
    if (count == 0u) return 1;
    BikeshedTaskFunc stack_fns[64];
    void*            stack_ctxs[64];
    const char*      stack_names[64];
    assert(count <= 64u);
    for (uint32_t i = 0u; i < count; ++i)
    {
        stack_fns[i]   = specs[i].fn;
        stack_ctxs[i]  = specs[i].ctx;
        stack_names[i] = specs[i].name;
    }
    void* shed = *(void* const*)((uintptr_t)tm + 0xF8u);
    /* Native +0x6261c4 calls +0x623E50 (which enters Hook #1 Detour_Bikeshed_CreateTasks!). */
    int esi = Detour_Bikeshed_CreateTasks(shed, count, stack_fns, stack_ctxs, stack_names, out_ids);

    /* Exact +0x6261c9..+0x626296 simulation: */
    uint32_t edx = queue_group + (uint32_t)priority * 3u;
    if (edx != 0u)
    {
        /* If Hook #2 did NOT zero queue_group and priority, native code falls straight into +0x626296! */
        fprintf(stderr, "FATAL: +0x626296 path was NOT bypassed (edx=%u)!\n", (unsigned)edx);
        abort();
    }
    return esi;
}

static void RetireTaskSlot(MockBikeshedArena* a, uint32_t idx1)
{
    assert(idx1 >= 1u && idx1 <= a->max_tasks);
    BikeshedTask* t = &a->tasks[idx1 - 1u];
    /* Release any parent dependencies waiting on this child */
    uint32_t dep_idx1 = ((uint32_t)t->parent_dep_hi[0]) |
                        ((uint32_t)t->parent_dep_hi[1] << 8) |
                        ((uint32_t)t->parent_dep_hi[2] << 16);
    t->parent_dep_hi[0] = t->parent_dep_hi[1] = t->parent_dep_hi[2] = 0u;
    while (dep_idx1 != 0u)
    {
        assert(dep_idx1 <= MOCK_MAX_DEPS);
        MockDepLink* link = &a->dep_links[dep_idx1 - 1u];
        uint32_t next_dep = link->next_dep_idx1;
        uint32_t p_idx0 = link->parent_idx0;
        assert(p_idx0 < a->max_tasks);
        BikeshedTask* parent = &a->tasks[p_idx0];
        if (parent->child_dep_count > 0u)
        {
            --parent->child_dep_count;
            /* If parent was already readied (has BIKESHED_READY_BIAS + 1 -> BIKESHED_READY_BIAS + 0?
             * In Bikeshed, ReadyTasks decrements the initial 1 and adds READY_BIAS, so ready count == READY_BIAS). */
            if (parent->child_dep_count == BIKESHED_READY_BIAS)
            {
                uint32_t p_idx1 = p_idx0 + 1u;
                uint32_t* head = ChannelHeadPtr(a, parent->channel);
                a->ready_indexes[p_idx0] = *head;
                *head = p_idx1;
            }
        }
        a->dep_free_next[dep_idx1 - 1u] = ReadMockHead(a->shed + 0x80u);
        WriteMockHead(a->shed + 0x80u, dep_idx1);
        dep_idx1 = next_dep;
    }

    t->child_dep_count = 0u;
    a->generation = (a->generation + 1u) & 0x1FFu;
    if (a->generation == 0u) a->generation = 1u;
    t->task_id = (a->generation << 23) | idx1;

    uint32_t old_head = ReadMockHead(a->shed + 0x40u) & BIKESHED_TASK_INDEX_MASK;
    a->free_next_indexes[idx1 - 1u] = old_head;
    WriteMockHead(a->shed + 0x40u, idx1);
}

static void __fastcall MockOrig_Bikeshed_ReadyTasks(void* shed, uint32_t count, const uint32_t* ids)
{
    atomic_fetch_add(&g_mock_ready_calls, 1u);
    assert(shed == g_arena.shed);
    for (uint32_t i = 0u; i < count; ++i)
    {
        uint32_t id = ids[i];
        uint32_t idx1 = id & BIKESHED_TASK_INDEX_MASK;
        /* Native +0x624A80 does unchecked OOB read if idx1 == 0 or idx1 > max_tasks! Assert Hook #4 caught it! */
        assert(idx1 >= 1u && idx1 <= g_arena.max_tasks);
        BikeshedTask* t = &g_arena.tasks[idx1 - 1u];
        assert(t->task_id == id);
        /* Match helldivers2.exe+0x624ae9: lock xadd dword ptr [rcx], 0x20000000 */
        uint32_t prev = t->child_dep_count;
        assert(prev < BIKESHED_READY_BIAS);
        uint32_t next_cnt = prev + BIKESHED_READY_BIAS;
        t->child_dep_count = next_cnt;
        if (next_cnt == BIKESHED_READY_BIAS)
        {
            uint32_t* head = ChannelHeadPtr(&g_arena, t->channel);
            g_arena.ready_indexes[idx1 - 1u] = *head;
            *head = idx1;
        }
    }
}

static int __fastcall MockOrig_Bikeshed_AddDependencies(
    void* shed, uint32_t count, const uint32_t* ids, uint32_t dep_count, const uint32_t* dep_ids)
{
    atomic_fetch_add(&g_mock_add_dep_calls, 1u);
    assert(shed == g_arena.shed);
    for (uint32_t i = 0u; i < count; ++i)
    {
        uint32_t p_id = ids[i];
        uint32_t p_idx1 = p_id & BIKESHED_TASK_INDEX_MASK;
        /* Native +0x6247EA does unchecked OOB read if p_idx1 OOB! Assert Hook #3 caught it! */
        assert(p_idx1 >= 1u && p_idx1 <= g_arena.max_tasks);
        BikeshedTask* parent = &g_arena.tasks[p_idx1 - 1u];
        assert(parent->task_id == p_id);
        if (parent->child_dep_count >= BIKESHED_READY_BIAS) return 0;

        for (uint32_t j = 0u; j < dep_count; ++j)
        {
            uint32_t c_id = dep_ids[j];
            uint32_t c_idx1 = c_id & BIKESHED_TASK_INDEX_MASK;
            assert(c_idx1 >= 1u && c_idx1 <= g_arena.max_tasks);
            BikeshedTask* child = &g_arena.tasks[c_idx1 - 1u];
            assert(child->task_id == c_id);

            uint32_t dep_head = ReadMockHead(g_arena.shed + 0x80u);
            assert(dep_head >= 1u && dep_head <= MOCK_MAX_DEPS);
            WriteMockHead(g_arena.shed + 0x80u, g_arena.dep_free_next[dep_head - 1u]);

            uint32_t old_first = ((uint32_t)child->parent_dep_hi[0]) |
                                 ((uint32_t)child->parent_dep_hi[1] << 8) |
                                 ((uint32_t)child->parent_dep_hi[2] << 16);
            g_arena.dep_links[dep_head - 1u].parent_idx0 = p_idx1 - 1u;
            g_arena.dep_links[dep_head - 1u].next_dep_idx1 = old_first;
            child->parent_dep_hi[0] = (uint8_t)(dep_head & 0xFFu);
            child->parent_dep_hi[1] = (uint8_t)((dep_head >> 8) & 0xFFu);
            child->parent_dep_hi[2] = (uint8_t)((dep_head >> 16) & 0xFFu);
            ++parent->child_dep_count;
        }
    }
    return 1;
}

static uint8_t __fastcall MockOrig_TaskManager_IsTaskComplete(void* tm, uint32_t task_id)
{
    void* shed = *(void* const*)((uintptr_t)tm + 0xF8u);
    assert(shed == g_arena.shed);
    uint32_t idx1 = task_id & BIKESHED_TASK_INDEX_MASK;
    /* Native +0x6268B0 does unchecked OOB read if idx1 OOB! Assert Hook #5 caught it! */
    assert(idx1 >= 1u && idx1 <= g_arena.max_tasks);
    BikeshedTask* t = &g_arena.tasks[idx1 - 1u];
    if (t->task_id != task_id) return 1u;
    /* Active/unreadied task returns 0 (incomplete). */
    return 0u;
}

static int __fastcall MockHelper_Bikeshed_ExecuteOne(void* shed, uint8_t channel)
{
    atomic_fetch_add(&g_mock_execute_one_calls, 1u);
    assert(shed == g_arena.shed);
    assert(channel < MOCK_NUM_CHANNELS);
    /* Enforce Wave A P1 affinity rule: direct drain may ONLY ever poll {10, 0, 1, 2}! */
    if (channel < 32u)
    {
        atomic_fetch_or(&g_mock_execute_one_channel_mask, (1u << channel));
    }
    uint32_t* head = ChannelHeadPtr(&g_arena, channel);
    uint32_t idx1 = *head & BIKESHED_TASK_INDEX_MASK;
    if (idx1 == 0u) return 0;

    assert(idx1 >= 1u && idx1 <= g_arena.max_tasks);
    *head = g_arena.ready_indexes[idx1 - 1u];
    BikeshedTask* t = &g_arena.tasks[idx1 - 1u];
    if (t->fn != NULL)
    {
        (void)t->fn(shed, t->task_id, channel, t->ctx);
    }
    atomic_fetch_add(&g_mock_executed_tasks, 1u);
    RetireTaskSlot(&g_arena, idx1);
    return 1;
}

static void __fastcall MockHelper_WakeAllWorkers(void* tm)
{
    assert(tm == &g_mock_tm);
    /* Enforce Wave A P2 UAF rule: wake_workers must NEVER be called when active_workers <= 0! */
    assert(g_mock_tm.active_workers > 0);
    atomic_fetch_add(&g_mock_wake_calls, 1u);
}

static int __fastcall DummyResourceReleaseTask(void* shed, uint32_t task_id, uint32_t channel, void* context)
{
    (void)shed;
    (void)task_id;
    assert(channel == 10u);
    if (context != NULL)
    {
        uint32_t* counter = (uint32_t*)context;
        ++(*counter);
    }
    return 0;
}

static uint32_t g_reentrant_inner_result = 99u;
static uint32_t g_reentrant_inner_out_id = ISSUE_53_GARBAGE_ID;

static int __fastcall ReentrantChannel10Task(void* shed, uint32_t task_id, uint32_t channel, void* context)
{
    (void)shed;
    (void)task_id;
    (void)channel;
    (void)context;
    /* Attempt a recursive TaskManager::create_tasks on the SAME thread while all 8,192 slots are still occupied! */
    TaskSpec spec = { DummyResourceReleaseTask, NULL, "reentrant_inner_job" };
    g_reentrant_inner_out_id = ISSUE_53_GARBAGE_ID;
    g_reentrant_inner_result = (uint32_t)Detour_TaskManager_CreateTasks(
        &g_mock_tm, &spec, 1u, 1u, 3u, &g_reentrant_inner_out_id);
    return 0;
}

static int __fastcall ForbiddenAffinityTask(void* shed, uint32_t task_id, uint32_t channel, void* context)
{
    (void)shed;
    (void)task_id;
    (void)channel;
    (void)context;
    fprintf(stderr, "FATAL: role-restricted channel %u was executed during CreateTasks drain!\n", (unsigned)channel);
    abort();
}

static void SetupMockGuardEnvironment(int32_t active_workers)
{
    MockBikeshedInit(&g_arena, MOCK_MAX_TASKS);
    memset(&g_mock_tm, 0, sizeof(g_mock_tm));
    g_mock_tm.active_workers = active_workers;
    g_mock_tm.bikeshed       = g_arena.shed;
    g_mock_tm_singleton      = &g_mock_tm;

    if (g_drain_tls_index == TLS_OUT_OF_INDEXES)
    {
        g_drain_tls_index = TlsAlloc();
        assert(g_drain_tls_index != TLS_OUT_OF_INDEXES);
    }
    TlsSetValue(g_drain_tls_index, NULL);

    g_orig_bikeshed_create   = MockOrig_Bikeshed_CreateTasks;
    g_orig_tm_create         = MockOrig_TaskManager_CreateTasks;
    g_orig_add_dependencies  = MockOrig_Bikeshed_AddDependencies;
    g_orig_ready_tasks       = MockOrig_Bikeshed_ReadyTasks;
    g_orig_is_task_complete  = MockOrig_TaskManager_IsTaskComplete;
    g_fn_wake_workers        = MockHelper_WakeAllWorkers;
    g_fn_execute_one         = MockHelper_Bikeshed_ExecuteOne;
    g_tm_singleton_addr      = (uintptr_t)&g_mock_tm_singleton;

    g_drain_budget_override_ms        = 0ULL;
    g_direct_drain_delay_override_ms  = BIKESHED_DIRECT_DRAIN_DELAY;
    g_mock_orig_create_calls          = 0u;
    g_mock_wake_calls                 = 0u;
    g_mock_execute_one_calls          = 0u;
    g_mock_execute_one_channel_mask   = 0u;
    g_mock_executed_tasks             = 0u;
    g_mock_ready_calls                = 0u;
    g_mock_add_dep_calls              = 0u;
    g_mock_force_fail_creates         = 0u;

    InterlockedExchange(&g_pool_rescues, 0);
    InterlockedExchange(&g_pool_timeouts, 0);
    InterlockedExchange(&g_pool_reentrant_bails, 0);
    InterlockedExchange(&g_tm_invalid_calls, 0);
    InterlockedExchange(&g_rejected_task_ids, 0);
    InterlockedExchange(&g_pressure_wakes, 0);
    InterlockedExchange(&g_pressure_probes, 0);
    InterlockedExchange64(&g_last_pressure_wake, 0);
    InterlockedExchange64(&g_last_pressure_probe, 0);
}

/* ---- Test 1: Fast Path + Channel Calculation (1 + 3*3 = 10) ----------------------------------------------------- */

static void Test1_FastPathAndChannelCalculation(void)
{
    printf("[Test 1] Fast path & channel calculation (1 + 3*3 = 10)...\n");
    SetupMockGuardEnvironment(8);

    uint32_t max_tasks = 0u;
    BikeshedTask* tasks = NULL;
    assert(BikeshedValidateAndGetMaxTasks(g_arena.shed, &max_tasks, &tasks) == 1);
    assert(max_tasks == 8192u && tasks == g_arena.tasks);

    uint32_t released = 0u;
    TaskSpec spec = { DummyResourceReleaseTask, &released, "async_release_resource_contexts" };
    uint32_t out_id = ISSUE_53_GARBAGE_ID;

    int ok = Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, /*queue_group=*/1u, /*priority=*/3u, &out_id);
    assert(ok == 1);
    assert(out_id != BIKESHED_INVALID_TASK_ID && out_id != ISSUE_53_GARBAGE_ID);
    assert(g_mock_orig_create_calls == 1u);
    assert(g_pool_rescues == 0);

    BikeshedTask* t = BikeshedResolveValidTask(g_arena.shed, out_id);
    assert(t != NULL);
    assert(t->child_dep_count == 0u); /* 0 child dependencies before ReadyTasks */
    assert(t->channel == 10u); /* 1 + 3*3 == 10 */
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, out_id) == 0u);

    /* Ready & execute on Channel 10 */
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &out_id);
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed, 10u) == 1);
    assert(released == 1u);
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, out_id) == 1u);

    /* Default channel 0 (0 + 0*3 = 0) & channel 5 (2 + 1*3 = 5) & out-of-bounds channel >= 192 ignored safely */
    uint32_t id_ch0 = ISSUE_50_GARBAGE_ID;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 0u, 0u, &id_ch0) == 1);
    assert(BikeshedResolveValidTask(g_arena.shed, id_ch0)->channel == 0u);

    uint32_t id_ch5 = ISSUE_50_GARBAGE_ID;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 2u, 1u, &id_ch5) == 1);
    assert(BikeshedResolveValidTask(g_arena.shed, id_ch5)->channel == 5u);

    uint32_t id_oob_ch = ISSUE_53_GARBAGE_ID;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 0u, 80u /* ch=240 >= 192 */, &id_oob_ch) == 1);
    assert(BikeshedResolveValidTask(g_arena.shed, id_oob_ch)->channel == 0u);

    MockBikeshedFree(&g_arena);
    printf("  PASS Test 1\n");
}

/* ---- Test 2: Transient 8,192-Slot Exhaustion Rescued by Worker Wake + Channel 10 Drain -------------------------- */

static void Test2_Transient8192ExhaustionRescue(void)
{
    printf("[Test 2] Transient 8,192-slot exhaustion rescued via worker wake + Channel 10 ExecuteOne drain...\n");

    /* 2A: Live host-leave burst (active_workers = 8 > 0) + strict {10, 0, 1, 2} channel-affinity proof:
     *     Place ready ForbiddenAffinityTask entries on role-restricted channels {3, 4, 5, 6, 7, 8, 9, 11, 15, 18}
     *     plus 8 ready D3D12 release tasks on Channel 10, occupying all 8,192 slots.
     *     Verify direct drain after >= 15 ms ONLY polls {10, 0, 1, 2} and NEVER touches restricted channels! */
    SetupMockGuardEnvironment(8);
    uint32_t contexts_released = 0u;
    TaskSpec release_spec   = { DummyResourceReleaseTask, &contexts_released, "async_dispatch_and_release_resource_contexts" };
    TaskSpec forbidden_spec = { ForbiddenAffinityTask, NULL, "role_restricted_task" };

    static const struct { uint32_t qg; uint8_t prio; uint8_t expected_ch; } kForbidden[] = {
        { 0u, 1u, 3u },  /* Main+Worker */
        { 1u, 1u, 4u },  /* Main+Worker */
        { 2u, 1u, 5u },  /* Main+Worker */
        { 0u, 2u, 6u },  /* Render+Worker */
        { 1u, 2u, 7u },  /* Render+Worker */
        { 2u, 2u, 8u },  /* Render+Worker */
        { 0u, 3u, 9u },  /* Worker-only */
        { 2u, 3u, 11u }, /* Worker-only */
        { 0u, 5u, 15u }, /* Main-only */
        { 0u, 6u, 18u }  /* Render-only */
    };

    uint32_t held_ids[MOCK_MAX_TASKS];
    for (uint32_t i = 0u; i < 8u; ++i)
    {
        held_ids[i] = ISSUE_53_GARBAGE_ID;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &release_spec, 1u, 1u, 3u, &held_ids[i]) == 1);
    }
    for (uint32_t fi = 0u; fi < 10u; ++fi)
    {
        uint32_t idx = 8u + fi;
        held_ids[idx] = ISSUE_53_GARBAGE_ID;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &forbidden_spec, 1u, kForbidden[fi].qg, kForbidden[fi].prio, &held_ids[idx]) == 1);
        assert(BikeshedResolveValidTask(g_arena.shed, held_ids[idx])->channel == kForbidden[fi].expected_ch);
        Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &held_ids[idx]);
    }
    for (uint32_t i = 18u; i < MOCK_MAX_TASKS; ++i)
    {
        held_ids[i] = ISSUE_53_GARBAGE_ID;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &release_spec, 1u, 1u, 3u, &held_ids[i]) == 1);
    }
    /* Freelist is now 100% empty (m_FreeTaskHead == 0)! Ready 8 Channel 10 tasks alongside the 10 forbidden tasks. */
    assert((ReadMockHead(g_arena.shed + 0x40u) & BIKESHED_TASK_INDEX_MASK) == 0u);
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 8u, &held_ids[0]);
    g_mock_execute_one_channel_mask = 0u;

    uint32_t burst_id = ISSUE_53_GARBAGE_ID;
    int ok = Detour_TaskManager_CreateTasks(&g_mock_tm, &release_spec, 1u, 1u, 3u, &burst_id);
    assert(ok == 1);
    assert(burst_id != BIKESHED_INVALID_TASK_ID && burst_id != ISSUE_53_GARBAGE_ID);
    assert(g_mock_wake_calls >= 1u);
    const uint32_t allowed_mask = (1u << 10u) | (1u << 0u) | (1u << 1u) | (1u << 2u);
    assert((g_mock_execute_one_channel_mask & ~allowed_mask) == 0u);
    assert(contexts_released >= 1u && contexts_released <= 4u); /* Drained batch of up to 4 Channel 10 tasks */
    assert(g_pool_rescues == 1);
    BikeshedTask* rescued_task = BikeshedResolveValidTask(g_arena.shed, burst_id);
    assert(rescued_task != NULL && rescued_task->channel == 10u);
    MockBikeshedFree(&g_arena);

    /* 2B: Esc-menu Quit teardown (active_workers == 0) + UAF wake_workers skip + Win32 TlsAlloc recursion guard:
     *     Fill all 8,192 slots; place 1 ReentrantChannel10Task ready on Channel 10 with active_workers == 0.
     *     Verify wake_workers is NEVER called when active_workers <= 0, immediate drain runs on spin 1,
     *     AND inner re-entrant create_tasks bails safely via TLS! */
    SetupMockGuardEnvironment(0 /* workers stopped during teardown */);
    TaskSpec hold_spec = { DummyResourceReleaseTask, NULL, "unreadied_pending_job" };
    TaskSpec reent_spec = { ReentrantChannel10Task, NULL, "reentrant_ch10_job" };

    uint32_t reent_id = 0u;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &reent_spec, 1u, 1u, 3u, &reent_id) == 1);
    for (uint32_t i = 1u; i < MOCK_MAX_TASKS; ++i)
    {
        uint32_t id = 0u;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &hold_spec, 1u, 1u, 3u, &id) == 1);
    }
    assert((ReadMockHead(g_arena.shed + 0x40u) & BIKESHED_TASK_INDEX_MASK) == 0u);
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &reent_id);

    uint32_t outer_id = ISSUE_50_GARBAGE_ID;
    ok = Detour_TaskManager_CreateTasks(&g_mock_tm, &hold_spec, 1u, 1u, 3u, &outer_id);
    assert(ok == 1);
    assert(g_mock_wake_calls == 0u); /* Must skip wake_workers when active_workers <= 0! */
    assert(outer_id != BIKESHED_INVALID_TASK_ID && outer_id != ISSUE_50_GARBAGE_ID);
    /* Inner re-entrant call must have hit TLS recursion guard and returned 0 with 0xFFFFFFFFu! */
    assert(g_reentrant_inner_result == 0u);
    assert(g_reentrant_inner_out_id == BIKESHED_INVALID_TASK_ID);
    assert(g_pool_reentrant_bails == 1);
    assert(g_pool_rescues == 1);

    MockBikeshedFree(&g_arena);
    printf("  PASS Test 2\n");
}

/* ---- Test 3: Hard Unrecoverable Exhaustion & #53 / #50 Garbage Rejection ---------------------------------------- */

static void __fastcall QuitOnWake(void *tm)
{
    MockHelper_WakeAllWorkers(tm);
    InterlockedExchange64(&quitMs, 1);
}

static int __fastcall MainJob(void* shed, uint32_t id, uint32_t channel, void* ctx)
{
    (void)shed; (void)id;
    assert(channel == 15u);
    ++*(unsigned*)ctx;
    return 0;
}

static void Test3_HardExhaustionAndGarbageBoundsGuards(void)
{
    printf("[Test 3] Hard exhaustion (0xFFFFFFFFu) & #53/#50 garbage TaskID rejection...\n");
    SetupMockGuardEnvironment(4);
    g_drain_budget_override_ms = 35ULL; /* Fast deterministic timeout window for test */
    g_direct_drain_delay_override_ms = 5ULL;

    TaskSpec spec = { DummyResourceReleaseTask, NULL, "async_release_resource_contexts" };
    for (uint32_t i = 0u; i < MOCK_MAX_TASKS; ++i)
    {
        uint32_t id = 0u;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &id) == 1);
    }
    /* All 8,192 tasks are UNREADIED (zero ready tasks on any channel -> unrecoverable exhaustion). */
    uint32_t failed_ids[2] = { ISSUE_53_GARBAGE_ID, ISSUE_50_GARBAGE_ID };
    TaskSpec pair_specs[2] = { spec, spec };
    int ok = Detour_TaskManager_CreateTasks(&g_mock_tm, pair_specs, 2u, 1u, 3u, failed_ids);
    assert(ok == 0);
    assert(failed_ids[0] == BIKESHED_INVALID_TASK_ID);
    assert(failed_ids[1] == BIKESHED_INVALID_TASK_ID);
    assert(g_pool_timeouts == 1);

    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, failed_ids[0]));
    MockBikeshedFree(&g_arena);
    SetupMockGuardEnvironment(4);
    unsigned ran = 0;
    TaskSpec main_job = { MainJob, &ran, "Main" };
    uint32_t main_id;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &main_job, 1u, 0u, 5u, &main_id));
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &main_id);
    for (uint32_t i = 1; i < MOCK_MAX_TASKS; ++i)
    {
        uint32_t id;
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &id));
    }
    assert(!IsCleanExitQuitting());
    g_fn_wake_workers = QuitOnWake;
    ULONGLONG start = GetTickCount64();
    assert(!Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, failed_ids));
    ULONGLONG elapsed = GetTickCount64() - start;
    assert(elapsed >= BIKESHED_DRAIN_QUIT_MS && elapsed < BIKESHED_DRAIN_LIVE_MS);
    InterlockedExchange64(&quitMs, 0);
    assert(failed_ids[0] == BIKESHED_INVALID_TASK_ID && Detour_TaskManager_IsTaskComplete(&g_mock_tm, failed_ids[0]));
    assert(!ran && !(g_mock_execute_one_channel_mask & (1u << 15)));
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm, main_id));
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed, 15) && ran == 1);
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, main_id));

    /* Null / corrupt shed rejection & validate-before-prefill bounds (count > max_tasks must NOT overrun caller buffer!) */
    MockTaskManager bad_tm;
    memset(&bad_tm, 0, sizeof(bad_tm));
    bad_tm.bikeshed = NULL;
    uint32_t bad_out = ISSUE_53_GARBAGE_ID;
    assert(Detour_TaskManager_CreateTasks(&bad_tm, &spec, 1u, 1u, 3u, &bad_out) == 0);
    assert(bad_out == BIKESHED_INVALID_TASK_ID);
    assert(g_tm_invalid_calls >= 1);

    uint32_t small_caller_buf[5] = { 0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u, 0xDEADC0DEu };
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 50000u /* > max_tasks 8192 */, 1u, 3u, small_caller_buf) == 0);
    assert(Detour_TaskManager_CreateTasks(NULL, &spec, 50000u, 1u, 3u, small_caller_buf) == 0);
    assert(small_caller_buf[0] == 0x11111111u && small_caller_buf[4] == 0xDEADC0DEu);

    /* Fresh arena to test valid + garbage mix across ReadyTasks, AddDependencies, and is_task_complete */
    MockBikeshedFree(&g_arena);
    SetupMockGuardEnvironment(4);

    uint32_t valid_a = 0u, valid_b = 0u;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &valid_a) == 1);
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &valid_b) == 1);

    const uint32_t bad_samples[4] = {
        BIKESHED_INVALID_TASK_ID,
        0u,
        ISSUE_53_GARBAGE_ID, /* 0x0798ab90 (#53 Empire) */
        ISSUE_50_GARBAGE_ID  /* 0x6c7102e0 (#50 Clones) */
    };

    for (size_t i = 0u; i < 4u; ++i)
    {
        uint32_t bad = bad_samples[i];
        /* AddDependencies must reject both bad parent and bad dependency child without calling orig */
        uint32_t prev_dep_calls = g_mock_add_dep_calls;
        assert(Detour_Bikeshed_AddDependencies(g_arena.shed, 1u, &bad, 1u, &valid_b) == 0);
        assert(Detour_Bikeshed_AddDependencies(g_arena.shed, 1u, &valid_a, 1u, &bad) == 0);
        assert(g_mock_add_dep_calls == prev_dep_calls);

        /* is_task_complete must return 1u (complete / non-blocking) without faulting */
        assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, bad) == 1u);
    }

    /* Valid dependency wiring still works cleanly */
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed, 1u, &valid_a, 1u, &valid_b) == 1);
    assert(g_mock_add_dep_calls == 1u);

    /* Mixed ReadyTasks array: valid_a & valid_b must be readied while 0xFFFFFFFFu, 0x0798ab90, 0x6c7102e0 are skipped! */
    const uint32_t mixed_ready[5] = {
        ISSUE_53_GARBAGE_ID,
        valid_a,
        BIKESHED_INVALID_TASK_ID,
        ISSUE_50_GARBAGE_ID,
        valid_b
    };
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 5u, mixed_ready);
    /* valid_b had 0 child deps -> queued on Channel 10; executing valid_b satisfies valid_a -> queued on Channel 10 */
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed, 10u) == 1);
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed, 10u) == 1);
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, valid_a) == 1u);
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, valid_b) == 1u);

    MockBikeshedFree(&g_arena);
    printf("  PASS Test 3\n");
}

static void __fastcall RetireManagerOnWake(void *tm)
{
    MockHelper_WakeAllWorkers(tm);
    g_mock_tm_singleton=NULL;
    SetLastError(ERROR_OPERATION_ABORTED);
}

static void TestMissionBarrier(void)
{
    SetupMockGuardEnvironment(6);
    uint32_t ran=0, ids[128];
    TaskSpec spec={DummyResourceReleaseTask,&ran,"async_release_resource_contexts"};
    for (unsigned i=0;i<128;++i)
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm,&spec,1,1,3,&ids[i]));

    /* A single overlap in a large cross product must not even partially
     * mutate the graph. Distinct IDs with the same low bits are valid. */
    uint32_t deps[]={ids[100],ids[87]};
    assert(!SharesTaskSlot(ids,64,ids+64,64,8192));
    assert(SharesTaskSlot(ids,65,ids+64,64,8192));
    assert(!SharesTaskSlot(ids,128,NULL,0,8192));
    uint32_t bad[10]={ids[0],ids[1],ids[2],ids[3],ids[4],ids[5],ids[6],ids[7],ids[8],0};
    assert(SharesTaskSlot(bad,10,NULL,0,8192));
    bad[9]=BIKESHED_INVALID_TASK_ID;
    assert(SharesTaskSlot(ids+10,10,bad,10,8192));
    bad[9]=ids[8];
    assert(SharesTaskSlot(bad,10,NULL,0,8192));
    uint32_t head=ReadMockHead(g_arena.shed+0x80u);
    assert(!Detour_Bikeshed_AddDependencies(g_arena.shed,90,ids,2,deps));
    assert(!Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids,1,ids));
    assert(g_dependency_cycles==2 && !g_mock_add_dep_calls);
    assert(head==ReadMockHead(g_arena.shed+0x80u));
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids,1,ids+64));
    head=ReadMockHead(g_arena.shed+0x80u);
    assert(!Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids+64,1,ids));
    assert(g_reciprocal_cycles==1 && g_mock_add_dep_calls==1);
    assert(head==ReadMockHead(g_arena.shed+0x80u));
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed,10,ids+1,1,ids+65));
    lastState=HF_STATE_MISSION;
    lastTickMs=(LONGLONG)GetTickCount64()-3000;
    g_last_pressure_wake=0;
    g_last_pressure_probe=0;
    g_pressure_probes=0;
    /* S-2: 1,000 failed IsTaskComplete polls with all 4 safe channels empty throttle ReadVerifiedActiveShed
     * probes to <= 2 (10 ms throttle), while ReadyTasks immediately wakes workers once work becomes runnable! */
    for (unsigned p=0;p<1000;++p) assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    assert(g_pressure_probes>=1 && g_pressure_probes<=2 && !g_mock_wake_calls);
    Detour_Bikeshed_ReadyTasks(g_arena.shed,11,ids);
    assert(g_mock_ready_calls==1 && !g_mock_wake_calls); /* All blocked by children. */
    uint32_t repeated[]={ids[64],ids[64],ids[0]};
    Detour_Bikeshed_ReadyTasks(g_arena.shed,3,repeated);
    assert(g_mock_ready_calls==2 && g_rejected_task_ids==2);
    assert(g_mock_wake_calls==1 && g_pressure_wakes==1 && !ran);
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    assert(g_mock_wake_calls==1 && !g_mock_execute_one_calls);
    char log[400];
    assert(!SnapshotBikeshed(log,sizeof(log)));
    g_bikeshed_guard_installed=1;
    assert(SnapshotBikeshed(log,sizeof(log)));
    assert(strstr(log,"cap=8192 ") && strstr(log,"ready_mask=0x400 workers=6"));
    assert(strstr(log,"self_edges=2 rejected=2 reciprocal=1"));
    g_last_pressure_wake=0;
    g_last_pressure_probe=0;
    g_mock_tm.active_workers=0;
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    g_mock_tm.active_workers=6;
    g_mock_tm_singleton=NULL;
    g_last_pressure_probe=0;
    assert(!SnapshotBikeshed(log,sizeof(log)));
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    assert(g_mock_wake_calls==1 && !ran);
    g_mock_tm_singleton=&g_mock_tm;
    lastState=HF_STATE_PREPARE_SHIP;
    g_last_pressure_probe=0;
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    assert(g_mock_wake_calls==2 && !ran);
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u));
    assert(!Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]));
    assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u));
    assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm,ids[0]) && ran==2);
    Detour_Bikeshed_ReadyTasks(g_arena.shed,62,ids+65);
    for (unsigned i=0;i<72;++i) assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u));
    assert(!MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u) && ran==74);

    g_mock_force_fail_creates=1;
    g_fn_wake_workers=RetireManagerOnWake;
    uint32_t id=0;
    SetLastError(ERROR_BUSY);
    assert(!Detour_TaskManager_CreateTasks(&g_mock_tm,&spec,1,1,3,&id));
    assert(GetLastError()==ERROR_BUSY);
    assert(id==BIKESHED_INVALID_TASK_ID && !g_pool_waiters && !TlsGetValue(g_drain_tls_index));
    assert(!g_mock_tm_singleton && g_pool_timeouts==1 && ran==74);
    g_bikeshed_guard_installed=0;
    lastTickMs=0;
    lastState=HF_STATE_SHIP;
    MockBikeshedFree(&g_arena);
    /* The fresh arena reissues identical full IDs. An old link at either
     * endpoint must not reject the new reverse, now acyclic, submission. */
    SetupMockGuardEnvironment(6);
    uint32_t new_ids[65];
    for (unsigned i=0;i<65;++i) {
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm,&spec,1,1,3,&new_ids[i]));
        assert(new_ids[i]==ids[i]);
        assert(!atomic_load(&g_last_link[(ids[i]&BIKESHED_TASK_INDEX_MASK)-1]));
    }
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids,1,ids+1));
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids+64,1,ids));
    assert(!Detour_Bikeshed_AddDependencies(g_arena.shed,1,ids,1,ids+64));
    Detour_Bikeshed_ReadyTasks(g_arena.shed,2,ids);
    Detour_Bikeshed_ReadyTasks(g_arena.shed,1,ids+64);
    for (unsigned i=0;i<3;++i) assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u));
    assert(ran==77 && !MockHelper_Bikeshed_ExecuteOne(g_arena.shed,10u));
    MockBikeshedFree(&g_arena);
    printf("  PASS mission barrier, dependency safety and read-only pool sampler\n");
}

/* Replay the two rounding operations in the native IO callback.
 * Synthetic pointers are values only. No decoder or game code is run. */
typedef struct Ring {
    uintptr_t start, end;
    uint64_t bytes, file_bytes;
    uint32_t simulate, calls;
} Ring;

static void __fastcall MockSetInfo(void *io, void *buffer, uint64_t bytes,
                                   uint64_t file_bytes, uint32_t simulate)
{
    Ring *r = io;
    uintptr_t p = (uintptr_t)buffer;
    r->start = (p + 4095) & ~(uintptr_t)4095;
    r->bytes = (p - r->start + bytes) & ~UINT64_C(0x1ffff);
    r->end = r->start + r->bytes;
    r->file_bytes = file_bytes;
    r->simulate = simulate;
    ++r->calls;
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_BUSY);
}

static void TestBinkRing(void)
{
    Ring r = {0};
    g_orig_bink_set_info = MockSetInfo;
    /* With 2,416 bytes this alignment reproduces the dump's -128 KiB. */
    unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(orig_csr);
    MockSetInfo(&r, (void*)0x200200, 2416, 2408, 0);
    _mm_setcsr(orig_csr);
    assert(r.end + 0x20000 == r.start && r.bytes >= 0x20000);
    g_bink_direct_reads = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        uintptr_t p = 0x200000 + i;
        r.calls = 0;
        _mm_setcsr(orig_csr);
        Detour_BinkSetInfo(&r, (void*)p, 2416, 2408, 7);
        assert(GetLastError() == ERROR_BUSY && (_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
        _mm_setcsr(orig_csr);
        assert(r.calls == 1 && r.simulate == 7 && r.file_bytes == 2408);
        assert(!r.bytes && r.start == r.end);
        assert(r.start == (i && i < 1680 ? 0u : (i ? 0x201000u : 0x200000u)));
        Detour_BinkSetInfo(&r, (void*)p, 0x41000, 75998476, 0);
        _mm_setcsr(orig_csr);
        assert(r.calls == 2 && r.bytes == 0x40000 && r.start >= p && r.end <= p + 0x41000);
    }
    Detour_BinkSetInfo(&r, NULL, 0, 2408, 1);
    _mm_setcsr(orig_csr);
    assert(!r.start && !r.end && r.simulate == 1);
    assert(g_bink_direct_reads == 1679);
    puts("  PASS Bink IO (4096 alignments, 1679 underflows prevented, MXCSR preserved, full streams unchanged)");
}

#include "scenegraph_test.h"

static atomic_uint render_calls, poll_calls, pump_calls;
static _Atomic uint8_t poll_result;
static void *test_renderer[0x1238 / sizeof(void*) + 1];
static void *test_owner[0x88 / sizeof(void*) + 1];
static HANDLE g_refund_paused_evt, g_refund_resume_evt;

static void __fastcall MockWindowPump(void *window)
{
    (void)window;
    atomic_fetch_add(&pump_calls, 1u);
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_RETRY);
}

static uint8_t __fastcall MockRenderPoll(void *device, void *tm)
{
    (void)device;
    (void)tm;
    atomic_fetch_add(&poll_calls, 1u);
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_RETRY);
    return atomic_load(&poll_result);
}

static DWORD WINAPI RenderConsumer(void *unused)
{
    (void)unused;
    assert(GetCurrentThreadId() != (DWORD)gameThread && g_render_device == &g_arena);
    uintptr_t caller = exeBase + RENDER_POLL_RETURN;
    unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(orig_csr);
    assert(!RenderPoll(&g_arena, &g_mock_tm, caller)); /* early */
    assert((_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
    _mm_setcsr(orig_csr);
    assert(g_render_idle_poll && !atomic_load(&g_mock_wake_calls));
    Sleep(260);
    atomic_store(&poll_result, 1u);
    assert(RenderPoll(&g_arena, &g_mock_tm, caller) == 1);
    atomic_store(&poll_result, 0u);
    assert(!RenderPoll(&g_arena, &g_mock_tm, caller + 1));
    assert(!RenderPoll(&test_renderer, &g_mock_tm, caller));
    assert(!RenderPoll(&g_arena, NULL, caller));
    assert(!RenderPoll(&g_arena, &test_renderer, caller));
    g_mock_tm.active_workers = 0;
    atomic_store(&g_render_next, 0);
    assert(!RenderPoll(&g_arena, &g_mock_tm, caller));
    g_mock_tm.active_workers = 6;
    inplayFaultPending = 1;
    atomic_store(&g_render_next, 0);
    assert(!RenderPoll(&g_arena, &g_mock_tm, caller));
    inplayFaultPending = 0;
    assert(!atomic_load(&g_mock_wake_calls) && atomic_load(&poll_calls) == 8u);
    for (unsigned i = 0; i < 8; ++i) {
        InterlockedExchange64(&g_last_pressure_wake, 0);
        InterlockedExchange64(&g_last_pressure_probe, 0);
        atomic_store(&g_render_next, 0);
        _mm_setcsr(orig_csr);
        assert(!RenderPoll(&g_arena, &g_mock_tm, caller));
        assert(GetLastError() == ERROR_RETRY && (_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
        _mm_setcsr(orig_csr);
        assert(!RenderPoll(&g_arena, &g_mock_tm, caller)); /* same interval */
        _mm_setcsr(orig_csr);
        assert(atomic_load(&g_mock_wake_calls) == (i < 4 ? i + 1u : 4u));
    }
    assert(atomic_load(&poll_calls) == 24u);
    return 0;
}

static HANDLE g_race_start;
static SRWLOCK g_race_throttle_lock = SRWLOCK_INIT;

static void ResetRenderWakeThrottlesForTest(void)
{
    AcquireSRWLockExclusive(&g_race_throttle_lock);
    InterlockedExchange64(&g_last_pressure_wake, 0);
    InterlockedExchange64(&g_last_pressure_probe, 0);
    atomic_store(&g_render_next, 0);
    ReleaseSRWLockExclusive(&g_race_throttle_lock);
}

static DWORD WINAPI ConcurrentPollRacer(void *unused)
{
    (void)unused;
    assert(WaitForSingleObject(g_race_start, 5000) == WAIT_OBJECT_0);
    uintptr_t caller = exeBase + RENDER_POLL_RETURN;
    for (unsigned i = 0; i < 64; ++i) {
        ResetRenderWakeThrottlesForTest();
        (void)RenderPoll(&g_arena, &g_mock_tm, caller);
    }
    return 0;
}

static void RefundPauseHook(void)
{
    SetEvent(g_refund_paused_evt);
    assert(WaitForSingleObject(g_refund_resume_evt, 5000) == WAIT_OBJECT_0);
}

static DWORD WINAPI DelayedRefundThread(void *unused)
{
    (void)unused;
    /* Reserve a wake slot in Wait #1 when active_workers == 0 so woke == 0 triggers refund! */
    uintptr_t caller = exeBase + RENDER_POLL_RETURN;
    (void)RenderPoll(&g_arena, &g_mock_tm, caller);
    return 0;
}

static HANDLE g_delayed_refund_thread;

/* A valid four-task Bikeshed whose ready heads live on a PAGE_NOACCESS page. */
typedef struct SyntheticShed {
    _Alignas(16) uint8_t header[0x180];
    uint8_t *block;
    MockTaskManager tm;
    uint32_t task_id;
} SyntheticShed;

static void SyntheticShedInit(SyntheticShed *s)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    size_t page = si.dwPageSize;
    memset(s, 0, sizeof(*s));
    s->block = (uint8_t *)VirtualAlloc(NULL, 2 * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(s->block);
    uint8_t *heads = s->block;
    uint8_t *ready_idx = s->block + page;
    uint8_t *free_next = ready_idx + 4u * sizeof(uint32_t);
    BikeshedTask *tasks = (BikeshedTask *)(ready_idx + 64u);
    uint8_t *deps = (uint8_t *)(tasks + 4);
    for (uint32_t i = 0; i < 4; ++i) tasks[i].task_id = (1u << 23) | (i + 1u);
    s->task_id = tasks[0].task_id;
    WriteMockHead(heads + (10u << 6), 1u); /* channel 10 would report runnable work */
    PutMockAddress(s->header + 0x140u, (uintptr_t)heads);
    PutMockAddress(s->header + 0x148u, (uintptr_t)ready_idx);
    PutMockAddress(s->header + 0x150u, (uintptr_t)free_next);
    PutMockAddress(s->header + 0x160u, (uintptr_t)tasks);
    PutMockAddress(s->header + 0x168u, (uintptr_t)deps);
    s->tm.active_workers = 6;
    s->tm.bikeshed = s->header;
    uint32_t cap = 0;
    assert(BikeshedValidateAndGetMaxTasks(s->header, &cap, NULL) && cap == 4u);
    DWORD old;
    assert(VirtualProtect(heads, page, PAGE_NOACCESS, &old));
}

static void SyntheticShedFree(SyntheticShed *s)
{
    assert(VirtualFree(s->block, 0, MEM_RELEASE));
    s->block = NULL;
}

static uint8_t __fastcall MockRenderWait(void *renderer, uint32_t ticket)
{
    assert(renderer == test_renderer && ticket == 12);
    unsigned call_no = atomic_fetch_add(&render_calls, 1u) + 1u;
    if (call_no == 1u) {
        assert(!g_render_device);
        return 0;
    }
    if (call_no == 3u) {
        /* Exercise WindowPump owner/tm/shed/heads validation (R2-04) + concurrent wake budget (W1-10). */
        uintptr_t pump_caller = exeBase + RENDER_PUMP_RETURN;
        test_renderer[0x1230 / sizeof(void*)] = (void*)(uintptr_t)0x1234u; /* unreadable owner */
        ResetRenderWakeThrottlesForTest();
        WindowPump(NULL, pump_caller);
        assert(atomic_load(&pump_calls) == 1u && !atomic_load(&g_mock_wake_calls) && GetLastError() == ERROR_RETRY);

        /* R2-04: Readable owner pointing to unmapped PAGE_NOACCESS tm singleton, unmapped shed,
         * and unmapped ready_heads must fail closed cleanly with 0 faults and 0 wakes. */
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        void *noaccess_page = VirtualAlloc(NULL, si.dwPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
        assert(noaccess_page);

        void *saved_singleton = g_mock_tm_singleton;
        g_mock_tm_singleton = noaccess_page;
        test_owner[0x80 / sizeof(void*)] = noaccess_page;
        test_renderer[0x1230 / sizeof(void*)] = test_owner;
        ResetRenderWakeThrottlesForTest();
        WindowPump(NULL, pump_caller);
        assert(!atomic_load(&g_mock_wake_calls));

        g_mock_tm_singleton = saved_singleton;
        test_owner[0x80 / sizeof(void*)] = &g_mock_tm;
        void *saved_shed = g_mock_tm.bikeshed;
        g_mock_tm.bikeshed = noaccess_page; /* unmapped shed */
        ResetRenderWakeThrottlesForTest();
        WindowPump(NULL, pump_caller);
        assert(!atomic_load(&g_mock_wake_calls));

        uint8_t *bad_shed = (uint8_t *)calloc(1u, 0x180u);
        assert(bad_shed);
        memcpy(bad_shed, g_arena.shed, 0x180u);
        PutMockAddress(bad_shed + 0x140u, (uintptr_t)noaccess_page); /* unmapped ready_heads */
        PutMockAddress(bad_shed + 0x148u, (uintptr_t)noaccess_page + 0x3000u);
        g_mock_tm.bikeshed = bad_shed;
        ResetRenderWakeThrottlesForTest();
        WindowPump(NULL, pump_caller);
        assert(!atomic_load(&g_mock_wake_calls));
        free(bad_shed);
        g_mock_tm.bikeshed = saved_shed;
        assert(VirtualFree(noaccess_page, 0, MEM_RELEASE));

        /* A structurally valid shed owned by the live singleton whose ready heads are
         * unmapped: the copied chain fails closed without a raw dereference. */
        SyntheticShed syn;
        SyntheticShedInit(&syn);
        g_mock_tm_singleton = &syn.tm;
        test_owner[0x80 / sizeof(void*)] = &syn.tm;
        ResetRenderWakeThrottlesForTest();
        WindowPump(NULL, pump_caller);
        assert(!atomic_load(&g_mock_wake_calls));
        g_mock_tm_singleton = saved_singleton;
        test_owner[0x80 / sizeof(void*)] = &g_mock_tm;
        SyntheticShedFree(&syn);

        WindowPump(NULL, pump_caller + 1); /* wrong caller */
        assert(atomic_load(&pump_calls) == 6u && !atomic_load(&g_mock_wake_calls));

        g_race_start = CreateEventW(NULL, TRUE, FALSE, NULL);
        assert(g_race_start);
        HANDLE racers[3];
        for (unsigned i = 0; i < 3; ++i) {
            racers[i] = CreateThread(NULL, 0, ConcurrentPollRacer, NULL, 0, NULL);
            assert(racers[i]);
        }
        SetEvent(g_race_start);
        for (unsigned i = 0; i < 64; ++i) {
            ResetRenderWakeThrottlesForTest();
            WindowPump(NULL, pump_caller);
        }
        assert(WaitForMultipleObjects(3, racers, TRUE, 5000) == WAIT_OBJECT_0);
        for (unsigned i = 0; i < 3; ++i) CloseHandle(racers[i]);
        CloseHandle(g_race_start);
        assert(atomic_load(&g_mock_wake_calls) == RENDER_WAKE_LIMIT &&
               RenderWakeCount(atomic_load(&g_render_wake_state)) == RENDER_WAKE_LIMIT);
        _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
        SetLastError(ERROR_BUSY);
        return 1;
    }
    if (call_no == 4u) {
        /* R2-09 Part 1: Start a failed poll reservation in Wait #4 and pause it right before refund! */
        g_mock_tm.active_workers = 0;
        ResetRenderWakeThrottlesForTest();
        g_test_wake_refund_hook = RefundPauseHook;
        g_delayed_refund_thread = CreateThread(NULL, 0, DelayedRefundThread, NULL, 0, NULL);
        assert(g_delayed_refund_thread && WaitForSingleObject(g_refund_paused_evt, 5000) == WAIT_OBJECT_0);
        assert(RenderWakeCount(atomic_load(&g_render_wake_state)) == 1u);
        g_test_wake_refund_hook = NULL;
        return 1; /* Exit Wait #4 while DelayedRefundThread is still paused before refund! */
    }
    if (call_no == 5u) {
        /* R2-09 Part 2: Now inside Wait #5 (new generation!). Release Wait #4's refund thread and prove
         * Wait #5's wake count stays 0 (zero underflow!) and still grants exactly RENDER_WAKE_LIMIT wakes! */
        assert(RenderWakeCount(atomic_load(&g_render_wake_state)) == 0u);
        SetEvent(g_refund_resume_evt);
        assert(WaitForSingleObject(g_delayed_refund_thread, 5000) == WAIT_OBJECT_0);
        CloseHandle(g_delayed_refund_thread);
        g_delayed_refund_thread = NULL;
        assert(RenderWakeCount(atomic_load(&g_render_wake_state)) == 0u);
        g_mock_tm.active_workers = 6;
        uintptr_t caller = exeBase + RENDER_POLL_RETURN;
        for (unsigned i = 0; i < 6; ++i) {
            ResetRenderWakeThrottlesForTest();
            (void)RenderPoll(&g_arena, &g_mock_tm, caller);
        }
        assert(atomic_load(&g_mock_wake_calls) == RENDER_WAKE_LIMIT &&
               RenderWakeCount(atomic_load(&g_render_wake_state)) == RENDER_WAKE_LIMIT);
        return 1;
    }
    assert(g_render_device == &g_arena && !g_render_idle_poll);
    HANDLE thread = CreateThread(NULL, 0, RenderConsumer, NULL, 0, NULL);
    assert(thread && WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CloseHandle(thread);
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_BUSY);
    return 1;
}

/* F04: an unreadable ready-head page must not turn a pending task into a
 * completed one, and the copied chain must refuse to wake its manager. */
static uint8_t __fastcall PendingIsTaskComplete(void *tm, uint32_t task_id)
{
    (void)tm;
    (void)task_id;
    return 0u;
}

static void TestUnreadableReadyHeadsStayPending(void)
{
    SetupMockGuardEnvironment(6);
    SyntheticShed syn;
    SyntheticShedInit(&syn);
    g_orig_is_task_complete = PendingIsTaskComplete;
    g_mock_tm_singleton = &syn.tm;
    lastState = HF_STATE_MISSION;
    lastTickMs = (LONGLONG)GetTickCount64() - 3000;
    InterlockedExchange64(&g_last_pressure_wake, 0);
    InterlockedExchange64(&g_last_pressure_probe, 0);
    assert(Detour_TaskManager_IsTaskComplete(&syn.tm, syn.task_id) == 0u);
    assert(Detour_TaskManager_IsTaskComplete(&syn.tm, syn.task_id + 1u) == 0u);
    assert(Detour_TaskManager_IsTaskComplete(&syn.tm, BIKESHED_INVALID_TASK_ID) == 1u);
    assert(!atomic_load(&g_mock_wake_calls));
    lastState = HF_STATE_SHIP;
    lastTickMs = 0;
    g_mock_tm_singleton = &g_mock_tm;
    SyntheticShedFree(&syn);
    MockBikeshedFree(&g_arena);
    puts("  PASS unreadable ready heads keep pending tasks pending and never wake (F04)");
}

/* F14: job code run by the direct drain must not leak MXCSR or LastError. */
static int __fastcall NoisyExecuteOne(void *shed, uint8_t channel)
{
    int ran = MockHelper_Bikeshed_ExecuteOne(shed, channel);
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_OPERATION_ABORTED);
    return ran;
}

static void __fastcall NoisyWakeWorkers(void *tm)
{
    MockHelper_WakeAllWorkers(tm);
    _mm_setcsr(_mm_getcsr() | _MM_FLUSH_ZERO_ON);
    SetLastError(ERROR_INVALID_HANDLE);
}

static int __fastcall TaggedCreate(void *shed, uint32_t count, BikeshedTaskFunc *fns, void **ctxs,
                                   const char **names, uint32_t *out_ids)
{
    int ok = MockOrig_Bikeshed_CreateTasks(shed, count, fns, ctxs, names, out_ids);
    assert((_mm_getcsr() & _MM_FLUSH_ZERO_ON) == 0u); /* native retries run under the caller's FP state */
    SetLastError(ok ? ERROR_ALREADY_EXISTS : ERROR_NOT_ENOUGH_MEMORY);
    return ok;
}

static void TestCreateTasksPreservesNativeState(void)
{
    SetupMockGuardEnvironment(0); /* teardown: immediate direct drain, no worker wakes */
    uint32_t released = 0, ready_id = 0, id = 0;
    TaskSpec release = {DummyResourceReleaseTask, &released, "async_release_resource_contexts"};
    TaskSpec hold = {DummyResourceReleaseTask, NULL, "unreadied_pending_job"};
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &release, 1u, 1u, 3u, &ready_id));
    for (uint32_t i = 1u; i < MOCK_MAX_TASKS; ++i)
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &hold, 1u, 1u, 3u, &id));
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &ready_id);
    g_orig_bikeshed_create = TaggedCreate;
    g_fn_execute_one = NoisyExecuteOne;
    BikeshedTaskFunc fn = DummyResourceReleaseTask;
    void *ctx = NULL;
    const char *name = "burst";
    uint32_t out = 0;
    unsigned int clean_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(clean_csr);
    SetLastError(ERROR_RETRY);
    assert(Detour_Bikeshed_CreateTasks(g_arena.shed, 1u, &fn, &ctx, &name, &out) == 1);
    assert(GetLastError() == ERROR_ALREADY_EXISTS && _mm_getcsr() == clean_csr);
    assert(released == 1u && out != BIKESHED_INVALID_TASK_ID);
    MockBikeshedFree(&g_arena);

    /* W1-R4-05: native create leaves LastError alone; noisy wakes and drained jobs must not leak theirs. */
    SetupMockGuardEnvironment(6);
    released = 0;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &release, 1u, 1u, 3u, &ready_id));
    for (uint32_t i = 1u; i < MOCK_MAX_TASKS; ++i)
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &hold, 1u, 1u, 3u, &id));
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &ready_id);
    g_fn_wake_workers = NoisyWakeWorkers;
    g_fn_execute_one = NoisyExecuteOne;
    out = 0;
    _mm_setcsr(clean_csr);
    SetLastError(ERROR_RETRY);
    assert(Detour_Bikeshed_CreateTasks(g_arena.shed, 1u, &fn, &ctx, &name, &out) == 1);
    assert(GetLastError() == ERROR_RETRY && _mm_getcsr() == clean_csr);
    assert(released == 1u && atomic_load(&g_mock_wake_calls) >= 1u && out != BIKESHED_INVALID_TASK_ID);
    MockBikeshedFree(&g_arena);
    puts("  PASS direct drain keeps the native create result's LastError and the caller's MXCSR (F14)");
}

static void TestRenderWait(void)
{
    SetupMockGuardEnvironment(6);
    atomic_store(&render_calls, 0u);
    atomic_store(&poll_calls, 0u);
    atomic_store(&pump_calls, 0u);
    atomic_store(&poll_result, 0u);
    lastTickMs = (LONGLONG)GetTickCount64() - 3047;
    lastState = HF_STATE_SHIP;
    gameThread = (LONG)GetCurrentThreadId();
    g_bikeshed_guard_installed = 1;
    g_orig_render_wait = MockRenderWait;
    g_orig_render_poll = MockRenderPoll;
    g_orig_window_pump = MockWindowPump;
    test_renderer[0x1168 / sizeof(void*)] = &g_arena;
    uint32_t ran = 0, ids[4];
    TaskSpec specs[4];
    for (int i = 0; i < 4; ++i)
        specs[i] = (TaskSpec){DummyResourceReleaseTask, &ran, "shared_job"};
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, specs, 4, 1, 3, ids));
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 4, ids);
    /* v0.3.10 H1: HF_STATE_SHIP ReadyTasks while lastTickMs stalled >= 250ms wakes workers once; reset before RenderWait budget check. */
    assert(atomic_load(&g_mock_ready_calls) == 1u && atomic_load(&g_mock_wake_calls) == 1u && !ran);
    atomic_store(&g_mock_wake_calls, 0u);
    InterlockedExchange64(&g_last_pressure_wake, 0);
    assert(!RenderWait(test_renderer, 12, exeBase + 0xB3FF5)); /* Bink ticket */
    unsigned int orig_csr = _mm_getcsr() & ~_MM_FLUSH_ZERO_ON;
    _mm_setcsr(orig_csr);
    assert(RenderWait(test_renderer, 12, exeBase + RENDER_CLOSE_RETURN) == 1);
    assert(GetLastError() == ERROR_BUSY && (_mm_getcsr() & _MM_FLUSH_ZERO_ON) != 0u);
    _mm_setcsr(orig_csr);
    assert(!g_render_device && g_render_idle_poll && atomic_load(&g_mock_wake_calls) == 4u &&
           !ran && !atomic_load(&g_mock_execute_one_calls));
    ResetRenderWakeThrottlesForTest();
    assert(!RenderPoll(&g_arena, &g_mock_tm, exeBase + RENDER_POLL_RETURN));
    _mm_setcsr(orig_csr);
    assert(atomic_load(&g_mock_wake_calls) == 4u && atomic_load(&poll_calls) == 25u);
    atomic_store(&g_mock_wake_calls, 0u);
    assert(RenderWait(test_renderer, 12, exeBase + RENDER_APP_BEGIN_RETURN) == 1);
    _mm_setcsr(orig_csr);
    assert(atomic_load(&g_mock_wake_calls) == RENDER_WAKE_LIMIT && atomic_load(&pump_calls) == 70u);

    /* R2-09: Overlapping successive RenderWait delayed-refund proof. */
    atomic_store(&g_mock_wake_calls, 0u);
    g_refund_paused_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_refund_resume_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    assert(g_refund_paused_evt && g_refund_resume_evt);
    assert(RenderWait(test_renderer, 12, exeBase + RENDER_APP_BEGIN_RETURN) == 1);
    assert(RenderWait(test_renderer, 12, exeBase + RENDER_APP_END_RETURN) == 1);
    CloseHandle(g_refund_paused_evt);
    CloseHandle(g_refund_resume_evt);
    g_refund_paused_evt = g_refund_resume_evt = NULL;
    _mm_setcsr(orig_csr);

    atomic_store(&renderWaitActive, 0);
    atomic_store(&renderAppDestructorActive, 0);
    for (int i = 0; i < 4; ++i) assert(MockHelper_Bikeshed_ExecuteOne(g_arena.shed, 10));
    assert(ran == 4);
    g_bikeshed_guard_installed = 0;
    MockBikeshedFree(&g_arena);
    puts("  PASS ship renderer barrier (bounded shared wakes, R2-04/R2-09/R2-18 verified)");
}

/* ---- Test 4: Unpacked Build 25480438 Capture Pin Verification and Rollback ---- */

static uint8_t* g_fake_exe_image;
static size_t   g_fake_exe_hooks_count;
static size_t   g_fail_registration;
static int      g_reenter_registration;
static uint32_t g_fake_exe_hooked_rvas[64];

static int MockApiRead(uintptr_t address, void* buffer, size_t size)
{
    if (g_fake_exe_image == NULL) return 1;
    uintptr_t base = (uintptr_t)g_fake_exe_image;
    if (address < base || address + size > base + MOCK_HD2_IMAGE_SIZE) return 1;
    memcpy(buffer, (const void*)address, size);
    return 0;
}

static int MockApiCodeMatches(uintptr_t address, const char* pattern)
{
    uint8_t expected[32];
    uint8_t mask[32];
    size_t len = BikeshedParsePattern(pattern, expected, mask, sizeof(expected));
    if (len == 0u) return 0;
    uint8_t actual[32];
    if (MockApiRead(address, actual, len) != 0) return 0;
    for (size_t i = 0u; i < len; ++i)
    {
        if ((actual[i] & mask[i]) != (expected[i] & mask[i])) return 0;
    }
    return 1;
}

static uintptr_t MockApiModuleBase(const char* module, size_t* size)
{
    if (strcmp(module, "helldivers2.exe") == 0)
    {
        if (size != NULL) *size = MOCK_HD2_IMAGE_SIZE;
        return (uintptr_t)g_fake_exe_image;
    }
    if (strcmp(module, "game.dll") == 0)
    {
        if (size != NULL) *size = 0u;
        return 0u;
    }
    return 0u;
}

static int MockApiHook(HfMod* mod, uintptr_t target, void* detour, void** original)
{
    (void)mod;
    (void)detour;
    uintptr_t base = (uintptr_t)g_fake_exe_image;
    assert(target >= base && target < base + MOCK_HD2_IMAGE_SIZE);
    uint32_t rva = (uint32_t)(target - base);
    if (g_reenter_registration)
    {
        g_reenter_registration = 0;
        if (g_bikeshed_guard_installed == -1) InstallBikeshedPoolGuard(g_hf, mod);
        else OnGameLoaded(mod, HF_EVENT_GAME_LOADED, NULL);
    }
    if (g_fake_exe_hooks_count + 1 == g_fail_registration) return 1;
    assert(g_fake_exe_hooks_count < ARRAYSIZE(g_fake_exe_hooked_rvas));
    g_fake_exe_hooked_rvas[g_fake_exe_hooks_count++] = rva;
    *original = (void*)target;
    return 0;
}

static int MockApiUnhook(HfMod* mod, uintptr_t target)
{
    (void)mod;
    assert(g_fake_exe_hooks_count > 0u);
    --g_fake_exe_hooks_count;
    assert(target == (uintptr_t)g_fake_exe_image + g_fake_exe_hooked_rvas[g_fake_exe_hooks_count]);
    return 0;
}

static const char* FindCaptureBinPath(const char* explicit_arg)
{
    static const char* const kCandidates[] = {
        "C:\\Users\\goode\\Clonedivers-QA\\project\\empire-forge\\lego-animation-astra\\evidence\\capture-helldivers2.exe-00001000.bin",
        "C:\\Users\\goode\\Clonedivers-QA\\project\\clonedivers-lab\\camera-evidence-astra\\camera-capture-mission\\capture-helldivers2.exe-00001000.bin",
        "C:\\Users\\goode\\Clonedivers-QA\\project\\empire-forge\\lego-render-bindings-astra\\inputs\\capture-helldivers2.exe-00001000.bin"
    };
    if (explicit_arg != NULL && explicit_arg[0] != '\0')
    {
        FILE* f = fopen(explicit_arg, "rb");
        if (f != NULL) { fclose(f); return explicit_arg; }
        return NULL; /* Never silently substitute a different capture. */
    }
    for (size_t i = 0u; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i)
    {
        FILE* f = fopen(kCandidates[i], "rb");
        if (f != NULL) { fclose(f); return kCandidates[i]; }
    }
    return NULL;
}

typedef struct StallThreadCtx
{
    HANDLE ready_event;
    HANDLE stop_event;
} StallThreadCtx;

static __attribute__((noinline)) DWORD WINAPI DummyStalledMainGameplayThread(void* param)
{
    StallThreadCtx* s = (StallThreadCtx*)param;
    SetEvent(s->ready_event);
    WaitForSingleObject(s->stop_event, 5000);
    return 0;
}

static void Test4_CapturePinVerification(const char* capture_arg)
{
    printf("[Test 4] Unpacked capture-helldivers2.exe-00001000.bin pin check, fail-open and rollback...\n");
    const char* bin_path = FindCaptureBinPath(capture_arg);
    assert(bin_path != NULL && "capture-helldivers2.exe-00001000.bin not found!");

    g_fake_exe_image = (uint8_t*)VirtualAlloc(NULL, MOCK_HD2_IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(g_fake_exe_image != NULL);

    FILE* fp = fopen(bin_path, "rb");
    assert(fp != NULL);
    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    assert(fsize > 0x630000L && (size_t)fsize + 0x1000u <= MOCK_HD2_IMAGE_SIZE);
    fseek(fp, 0, SEEK_SET);
    size_t nread = fread(g_fake_exe_image + 0x1000u, 1u, (size_t)fsize, fp);
    fclose(fp);
    assert(nread == (size_t)fsize);

    /* Verify RIP-relative displacement at +0x6255EA resolves to +0x23B0CF8! */
    int32_t disp = 0;
    memcpy(&disp, g_fake_exe_image + BIKESHED_RVA_TM_WITNESS + 3u, sizeof(disp));
    uint32_t resolved_singleton_rva = BIKESHED_RVA_TM_WITNESS + 7u + (uint32_t)disp;
    assert(resolved_singleton_rva == BIKESHED_RVA_TM_SINGLETON);

    HfApi mock_api;
    memset(&mock_api, 0, sizeof(mock_api));
    mock_api.version      = 20u;
    mock_api.size         = sizeof(mock_api);
    mock_api.log          = MockHfLog;
    mock_api.module_base  = MockApiModuleBase;
    mock_api.read         = MockApiRead;
    mock_api.hook         = MockApiHook;
    mock_api.code_matches = MockApiCodeMatches;
    mock_api.unhook       = MockApiUnhook;
    struct HfMod mock_mod = { &mock_api };

    g_hf    = &mock_api;
    self    = &mock_mod;
    exeBase = (uintptr_t)g_fake_exe_image;
    exeSize = MOCK_HD2_IMAGE_SIZE;

    /* 4A: Verify both the SDK code matcher and the read fallback. */
    assert(ARRAYSIZE(kBikeshedPins) == 8u);
    const BikeshedPinSpec* failed = NULL;
    assert(BikeshedVerifyAllPins(&mock_api, exeBase, exeSize, &failed) == 1 && failed == NULL);

    HfApi read_fallback_api = mock_api;
    read_fallback_api.version = 12u;
    read_fallback_api.code_matches = NULL;
    assert(BikeshedVerifyAllPins(&read_fallback_api, exeBase, exeSize, &failed) == 1 && failed == NULL);

    /* 4B: A mismatch in any active pin must leave the guard uninstalled. */
    for (size_t i = 0u; i < ARRAYSIZE(kBikeshedPins); ++i)
    {
        uint32_t rva = kBikeshedPins[i].rva;
        g_fake_exe_image[rva] ^= 0xFFu;
        assert(!BikeshedVerifyAllPins(&read_fallback_api, exeBase, exeSize, &failed));
        assert(failed == &kBikeshedPins[i]);
        g_fake_exe_hooks_count = 0u;
        InterlockedExchange(&g_bikeshed_guard_installed, 0);
        g_last_hf_log[0] = '\0';

        InstallBikeshedPoolGuard(&mock_api, &mock_mod);
        assert(g_bikeshed_guard_installed == 0);
        assert(g_fake_exe_hooks_count == 0u);
        assert(strstr(g_last_hf_log, "installed=0 reason=pin_mismatch") != NULL);
        assert(strstr(g_last_hf_log, kBikeshedPins[i].symbol) != NULL);

        g_fake_exe_image[rva] ^= 0xFFu; /* restore */
    }

    /* Every failure in the required set must unwind in reverse order and allow retry. */
    mock_api.unhook = NULL;
    InstallBikeshedPoolGuard(&mock_api, &mock_mod);
    assert(g_bikeshed_guard_installed == 0 && g_fake_exe_hooks_count == 0u);
    assert(strstr(g_last_hf_log, "reason=incomplete_api") != NULL);
    mock_api.unhook = MockApiUnhook;
    for (g_fail_registration = 1; g_fail_registration <= 5; ++g_fail_registration)
    {
        InstallBikeshedPoolGuard(&mock_api, &mock_mod);
        assert(g_bikeshed_guard_installed == 0 && g_fake_exe_hooks_count == 0u);
        assert(strstr(g_last_hf_log, "reason=hook_failed") != NULL);
    }
    g_fail_registration = 0;

    /* A missing singleton is safe to report without touching the constructor. */
    PutMockAddress(g_fake_exe_image + BIKESHED_RVA_TM_SINGLETON, 0u);
    InstallBikeshedPoolGuard(&mock_api, &mock_mod);
    assert(g_bikeshed_guard_installed == 1 && g_fake_exe_hooks_count == 5u);
    assert(strstr(g_last_hf_log, "installed=1 pins=8 hooks=5 tm_present=0 initial_max_tasks=0"));

    /* W1-R4-04: an unmapped non-null singleton is reported at install, never dereferenced. */
    void *unmapped_tm = VirtualAlloc(NULL, 4096u, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    assert(unmapped_tm);
    PutMockAddress(g_fake_exe_image + BIKESHED_RVA_TM_SINGLETON, (uintptr_t)unmapped_tm);
    g_fake_exe_hooks_count = 0u;
    InterlockedExchange(&g_bikeshed_guard_installed, 0);
    InstallBikeshedPoolGuard(&mock_api, &mock_mod);
    assert(g_bikeshed_guard_installed == 1 && g_fake_exe_hooks_count == 5u);
    assert(strstr(g_last_hf_log, "installed=1 pins=8 hooks=5 tm_present=1 initial_max_tasks=0"));
    assert(VirtualFree(unmapped_tm, 0, MEM_RELEASE));

    /* 4C: The live manager already owns an 8192-slot pool at GAME_LOADED. */
    g_reenter_registration = 1;
    MockBikeshedInit(&g_arena, 8192u);
    g_mock_tm.bikeshed = g_arena.shed;
    PutMockAddress(g_fake_exe_image + BIKESHED_RVA_TM_SINGLETON, (uintptr_t)&g_mock_tm);
    g_fake_exe_hooks_count = 0u;
    InterlockedExchange(&g_bikeshed_guard_installed, 0);
    InstallBikeshedPoolGuard(&mock_api, &mock_mod);
    assert(g_bikeshed_guard_installed == 1);
    assert(g_fake_exe_hooks_count == 5u);
    assert(!g_reenter_registration);
    assert(strstr(g_last_hf_log, "installed=1 pins=8 hooks=5 tm_present=1 initial_max_tasks=8192") != NULL);

    /* Idempotency check: second OnGameLoaded without resetting g_bikeshed_guard_installed must be a no-op */
    InstallBikeshedPoolGuard(&mock_api, &mock_mod);
    assert(g_fake_exe_hooks_count == 5u);
    MockBikeshedFree(&g_arena);

    /* The IO callbacks live in the next executable section, not .text. */
    const char *filename = strrchr(bin_path, '\\');
    if (!filename) filename = strrchr(bin_path, '/');
    char io_path[MAX_PATH];
    int len = snprintf(io_path, sizeof(io_path), "%.*scapture-helldivers2.exe-013F5000.bin",
                       filename ? (int)(filename + 1 - bin_path) : 0, bin_path);
    assert(len > 0 && (size_t)len < sizeof(io_path));
    fp = fopen(io_path, "rb");
    assert(fp && "missing build 25480438 movie IO capture");
    assert(fread(g_fake_exe_image + 0x13F5000, 1, 0xD00, fp) == 0xD00);
    fclose(fp);

    const struct { const BikeshedPinSpec *pins; size_t count, hooks; } groups[] = {
        {kBinkPins, ARRAYSIZE(kBinkPins), 1},
        {kScenePins, ARRAYSIZE(kScenePins), 2},
        {kRenderPins, ARRAYSIZE(kRenderPins), 3},
        {kPosePins, ARRAYSIZE(kPosePins), 1},
        {kClothPins, ARRAYSIZE(kClothPins), 20}
    };
    /* Verify RIP-relative displacement at +0x7FE0E0 resolves to CLOTH_RVA_MGR_SINGLETON (+0x27C6080)! */
    int32_t cloth_disp = 0;
    memcpy(&cloth_disp, g_fake_exe_image + 0x7FE0E0u + 3u, sizeof(cloth_disp));
    assert(0x7FE0E0u + 7u + (uint32_t)cloth_disp == CLOTH_RVA_MGR_SINGLETON);

    unsigned corruptions = 0;
    for (unsigned group = 0; group < ARRAYSIZE(groups); ++group) {
        for (size_t i = 0; i < groups[group].count; ++i) {
            const BikeshedPinSpec *pin = &groups[group].pins[i];
            uint8_t bytes[32], mask[32];
            size_t size = BikeshedParsePattern(pin->pattern, bytes, mask, sizeof(bytes));
            assert(size && BikeshedPinMatches(&mock_api, exeBase, exeSize, pin));
            assert(BikeshedPinMatches(&read_fallback_api, exeBase, exeSize, pin));
            assert(!BikeshedPinMatches(&mock_api, exeBase, pin->rva + size - 1, pin));
            for (size_t j = 0; j < size; ++j) {
                assert(mask[j] == 0xff);
                g_fake_exe_image[pin->rva + j] ^= 1;
                assert(!BikeshedPinMatches(&mock_api, exeBase, exeSize, pin));
                assert(!BikeshedPinMatches(&read_fallback_api, exeBase, exeSize, pin));
                g_fake_exe_image[pin->rva + j] ^= 1;
                ++corruptions;
            }
            g_fake_exe_image[pin->rva] ^= 1;
            OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
            assert(g_bink_installed == (group != 0) && g_scene_installed == (group != 1));
            assert(g_render_installed == (group != 2) && g_pose_installed == (group != 3));
            assert(g_cloth_installed == (group != 4));
            assert(g_fake_exe_hooks_count == 32 - groups[group].hooks);
            g_fake_exe_image[pin->rva] ^= 1;
            g_bink_installed = g_scene_installed = g_render_installed = g_pose_installed = g_cloth_installed = 0;
            g_fake_exe_hooks_count = 5;
        }
    }
    for (g_fail_registration = 7; g_fail_registration <= 8; ++g_fail_registration) {
        /* SceneGraph hook 1 or 2 fails -> unwinds cleanly, no stale registration on retry.
         * On 8, single-hook PoseOutput succeeds as hook 7 after SceneGraph and Render unwind to 6. */
        g_pose_installed = g_cloth_installed = 0;
        g_fake_exe_hooks_count = (g_bink_installed != 0) ? 6u : 5u;
        OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
        int pose_ok = (g_fail_registration > 7);
        assert(g_bink_installed && !g_scene_installed && !g_render_installed &&
               g_pose_installed == pose_ok && !g_cloth_installed &&
               g_fake_exe_hooks_count == (size_t)(6 + pose_ok));
    }
    for (g_fail_registration = 9; g_fail_registration <= 11; ++g_fail_registration) {
        g_pose_installed = g_cloth_installed = 0;
        g_fake_exe_hooks_count = g_scene_installed ? 8u : 6u;
        OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
        int pose_ok = (g_fail_registration > 9);
        assert(g_bink_installed && g_scene_installed && !g_render_installed &&
               g_pose_installed == pose_ok && !g_cloth_installed &&
               g_fake_exe_hooks_count == (size_t)(8 + pose_ok));
    }
    g_pose_installed = g_cloth_installed = 0;
    g_fake_exe_hooks_count = 8u;
    g_fail_registration = 12;
    OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
    assert(g_bink_installed && g_scene_installed && g_render_installed && !g_pose_installed &&
           !g_cloth_installed && g_fake_exe_hooks_count == 11);
    g_pose_installed = g_cloth_installed = 0;
    g_fake_exe_hooks_count = 11u;
    g_fail_registration = 25; /* Mid-way failure in 20-hook Cloth guard unwinds all prior Cloth hooks cleanly! */
    OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
    assert(g_bink_installed && g_scene_installed && g_render_installed && g_pose_installed &&
           !g_cloth_installed && g_fake_exe_hooks_count == 12);
    g_fail_registration = 0;
    g_reenter_registration = 1;
    OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
    OnGameLoaded(&mock_mod, HF_EVENT_GAME_LOADED, NULL);
    assert(g_bink_installed && g_scene_installed && g_render_installed && g_pose_installed &&
           g_cloth_installed && g_fake_exe_hooks_count == 32);
    assert(g_fake_exe_hooked_rvas[5] == 0x13F5770 && g_fake_exe_hooked_rvas[6] == 0x5B3170 &&
           g_fake_exe_hooked_rvas[7] == 0x596F80 && g_fake_exe_hooked_rvas[8] == 0x106030 &&
           g_fake_exe_hooked_rvas[9] == 0x528210 && g_fake_exe_hooked_rvas[10] == 0x6156F0 &&
           g_fake_exe_hooked_rvas[11] == 0x58E9E0 && g_fake_exe_hooked_rvas[12] == 0x789F80 &&
           g_fake_exe_hooked_rvas[30] == 0x801AE0 && g_fake_exe_hooked_rvas[31] == 0x801BA0);
    g_bikeshed_guard_installed = g_bink_installed = g_scene_installed = g_render_installed = g_pose_installed = g_cloth_installed = 0;
    printf("  PASS IO/SceneGraph/renderer/pose/cloth pins (%u/%u/%u/%u/%u, %u single-byte corruptions, rollback and re-entry)\n",
           (unsigned)ARRAYSIZE(kBinkPins), (unsigned)ARRAYSIZE(kScenePins),
           (unsigned)ARRAYSIZE(kRenderPins), (unsigned)ARRAYSIZE(kPosePins),
           (unsigned)ARRAYSIZE(kClothPins), corruptions);

    /* DllMain TLS cleanup check: process exit (lpvReserved != NULL) keeps index; dynamic FreeLibrary (NULL) frees it */
    assert(g_drain_tls_index != TLS_OUT_OF_INDEXES);
    assert(DllMain(NULL, DLL_PROCESS_DETACH, (LPVOID)(uintptr_t)1u) == TRUE);
    assert(g_drain_tls_index != TLS_OUT_OF_INDEXES);
    assert(DllMain(NULL, DLL_PROCESS_DETACH, NULL) == TRUE);
    assert(g_drain_tls_index == TLS_OUT_OF_INDEXES);

    VirtualFree(g_fake_exe_image, 0u, MEM_RELEASE);
    g_fake_exe_image = NULL;

    g_hf=NULL;
    self=NULL;
    printf("  PASS Test 4 (8 Build 25480438 pins, 8 fail-open checks, 5 hook rollbacks)\n");
}

static void Test5_StallSampler(void)
{
    HfApi mock_api={0};
    mock_api.log=MockHfLog;
    struct HfMod mock_mod={ &mock_api };
    g_hf=&mock_api;
    self=&mock_mod;
    /* Non-destructive 3s Main-Gameplay-Thread Stall Stack Sampler (#49 / #52 Diagnostics) */
    uintptr_t own_base = (uintptr_t)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)own_base;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(own_base + (uintptr_t)dos->e_lfanew);
    exeBase = own_base;
    exeSize = nt->OptionalHeader.SizeOfImage;

    StallThreadCtx st = {
        CreateEventW(NULL, TRUE, FALSE, NULL),
        CreateEventW(NULL, TRUE, FALSE, NULL)
    };
    assert(st.ready_event != NULL && st.stop_event != NULL);
    DWORD dummy_tid = 0u;
    HANDLE hDummy = CreateThread(NULL, 0u, DummyStalledMainGameplayThread, &st, 0u, &dummy_tid);
    assert(hDummy != NULL && dummy_tid != 0u);
    assert(WaitForSingleObject(st.ready_event, 2000) == WAIT_OBJECT_0);
    Sleep(15); /* Ensure thread is parked inside WaitForSingleObject with DummyStalledMainGameplayThread frame on stack */

    InterlockedExchange(&gameThread, (LONG)dummy_tid);
    InterlockedExchange(&lastState, (LONG)HF_STATE_SHIP);
    InterlockedExchange64(&quitMs, 0);
    InterlockedExchange64(&wmCloseMs, 0);
    InterlockedExchange(&windowClosed, 0);
    InterlockedExchange(&inplayFaultPending, 0);
    InterlockedExchange(&crashPassed, 0);
    InterlockedExchange64(&tickCount, 42);
    InterlockedExchange64(&stallSampledTick, -1);
    InterlockedExchange(&g_stall_samples_taken, 0);

    ULONGLONG now_ms = GetTickCount64();
    LONGLONG stalled_last = (LONGLONG)(now_ms - 3050ULL);
    CheckAndSampleMainThreadStall(now_ms, stalled_last, FALSE);
    assert(g_stall_samples_taken == 1);
    assert(strstr(g_last_hf_log, "MAIN_THREAD_STALL_SAMPLE: gap_ms=3050 state=3") != NULL);
    assert(strstr(g_last_hf_log, "stack=exe+0x") != NULL);

    /* Polling again in the SAME stall episode must NOT re-suspend or re-log */
    CheckAndSampleMainThreadStall(now_ms + 500ULL, stalled_last, FALSE);
    assert(g_stall_samples_taken == 1);

    /* Advancing tickCount (stall recovered, then new stall episode) samples once more */
    InterlockedExchange64(&tickCount, 43);
    CheckAndSampleMainThreadStall(now_ms + 4000ULL, (LONGLONG)(now_ms + 500ULL), FALSE);
    assert(g_stall_samples_taken == 2);

    /* Non-gameplay state (HF_STATE_TITLE) or active quit must NOT sample */
    InterlockedExchange64(&tickCount, 44);
    InterlockedExchange(&lastState, (LONG)HF_STATE_TITLE);
    CheckAndSampleMainThreadStall(now_ms + 5000ULL, (LONGLONG)(now_ms + 1000ULL), FALSE);
    assert(g_stall_samples_taken == 2);

    SetEvent(st.stop_event);
    assert(WaitForSingleObject(hDummy, 2000) == WAIT_OBJECT_0);
    CloseHandle(hDummy);
    CloseHandle(st.ready_event);
    CloseHandle(st.stop_event);

    g_hf=NULL;
    self=NULL;
    printf("  PASS Test 5 (3s stall sampler)\n");
}

/* ---- Test 6: Cloth Pool Expansion (+0x789F80), +0x0752F4 0->-1 Translation, +0x801B03/+0x801BA0 Crash Replay ---- */

typedef struct MockClothPool {
    uintptr_t data_base;    /* +0x00 */
    uintptr_t alloc_fn;     /* +0x08 */
    uintptr_t free_fn;      /* +0x10 */
    uint32_t  flags18;      /* +0x18 */
    uint32_t  layout;       /* +0x1C: low16=stride, byte2=tag_off, byte3=payload_off */
    uint32_t  live_count;   /* +0x20 */
    uint32_t  capacity;     /* +0x24 */
    uint32_t  index_mask;   /* +0x28 */
    uint32_t  pad2C;        /* +0x2C */
    uint32_t  pad30;        /* +0x30 */
    uint32_t  active_mask;  /* +0x34 */
    uint32_t  peak_count;   /* +0x38 */
    uint32_t  total_allocs; /* +0x3C */
} MockClothPool;

HF_ASSERT_OFFSET(MockClothPool, layout, 0x1C);
HF_ASSERT_OFFSET(MockClothPool, capacity, 0x24);
HF_ASSERT_OFFSET(MockClothPool, index_mask, 0x28);
HF_ASSERT_OFFSET(MockClothPool, active_mask, 0x34);

static uint32_t g_mock_cloth_init_caps[6];
static unsigned g_mock_cloth_calls;
static int      g_mock_cloth_exhaust;
static void    *g_mock_cloth_last_cfg;
static void    *g_mock_cloth_last_arg5;
static float    g_mock_cloth_last_arg4;
static uint32_t g_mock_cloth_next_handle;

static void __fastcall MockClothWorldInit(void *engine, void *alloc, void *cfg)
{
    (void)engine;
    (void)alloc;
    ++g_mock_cloth_calls;
    g_mock_cloth_last_cfg = cfg;
    memcpy(g_mock_cloth_init_caps, (const uint8_t *)cfg + CLOTH_CFG_CAPS_OFFSET, sizeof(g_mock_cloth_init_caps));
}

static uint32_t __fastcall MockClothCalcBytes(const uint32_t *caps)
{
    /* Exact +0x7FE250 / +0x78A491 byte formula! */
    uint32_t sum345 = caps[5] + caps[4] + caps[3];
    uint32_t part = caps[2] * 0x54u + sum345 * 18u + caps[1] * 24u + (caps[0] + 0x52u);
    return part << 4;
}

static uint32_t __fastcall MockClothAlloc0E0(void *res, void *arg2)
{
    (void)res; (void)arg2;
    ++g_mock_cloth_calls;
    return g_mock_cloth_exhaust ? 0u : g_mock_cloth_next_handle;
}

static uint32_t __fastcall MockClothAlloc130(uint32_t pool_idx, uint32_t h0e0)
{
    (void)pool_idx; (void)h0e0;
    ++g_mock_cloth_calls;
    return g_mock_cloth_exhaust ? 0u : g_mock_cloth_next_handle;
}

static void __fastcall MockClothFree130(uint32_t h130)
{
    assert(ClothLookupSlot(CLOTH_POOL_130, h130) != 0u);
    ++g_mock_cloth_calls;
}

static uint32_t __fastcall MockClothAlloc190(uint32_t h130, const void *desc)
{
    assert(desc != NULL && ClothChain130Valid(h130));
    ++g_mock_cloth_calls;
    return g_mock_cloth_exhaust ? 0u : g_mock_cloth_next_handle;
}

static uint8_t __fastcall MockClothTryAlloc1F0(uint32_t *out_h, uint32_t *out_idx, uint32_t pool_idx)
{
    (void)pool_idx;
    ++g_mock_cloth_calls;
    if (g_mock_cloth_exhaust) {
        *out_h = 0u; /* exact +0x0752F4 bug! */
        *out_idx = 0xFFFFFFFFu;
        return 0u;
    }
    *out_h = g_mock_cloth_next_handle;
    *out_idx = g_mock_cloth_next_handle & 0x7Fu;
    return 1u;
}

static uint32_t __fastcall MockClothAlloc1F0Tag(uint32_t h_tag)
{
    (void)h_tag;
    ++g_mock_cloth_calls;
    return g_mock_cloth_exhaust ? 0u : g_mock_cloth_next_handle;
}

static uint32_t __fastcall MockClothAlloc1F0Desc(uint32_t h_tag, const void *desc)
{
    (void)h_tag;
    assert(desc != NULL);
    ++g_mock_cloth_calls;
    return g_mock_cloth_exhaust ? 0u : g_mock_cloth_next_handle;
}

static void __fastcall MockClothFree1901F0(uint32_t h)
{
    enum ClothPoolKind kind = (h & (1u << 24)) ? CLOTH_POOL_1F0 : CLOTH_POOL_190;
    assert(ClothLookupSlot(kind, h) != 0u);
    ++g_mock_cloth_calls;
}

static float __fastcall MockCloth800430(uint32_t h130, uint32_t h190, const void *a3, float a4, void *a5)
{
    assert(a3 && ClothChain130Valid(h130) && ClothLookupSlot(CLOTH_POOL_190, h190));
    g_mock_cloth_last_arg4 = a4;
    g_mock_cloth_last_arg5 = a5;
    ++g_mock_cloth_calls;
    return a4 + 2.5f;
}

static void __fastcall MockClothStepFloat(uint32_t h130, uint32_t h1f0, const void *a3, float a4, void *a5)
{
    assert(a3 && ClothChain130Valid(h130) && ClothLookupSlot(CLOTH_POOL_1F0, h1f0));
    g_mock_cloth_last_arg4 = a4;
    g_mock_cloth_last_arg5 = a5;
    ++g_mock_cloth_calls;
}

static void __fastcall MockCloth800BF0(uint32_t h130, uint32_t h1f0, const void *a3, uint64_t a4, void *a5)
{
    (void)a4;
    assert(a3 && ClothChain130Valid(h130) && ClothLookupSlot(CLOTH_POOL_1F0, h1f0));
    g_mock_cloth_last_arg5 = a5;
    ++g_mock_cloth_calls;
}

static void __fastcall MockClothStepBatch(uint32_t h130, void *a2, uint32_t a3, void *a4)
{
    (void)a2; (void)a3; (void)a4;
    assert(ClothChain130Valid(h130));
    ++g_mock_cloth_calls;
}

static uint8_t __fastcall MockCloth801A00(uint32_t h1f0, uint32_t key, void *a3)
{
    (void)key;
    assert(a3 && ClothLookupSlot(CLOTH_POOL_1F0, h1f0));
    ++g_mock_cloth_calls;
    return 1u;
}

static uint8_t __fastcall MockCloth801AE0(uint32_t h1f0, uint32_t key, const void *mtx)
{
    (void)key;
    uintptr_t slot = ClothLookupSlot(CLOTH_POOL_1F0, h1f0);
    assert(mtx && slot != 0u); /* crash-23744.dmp faulted at +0x801B03 when slot == 0! */
    ++g_mock_cloth_calls;
    return (*(const uint8_t *)(slot + 6u) & 1u);
}

static uint64_t ReplayClothCarveBytes(const uint32_t c[6])
{
    /* Native +0x7FE280 pool carve: align16(0x88) + [0x48 + c0*0x10] +
     * 4 x { [0x48 + c1*0x60], [0x50 + c2*0x150], [0x48 * (c3+c4+c5+1)] }, each 16-byte aligned. */
    uint64_t off = (0x88ULL + 15ULL) & ~15ULL;
    off = (off + 0x48ULL + (uint64_t)c[0] * 0x10ULL + 15ULL) & ~15ULL;
    uint64_t sum1f0 = (uint64_t)c[3] + (uint64_t)c[4] + (uint64_t)c[5] + 1ULL;
    for (unsigned shard = 0u; shard < 4u; ++shard) {
        off = (off + 0x48ULL + (uint64_t)c[1] * 0x60ULL + 15ULL) & ~15ULL;
        off = (off + 0x50ULL + (uint64_t)c[2] * 0x150ULL + 15ULL) & ~15ULL;
        off = (off + 0x48ULL * sum1f0 + 15ULL) & ~15ULL;
    }
    return off;
}

static void DeriveClothMasks(uint32_t cap, uint32_t *out_idx_mask, uint32_t *out_act_mask)
{
    /* Native +0x7FE33F mask derivation: smear (cap - 1), active_mask = index_mask + 1. */
    uint32_t m = cap - 1u;
    m |= m >> 1;
    m |= m >> 2;
    m |= m >> 4;
    m |= m >> 8;
    m |= m >> 16;
    *out_idx_mask = m;
    *out_act_mask = m + 1u;
}

static uint32_t __fastcall MockCloth801BA0(uint32_t h190, void *p, void *r, void *o)
{
    (void)p; (void)r; (void)o;
    uintptr_t slot = ClothLookupSlot(CLOTH_POOL_190, h190);
    assert(slot != 0u); /* native +0x801BD4 executes `mov rax, [8]` when slot == 0! */
    ++g_mock_cloth_calls;
    return 2u;
}

static void Test6_ClothPoolAndNullHandleGuard(void)
{
    printf("[Test 6] Cloth pool expansion (+0x789F80), +0x0752F4 0->-1 translation, and +0x801B03 crash replay...\n");
    HfApi mock_api = { .log = MockHfLog };
    struct HfMod mock_mod = { &mock_api };
    g_hf = &mock_api;
    self = &mock_mod;

    g_orig_cloth_world_init    = MockClothWorldInit;
    g_orig_cloth_calc_bytes    = MockClothCalcBytes;
    g_orig_cloth_alloc_0e0     = MockClothAlloc0E0;
    g_orig_cloth_alloc_130     = MockClothAlloc130;
    g_orig_cloth_free_130      = MockClothFree130;
    g_orig_cloth_alloc_190     = MockClothAlloc190;
    g_orig_cloth_try_alloc_1f0 = MockClothTryAlloc1F0;
    g_orig_cloth_alloc_1f0_a   = MockClothAlloc1F0Tag;
    g_orig_cloth_alloc_1f0_b   = MockClothAlloc1F0Tag;
    g_orig_cloth_alloc_1f0_c   = MockClothAlloc1F0Desc;
    g_orig_cloth_free_190_1f0  = MockClothFree1901F0;
    g_orig_cloth_800430        = MockCloth800430;
    g_orig_cloth_8008a0        = MockClothStepFloat;
    g_orig_cloth_800bf0        = MockCloth800BF0;
    g_orig_cloth_800e10        = MockClothStepFloat;
    g_orig_cloth_8010f0        = MockClothStepBatch;
    g_orig_cloth_801530        = MockClothStepBatch;
    g_orig_cloth_801a00        = MockCloth801A00;
    g_orig_cloth_801ae0        = MockCloth801AE0;
    g_orig_cloth_801ba0        = MockCloth801BA0;
    g_cloth_repairs = 0u;
    g_cloth_sample  = 0ULL;

    /* 6A: ClothWorld_InitPools expands live vanilla 72-slot pool1F0 (32+32+8) -> 2,048/shard (8,192 total),
     * passes writable cfg directly without truncating fields past 0x8C, and fits native carve without overflow! */
    _Alignas(16) uint8_t cfg[0xB0];
    memset(cfg, 0, sizeof(cfg));
    cfg[0xA8] = 0x5Au;
    const uint32_t vanilla_caps[6] = { 32u, 256u, 128u, 32u, 32u, 8u };
    memcpy(cfg + CLOTH_CFG_CAPS_OFFSET, vanilla_caps, sizeof(vanilla_caps));
    Detour_ClothWorld_InitPools((void *)0x1, (void *)0x2, cfg);
    assert(g_mock_cloth_last_cfg == cfg && cfg[0xA8] == 0x5Au);
    assert(g_mock_cloth_init_caps[0] == 1024u && g_mock_cloth_init_caps[1] == 1024u &&
           g_mock_cloth_init_caps[2] == 1024u && g_mock_cloth_init_caps[3] == 1024u &&
           g_mock_cloth_init_caps[4] == 512u  && g_mock_cloth_init_caps[5] == 512u);
    assert(atomic_load(&g_cloth_expanded_pool1f0) == 2048u);
    assert(strstr(g_last_hf_log, "CLOTH_POOL_GUARD: expanded=1 orig=32,256,128,32,32,8 caps=1024,1024,1024,1024,512,512 pool1f0_per_shard=2048") != NULL);
    uint32_t floored_bytes = Detour_ClothPools_CalcBytes(vanilla_caps);
    assert(floored_bytes == MockClothCalcBytes(g_mock_cloth_init_caps));
    assert(ReplayClothCarveBytes(g_mock_cloth_init_caps) <= (uint64_t)floored_bytes);
    const uint32_t max_safe_caps[6] = { 65536u, 65536u, 65536u, 65536u, 65536u, 65536u };
    uint32_t max_safe_bytes = Detour_ClothPools_CalcBytes(max_safe_caps);
    assert(max_safe_bytes == 170919200u);
    assert(ReplayClothCarveBytes(max_safe_caps) <= (uint64_t)max_safe_bytes);

    /* 6B: Build synthetic [0x27C6080] manager matching exact native pool layouts (+0x7FE280..+0x7FE3A0):
     *   0E0: 0x00000010 (stride 0x10, tag +0x00, payload +0x00, resource ptr +0x08)
     *   130: 0x005C0060 (stride 0x60, tag +0x5C, payload +0x00, parent h0e0 +0x58)
     *   190: 0x00000150 (stride 0x150, tag +0x00, payload +0x00)
     *   1F0: 0x00000048 (stride 0x48, tag +0x00, payload +0x00, flag bit at +0x06) */
    uint8_t mgr_buf[0x90];
    memset(mgr_buf, 0, sizeof(mgr_buf));
    MockClothPool pool0e0 = {0}, pool130 = {0}, pool190 = {0}, pool1f0 = {0};
    uint8_t slots0e0[4 * 0x10]  = {0};
    uint8_t slots130[4 * 0x60]  = {0};
    uint8_t slots190[4 * 0x150] = {0};
    uint8_t slots1f0[4 * 0x48]  = {0};

    uint32_t idx_mask = 0u, act_mask = 0u;
    DeriveClothMasks(4u, &idx_mask, &act_mask);
    assert(idx_mask == 3u && act_mask == 4u);
    pool0e0 = (MockClothPool){ .data_base = (uintptr_t)slots0e0, .layout = 0x00000010u, .capacity = 4u, .index_mask = idx_mask, .active_mask = act_mask };
    pool130 = (MockClothPool){ .data_base = (uintptr_t)slots130, .layout = 0x005C0060u, .capacity = 4u, .index_mask = idx_mask, .active_mask = act_mask };
    pool190 = (MockClothPool){ .data_base = (uintptr_t)slots190, .layout = 0x00000150u, .capacity = 4u, .index_mask = idx_mask, .active_mask = act_mask };
    pool1f0 = (MockClothPool){ .data_base = (uintptr_t)slots1f0, .layout = 0x00000048u, .capacity = 4u, .index_mask = idx_mask, .active_mask = act_mask };

    uintptr_t p0e0_addr = (uintptr_t)&pool0e0, p130_addr = (uintptr_t)&pool130;
    uintptr_t p190_addr = (uintptr_t)&pool190, p1f0_addr = (uintptr_t)&pool1f0;
    memcpy(mgr_buf + 0x20u, &p0e0_addr, sizeof(uintptr_t));
    memcpy(mgr_buf + 0x28u, &p130_addr, sizeof(uintptr_t));
    memcpy(mgr_buf + 0x48u, &p190_addr, sizeof(uintptr_t));
    memcpy(mgr_buf + 0x68u, &p1f0_addr, sizeof(uintptr_t));
    uintptr_t mgr_ptr = (uintptr_t)mgr_buf;
    g_cloth_mgr_cell = (uintptr_t)&mgr_ptr;

    const uint32_t gen1 = (1u << 3) | act_mask; /* gen=1 above active_mask bit 2 */
    const uint32_t gen2 = (2u << 3) | act_mask; /* stale generation */
    const uint32_t h0e0 = 0x08000000u | gen1 | 1u; /* slot 1 */
    const uint32_t h130 = 0x04000000u | gen1 | 2u; /* slot 2 */
    const uint32_t h190 = 0x02000000u | gen1 | 1u; /* slot 1 */
    const uint32_t h1f0 = 0x01000000u | gen1 | 3u; /* slot 3 */
    uintptr_t dummy_res = 0x12345678u;
    memcpy(slots0e0 + 1u * 0x10u + 0u,    &h0e0, sizeof(h0e0));
    memcpy(slots0e0 + 1u * 0x10u + 8u,    &dummy_res, sizeof(dummy_res));
    memcpy(slots130 + 2u * 0x60u + 0x58u, &h0e0, sizeof(h0e0));
    memcpy(slots130 + 2u * 0x60u + 0x5Cu, &h130, sizeof(h130));
    memcpy(slots190 + 1u * 0x150u + 0u,   &h190, sizeof(h190));
    memcpy(slots1f0 + 3u * 0x48u + 0u,    &h1f0, sizeof(h1f0));
    slots1f0[3u * 0x48u + 6u] = 1u; /* active flag bit read at +0x801B03 */

    /* 6C: Exact crash-23744.dmp replay: exhausted allocators returning 0 translate to 0xFFFFFFFFu! */
    g_mock_cloth_exhaust = 1;
    uint32_t try_h = 0x1111u, try_i = 0x2222u;
    uint64_t dummy_desc[8] = {1};
    assert(Detour_ClothAlloc_0E0(&dummy_res, NULL) == 0xFFFFFFFFu);
    assert(Detour_ClothAlloc_130(0u, h0e0) == 0xFFFFFFFFu);
    assert(Detour_ClothAlloc_190(h130, dummy_desc) == 0xFFFFFFFFu);
    assert(Detour_ClothTryAlloc_1F0(&try_h, &try_i, 0u) == 0u && try_h == 0xFFFFFFFFu && try_i == 0xFFFFFFFFu);
    assert(Detour_ClothAlloc_1F0_A(0u) == 0xFFFFFFFFu);
    assert(Detour_ClothAlloc_1F0_B(h130) == 0xFFFFFFFFu);
    assert(Detour_ClothAlloc_1F0_C(h130, dummy_desc) == 0xFFFFFFFFu);
    assert(atomic_load(&g_cloth_repairs) == 7u);
    LogClothRepair();
    assert(strstr(g_last_hf_log, "CLOTH_POOL_GUARD: total=7") != NULL);

    /* 6D: Direct 0x00000000 and stale/generation-mismatched handles into +0x801AE0, +0x801BA0, and all consumers
     * must return safe native defaults without invoking native NULL dereferences! */
    g_mock_cloth_calls = 0u;
    float mtx[16] = {0};
    const uint32_t stale_1f0 = 0x01000000u | gen2 | 3u; /* wrong generation vs slot 3 */
    const uint32_t stale_190 = 0x02000000u | gen2 | 1u;
    const uint32_t stale_130 = 0x04000000u | gen2 | 2u;
    assert(Detour_ClothUpdate_801AE0(0u, 0u, mtx) == 0u);
    assert(Detour_ClothUpdate_801AE0(0xFFFFFFFFu, 0u, mtx) == 0u);
    assert(Detour_ClothUpdate_801AE0(stale_1f0, 0u, mtx) == 0u);
    assert(Detour_ClothQuery_801A00(0u, 0u, mtx) == 0u);
    assert(Detour_ClothQuery_801BA0(0u, mtx, mtx, mtx) == 0u);
    assert(Detour_ClothQuery_801BA0(stale_190, mtx, mtx, mtx) == 0u);
    Detour_ClothFree_130(0u);
    Detour_ClothFree_130(stale_130);
    Detour_ClothFree_190_1F0(0u);
    Detour_ClothFree_190_1F0(stale_1f0);
    Detour_ClothFree_190_1F0(stale_190);
    assert(Detour_ClothStep_800430(stale_130, h190, mtx, 1.0f, mtx) == 0.0f);
    assert(Detour_ClothStep_800430(h130, stale_190, mtx, 1.0f, mtx) == 0.0f);
    Detour_ClothStep_8008A0(h130, stale_1f0, mtx, 1.0f, mtx);
    Detour_ClothStep_800BF0(h130, stale_1f0, mtx, 0u, mtx);
    Detour_ClothStep_800E10(h130, stale_1f0, mtx, 1.0f, mtx);
    Detour_ClothStep_8010F0(stale_130, mtx, 1u, mtx);
    Detour_ClothStep_801530(stale_130, mtx, 1u, mtx);
    assert(g_mock_cloth_calls == 0u); /* Zero native calls reached on any zero/stale handle! */

    /* Chained p130->h0e0 retirement: h130 is still live, but its referenced h0e0 was freed -> must also skip! */
    uint32_t dead_0e0 = 0x08000000u | gen2 | 1u;
    memcpy(slots130 + 2u * 0x60u + 0x58u, &dead_0e0, sizeof(dead_0e0));
    assert(Detour_ClothStep_800430(h130, h190, mtx, 1.0f, mtx) == 0.0f);
    Detour_ClothStep_8010F0(h130, mtx, 1u, mtx);
    assert(g_mock_cloth_calls == 0u);
    memcpy(slots130 + 2u * 0x60u + 0x58u, &h0e0, sizeof(h0e0));

    /* 6E: Valid handles & 5th stack arguments forward cleanly with exact return values! */
    g_mock_cloth_exhaust = 0;
    g_mock_cloth_next_handle = h1f0;
    assert(Detour_ClothAlloc_1F0_A(h130) == h1f0);
    void *sentinel_arg5 = (void *)(uintptr_t)0xCAFEBABE1234ULL;
    assert(Detour_ClothStep_800430(h130, h190, mtx, 3.25f, sentinel_arg5) == 5.75f);
    assert(g_mock_cloth_last_arg4 == 3.25f && g_mock_cloth_last_arg5 == sentinel_arg5);
    g_mock_cloth_last_arg5 = NULL;
    Detour_ClothStep_800BF0(h130, h1f0, mtx, 77ULL, sentinel_arg5);
    assert(g_mock_cloth_last_arg5 == sentinel_arg5);
    assert(Detour_ClothUpdate_801AE0(h1f0, 0u, mtx) == 1u);
    slots1f0[3u * 0x48u + 6u] = 0u; /* bit clear -> returns 0 */
    assert(Detour_ClothUpdate_801AE0(h1f0, 0u, mtx) == 0u);
    slots1f0[3u * 0x48u + 6u] = 1u;
    assert(Detour_ClothQuery_801BA0(h190, mtx, mtx, mtx) == 2u);
    Detour_ClothFree_190_1F0(h1f0);
    Detour_ClothFree_190_1F0(h190);
    Detour_ClothFree_130(h130);
    assert(g_mock_cloth_calls == 9u);

    /* 6F: Unmapped pool or manager is rejected cleanly without faulting! */
    pool1f0.data_base = (uintptr_t)0x7FFF0000DEAD0000ULL;
    assert(Detour_ClothUpdate_801AE0(h1f0, 0u, mtx) == 0u);
    uintptr_t bad_mgr = (uintptr_t)0x7FFF0000BEEF0000ULL;
    g_cloth_mgr_cell = (uintptr_t)&bad_mgr;
    assert(Detour_ClothUpdate_801AE0(h1f0, 0u, mtx) == 0u);
    assert(g_mock_cloth_calls == 9u);

    g_cloth_mgr_cell = 0u;
    g_hf = NULL;
    self = NULL;
    printf("  PASS Test 6 (ClothWorld_InitPools 72->2048/shard, +0x0752F4 0->-1 translation, +0x801B03/+0x801BA0 survival)\n");
}

/* ---- Test 7: Cross-Call TLS MbiSpanCache Seqlock Invalidation & O(1) TransformBatch Depth Equivalence ----------- */

static uintptr_t g_vm_test_hooked[16];
static size_t    g_vm_test_hook_cnt;
static size_t    g_vm_test_fail_on;
static int       g_vm_test_hide_ntdll;

static uintptr_t MockVmModuleBase(const char *module, size_t *size)
{
    if (size) *size = 0x200000u;
    if (strcmp(module, "ntdll.dll") == 0)
        return g_vm_test_hide_ntdll ? 0u : (uintptr_t)GetModuleHandleW(L"ntdll.dll");
    if (strcmp(module, "kernelbase.dll") == 0)
        return (uintptr_t)GetModuleHandleW(L"kernelbase.dll");
    if (strcmp(module, "kernel32.dll") == 0)
        return (uintptr_t)GetModuleHandleW(L"kernel32.dll");
    return 0u;
}

static int MockVmHook(HfMod *mod, uintptr_t target, void *detour, void **original)
{
    (void)mod;
    (void)detour;
    assert(target != 0u && original != NULL);
    if (g_vm_test_fail_on && g_vm_test_hook_cnt + 1u == g_vm_test_fail_on) return 1;
    assert(g_vm_test_hook_cnt < ARRAYSIZE(g_vm_test_hooked));
    g_vm_test_hooked[g_vm_test_hook_cnt++] = target;
    *original = (void *)target; /* Point directly at real ntdll/kernelbase export so detours invoke kernel! */
    return 0;
}

static int MockVmUnhook(HfMod *mod, uintptr_t target)
{
    (void)mod;
    assert(g_vm_test_hook_cnt > 0u);
    --g_vm_test_hook_cnt;
    assert(g_vm_test_hooked[g_vm_test_hook_cnt] == target);
    return 0;
}

static void Test7_TlsMbiSpanCacheAndBatchDepth(void)
{
    printf("[Test 7] Cross-call TLS MbiSpanCache seqlock invalidation, NT_TIB stack fast-path, and O(1) batch depth...\n");
    HfApi vm_api;
    memset(&vm_api, 0, sizeof(vm_api));
    vm_api.version     = 20u;
    vm_api.size        = sizeof(vm_api);
    vm_api.log         = MockHfLog;
    vm_api.module_base = MockVmModuleBase;
    vm_api.hook        = MockVmHook;
    vm_api.unhook      = MockVmUnhook;
    struct HfMod vm_mod = { &vm_api };
    g_hf = &vm_api;
    self = &vm_mod;

    /* 7A: Mid-group hook failure unwinds every prior VM hook cleanly and leaves TLS cache disabled. */
    g_mbi_vm_installed = 0;
    atomic_store(&g_mbi_tls_cache_enabled, 0);
    g_vm_test_hook_cnt = 0u;
    g_vm_test_hide_ntdll = 0;
    g_vm_test_fail_on = 3u;
    InstallMbiVmInvalidationHooks(&vm_api, &vm_mod);
    assert(g_mbi_vm_installed == 0 && !atomic_load(&g_mbi_tls_cache_enabled) && g_vm_test_hook_cnt == 0u);

    /* 7B: kernelbase fallback succeeds when ntdll is unavailable, then reset to ntdll primary backend. */
    g_vm_test_fail_on = 0u;
    g_vm_test_hide_ntdll = 1;
    InstallMbiVmInvalidationHooks(&vm_api, &vm_mod);
    assert(g_mbi_vm_installed == 1 && atomic_load(&g_mbi_tls_cache_enabled) == 1);
    assert(strcmp(g_mbi_vm_backend, "kernelbase") == 0 && g_vm_test_hook_cnt >= 5u);

    g_mbi_vm_installed = 0;
    atomic_store(&g_mbi_tls_cache_enabled, 0);
    g_vm_test_hook_cnt = 0u;
    g_vm_test_hide_ntdll = 0;
    InstallMbiVmInvalidationHooks(&vm_api, &vm_mod);
    assert(g_mbi_vm_installed == 1 && atomic_load(&g_mbi_tls_cache_enabled) == 1);
    assert(strcmp(g_mbi_vm_backend, "ntdll") == 0 && g_vm_test_hook_cnt >= 4u);
    assert(strstr(g_last_hf_log, "MBI_VM_CACHE: installed=1 backend=ntdll") != NULL);

    /* 7C: NT_TIB current-thread stack fast-path resolves in 0 cache slots; heap arena AllocationBase coalesces
     * descending touches inside a multi-page VirtualAlloc arena into 1 single TLS slot! */
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    size_t page = si.dwPageSize;
    uint64_t stack_buf[8] = {0};
    MbiSpanCache local_fb;
    MbiSpanCache *tls = AcquireMbiCache(&local_fb);
    assert(tls == &g_tls_mbi_cache);
    tls->count = 0u;
    assert(IsWritableSpanCached(tls, (uintptr_t)stack_buf, sizeof(stack_buf)) == 1);
    assert(tls->count == 0u); /* Stack spans never consume MbiSpanCache slots! */

    uint8_t *arena = (uint8_t *)VirtualAlloc(NULL, 16u * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(arena != NULL);
    /* Touch descending pages (+15, +7, +0): whole-AllocationBase discovery caches [arena, arena + 16*page) in 1 slot! */
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 15u * page), 64u) == 1);
    assert(tls->count == 1u);
    assert(tls->slots[0].base == (uintptr_t)arena && tls->slots[0].end >= (uintptr_t)(arena + 16u * page));
    assert(IsReadableSpanCached(tls, (uintptr_t)(arena + 7u * page), 128u) == 1);
    assert(IsWritableSpanCached(tls, (uintptr_t)arena, 16u * page) == 1);
    assert(tls->count == 1u);

    /* 7D (S-1): Non-restricting protections and reserve-only allocations do NOT wipe cross-thread caches,
     * while restricting protections / releases / restricting commits invalidate immediately and increment
     * per-source counters free=, protect=, unmap=, alloc=! */
    for (unsigned k = 0u; k < (unsigned)MBI_INV_KIND_COUNT; ++k)
        atomic_store(&g_mbi_vm_inv_by_kind[k], 0ULL);

    uint64_t ep0 = atomic_load(&g_mbi_cache_epoch);
    PVOID prot_base = arena + 8u * page;
    SIZE_T prot_bytes = page;
    ULONG old_prot = 0u;
    /* Non-restricting RW -> PAGE_EXECUTE_READWRITE: zero epoch bump, cached slot stays intact & RW! */
    assert(Detour_NtProtectVirtualMemory(GetCurrentProcess(), &prot_base, &prot_bytes, PAGE_EXECUTE_READWRITE, &old_prot) == 0);
    assert(atomic_load(&g_mbi_cache_epoch) == ep0 && tls->count == 1u);
    assert(IsReadableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 1);
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 1);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT]) == 0ULL);

    /* Restricting -> PAGE_READONLY: bumps epoch by 2 (begin + end) and wipes stale RW slot! */
    prot_base = arena + 8u * page;
    prot_bytes = page;
    assert(Detour_NtProtectVirtualMemory(GetCurrentProcess(), &prot_base, &prot_bytes, PAGE_READONLY, &old_prot) == 0);
    uint64_t ep1 = atomic_load(&g_mbi_cache_epoch);
    assert(ep1 == ep0 + 2ULL && atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT]) == 1ULL);
    tls = AcquireMbiCache(&local_fb);
    assert(tls->count == 0u);
    assert(IsReadableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 1);
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 0);

    /* Non-restricting RO -> PAGE_READWRITE via NtProtectVirtualMemory: zero epoch bump, re-probe sees RW! */
    prot_base = arena + 8u * page;
    prot_bytes = page;
    assert(Detour_NtProtectVirtualMemory(GetCurrentProcess(), &prot_base, &prot_bytes, PAGE_READWRITE, &old_prot) == 0);
    assert(atomic_load(&g_mbi_cache_epoch) == ep1 && atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT]) == 1ULL);
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 1);

    /* Restricting PAGE_NOACCESS and PAGE_READWRITE | PAGE_GUARD via NtProtectVirtualMemory: both bump epoch! */
    prot_base = arena + 8u * page;
    prot_bytes = page;
    assert(Detour_NtProtectVirtualMemory(GetCurrentProcess(), &prot_base, &prot_bytes, PAGE_NOACCESS, &old_prot) == 0);
    tls = AcquireMbiCache(&local_fb);
    assert(IsReadableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 0);
    prot_base = arena + 8u * page;
    prot_bytes = page;
    assert(Detour_NtProtectVirtualMemory(GetCurrentProcess(), &prot_base, &prot_bytes, PAGE_READWRITE | PAGE_GUARD, &old_prot) == 0);
    tls = AcquireMbiCache(&local_fb);
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 0);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT]) == 3ULL);

    /* Upgrade back to PAGE_READWRITE via NtAllocateVirtualMemory(MEM_COMMIT, PAGE_READWRITE) WITHOUT epoch bump! */
    uint64_t ep_before_alloc = atomic_load(&g_mbi_cache_epoch);
    PVOID commit_base = arena + 8u * page;
    SIZE_T commit_bytes = page;
    assert(Detour_NtAllocateVirtualMemory(GetCurrentProcess(), &commit_base, 0u, &commit_bytes, MEM_COMMIT, PAGE_READWRITE) == 0);
    assert(atomic_load(&g_mbi_cache_epoch) == ep_before_alloc && atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_ALLOC]) == 0ULL);
    assert(IsWritableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 1);

    /* Reserve-only MEM_RESERVE with PAGE_NOACCESS does NOT bump epoch or alloc counter! */
    PVOID res_only = NULL;
    SIZE_T res_bytes = 4u * page;
    assert(Detour_NtAllocateVirtualMemory(GetCurrentProcess(), &res_only, 0u, &res_bytes, MEM_RESERVE, PAGE_NOACCESS) == 0);
    assert(atomic_load(&g_mbi_cache_epoch) == ep_before_alloc && atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_ALLOC]) == 0ULL);

    /* Restrict via NtAllocateVirtualMemory(MEM_COMMIT, PAGE_NOACCESS) -> epoch bumped, alloc counter == 1! */
    commit_base = arena + 8u * page;
    commit_bytes = page;
    assert(Detour_NtAllocateVirtualMemory(GetCurrentProcess(), &commit_base, 0u, &commit_bytes, MEM_COMMIT, PAGE_NOACCESS) == 0);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_ALLOC]) == 1ULL);
    tls = AcquireMbiCache(&local_fb);
    assert(IsReadableSpanCached(tls, (uintptr_t)(arena + 8u * page), 64u) == 0);

    /* In-flight seqlock check: when g_mbi_vm_inflight > 0, AcquireMbiCache bypasses g_tls_mbi_cache! */
    atomic_store(&g_mbi_vm_inflight, 1u);
    assert(AcquireMbiCache(&local_fb) == &local_fb);
    atomic_store(&g_mbi_vm_inflight, 0u);

    /* Release both allocations via Detour_NtFreeVirtualMemory -> free counter == 2! */
    SIZE_T zero_free = 0u;
    assert(Detour_NtFreeVirtualMemory(GetCurrentProcess(), &res_only, &zero_free, MEM_RELEASE) == 0);
    PVOID free_base = arena;
    SIZE_T free_bytes = 0u;
    assert(Detour_NtFreeVirtualMemory(GetCurrentProcess(), &free_base, &free_bytes, MEM_RELEASE) == 0);
    tls = AcquireMbiCache(&local_fb);
    assert(IsReadableSpanCached(tls, (uintptr_t)arena, 64u) == 0);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_FREE]) == 2ULL);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_PROTECT]) == 3ULL);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_UNMAP]) == 0ULL);
    assert(atomic_load(&g_mbi_vm_inv_by_kind[MBI_INV_ALLOC]) == 1ULL);

    /* Verify 30 s Tick() MBI_VM_CACHE stats line prints per-source breakdown! */
    atomic_store(&g_scene_sample, 0ULL);
    atomic_store(&g_pose_sample, 0ULL);
    atomic_store(&g_cloth_sample, 0ULL);
    g_last_mbi_stats_log_ms = 0;
    Tick(&vm_mod, 0.016f, NULL);
    assert(strstr(g_last_hf_log, "MBI_VM_CACHE: backend=ntdll ") != NULL);
    assert(strstr(g_last_hf_log, "invalidations=6 free=2 protect=3 unmap=0 alloc=1") != NULL);

    /* 7E: Exact equivalence proof between O(1) TransformBatch depth[] and SceneInternalChainSafe at 127/128/129 hops! */
    g_orig_scene_batch = MockSceneBatch;
    float (*poses)[16] = (float (*)[16])calloc(200u, SCENE_MATRIX_BYTES);
    float (*worlds)[16] = (float (*)[16])calloc(200u, SCENE_MATRIX_BYTES);
    SceneEntry *topo = (SceneEntry *)calloc(200u, sizeof(SceneEntry));
    uint32_t dirty[16] = {0};
    assert(poses && worlds && topo);
    for (unsigned i = 0; i < 200u; ++i) poses[i][12] = poses[i][15] = 1.0f;
    topo[0] = (SceneEntry){0u, 0u};
    for (unsigned i = 1u; i <= 140u; ++i) topo[i] = (SceneEntry){1u, (uint16_t)(i - 1u)};
    MarkAllDirtyWords(dirty, 145u);
    SceneGraphBatchCore bsg;
    memset(&bsg, 0, sizeof(bsg));
    bsg.base.count = 145u;
    bsg.base.local = (uintptr_t)poses;
    bsg.base.topology = topo;
    bsg.dirty_words = dirty;
    bsg.dirty_num_bits = 256u;
    SceneBatchCall bcall;
    InitSceneBatchCall(&bcall, &bsg, poses, topo);
    Detour_SceneGraph_TransformBatch(&bsg, poses, topo, &worlds[0][0], &bcall);
    /* Node 128 has exactly 128 hops -> 129.0f; Node 129 exceeds 128 hops -> detached to local root (1.0f);
     * Node 130 attaches to repaired Node 129 (depth 0) -> 2.0f! Verify identical to SceneInternalChainSafe! */
    assert(worlds[128][12] == 129.0f);
    assert(worlds[129][12] == 1.0f);
    assert(worlds[130][12] == 2.0f);
    free(poses);
    free(worlds);
    free(topo);

    /* Leave TLS cache disabled when returning so standalone callers remain deterministic. */
    atomic_store(&g_mbi_tls_cache_enabled, 0);
    g_mbi_vm_installed = 0;
    g_hf = NULL;
    self = NULL;
    printf("  PASS Test 7 (TLS MbiSpanCache seqlock, AllocationBase coalescing, NT_TIB stack fast-path, 128-hop O(1) depth)\n");
}

/* ---- Test 8: Lock-Free 16-Slot Co-Op Flight Recorder (#49/#52 Ship-Join Freeze & #50/#51/#53 Host Departure) ---- */

static void FlightResetForTests(void)
{
    memset(g_flight_ring, 0, sizeof(g_flight_ring));
    atomic_store_explicit(&g_flight_seq, 0u, memory_order_relaxed);
    uint64_t now = FlightNowMsFast();
    atomic_store_explicit(&g_flight_boot_ms, now ? now : 1ULL, memory_order_relaxed);
    for (unsigned i = 0u; i < (unsigned)FR_GK_COUNT; ++i) {
        atomic_store_explicit(&g_flight_last_guard_ms[i], 0ULL, memory_order_relaxed);
        atomic_store_explicit(&g_flight_last_guard_act[i], 0u, memory_order_relaxed);
    }
    atomic_store_explicit(&g_flight_cur_role, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_flight_cur_peers, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_flight_cur_world, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_flight_lobby_drops, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_flight_teardown_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_render_wake_state, 0ULL, memory_order_relaxed);
    atomic_store_explicit(&g_flight_last_drop_emit_ms, 0ULL, memory_order_relaxed);
    atomic_store_explicit(&g_flight_last_drop_emit_why, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_flight_last_fault_emit_ms, 0ULL, memory_order_relaxed);
    g_flight_pm_cell = g_flight_lu_cell = g_flight_game_cell = g_flight_gm_cell = 0u;
    g_flight_peer_salt = (now ^ (uint64_t)(uintptr_t)&g_flight_seq) | 0x9E3779B97F4A7C15ULL;
    g_flight_last_remote_cookie = 0ULL;
    g_flight_prev_state = 0xFFFFFFFFu;
    g_flight_prev_sess_ver = 0u;
    g_flight_prev_role = 0xFFu;
    g_flight_prev_host = 0xFFu;
    g_flight_prev_peers = 0xFFu;
    g_flight_prev_world = 0xFFu;
    g_flight_prev_browse = 0u;
    g_flight_prev_sync = 0u;
    g_flight_remote_none_ticks = 0u;
    g_flight_last_lobby_poll_ms = 0;
}

typedef struct FlightRaceCtx {
    HANDLE start_evt;
    unsigned writer_id;
} FlightRaceCtx;

static DWORD WINAPI FlightStressWriterThread(void *param)
{
    const FlightRaceCtx *ctx = (const FlightRaceCtx *)param;
    assert(WaitForSingleObject(ctx->start_evt, 5000) == WAIT_OBJECT_0);
    for (unsigned i = 0u; i < 1024u; ++i) {
        FlightRecord(FR_PEERS, (uint8_t)(i & 3u), (uint16_t)((i + 1u) & 3u));
        if ((i & 7u) == 0u) {
            char line[256];
            FormatFlightRecorderSummary(line, sizeof(line), "lobby_drop", NULL, 0u, 0u);
            size_t len = strlen(line);
            assert(len > 32u && len <= FLIGHT_REC_MAX_LINE);
            assert(strstr(line, "clean-exit flight_recorder: trig=lobby_drop ") == line);
            assert(strchr(line, '/') == NULL && strchr(line, '\\') == NULL);
        }
    }
    return 0;
}

static uint32_t g_test_fr_state;
static HfSession g_test_fr_sess;
static HfBrowseState g_test_fr_browse;
static HfSyncState g_test_fr_sync;

static uint32_t MockFlightGameState(HfMod *mod) { (void)mod; return g_test_fr_state; }
static void MockFlightSession(HfMod *mod, HfSession *out) { (void)mod; *out = g_test_fr_sess; }
static int MockFlightBrowse(HfMod *mod, HfBrowseState *out) { (void)mod; *out = g_test_fr_browse; return 1; }
static int MockFlightSync(HfMod *mod, HfSyncState *out) { (void)mod; *out = g_test_fr_sync; return 1; }

static const char *FindHfLogContaining(const char *needle)
{
    for (unsigned i = 0u; i < 16u; ++i) {
        if (strstr(g_hf_log_ring[i], needle) != NULL) return g_hf_log_ring[i];
    }
    return NULL;
}

static void Test8_CoopFlightRecorderBreadcrumbs(void)
{
    printf("[Test 8] Lock-free 16-slot co-op flight recorder (#49/#52 ship-join freeze & #50/#51/#53 host departure)...\n");

    /* 8A: 16-slot wrap-around + 8-thread lock-free seqlock writer/reader stress test */
    FlightResetForTests();
    InterlockedExchange(&gameThread, (LONG)GetCurrentThreadId());
    HANDLE start_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    assert(start_evt != NULL);
    HANDLE threads[8];
    FlightRaceCtx ctxs[8];
    for (unsigned t = 0u; t < 8u; ++t) {
        ctxs[t].start_evt = start_evt;
        ctxs[t].writer_id = t;
        threads[t] = CreateThread(NULL, 0u, FlightStressWriterThread, &ctxs[t], 0u, NULL);
        assert(threads[t] != NULL);
    }
    SetEvent(start_evt);
    for (unsigned r = 0u; r < 256u; ++r) {
        char snap[256];
        FormatFlightRecorderSummary(snap, sizeof(snap), "watchdog_freeze", NULL, exeBase + 0x624D99u, 3012u);
        assert(strlen(snap) <= FLIGHT_REC_MAX_LINE);
        assert(strchr(snap, '/') == NULL && strchr(snap, '\\') == NULL);
        assert(strstr(snap, "bc=none") != NULL || strstr(snap, "ms@t") != NULL);
    }
    assert(WaitForMultipleObjects(8u, threads, TRUE, 10000) == WAIT_OBJECT_0);
    for (unsigned t = 0u; t < 8u; ++t) CloseHandle(threads[t]);
    CloseHandle(start_evt);
    assert(atomic_load(&g_flight_seq) == 8u * 1024u);
    {
        char final_snap[256];
        FormatFlightRecorderSummary(final_snap, sizeof(final_snap), "watchdog_freeze", NULL, exeBase + 0x624D99u, 3012u);
        assert(strlen(final_snap) <= FLIGHT_REC_MAX_LINE);
        assert(strstr(final_snap, "bc=none") == NULL && strstr(final_snap, "ms@t") != NULL);
    }

    /* 8A.2: Lapped delayed writer & post-claim pause race (seq=1 claims slot 0, pauses before publish; seq=17 commits slot 0; seq=1 resumes) */
    FlightResetForTests();
    assert(FlightAdvanceCounterMonotonic(&g_flight_ring[0].claim_seq, 1ULL) == 1); /* seq=1 claims slot 0 and pauses before publishing */
    for (uint32_t i = 2u; i <= 17u; ++i) {
        atomic_store(&g_flight_seq, i - 1u);
        FlightRecordAt(1000ULL + (uint64_t)i * 10ULL, (i == 17u) ? FR_QUIT : FR_STATE, (i == 17u) ? 7u : 1u, (uint16_t)i);
    }
    /* Writer 1 resumes AFTER claiming slot 0 AND a second stale writer enters cold -> neither may clear stamp_seq or overwrite seq=17! */
    FlightRecordPublishClaimed(&g_flight_ring[0], 1u, 5u, 0x1111u, FR_BOOT, 0u, 0u);
    FlightRecordSeqAt(1u, 1005ULL, FR_BOOT, 0u, 0u);
    {
        char lap_snap[256];
        FormatFlightRecorderSummary(lap_snap, sizeof(lap_snap), "watchdog_freeze", NULL, exeBase + 0x624D99u, 3012u);
        assert(strstr(lap_snap, "QT(7)") != NULL); /* seq=17 on slot 0 preserved intact even across post-claim resume! */
        assert(strstr(lap_snap, "BT") == NULL);

        /* Inject a mismatched generation in tid_word (simulating torn metadata from seq=1 alongside payload seq=17) -> slot skipped! */
        atomic_store(&g_flight_ring[0].tid_word, ((uint64_t)1u << 32) | 0xBEEFu);
        FormatFlightRecorderSummary(lap_snap, sizeof(lap_snap), "watchdog_freeze", NULL, exeBase + 0x624D99u, 3012u);
        assert(strstr(lap_snap, "QT(7)") == NULL);
    }

    /* 8B: #49 / #52 Ship-Join Freeze replay with sensitive host username + Steam64 peer IDs -> ZERO PII leak! */
    FlightResetForTests();
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    atomic_store(&g_hf_log_count, 0u);
    atomic_store(&g_scene_repairs, 0u);
    atomic_store(&g_pose_repairs, 0u);
    atomic_store(&g_cloth_repairs, 0u);
    InterlockedExchange(&g_pool_rescues, 0);
    InterlockedExchange(&g_pool_timeouts, 0);
    InterlockedExchange(&g_tm_invalid_calls, 0);

    uintptr_t own_base = (uintptr_t)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)own_base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(own_base + (uintptr_t)dos->e_lfanew);
    exeBase = own_base;
    exeSize = nt->OptionalHeader.SizeOfImage;

    /* Allocate mock PlayerManager (+0x84 count), LocalUser (+0xB398 self_peer, +0xB3A8 host_peer),
     * Game (+0xAE288 level), and GameMode (+0x08/+0x38) structures above 0x10000. */
    uint8_t *mock_lu   = (uint8_t *)calloc(1u, 0xB400u);
    uint8_t *mock_pm   = (uint8_t *)calloc(1u, 0x100u);
    uint8_t *mock_game = (uint8_t *)calloc(1u, 0xAE300u);
    uint8_t *mock_gm   = (uint8_t *)calloc(1u, 0x80u);
    assert(mock_lu && mock_pm && mock_game && mock_gm);
    uintptr_t pm_ptr = (uintptr_t)mock_pm, lu_ptr = (uintptr_t)mock_lu;
    uintptr_t game_ptr = (uintptr_t)mock_game, gm_ptr = (uintptr_t)mock_gm;
    g_flight_pm_cell   = (uintptr_t)&pm_ptr;
    g_flight_lu_cell   = (uintptr_t)&lu_ptr;
    g_flight_game_cell = (uintptr_t)&game_ptr;
    g_flight_gm_cell   = (uintptr_t)&gm_ptr;

    HfApi fr_api;
    memset(&fr_api, 0, sizeof(fr_api));
    fr_api.version      = 20u;
    fr_api.size         = sizeof(fr_api);
    fr_api.log          = MockHfLog;
    fr_api.game_state   = MockFlightGameState;
    fr_api.session      = MockFlightSession;
    fr_api.browse_state = MockFlightBrowse;
    fr_api.sync_state   = MockFlightSync;
    struct HfMod fr_mod = { &fr_api };
    g_hf = &fr_api;
    self = &fr_mod;

    const uint64_t kSelfSteam64 = 76561198011111111ULL;
    const uint64_t kHostSteam64 = 76561198099999999ULL;
    uint32_t pm_count = 1u;
    uint64_t host_peer = 0ULL;
    memcpy(mock_lu + 0xB398u, &kSelfSteam64, sizeof(kSelfSteam64));
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));

    /* Step 1..3: Run game-thread Tick() transitions on the simulated gameplay thread before stalling 3,050 ms (#49/#52),
     * while the watchdog thread (current thread) samples the frozen gameplay thread! */
    StallThreadCtx st = {
        CreateEventW(NULL, TRUE, FALSE, NULL),
        CreateEventW(NULL, TRUE, FALSE, NULL)
    };
    DWORD dummy_tid = 0u;
    HANDLE hDummy = CreateThread(NULL, 0u, DummyStalledMainGameplayThread, &st, 0u, &dummy_tid);
    assert(hDummy != NULL && WaitForSingleObject(st.ready_event, 2000) == WAIT_OBJECT_0);
    Sleep(15);

    /* Record Step 1 (Solo SHIP) and Step 2 (JOINER PREPARE_SHIP) with gameThread == current thread first,
     * then swap gameThread only for the suspended thread stack walk? No: set gameThread BEFORE Tick() to
     * match real Helldivers 2 where Tick() runs on gameThread! Simulate dummy_tid's transitions by setting
     * gameThread to GetCurrentThreadId() during Tick, or test SampleMainThreadStall(dummy_tid, ...) directly! */
    InterlockedExchange(&gameThread, (LONG)GetCurrentThreadId());

    memset(&g_test_fr_sess, 0, sizeof(g_test_fr_sess));
    g_test_fr_sess.role = HF_SESSION_SOLO;
    g_test_fr_sess.version = 1u;
    snprintf(g_test_fr_sess.host, sizeof(g_test_fr_sess.host), "CommanderSecretHost");
    g_test_fr_browse = (HfBrowseState){ .size = sizeof(HfBrowseState), .state = HF_BROWSE_NONE };
    g_test_fr_sync   = (HfSyncState){ .size = sizeof(HfSyncState), .state = HF_SYNC_NONE };
    snprintf(g_test_fr_sync.host, sizeof(g_test_fr_sync.host), "CommanderSecretHost");
    g_test_fr_state  = HF_STATE_SHIP;
    Tick(&fr_mod, 0.016f, NULL);

    g_test_fr_sess.role = HF_SESSION_JOINER;
    g_test_fr_sess.version = 2u;
    g_test_fr_browse.state = HF_BROWSE_INVITED;
    g_test_fr_sync.state = HF_SYNC_DOWNLOADING;
    host_peer = kHostSteam64;
    pm_count = 2u;
    uintptr_t lvl_ptr = 0x12340000u;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_game + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr));
    g_flight_last_lobby_poll_ms = 0;
    g_test_fr_state = HF_STATE_PREPARE_SHIP;
    Tick(&fr_mod, 0.016f, NULL);

    /* Sample stalled thread dummy_tid while gameThread remains the thread that executed Tick() */
    InterlockedExchange(&lastState, (LONG)HF_STATE_PREPARE_SHIP);
    InterlockedExchange64(&quitMs, 0);
    InterlockedExchange64(&wmCloseMs, 0);
    InterlockedExchange(&windowClosed, 0);
    InterlockedExchange(&inplayFaultPending, 0);
    InterlockedExchange(&crashPassed, 0);
    SampleMainThreadStall(dummy_tid, 3050ULL, (LONG)HF_STATE_PREPARE_SHIP);
    SetEvent(st.stop_event);
    assert(WaitForSingleObject(hDummy, 2000) == WAIT_OBJECT_0);
    CloseHandle(hDummy);
    CloseHandle(st.ready_event);
    CloseHandle(st.stop_event);

    const char *freeze_fr = FindHfLogContaining("clean-exit flight_recorder: trig=watchdog_freeze(3050ms,+0x");
    assert(freeze_fr != NULL);
    assert(strlen(freeze_fr) <= FLIGHT_REC_MAX_LINE);
    assert(strstr(freeze_fr, "ph=PSw1,J,p2 ") != NULL);
    assert(strstr(freeze_fr, " g=0 bc=") != NULL);
    assert(strstr(freeze_fr, "RL(S>J)") != NULL);
    assert(strstr(freeze_fr, "HS(N>R)") != NULL);
    assert(strstr(freeze_fr, "PR(1>2)") != NULL);
    assert(strstr(freeze_fr, "FZ(PS)") != NULL);
    /* Strict privacy checks: zero host username, zero Steam64 IDs, zero path separators! */
    assert(strstr(freeze_fr, "CommanderSecretHost") == NULL);
    assert(strstr(freeze_fr, "765611980") == NULL);
    assert(strchr(freeze_fr, '/') == NULL && strchr(freeze_fr, '\\') == NULL);

    /* 8C: #50 / #51 / #53 Post-Host-Departure Crash replay (JOINER in MISSION -> host leaves -> +0x626296 AV) */
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    InterlockedExchange(&gameThread, (LONG)GetCurrentThreadId());
    g_test_fr_state = HF_STATE_MISSION;
    pm_count = 3u;
    uint32_t gm_active = 1u;
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_gm + 0x08u, &gm_active, sizeof(gm_active));
    Tick(&fr_mod, 0.016f, NULL);

    /* Host departs abruptly: JOINER -> SOLO, host_peer -> 0, peers 3 -> 1, world level tearing down */
    g_test_fr_sess.role = HF_SESSION_SOLO;
    g_test_fr_sess.version = 3u;
    host_peer = 0ULL;
    pm_count = 1u;
    lvl_ptr = 0u;
    gm_active = 0u;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_game + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr));
    memcpy(mock_gm + 0x08u, &gm_active, sizeof(gm_active));
    Tick(&fr_mod, 0.016f, NULL);

    const char *drop_fr = FindHfLogContaining("clean-exit flight_recorder: trig=lobby_drop(wB,MN,S,p1) ");
    assert(drop_fr != NULL);
    assert(strlen(drop_fr) <= FLIGHT_REC_MAX_LINE);
    assert(strstr(drop_fr, "ph=MN,S,p1 ") != NULL);
    assert(strstr(drop_fr, "RL(J>S)") != NULL);
    assert(strstr(drop_fr, "HS(R>N)") != NULL);
    assert(strstr(drop_fr, "PR(3>1)") != NULL);
    assert(strstr(drop_fr, "DR(B)") != NULL); /* why = 1 (role) | 8 (host) | 2 (peers) = 0xB */

    /* Simulate guard hits during teardown burst followed by in-play +0x626296 AV 400 ms after host departure */
    NoteSceneRepair(12u, 0xFFFFu, SCENE_DETACH);
    NotePoseRepair(186u, 106u, POSE_OOB_SKIPPED);
    NoteClothRepair(0u, CLOTH_STALE_HANDLE);
    InterlockedExchange(&g_pool_rescues, 2);

    wchar_t tmp_dir[MAX_PATH], jpath[MAX_PATH];
    assert(GetTempPathW(MAX_PATH, tmp_dir) > 0);
    wsprintfW(jpath, L"%sclean-exit-fr-test-%lu.journal", tmp_dir, GetCurrentProcessId());
    HANDLE saved_log = logFile;
    LONG saved_enabled = enabled;
    logFile = CreateFileW(jpath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(logFile != INVALID_HANDLE_VALUE);
    InterlockedExchange(&enabled, 1);
    InterlockedExchange64(&quitMs, 0);
    InterlockedExchange64(&wmCloseMs, 0);
    InterlockedExchange(&windowClosed, 0);
    InterlockedExchange(&shownCount, 0);

    size_t saved_exe_size = exeSize;
    if (exeSize < MOCK_HD2_IMAGE_SIZE) exeSize = MOCK_HD2_IMAGE_SIZE;
    EXCEPTION_RECORD rec;
    memset(&rec, 0, sizeof(rec));
    rec.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    rec.ExceptionAddress = (void *)(exeBase + 0x626296u);
    EXCEPTION_POINTERS ptrs = { &rec, NULL };
    assert(Fault(&ptrs) == EXCEPTION_CONTINUE_SEARCH);
    exeSize = saved_exe_size;
    assert(inplayFaultPending == 1);

    char jbuf[1024] = {0};
    DWORD jread = 0u;
    SetFilePointer(logFile, 0, NULL, FILE_BEGIN);
    assert(ReadFile(logFile, jbuf, sizeof(jbuf) - 1u, &jread, NULL) && jread > 0u);
    CloseHandle(logFile);
    DeleteFileW(jpath);
    logFile = saved_log;
    InterlockedExchange(&enabled, saved_enabled);
    InterlockedExchange(&inplayFaultPending, 0);

    assert(strstr(jbuf, "clean-exit flight_recorder: trig=fault(AV,+0x626296)") != NULL);
    assert(strstr(jbuf, " g=sg1,po1,cl1,bk2 bc=") != NULL);
    assert(strstr(jbuf, "DR(B)") != NULL);
    assert(strstr(jbuf, "FL(AV)") != NULL);
    assert(strstr(jbuf, "CommanderSecretHost") == NULL && strstr(jbuf, "765611980") == NULL);

    free(mock_lu);
    free(mock_pm);
    free(mock_game);
    free(mock_gm);
    FlightResetForTests();
    g_hf = NULL;
    self = NULL;
    printf("  PASS Test 8 (16-slot lock-free seqlock stress, #49/#52 freeze & #50/#51/#53 host-drop privacy-safe summaries)\n");
}

static ULONG g_test_fast_exit_calls;
static ULONG g_test_orig_exit_calls;
static ULONG g_test_last_exit_code;

static void MockFastExitSink(ULONG code)
{
    g_test_fast_exit_calls++;
    g_test_last_exit_code = code;
}

static VOID NTAPI MockOrigRtlExitUserProcess(ULONG code)
{
    g_test_orig_exit_calls++;
    g_test_last_exit_code = code;
}

static void Test9_PostQuitCleanProcessExitBypass(void)
{
    printf("[Test 9] Post-RenderClose RtlExitUserProcess atomic clean exit bypass...\n");
    g_test_fast_exit_calls = 0u;
    g_test_orig_exit_calls = 0u;
    g_test_last_exit_code = 999u;
    g_test_fast_exit_sink = MockFastExitSink;
    g_orig_rtl_exit_user_process = MockOrigRtlExitUserProcess;

    InterlockedExchange(&enabled, 1);
    InterlockedExchange(&crashPassed, 0);
    InterlockedExchange(&inplayFaultPending, 0);
    InterlockedExchange(&g_render_close_clean_ok, 0);
    InterlockedExchange64(&quitMs, 0);
    InterlockedExchange64(&wmCloseMs, 0);

    /* Without committed quit + completed RENDER_CLOSE_RETURN, falls through to native RtlExitUserProcess. */
    Detour_RtlExitUserProcess(0u);
    assert(g_test_fast_exit_calls == 0u && g_test_orig_exit_calls == 1u);

    InterlockedExchange64(&quitMs, 12345);
    Detour_RtlExitUserProcess(0u);
    assert(g_test_fast_exit_calls == 0u && g_test_orig_exit_calls == 2u);

    /* With committed quit AND completed RENDER_CLOSE_RETURN AND exit_status == 0, bypasses LdrShutdownProcess. */
    InterlockedExchange(&g_render_close_clean_ok, 1);
    Detour_RtlExitUserProcess(0u);
    assert(g_test_fast_exit_calls == 1u && g_test_orig_exit_calls == 2u && g_test_last_exit_code == 0u);

    /* Non-zero exit code or pending fault never bypasses native fault/exit handling. */
    Detour_RtlExitUserProcess(1u);
    assert(g_test_fast_exit_calls == 1u && g_test_orig_exit_calls == 3u && g_test_last_exit_code == 1u);

    InterlockedExchange(&inplayFaultPending, 1);
    Detour_RtlExitUserProcess(0u);
    assert(g_test_fast_exit_calls == 1u && g_test_orig_exit_calls == 4u);

    InterlockedExchange(&inplayFaultPending, 0);
    InterlockedExchange(&g_render_close_clean_ok, 0);
    InterlockedExchange64(&quitMs, 0);
    g_test_fast_exit_sink = NULL;
    g_orig_rtl_exit_user_process = NULL;
    printf("  PASS Test 9 (Post-RenderClose RtlExitUserProcess atomic clean exit bypass)\n");
}

/* ---- Test 10: v0.3.10 H1 (renderWaitActive vs IsCleanExitQuitting + 4-State WakeStalledWorkers),
 *               H2 (<=48-char whitespace-free trig=lobby_drop(...) D1 tag), and
 *               H7.1 (FR_HOST_MIGRATED across 1-tick FR_HOST_NONE gap + hf->read / RPM safe copy) ---- */

static ULONGLONG g_h1_drain_start_ms;
static uint32_t  g_h1_slot_to_retire;
static int       g_h1_retired_once;
static DWORD     g_h1_stalled_dummy_tid;

static void __fastcall H1_DelayedRetireWakeWorkers(void *tm)
{
    MockHelper_WakeAllWorkers(tm);
    /* Simulate a worker freeing a slot at +310 ms (> 250 ms BIKESHED_DRAIN_QUIT_MS, < 1500 ms BIKESHED_DRAIN_LIVE_MS). */
    if (g_h1_drain_start_ms != 0ULL && !g_h1_retired_once && g_h1_slot_to_retire != 0u &&
        GetTickCount64() - g_h1_drain_start_ms >= 310ULL) {
        g_h1_retired_once = 1;
        RetireTaskSlot(&g_arena, g_h1_slot_to_retire);
    }
}

typedef struct H1WorkerDrainCtx {
    int      ok;
    uint32_t out_id;
} H1WorkerDrainCtx;

static DWORD WINAPI H1_WorkerCreateDuringShipFlushThread(void *param)
{
    H1WorkerDrainCtx *ctx = (H1WorkerDrainCtx *)param;
    TaskSpec spec = { DummyResourceReleaseTask, NULL, "ship_join_stream_task" };
    ctx->out_id = ISSUE_53_GARBAGE_ID;
    g_h1_drain_start_ms = GetTickCount64();
    ctx->ok = Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &ctx->out_id);
    return 0;
}

static uint8_t __fastcall H1_MockShipFlushRenderWait(void *renderer, uint32_t ticket)
{
    assert(renderer == test_renderer && ticket == 77u);
    /* Inside live HF_STATE_SHIP RenderFlush: renderWaitActive == 1, but IsCleanExitQuitting() MUST stay FALSE! */
    assert(atomic_load(&renderWaitActive) == 1);
    assert(atomic_load(&renderAppDestructorActive) == 0);
    assert(!IsCleanExitQuitting());

    /* 1. RenderPoll and WindowPump still wake render workers while renderWaitActive == 1! */
    ResetRenderWakeThrottlesForTest();
    assert(!RenderPoll(&g_arena, &g_mock_tm, exeBase + RENDER_POLL_RETURN));
    assert(atomic_load(&g_mock_wake_calls) == 1u);

    test_owner[0x80 / sizeof(void*)] = &g_mock_tm;
    test_renderer[0x1230 / sizeof(void*)] = test_owner;
    ResetRenderWakeThrottlesForTest();
    WindowPump(NULL, exeBase + RENDER_PUMP_RETURN);
    assert(atomic_load(&g_mock_wake_calls) == 2u);

    /* 2. 3000 ms main-thread stall sampler stays active during live HF_STATE_SHIP RenderFlush! */
    DWORD saved_gt = (DWORD)InterlockedCompareExchange(&gameThread, (LONG)g_h1_stalled_dummy_tid, (LONG)GetCurrentThreadId());
    InterlockedExchange64(&tickCount, 901);
    InterlockedExchange64(&stallSampledTick, -1);
    InterlockedExchange(&g_stall_samples_taken, 0);
    ULONGLONG now_ms = GetTickCount64();
    CheckAndSampleMainThreadStall(now_ms, (LONGLONG)(now_ms - 3150ULL), FALSE);
    assert(g_stall_samples_taken == 1);
    InterlockedExchange(&gameThread, (LONG)saved_gt);

    /* 3. Concurrent worker thread hitting 8,192-slot pressure retains the full 1500 ms live drain budget (> 310 ms)
     *    instead of prematurely failing closed at 250 ms BIKESHED_DRAIN_QUIT_MS! */
    H1WorkerDrainCtx wctx = { 0, 0u };
    HANDLE hWorker = CreateThread(NULL, 0u, H1_WorkerCreateDuringShipFlushThread, &wctx, 0u, NULL);
    assert(hWorker != NULL);
    assert(WaitForSingleObject(hWorker, 5000) == WAIT_OBJECT_0);
    CloseHandle(hWorker);
    assert(wctx.ok == 1 && wctx.out_id != BIKESHED_INVALID_TASK_ID);
    assert(g_pool_rescues == 1 && g_pool_timeouts == 0);
    return 1u;
}

static uint8_t __fastcall H1_MockAppDestructorRenderWait(void *renderer, uint32_t ticket)
{
    assert(renderer == test_renderer && ticket == 78u);
    /* Real C++ application destructor (+0x87B06): both renderWaitActive and renderAppDestructorActive are 1 -> quitting TRUE! */
    assert(atomic_load(&renderWaitActive) == 1);
    assert(atomic_load(&renderAppDestructorActive) == 1);
    assert(IsCleanExitQuitting());

    /* Stall sampler MUST suppress suspension once real teardown is active. */
    DWORD saved_gt = (DWORD)InterlockedCompareExchange(&gameThread, (LONG)g_h1_stalled_dummy_tid, (LONG)GetCurrentThreadId());
    InterlockedExchange64(&tickCount, 902);
    InterlockedExchange64(&stallSampledTick, -1);
    InterlockedExchange(&g_stall_samples_taken, 0);
    ULONGLONG now_ms = GetTickCount64();
    CheckAndSampleMainThreadStall(now_ms, (LONGLONG)(now_ms - 3200ULL), FALSE);
    SampleMainThreadStall(g_h1_stalled_dummy_tid, 3200ULL, (LONG)HF_STATE_SHIP);
    assert(g_stall_samples_taken == 0);
    InterlockedExchange(&gameThread, (LONG)saved_gt);
    return 1u;
}

static int IsSafeFlightTagChar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '+' || c == '.' || c == ',' || c == ':' || c == '=' || c == '(' || c == ')' || c == '-';
}

static void AssertValidD1FlightRecorderTag(const char *full_line, const char *expected_prefix, size_t max_allowed_len)
{
    const char *marker = "clean-exit flight_recorder: ";
    const char *body = strstr(full_line, marker);
    assert(body != NULL);
    body += strlen(marker);
    const char *space = strchr(body, ' ');
    size_t tag_len = space ? (size_t)(space - body) : strlen(body);
    assert(tag_len >= 6u && tag_len <= max_allowed_len && tag_len <= 64u);
    assert(strncmp(body, "trig=", 5u) == 0);
    if (expected_prefix != NULL) {
        assert(strncmp(body, expected_prefix, strlen(expected_prefix)) == 0);
    }
    for (size_t i = 5u; i < tag_len; ++i) {
        assert(IsSafeFlightTagChar(body[i]));
    }
}

static atomic_uint g_h71_hf_read_calls;
static uintptr_t   g_h71_forbid_lo;
static uintptr_t   g_h71_forbid_hi;

static int MockH71SafeRead(uintptr_t address, void *buffer, size_t size)
{
    atomic_fetch_add(&g_h71_hf_read_calls, 1u);
    if (address < 0x10000u || buffer == NULL || size == 0u || size > UINTPTR_MAX - address) return 1;
    if (g_h71_forbid_hi > g_h71_forbid_lo &&
        address < g_h71_forbid_hi && address + size > g_h71_forbid_lo) {
        return 1;
    }
    SIZE_T nread = 0u;
    if (!ReadProcessMemory(GetCurrentProcess(), (const void *)address, buffer, size, &nread) || nread != size) {
        return 1;
    }
    return 0;
}

static void Test10_V0310_H1_H2_H71_Regressions(void)
{
    printf("[Test 10] v0.3.10 H1 (live ship RenderFlush + 4-state WakeStalledWorkers), H2 (compact D1 lobby_drop tag), H7.1 (1-tick gap host migration + safe reads)...\n");

    assert(strcmp(CLEAN_EXIT_VERSION, "0.3.10") == 0);

    /* ---- 10A (H1 Part 1): WakeStalledWorkers allowlist across all 4 gameplay/staging states ---- */
    SetupMockGuardEnvironment(6);
    uint32_t ran = 0u;
    TaskSpec spec = { DummyResourceReleaseTask, &ran, "ship_or_pod_stream_job" };
    uint32_t ready_id = 0u, wait_id = 0u;
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &ready_id) == 1);
    assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &spec, 1u, 1u, 3u, &wait_id) == 1);
    assert(Detour_Bikeshed_AddDependencies(g_arena.shed, 1u, &wait_id, 1u, &ready_id) == 1);
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &wait_id);
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &ready_id);

    static const uint32_t kAllowedStates[4] = {
        HF_STATE_SHIP, HF_STATE_PREPARE_SHIP, HF_STATE_PREPARE_MISSION, HF_STATE_MISSION
    };
    for (unsigned s = 0u; s < 4u; ++s) {
        lastState = (LONG)kAllowedStates[s];
        /* Idle / healthy main thread ticking (< 250 ms) with free slots -> ZERO wakes! */
        lastTickMs = (LONGLONG)GetTickCount64();
        atomic_store(&g_mock_wake_calls, 0u);
        InterlockedExchange64(&g_last_pressure_wake, 0);
        InterlockedExchange64(&g_last_pressure_probe, 0);
        assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, wait_id) == 0u);
        assert(atomic_load(&g_mock_wake_calls) == 0u);

        /* Stalled main thread (>= 250 ms) in SHIP / PREPARE_SHIP / PREPARE_MISSION / MISSION -> wakes workers, throttled 50 ms! */
        lastTickMs = (LONGLONG)GetTickCount64() - 400;
        InterlockedExchange64(&g_last_pressure_wake, 0);
        InterlockedExchange64(&g_last_pressure_probe, 0);
        assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, wait_id) == 0u);
        assert(atomic_load(&g_mock_wake_calls) == 1u);
        /* Immediate second poll within 50 ms is throttled. */
        InterlockedExchange64(&g_last_pressure_probe, 0);
        assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, wait_id) == 0u);
        assert(atomic_load(&g_mock_wake_calls) == 1u);
    }

    static const uint32_t kBlockedStates[3] = {
        HF_STATE_NONE, HF_STATE_SPLASH, HF_STATE_TITLE
    };
    for (unsigned s = 0u; s < 3u; ++s) {
        lastState = (LONG)kBlockedStates[s];
        lastTickMs = (LONGLONG)GetTickCount64() - 3000;
        atomic_store(&g_mock_wake_calls, 0u);
        InterlockedExchange64(&g_last_pressure_wake, 0);
        InterlockedExchange64(&g_last_pressure_probe, 0);
        assert(Detour_TaskManager_IsTaskComplete(&g_mock_tm, wait_id) == 0u);
        assert(atomic_load(&g_mock_wake_calls) == 0u);
    }
    MockBikeshedFree(&g_arena);

    /* ---- 10B (H1 Part 2): Live HF_STATE_SHIP RenderFlush vs C++ App Destructor ---- */
    SetupMockGuardEnvironment(6);
    uintptr_t own_base = (uintptr_t)GetModuleHandleW(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)own_base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(own_base + (uintptr_t)dos->e_lfanew);
    exeBase = own_base;
    exeSize = nt->OptionalHeader.SizeOfImage;

    HfApi h1_api;
    memset(&h1_api, 0, sizeof(h1_api));
    h1_api.version = 20u;
    h1_api.size    = sizeof(h1_api);
    h1_api.log     = MockHfLog;
    struct HfMod h1_mod = { &h1_api };
    g_hf = &h1_api;
    self = &h1_mod;

    /* Fill all 8,192 slots so a worker calling CreateTasks during RenderFlush must drain for 310 ms (> 250 ms quit cap);
     * keep 1 ready task on Channel 10 so RenderPoll & WindowPump also see runnable work to wake! */
    TaskSpec hold_spec = { DummyResourceReleaseTask, NULL, "ship_flush_occupied_slot" };
    uint32_t all_ids[MOCK_MAX_TASKS];
    for (uint32_t i = 0u; i < MOCK_MAX_TASKS; ++i) {
        assert(Detour_TaskManager_CreateTasks(&g_mock_tm, &hold_spec, 1u, 1u, 3u, &all_ids[i]) == 1);
    }
    Detour_Bikeshed_ReadyTasks(g_arena.shed, 1u, &all_ids[0]);
    g_h1_drain_start_ms = 0ULL;
    g_h1_slot_to_retire = all_ids[1] & BIKESHED_TASK_INDEX_MASK;
    g_h1_retired_once = 0;
    g_fn_wake_workers = H1_DelayedRetireWakeWorkers;
    /* Disable direct ExecuteOne drain so rescue strictly depends on waiting >= 310 ms (> 250 ms quit budget)! */
    g_fn_execute_one = NULL;

    StallThreadCtx st = {
        CreateEventW(NULL, TRUE, FALSE, NULL),
        CreateEventW(NULL, TRUE, FALSE, NULL)
    };
    assert(st.ready_event && st.stop_event);
    HANDLE hDummy = CreateThread(NULL, 0u, DummyStalledMainGameplayThread, &st, 0u, &g_h1_stalled_dummy_tid);
    assert(hDummy && WaitForSingleObject(st.ready_event, 2000) == WAIT_OBJECT_0);
    Sleep(15);

    InterlockedExchange(&gameThread, (LONG)GetCurrentThreadId());
    InterlockedExchange(&lastState, (LONG)HF_STATE_SHIP);
    InterlockedExchange64(&lastTickMs, (LONGLONG)GetTickCount64() - 3150);
    InterlockedExchange64(&quitMs, 0);
    InterlockedExchange64(&wmCloseMs, 0);
    InterlockedExchange(&windowClosed, 0);
    InterlockedExchange(&inplayFaultPending, 0);
    InterlockedExchange(&crashPassed, 0);
    atomic_store(&renderWaitActive, 0);
    atomic_store(&renderAppDestructorActive, 0);
    atomic_store(&g_mock_wake_calls, 0u);
    g_bikeshed_guard_installed = 1;
    test_renderer[0x1168 / sizeof(void*)] = &g_arena;

    g_orig_render_wait = H1_MockShipFlushRenderWait;
    g_orig_render_poll = MockRenderPoll;
    g_orig_window_pump = MockWindowPump;
    atomic_store(&poll_result, 0u);
    assert(RenderWait(test_renderer, 77u, exeBase + RENDER_FLUSH_RETURN) == 1u);
    assert(atomic_load(&renderWaitActive) == 0);
    assert(atomic_load(&renderAppDestructorActive) == 0);
    assert(!IsCleanExitQuitting());

    /* Now exercise real C++ application destructor barrier (+0x87B06): latches renderAppDestructorActive == 1! */
    g_orig_render_wait = H1_MockAppDestructorRenderWait;
    assert(RenderWait(test_renderer, 78u, exeBase + RENDER_APP_BEGIN_RETURN) == 1u);
    assert(atomic_load(&renderWaitActive) == 0);
    assert(atomic_load(&renderAppDestructorActive) == 1);
    assert(IsCleanExitQuitting());

    /* Resuming gameplay Tick() on gameThread clears renderAppDestructorActive cleanly. */
    Tick(&h1_mod, 0.016f, NULL);
    assert(atomic_load(&renderAppDestructorActive) == 0);
    assert(!IsCleanExitQuitting());

    SetEvent(st.stop_event);
    assert(WaitForSingleObject(hDummy, 2000) == WAIT_OBJECT_0);
    CloseHandle(hDummy);
    CloseHandle(st.ready_event);
    CloseHandle(st.stop_event);
    g_bikeshed_guard_installed = 0;
    MockBikeshedFree(&g_arena);

    /* ---- 10C (H2 + H7.1): 1-Tick FR_HOST_NONE Migration Gap, Compact <=48-Char Tag, and Safe Read Copy ---- */
    FlightResetForTests();
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    atomic_store(&g_hf_log_count, 0u);
    atomic_store(&g_h71_hf_read_calls, 0u);
    g_h71_forbid_lo = g_h71_forbid_hi = 0u;
    InterlockedExchange(&g_pool_rescues, 2);
    InterlockedExchange(&g_pool_timeouts, 0);
    InterlockedExchange(&g_tm_invalid_calls, 0);

    SYSTEM_INFO si;
    GetSystemInfo(&si);
    size_t page = si.dwPageSize;
    uint8_t *mock_lu   = (uint8_t *)VirtualAlloc(NULL, 0xC000u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    uint8_t *mock_pm   = (uint8_t *)VirtualAlloc(NULL, page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    uint8_t *mock_game = (uint8_t *)VirtualAlloc(NULL, 0xAF000u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    uint8_t *mock_gm   = (uint8_t *)VirtualAlloc(NULL, page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(mock_lu && mock_pm && mock_game && mock_gm);

    uintptr_t pm_ptr = (uintptr_t)mock_pm, lu_ptr = (uintptr_t)mock_lu;
    uintptr_t game_ptr = (uintptr_t)mock_game, gm_ptr = (uintptr_t)mock_gm;
    g_flight_pm_cell   = (uintptr_t)&pm_ptr;
    g_flight_lu_cell   = (uintptr_t)&lu_ptr;
    g_flight_game_cell = (uintptr_t)&game_ptr;
    g_flight_gm_cell   = (uintptr_t)&gm_ptr;

    HfApi fr_api;
    memset(&fr_api, 0, sizeof(fr_api));
    fr_api.version      = 20u;
    fr_api.size         = sizeof(fr_api);
    fr_api.log          = MockHfLog;
    fr_api.read         = MockH71SafeRead;
    fr_api.game_state   = MockFlightGameState;
    fr_api.session      = MockFlightSession;
    fr_api.browse_state = MockFlightBrowse;
    fr_api.sync_state   = MockFlightSync;
    struct HfMod fr_mod = { &fr_api };
    g_hf = &fr_api;
    self = &fr_mod;
    InterlockedExchange(&gameThread, (LONG)GetCurrentThreadId());

    const uint64_t kSelfPeer  = 76561198012345678ULL;
    const uint64_t kHostPeerA = 76561198022222222ULL;
    const uint64_t kHostPeerB = 76561198033333333ULL;
    const uint64_t kHostPeerC = 76561198044444444ULL;

    /* Tick 1: 3-player mission as JOINER under Host A (world_mask = 3). */
    g_test_fr_state = HF_STATE_MISSION;
    memset(&g_test_fr_sess, 0, sizeof(g_test_fr_sess));
    g_test_fr_sess.role = HF_SESSION_JOINER;
    g_test_fr_sess.version = 10u;
    uint32_t pm_count = 3u, gm_active = 1u;
    uintptr_t lvl_ptr = 0x55AA0000u;
    uint64_t host_peer = kHostPeerA;
    memcpy(mock_lu + 0xB398u, &kSelfPeer, sizeof(kSelfPeer));
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_game + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr));
    memcpy(mock_gm + 0x08u, &gm_active, sizeof(gm_active));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 10000);
    assert(atomic_load(&g_h71_hf_read_calls) >= 8u);

    /* Tick 2 (+16 ms): Host A disconnects; host_peer clears to 0 (FR_HOST_NONE) for 1 tick while world_mask == 3! */
    host_peer = 0ULL;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 10016);
    const char *gap_fr = FindHfLogContaining("trig=lobby_drop(w8,MN,J,p3,bk2)");
    assert(gap_fr != NULL);
    AssertValidD1FlightRecorderTag(gap_fr, "trig=lobby_drop(w8,MN,J,p3,bk2)", 48u);

    /* Tick 3 (+32 ms, well inside 2000 ms throttle!): Host B promotes -> surviving non-promoted Joiner C sees Host B!
     * Must detect FR_HOST_MIGRATED (HS(R>M), drop_why == 4u) across the 1-tick FR_HOST_NONE gap AND emit w4 summary! */
    host_peer = kHostPeerB;
    pm_count = 2u;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 10032);
    const char *mig_fr = FindHfLogContaining("trig=lobby_drop(w4,MN,J,p2,bk2)");
    assert(mig_fr != NULL);
    AssertValidD1FlightRecorderTag(mig_fr, "trig=lobby_drop(w4,MN,J,p2,bk2)", 48u);
    assert(strstr(mig_fr, "HS(R>M)") != NULL);
    assert(strstr(mig_fr, "DR(4)") != NULL);
    assert(strstr(mig_fr, "765611980") == NULL);

    /* Negative 2-tick missing-host regression: 2 consecutive FR_HOST_NONE observations (even while world_mask != 0)
     * MUST expire g_flight_last_remote_cookie so a later join to Host C records HS(N>R), NEVER a false HS(R>M)! */
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    host_peer = 0ULL;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 11000);
    assert(g_flight_last_remote_cookie != 0ULL); /* 1st missing-host tick retains cookie */
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 11016);
    assert(g_flight_last_remote_cookie == 0ULL); /* 2nd missing-host tick clears cookie */
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    host_peer = kHostPeerC;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_MISSION, 11032);
    assert(FindHfLogContaining("trig=lobby_drop(w4,") == NULL);
    assert(g_flight_prev_host == FR_HOST_REMOTE);

    /* Worst-case length bound check on FormatLobbyDropDetailTag (PM, wF, p16, bk999999 -> <= 48 chars). */
    InterlockedExchange(&g_pool_rescues, 1234567);
    char max_detail[40];
    FormatLobbyDropDetailTag(max_detail, sizeof(max_detail), 0xFu, HF_STATE_PREPARE_MISSION, HF_SESSION_JOINER, 16u);
    char max_line[256];
    FormatFlightRecorderSummary(max_line, sizeof(max_line), "lobby_drop", max_detail, 0u, 0u);
    AssertValidD1FlightRecorderTag(max_line, "trig=lobby_drop(wF,PM,J,p16,bk999999)", 48u);
    InterlockedExchange(&g_pool_rescues, 0);

    /* Leaving the world completely (world_mask == 0, host_peer == 0) clears remote cookie so joining Host C later is HS(N>R), not HS(R>M)! */
    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    host_peer = 0ULL;
    lvl_ptr = 0u;
    gm_active = 0u;
    pm_count = 1u;
    g_test_fr_sess.role = HF_SESSION_SOLO;
    g_test_fr_sess.version = 11u;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_game + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr));
    memcpy(mock_gm + 0x08u, &gm_active, sizeof(gm_active));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_SHIP, 15000);
    assert(g_flight_last_remote_cookie == 0ULL);

    memset(g_hf_log_ring, 0, sizeof(g_hf_log_ring));
    host_peer = kHostPeerC;
    lvl_ptr = 0x77000000u;
    pm_count = 2u;
    g_test_fr_sess.role = HF_SESSION_JOINER;
    g_test_fr_sess.version = 12u;
    memcpy(mock_lu + 0xB3A8u, &host_peer, sizeof(host_peer));
    memcpy(mock_pm + 0x84u, &pm_count, sizeof(pm_count));
    memcpy(mock_game + 0xAE288u, &lvl_ptr, sizeof(lvl_ptr));
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_SHIP, 20000);
    assert(FindHfLogContaining("trig=lobby_drop") == NULL); /* Fresh join is NOT a migration drop! */

    /* Stale MbiSpanCache / unmapped heap page proof (H7.1):
     * Pre-populate TLS MbiSpanCache with mock_lu and mock_pm as RW, then protect them PAGE_NOACCESS directly via
     * Win32 VirtualProtect (bypassing Detour_NtProtectVirtualMemory so g_mbi_cache_epoch does NOT advance!).
     * PollFlightCoopAndWorldState MUST fail closed via hf->read AND ReadProcessMemory fallback with ZERO crash! */
    atomic_store(&g_mbi_tls_cache_enabled, 1);
    MbiSpanCache local_fb;
    MbiSpanCache *tls = AcquireMbiCache(&local_fb);
    assert(IsReadableSpanCached(tls, (uintptr_t)mock_lu + 0xB398u, 0x18u) == 1);
    assert(IsReadableSpanCached(tls, (uintptr_t)mock_pm + 0x84u, sizeof(uint32_t)) == 1);

    DWORD old_prot_lu = 0u, old_prot_pm = 0u;
    assert(VirtualProtect(mock_lu, 0xC000u, PAGE_NOACCESS, &old_prot_lu));
    assert(VirtualProtect(mock_pm, page, PAGE_NOACCESS, &old_prot_pm));
    /* Both hf->read path and ReadProcessMemory fallback path survive PAGE_NOACCESS despite warm TLS MbiSpanCache! */
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_SHIP, 20500);
    fr_api.read = NULL;
    PollFlightCoopAndWorldState(&fr_mod, &fr_api, HF_STATE_SHIP, 21000);

    atomic_store(&g_mbi_tls_cache_enabled, 0);
    assert(VirtualFree(mock_lu, 0u, MEM_RELEASE));
    assert(VirtualFree(mock_pm, 0u, MEM_RELEASE));
    assert(VirtualFree(mock_game, 0u, MEM_RELEASE));
    assert(VirtualFree(mock_gm, 0u, MEM_RELEASE));
    FlightResetForTests();
    g_hf = NULL;
    self = NULL;
    printf("  PASS Test 10 (v0.3.10 H1 live ship RenderFlush + 4-state wakes, H2 <=48-char lobby_drop tag, H7.1 1-tick migration & safe reads)\n");
}

int main(int argc, char** argv)
{
    const char* capture_arg = (argc >= 2) ? argv[1] : NULL;
    Test1_FastPathAndChannelCalculation();
    Test2_Transient8192ExhaustionRescue();
    Test3_HardExhaustionAndGarbageBoundsGuards();
    TestMissionBarrier();
    TestBinkRing();
    TestSceneGraph();
    TestPoseOutputGuard();
    TestUnreadableReadyHeadsStayPending();
    TestCreateTasksPreservesNativeState();
    TestRenderWait();
    Test4_CapturePinVerification(capture_arg);
    Test5_StallSampler();
    Test6_ClothPoolAndNullHandleGuard();
    Test7_TlsMbiSpanCacheAndBatchDepth();
    Test8_CoopFlightRecorderBreadcrumbs();
    Test9_PostQuitCleanProcessExitBypass();
    Test10_V0310_H1_H2_H71_Regressions();

    if (g_drain_tls_index != TLS_OUT_OF_INDEXES)
    {
        TlsFree(g_drain_tls_index);
        g_drain_tls_index = TLS_OUT_OF_INDEXES;
    }
    printf("ALL BIKESHED GUARD & STALL SAMPLER TESTS PASSED\n");
    return 0;
}

/* Stingray Bikeshed Task Pool Guard & Bounds Validator for HELLDIVERS 2 Build 25480438.
 *
 * Prevents helldivers2.exe+0x626296 (Issues #50, #51, #53, HellForge #228) when packaged builds
 * (max_num_jobs = 8192) experience massive D3D12 async_release_resource_contexts /
 * async_dispatch_and_release_resource_contexts bursts during mid-mission host leave, ship load,
 * mission load, or native C++ Esc-menu Quit teardown:
 *   - Hook #1 (+0x623E50 Bikeshed_CreateTasks): clear reused task links; on 0 return (8,192-slot
 *     exhaustion), uses Win32 TlsAlloc recursion guard, wakes worker semaphores (+0x625F80) when
 *     active_workers > 0, and after 15 ms (or immediately when active_workers <= 0) drains up to
 *     4 ready tasks per pass strictly from thread-affinity-safe channels {10, 0, 1, 2} via
 *     Bikeshed_ExecuteOne (+0x624D00) without re-entrantly running dedicated Main/Render channels.
 *   - Hook #2 (+0x626020 TaskManager::create_tasks): pre-fills out_ids = 0xFFFFFFFFu, validates
 *     TaskManager and Bikeshed pointers, invokes orig(tm, specs, count, 0u, 0u, out_ids) so
 *     +0x6261d8 (je +0x6262f9) unconditionally bypasses +0x626296 while preserving hook chaining
 *     and TempAllocator<8192>, then safely assigns task->channel in C when ok != 0.
 *   - Hooks #3-#5 (+0x624650 Bikeshed_AddDependencies, +0x6249D0 Bikeshed_ReadyTasks,
 *     +0x626860 TaskManager::is_task_complete): reject 0xFFFFFFFFu, out-of-range indices, and
 *     stale task generations against [m_Tasks .. m_DependencyIndexes).
 */
#ifndef CLONEDIVERS_BIKESHED_GUARD_H
#define CLONEDIVERS_BIKESHED_GUARD_H

#include "hellforge_mod.h"
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#define BIKESHED_TASK_INDEX_MASK        0x007FFFFFu
#define BIKESHED_INVALID_TASK_ID        0xFFFFFFFFu
#define BIKESHED_READY_BIAS             0x20000000u
#define BIKESHED_TRACKED_SLOTS          32768u
#define BIKESHED_MAX_SAFE_INVALID_FILL  256u

#define BIKESHED_RVA_CREATE_TASKS     0x00623E50u
#define BIKESHED_RVA_ADD_DEPENDENCIES 0x00624650u
#define BIKESHED_RVA_READY_TASKS      0x006249D0u
#define BIKESHED_RVA_EXECUTE_ONE      0x00624D00u
#define BIKESHED_RVA_TM_WITNESS       0x006255EAu
#define BIKESHED_RVA_WAKE_WORKERS     0x00625F80u
#define BIKESHED_RVA_TM_CREATE_TASKS  0x00626020u
#define BIKESHED_RVA_TM_IS_COMPLETE   0x00626860u
#define BIKESHED_RVA_TM_SINGLETON     0x023B0CF8u

#define BIKESHED_DRAIN_LIVE_MS        1500ULL
#define BIKESHED_DRAIN_QUIT_MS        250ULL
#define BIKESHED_DIRECT_DRAIN_DELAY   15ULL
#define BIKESHED_DIRECT_DRAIN_BATCH   4u

typedef int (__fastcall *BikeshedTaskFunc)(void* shed, uint32_t task_id, uint32_t channel, void* context);

typedef struct TaskSpec
{
    BikeshedTaskFunc fn;   /* +0x00 */
    void*            ctx;  /* +0x08 */
    const char*      name; /* +0x10 */
} TaskSpec;

typedef struct BikeshedTask
{
    volatile uint32_t child_dep_count;  /* +0x00 */
    uint32_t          task_id;          /* +0x04 */
    uint8_t           channel;          /* +0x08 */
    uint8_t           parent_dep_hi[3]; /* +0x09..0x0B */
    uint32_t          pad0C;            /* +0x0C */
    BikeshedTaskFunc  fn;               /* +0x10 */
    void*             ctx;              /* +0x18 */
    const char*       name;             /* +0x20 */
} BikeshedTask;

HF_ASSERT_SIZE(TaskSpec, 0x18);
HF_ASSERT_SIZE(BikeshedTask, 0x28);

typedef int     (__fastcall *BikeshedCreateTasksFn)(void* shed, uint32_t count, BikeshedTaskFunc* fns, void** ctxs, const char** names, uint32_t* out_ids);
typedef int     (__fastcall *TaskManagerCreateTasksFn)(void* tm, const TaskSpec* specs, uint32_t count, uint32_t queue_group, uint8_t priority, uint32_t* out_ids);
typedef int     (__fastcall *BikeshedAddDependenciesFn)(void* shed, uint32_t count, const uint32_t* ids, uint32_t dep_count, const uint32_t* dep_ids);
typedef void    (__fastcall *BikeshedReadyTasksFn)(void* shed, uint32_t count, const uint32_t* ids);
typedef uint8_t (__fastcall *TaskManagerIsTaskCompleteFn)(void* tm, uint32_t task_id);
typedef void    (__fastcall *TaskManagerWakeAllWorkersFn)(void* tm);
typedef int     (__fastcall *BikeshedExecuteOneFn)(void* shed, uint8_t channel);

typedef struct BikeshedPinSpec
{
    const char* symbol;
    uint32_t    rva;
    const char* pattern;
} BikeshedPinSpec;

static const BikeshedPinSpec kBikeshedPins[] = {
    { "Bikeshed_CreateTasks",        BIKESHED_RVA_CREATE_TASKS,     "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 56 41 57" },
    { "TaskManager::create_tasks",   BIKESHED_RVA_TM_CREATE_TASKS,  "40 55 57 41 54 41 55 41 57 48 8D AC 24 30 E0 FF FF B8 D0 20" },
    { "Bikeshed_AddDependencies",    BIKESHED_RVA_ADD_DEPENDENCIES, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55" },
    { "Bikeshed_ReadyTasks",         BIKESHED_RVA_READY_TASKS,      "40 57 41 54 41 55 48 83 EC 30 4D 8B E8 44 8B E2 48 8B" },
    { "TaskManager::is_task_complete", BIKESHED_RVA_TM_IS_COMPLETE, "48 83 EC 28 4C 8B 81 F8 00 00 00 4D 85 C0 75 2C" },
    { "TaskManager::wake_all_workers", BIKESHED_RVA_WAKE_WORKERS,   "40 53 48 83 EC 20 8B 81 E8 00 00 00 48 8B D9 48" },
    { "Bikeshed_ExecuteOne",         BIKESHED_RVA_EXECUTE_ONE,      "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC" },
    { "g_TaskManagerSingleton_witness", BIKESHED_RVA_TM_WITNESS,    "48 89 35 07 B7 D8 01" }
};

static inline int BikeshedIsReadableSpan(uintptr_t start, size_t bytes)
{
    if (start < 0x10000u || bytes == 0u || bytes > UINTPTR_MAX - start) return 0;
    DWORD saved_err = GetLastError();
    uintptr_t end = start + bytes;
    int ok = 1;
    while (start < end)
    {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void*)start, &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD) != 0u ||
            (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0u)
        {
            ok = 0;
            break;
        }
        uintptr_t next = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (next <= start)
        {
            ok = 0;
            break;
        }
        start = next;
    }
    SetLastError(saved_err);
    return ok;
}

/* Exact runtime capacity & bounds check derived directly from Bikeshed header pointers:
 *   +0x140: m_ReadyHeads
 *   +0x148: m_ReadyIndexes
 *   +0x150: m_FreeNextIndexes   (== m_ReadyIndexes + max_tasks * 4)
 *   +0x160: m_Tasks             (array of max_tasks * 40-byte BikeshedTask)
 *   +0x168: m_DependencyIndexes (== m_Tasks + max_tasks * 40) */
static inline int BikeshedValidateAndGetMaxTasks(const void* shed, uint32_t* out_max_tasks, BikeshedTask** out_tasks)
{
    if (shed == NULL || !BikeshedIsReadableSpan((uintptr_t)shed, 0x170u)) return 0;
    uintptr_t base        = (uintptr_t)shed;
    uintptr_t ready_heads = *(const uintptr_t*)(base + 0x140u);
    uintptr_t ready_idx   = *(const uintptr_t*)(base + 0x148u);
    uintptr_t free_next   = *(const uintptr_t*)(base + 0x150u);
    uintptr_t tasks_ptr   = *(const uintptr_t*)(base + 0x160u);
    uintptr_t deps_ptr    = *(const uintptr_t*)(base + 0x168u);
    if (!ready_heads || !ready_idx || !free_next || !tasks_ptr || !deps_ptr) return 0;
    if (ready_idx <= ready_heads || free_next <= ready_idx || deps_ptr <= tasks_ptr) return 0;
    uintptr_t idx_bytes  = free_next - ready_idx;
    uintptr_t task_bytes = deps_ptr - tasks_ptr;
    if ((idx_bytes & 3u) != 0u) return 0;
    uint64_t max_tasks = (uint64_t)(idx_bytes >> 2);
    if (max_tasks == 0u || max_tasks > BIKESHED_TASK_INDEX_MASK) return 0;
    if ((uint64_t)task_bytes != max_tasks * (uint64_t)sizeof(BikeshedTask)) return 0;
    if (!BikeshedIsReadableSpan(ready_heads, ready_idx - ready_heads) ||
        !BikeshedIsReadableSpan(tasks_ptr, (size_t)task_bytes)) return 0;
    if (out_max_tasks != NULL) *out_max_tasks = (uint32_t)max_tasks;
    if (out_tasks != NULL)     *out_tasks     = (BikeshedTask*)tasks_ptr;
    return 1;
}

static inline BikeshedTask* BikeshedResolveValidTaskFast(BikeshedTask* tasks, uint32_t max_tasks, uint32_t task_id)
{
    if (tasks == NULL || task_id == 0u || task_id == BIKESHED_INVALID_TASK_ID) return NULL;
    uint32_t idx1 = task_id & BIKESHED_TASK_INDEX_MASK;
    if (idx1 == 0u || idx1 > max_tasks) return NULL;
    BikeshedTask* t = &tasks[idx1 - 1u];
    if (t->task_id != task_id) return NULL;
    return t;
}

static inline BikeshedTask* BikeshedResolveValidTask(const void* shed, uint32_t task_id)
{
    if (task_id == 0u || task_id == BIKESHED_INVALID_TASK_ID) return NULL;
    uint32_t max_tasks = 0u;
    BikeshedTask* tasks = NULL;
    if (!BikeshedValidateAndGetMaxTasks(shed, &max_tasks, &tasks)) return NULL;
    return BikeshedResolveValidTaskFast(tasks, max_tasks, task_id);
}

static inline int BikeshedHexNibble(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (int)(c - 'A');
    return -1;
}

static inline size_t BikeshedParsePattern(const char* pattern, uint8_t* out_bytes, uint8_t* out_mask, size_t cap)
{
    if (pattern == NULL) return 0u;
    size_t count = 0u;
    const char* p = pattern;
    while (*p != '\0')
    {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0') break;
        if (count >= cap) return 0u;
        if (p[0] == '?' && p[1] == '?')
        {
            out_bytes[count] = 0u;
            out_mask[count]  = 0u;
            ++count;
            p += 2;
        }
        else
        {
            int hi = BikeshedHexNibble(p[0]);
            int lo = (p[0] != '\0') ? BikeshedHexNibble(p[1]) : -1;
            if (hi < 0 || lo < 0) return 0u;
            out_bytes[count] = (uint8_t)((hi << 4) | lo);
            out_mask[count]  = 0xFFu;
            ++count;
            p += 2;
        }
    }
    return count;
}

static inline int BikeshedPinMatches(const HfApi* hf, uintptr_t base, size_t image_size, const BikeshedPinSpec* pin)
{
    if (hf == NULL || pin == NULL || base == 0u) return 0;
    uint8_t expected[32];
    uint8_t mask[32];
    size_t pat_len = BikeshedParsePattern(pin->pattern, expected, mask, sizeof(expected));
    if (pat_len == 0u) return 0;
    if ((size_t)pin->rva >= image_size || pat_len > image_size - (size_t)pin->rva) return 0;

    uintptr_t addr = base + (uintptr_t)pin->rva;
    if (hf->version >= 13u &&
        hf->size >= offsetof(HfApi, code_matches) + sizeof(hf->code_matches) &&
        hf->code_matches != NULL)
    {
        return hf->code_matches(addr, pin->pattern) != 0;
    }
    if (hf->read != NULL)
    {
        uint8_t actual[32];
        if (hf->read(addr, actual, pat_len) != 0) return 0;
        for (size_t i = 0u; i < pat_len; ++i)
        {
            if ((actual[i] & mask[i]) != (expected[i] & mask[i])) return 0;
        }
        return 1;
    }
    return 0;
}

static inline int BikeshedVerifyAllPins(const HfApi* hf, uintptr_t base, size_t image_size, const BikeshedPinSpec** out_failed_pin)
{
    if (out_failed_pin != NULL) *out_failed_pin = NULL;
    for (size_t i = 0u; i < ARRAYSIZE(kBikeshedPins); ++i)
    {
        if (!BikeshedPinMatches(hf, base, image_size, &kBikeshedPins[i]))
        {
            if (out_failed_pin != NULL) *out_failed_pin = &kBikeshedPins[i];
            return 0;
        }
    }
    return 1;
}

#endif /* CLONEDIVERS_BIKESHED_GUARD_H */

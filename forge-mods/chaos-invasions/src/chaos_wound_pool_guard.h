/* Build 25480438 Component 0xB2 wound-decal 32-slot pool guard (Issue #52).
 *
 * Root cause (disassembly-verified at game.dll+0x7A2A20..0x7A2E12):
 *   Global GPU pool [game.dll+0x347CE88] has two 32-slot buckets (type <= 0x29 vs > 0x29,
 *   stride 0x8278, slot count 0x20 at +0x8254, sentinel 0x3FF at +0x8). When all 32 slots
 *   in a bucket are occupied, 0x7A2A20 enters an eviction loop that skips culled units
 *   ([desc+0x0C] == 0), self, wrong bucket, 0x3FF, and negative/NaN ages. Meanwhile destroy
 *   path 0x7A3421 skips freeing slots in some teardown paths. When no evictable entry is
 *   found, the loop exits with ESI = 0xFFFFFFFF and 0x7A2DAD computes imul rbx, rsi, 0x128
 *   without checking ESI == -1, crashing at 0x7A2DCA. All five callers immediately pass
 *   word[entry] into unchecked 0x13A82A0, so leaving 0x3FF is unsafe.
 *
 * Guard contract (installed on ALL clients — host and joiner):
 *   Fast path: if any slot 0..pool_cap-1 in the entity's bucket is already 0x3FF, forward
 *   immediately to orig. Only when all pool_cap slots are occupied, serialize under a
 *   CRITICAL_SECTION and reclaim 1 slot via native 0x13A7C10(NULL, slot, bucket) in order:
 *     1. Orphaned/leaked pool slot referenced by no entry in mgr (zero visual impact).
 *     2. Culled/zombie mgr entry with [desc+0x0C] == 0 (zero visual impact).
 *     3. Oldest valid non-self mgr entry in bucket (also calling native 0x7A2E40).
 *     4. Emergency slot 0 reclamation if still full.
 *   Then orig's first 0x13A7B60 allocation succeeds cleanly with a valid 0..pool_cap-1 slot
 *   and never enters the broken ESI == -1 eviction path. */
#ifndef CHAOS_WOUND_POOL_GUARD_H
#define CHAOS_WOUND_POOL_GUARD_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

#define CHAOS_WOUND_ALLOC_RVA        0x07A2A20u
#define CHAOS_WOUND_CLEAR_RVA        0x07A2E40u
#define CHAOS_WOUND_FREE_RVA         0x13A7C10u
#define CHAOS_WOUND_POOL_LOAD_RVA    0x13A7B6Fu
#define CHAOS_WOUND_POOL_RVA         0x347CE88u
#define CHAOS_WOUND_INVALID_ENT_RVA  0x3483C34u
#define CHAOS_WOUND_SENTINEL         0x03FFu
#define CHAOS_WOUND_ENTRY_STRIDE     0x128u
#define CHAOS_WOUND_BUCKET_STRIDE    0x8278u
#define CHAOS_WOUND_MAX_POOL_CAP     64u
#define CHAOS_WOUND_MAX_ENTRIES      16384u

static const uint8_t kWoundAllocPin[20] = {
    0x89, 0x54, 0x24, 0x10, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54,
    0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x28
};
static const uint8_t kWoundClearPin[16] = {
    0x40, 0x53, 0x56, 0x57, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x28,
    0x3B, 0x15, 0xE4, 0x0D, 0xCE, 0x02
};
static const uint8_t kWoundFreePin[17] = {
    0x40, 0x56, 0x41, 0x54, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x30,
    0x48, 0x8B, 0x35, 0x67, 0x52, 0x0D, 0x02
};
static const uint8_t kWoundPoolLoadPin[7] = {
    0x4C, 0x8B, 0x15, 0x12, 0x53, 0x0D, 0x02
};
static const uint8_t kWoundInvalidLoadPin[6] = {
    0x3B, 0x15, 0xF5, 0x11, 0xCE, 0x02
};

typedef uint64_t (__fastcall *ChaosWoundAllocFn)(void* mgr, uint32_t entity_id);
typedef void (__fastcall *ChaosWoundPoolFreeFn)(void* unused, uint16_t slot, uint32_t bucket);
typedef void (__fastcall *ChaosWoundClearUnitFn)(void* mgr, uint32_t entity_id);

typedef struct ChaosWoundPoolGuardState {
    CRITICAL_SECTION cs;
    int cs_init;
    int installed;
    int pins_ok;
    uintptr_t cached_gbase;
    volatile LONG orphans_reclaimed;
    volatile LONG zombies_reclaimed;
    volatile LONG oldest_evicted;
    volatile LONG emergency_reclaimed;
    volatile LONG total_rescues;
} ChaosWoundPoolGuardState;

static ChaosWoundPoolGuardState g_wound_pool_guard;
#if defined(__GNUC__) || defined(__clang__)
static ChaosWoundAllocFn g_wound_alloc_orig __attribute__((aligned(8))) = NULL;
#else
static __declspec(align(8)) ChaosWoundAllocFn g_wound_alloc_orig = NULL;
#endif

#ifdef CHAOS_UNIT_TEST
static uintptr_t g_test_wound_pool_ptr = 0;
static uint32_t g_test_wound_invalid_ent = 0xFFFFFFFFu;
static ChaosWoundPoolFreeFn g_test_wound_free_fn = NULL;
static ChaosWoundClearUnitFn g_test_wound_clear_fn = NULL;
#endif

static inline int ChaosWoundWriteU16(uintptr_t at, uint16_t val)
{
    if (!hf || !hf->write || !PtrValid(at)) return 0;
    return hf->write(at, &val, sizeof val) == 0;
}

static inline void ChaosWoundGuardEnsureCs(void)
{
    if (!g_wound_pool_guard.cs_init) {
        InitializeCriticalSection(&g_wound_pool_guard.cs);
        g_wound_pool_guard.cs_init = 1;
    }
}

static inline ChaosWoundAllocFn ChaosLoadOrigWoundAlloc(void)
{
    return (ChaosWoundAllocFn)InterlockedCompareExchangePointer(
        (PVOID volatile*)&g_wound_alloc_orig, NULL, NULL);
}

static int ChaosWoundLookupIndex(uintptr_t mgr, uint32_t entity_id, uint32_t invalid_ent, uint32_t* out_idx)
{
    if (!mgr || !out_idx || entity_id == invalid_ent) return 0;
    uint32_t ht_cap = 0u, ht_empty = 0u, ht_mult = 0u;
    uintptr_t ht_pairs = 0u;
    if (!ReadMem(mgr + 0x6E0u, &ht_cap, sizeof ht_cap) || ht_cap == 0u ||
        ht_cap > 65536u || (ht_cap & (ht_cap - 1u)) != 0u) return 0;
    if (!ReadPtr(mgr + 0x6D8u, &ht_pairs) ||
        !ReadMem(mgr + 0x6E4u, &ht_empty, sizeof ht_empty) ||
        !ReadMem(mgr + 0x6E8u, &ht_mult, sizeof ht_mult)) return 0;

    uint32_t mask = ht_cap - 1u;
    uint32_t start = ht_mult * entity_id;
    for (uint32_t probe = 0u; probe < ht_cap; ++probe) {
        uint32_t idx = (start + probe) & mask;
        uint32_t pair[2] = {0u, 0u};
        if (!ReadMem(ht_pairs + (uintptr_t)idx * 8u, pair, sizeof pair)) return 0;
        if (pair[0] == entity_id) {
            *out_idx = pair[1];
            return 1;
        }
        if (pair[0] == ht_empty) return 0;
    }
    return 0;
}

static int ChaosWoundSlotIsFree(uintptr_t gbase, uintptr_t pool, uint16_t slot, uint32_t bucket)
{
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    if (pool != g_test_wound_pool_ptr) return 0;
#else
    uintptr_t live_pool;
    if (!ReadPtr(gbase + CHAOS_WOUND_POOL_RVA, &live_pool) || live_pool != pool) return 0;
#endif
    uint16_t value;
    return ReadMem(pool + bucket * CHAOS_WOUND_BUCKET_STRIDE + 8u + slot * 2u,
                   &value, sizeof value) && value == CHAOS_WOUND_SENTINEL;
}

static int ChaosWoundCallFree(uintptr_t gbase, uintptr_t pool, uint16_t slot, uint32_t bucket)
{
#ifdef CHAOS_UNIT_TEST
    if (g_test_wound_free_fn) g_test_wound_free_fn(NULL, slot, bucket);
#else
    uintptr_t live_pool;
    if (!ReadPtr(gbase + CHAOS_WOUND_POOL_RVA, &live_pool) || live_pool != pool) return 0;
    ((ChaosWoundPoolFreeFn)(gbase + CHAOS_WOUND_FREE_RVA))(NULL, slot, bucket);
#endif
    /* A refused free must not invalidate its owner or count as a rescue. */
    return ChaosWoundSlotIsFree(gbase, pool, slot, bucket);
}

static inline void ChaosWoundCallClear(uintptr_t gbase, void* mgr, uint32_t entity_id)
{
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    if (g_test_wound_clear_fn) g_test_wound_clear_fn(mgr, entity_id);
#else
    ((ChaosWoundClearUnitFn)(gbase + CHAOS_WOUND_CLEAR_RVA))(mgr, entity_id);
#endif
}

/* Ensures at least one slot in `bucket` is 0x3FF before native 0x7A2A20 runs.
 * Returns -1 for unsafe/unverifiable storage, 0 only for a proven free slot,
 * 1=orphan reclaimed, 2=zombie reclaimed, 3=oldest evicted, 4=emergency slot 0. */
static int ChaosWoundEnsureFreeSlot(uintptr_t gbase, void* mgr_ptr, uint32_t entity_id,
                                    uint32_t* out_bucket, uint32_t* out_cap, uint16_t* out_slot)
{
    if (!mgr_ptr) return -1;
    uintptr_t mgr = (uintptr_t)mgr_ptr;
#ifdef CHAOS_UNIT_TEST
    uintptr_t pool = g_test_wound_pool_ptr;
    uint32_t invalid_ent = g_test_wound_invalid_ent;
#else
    if (!gbase || !g_wound_pool_guard.pins_ok) return -1;
    uintptr_t pool = 0u;
    if (!ReadPtr(gbase + CHAOS_WOUND_POOL_RVA, &pool)) return -1;
    uint32_t invalid_ent;
    if (!ReadMem(gbase + CHAOS_WOUND_INVALID_ENT_RVA, &invalid_ent, sizeof invalid_ent)) return -1;
#endif
    if (!pool) return -1;

    uint32_t entry_count = 0u;
    uintptr_t desc_ptrs = 0u, entries = 0u;
    if (!ReadMem(mgr + 0x6C8u, &entry_count, sizeof entry_count) ||
        entry_count == 0u || entry_count > CHAOS_WOUND_MAX_ENTRIES ||
        !ReadPtr(mgr + 0x6F0u, &desc_ptrs) ||
        !ReadPtr(mgr + 0x6F8u, &entries)) {
        return -1;
    }

    uint32_t self_idx = UINT32_MAX;
    if (!ChaosWoundLookupIndex(mgr, entity_id, invalid_ent, &self_idx) || self_idx >= entry_count) {
        return -1;
    }

    uint64_t self_type = 0ULL;
    if (!ReadMem(entries + (uintptr_t)self_idx * CHAOS_WOUND_ENTRY_STRIDE + 0x110u,
                 &self_type, sizeof self_type)) {
        return -1;
    }
    uint32_t bucket = (self_type > 0x29ULL) ? 1u : 0u;
    uintptr_t bptr = pool + (uintptr_t)bucket * CHAOS_WOUND_BUCKET_STRIDE;

    uint32_t pool_cap = 0u;
    if (!ReadMem(bptr + 0x8254u, &pool_cap, sizeof pool_cap) ||
        pool_cap == 0u || pool_cap > CHAOS_WOUND_MAX_POOL_CAP) {
        return -1;
    }

    uint16_t slot_table[CHAOS_WOUND_MAX_POOL_CAP];
    if (!ReadMem(bptr + 8u, slot_table, (size_t)pool_cap * sizeof(uint16_t))) {
        return -1;
    }

    /* Fast path: if at least one slot is already 0x3FF, native 0x13A7B60 succeeds on first try. */
    for (uint32_t s = 0u; s < pool_cap; ++s) {
        if (slot_table[s] == CHAOS_WOUND_SENTINEL) return 0;
    }

    if (stopped || g_phase != PHASE_ACTIVE) return -1;
    if (out_bucket) *out_bucket = bucket;
    if (out_cap) *out_cap = pool_cap;

    /* All pool_cap slots in this bucket are occupied! Classify every entry in mgr. */
    uint64_t owned_mask = 0ULL;
    int zombie_idx = -1;
    uint16_t zombie_slot = CHAOS_WOUND_SENTINEL;
    int oldest_idx = -1;
    uint16_t oldest_slot = CHAOS_WOUND_SENTINEL;
    uint32_t oldest_eid = 0u;
    float oldest_age = -1.0e30f;
    int any_idx = -1;
    uint16_t any_slot = CHAOS_WOUND_SENTINEL;
    uint32_t any_eid = 0u;

    for (uint32_t i = 0u; i < entry_count; ++i) {
        uintptr_t eaddr = entries + (uintptr_t)i * CHAOS_WOUND_ENTRY_STRIDE;
        uint16_t eslot = CHAOS_WOUND_SENTINEL;
        uint64_t etype = 0ULL;
        if (!ReadMem(eaddr, &eslot, sizeof eslot)) return -1;
        if (eslot >= pool_cap) continue;
        if (!ReadMem(eaddr + 0x110u, &etype, sizeof etype)) return -1;
        uint32_t ebucket = (etype > 0x29ULL) ? 1u : 0u;
        if (ebucket != bucket) continue;

        owned_mask |= (1ULL << eslot);
        if (i == self_idx) continue;

        uintptr_t desc = 0u;
        uint32_t eid = 0u, unit_h = 0u;
        if (!ReadPtr(desc_ptrs + (uintptr_t)i * 8u, &desc) ||
            !ReadMem(desc + 0x08u, &eid, sizeof eid) ||
            !ReadMem(desc + 0x0Cu, &unit_h, sizeof unit_h)) return -1;

        if (unit_h == 0u) {
            if (zombie_idx < 0) { zombie_idx = (int)i; zombie_slot = eslot; }
            continue;
        }

        if (any_idx < 0) { any_idx = (int)i; any_slot = eslot; any_eid = eid; }
        float age = 0.0f;
        if (ReadMem(eaddr + 0x108u, &age, sizeof age) && isfinite(age)) {
            if (oldest_idx < 0 || age > oldest_age) {
                oldest_idx = (int)i;
                oldest_slot = eslot;
                oldest_eid = eid;
                oldest_age = age;
            }
        }
    }

    /* A teardown or compaction during the scan invalidates every candidate. */
    {
        uintptr_t live_entries, live_descs, self_desc;
        uint32_t live_count, live_eid;
        if (!ReadMem(mgr + 0x6C8u, &live_count, 4u) || live_count != entry_count ||
            !ReadPtr(mgr + 0x6F8u, &live_entries) || live_entries != entries ||
            !ReadPtr(mgr + 0x6F0u, &live_descs) || live_descs != desc_ptrs ||
            !ReadPtr(desc_ptrs + (uintptr_t)self_idx * 8u, &self_desc) ||
            !ReadMem(self_desc + 8u, &live_eid, 4u) || live_eid != entity_id ||
            stopped || g_phase != PHASE_ACTIVE) return -1;
    }

    /* Priority 1: Orphaned/leaked pool slot owned by no mgr entry at all (0x7A3421 leak). */
    for (uint32_t s = 0u; s < pool_cap; ++s) {
        if (slot_table[s] != CHAOS_WOUND_SENTINEL && ((owned_mask & (1ULL << s)) == 0ULL)) {
            if (!ChaosWoundCallFree(gbase, pool, (uint16_t)s, bucket)) return -1;
            InterlockedIncrement(&g_wound_pool_guard.orphans_reclaimed);
            InterlockedIncrement(&g_wound_pool_guard.total_rescues);
            if (out_slot) *out_slot = (uint16_t)s;
            return 1;
        }
    }

    /* Priority 2: Culled/unloaded zombie entry ([desc+0x0C] == 0) skipped by native loop. */
    if (zombie_idx >= 0) {
        if (!ChaosWoundCallFree(gbase, pool, zombie_slot, bucket)) return -1;
        uint16_t sentinel = CHAOS_WOUND_SENTINEL;
        uintptr_t zaddr = entries + (uintptr_t)(uint32_t)zombie_idx * CHAOS_WOUND_ENTRY_STRIDE;
        (void)ChaosWoundWriteU16(zaddr, sentinel);
        InterlockedIncrement(&g_wound_pool_guard.zombies_reclaimed);
        InterlockedIncrement(&g_wound_pool_guard.total_rescues);
        if (out_slot) *out_slot = zombie_slot;
        return 2;
    }

    /* Priority 3: Oldest valid non-self entry in bucket (handles negative/NaN ages too). */
    if (oldest_idx >= 0 || any_idx >= 0) {
        int evict_idx = (oldest_idx >= 0) ? oldest_idx : any_idx;
        uint16_t evict_slot = (oldest_idx >= 0) ? oldest_slot : any_slot;
        uint32_t evict_eid = (oldest_idx >= 0) ? oldest_eid : any_eid;
        if (!ChaosWoundCallFree(gbase, pool, evict_slot, bucket)) return -1;
        uint16_t sentinel = CHAOS_WOUND_SENTINEL;
        uintptr_t eaddr = entries + (uintptr_t)(uint32_t)evict_idx * CHAOS_WOUND_ENTRY_STRIDE;
        (void)ChaosWoundWriteU16(eaddr, sentinel);
        uint32_t tmp_idx = 0u;
        if (evict_eid != 0u && evict_eid != invalid_ent &&
            ChaosWoundLookupIndex(mgr, evict_eid, invalid_ent, &tmp_idx) &&
            tmp_idx == (uint32_t)evict_idx) {
            ChaosWoundCallClear(gbase, mgr_ptr, evict_eid);
            /* Native clear can reenter the allocator. */
            if (!ChaosWoundSlotIsFree(gbase, pool, evict_slot, bucket)) return -1;
        }
        InterlockedIncrement(&g_wound_pool_guard.oldest_evicted);
        InterlockedIncrement(&g_wound_pool_guard.total_rescues);
        if (out_slot) *out_slot = evict_slot;
        return 3;
    }

    /* Priority 4: Emergency reclamation of slot 0 (e.g. only self_idx existed or corrupted tags). */
    if (!ChaosWoundCallFree(gbase, pool, 0u, bucket)) return -1;
    uint16_t sentinel = CHAOS_WOUND_SENTINEL;
    for (uint32_t i = 0u; i < entry_count; ++i) {
        uintptr_t eaddr = entries + (uintptr_t)i * CHAOS_WOUND_ENTRY_STRIDE;
        uint16_t eslot = CHAOS_WOUND_SENTINEL;
        uint64_t etype = 0ULL;
        if (ReadMem(eaddr, &eslot, sizeof eslot) && eslot == 0u &&
            ReadMem(eaddr + 0x110u, &etype, sizeof etype) &&
            ((etype > 0x29ULL) ? 1u : 0u) == bucket) {
            (void)ChaosWoundWriteU16(eaddr, sentinel);
        }
    }
    InterlockedIncrement(&g_wound_pool_guard.emergency_reclaimed);
    InterlockedIncrement(&g_wound_pool_guard.total_rescues);
    if (out_slot) *out_slot = 0u;
    return 4;
}

static uint64_t __fastcall ChaosHookWoundDecalAlloc(void* mgr, uint32_t entity_id)
{
    ChaosWoundAllocFn orig = ChaosLoadOrigWoundAlloc();
    if (!orig) return 0ULL;
    /* Retired packages can drain during combat. Only allocator lifetime matters here. */
    if (!mgr || !g_wound_pool_guard.cs_init) return 0ULL;

    EnterCriticalSection(&g_wound_pool_guard.cs);
    uint32_t bucket = 0u, cap = 0u;
    uint16_t freed_slot = CHAOS_WOUND_SENTINEL;
    uintptr_t gbase = g_wound_pool_guard.cached_gbase ? g_wound_pool_guard.cached_gbase : GameBase(NULL);
    int action = ChaosWoundEnsureFreeSlot(gbase, mgr, entity_id, &bucket, &cap, &freed_slot);
    /* The callers consume entry->slot unchecked. Zero only refuses unsafe
     * storage. Never invent an owner or invoke native eviction on failure. */
    uint64_t rc = action >= 0 ? orig(mgr, entity_id) : 0ULL;
    LeaveCriticalSection(&g_wound_pool_guard.cs);

    if (action > 0 && hf && hf->log && self) {
        LONG total = InterlockedCompareExchange(&g_wound_pool_guard.total_rescues, 0L, 0L);
        if (total <= 16L || (total & (total - 1L)) == 0L) {
            static const char* const kActions[] = {
                "none", "orphan_reclaim", "zombie_reclaim", "oldest_evict", "emergency_slot0"
            };
            hf->log(self,
                    "CHAOS_WOUND_POOL_GUARD: bucket=%u cap=%u action=%s slot=%u orphans=%ld zombies=%ld evicted=%ld emergency=%ld total=%ld",
                    bucket, cap, (action >= 0 && action <= 4) ? kActions[action] : "unknown",
                    (unsigned)freed_slot,
                    (long)g_wound_pool_guard.orphans_reclaimed,
                    (long)g_wound_pool_guard.zombies_reclaimed,
                    (long)g_wound_pool_guard.oldest_evicted,
                    (long)g_wound_pool_guard.emergency_reclaimed,
                    (long)total);
        }
    }
    return rc;
}

static void ChaosInstallWoundPoolGuard(uintptr_t gbase)
{
    if (g_wound_pool_guard.installed || !hf || !self) return;
    if (!hf->hook) {
        if (hf->log) hf->log(self, "CHAOS_WOUND_POOL_GUARD: installed=0 reason=no_hook_api");
        return;
    }
    if (!gbase) {
        if (hf->log) hf->log(self, "CHAOS_WOUND_POOL_GUARD: installed=0 reason=no_game_base");
        return;
    }
    ChaosWoundGuardEnsureCs();
    int pins_ok =
        ChaosCarbonPin(gbase, CHAOS_WOUND_ALLOC_RVA, kWoundAllocPin, sizeof kWoundAllocPin) &&
        ChaosCarbonPin(gbase, CHAOS_WOUND_ALLOC_RVA + 0x19u, kWoundInvalidLoadPin, sizeof kWoundInvalidLoadPin) &&
        ChaosCarbonPin(gbase, CHAOS_WOUND_CLEAR_RVA, kWoundClearPin, sizeof kWoundClearPin) &&
        ChaosCarbonPin(gbase, CHAOS_WOUND_FREE_RVA, kWoundFreePin, sizeof kWoundFreePin) &&
        ChaosCarbonPin(gbase, CHAOS_WOUND_POOL_LOAD_RVA, kWoundPoolLoadPin, sizeof kWoundPoolLoadPin);
    g_wound_pool_guard.pins_ok = pins_ok;
    g_wound_pool_guard.cached_gbase = gbase;
    if (!pins_ok) {
        if (hf->log) hf->log(self, "CHAOS_WOUND_POOL_GUARD: installed=0 reason=pin_mismatch");
        return;
    }
    int rc = hf->hook(self, gbase + CHAOS_WOUND_ALLOC_RVA,
                      (void*)ChaosHookWoundDecalAlloc, (void**)&g_wound_alloc_orig);
    if (rc == 0) {
        g_wound_pool_guard.installed = 1;
    }
    if (hf->log) {
        hf->log(self, "CHAOS_WOUND_POOL_GUARD: installed=%d pins=%d rc=%d target=game.dll+0x%X",
                g_wound_pool_guard.installed, pins_ok, rc, CHAOS_WOUND_ALLOC_RVA);
    }
}

static void ChaosLogAndResetWoundPoolGuardSummary(void)
{
    LONG total = InterlockedExchange(&g_wound_pool_guard.total_rescues, 0L);
    LONG orphans = InterlockedExchange(&g_wound_pool_guard.orphans_reclaimed, 0L);
    LONG zombies = InterlockedExchange(&g_wound_pool_guard.zombies_reclaimed, 0L);
    LONG evicted = InterlockedExchange(&g_wound_pool_guard.oldest_evicted, 0L);
    LONG emerg = InterlockedExchange(&g_wound_pool_guard.emergency_reclaimed, 0L);
    if (total > 0L && hf && hf->log && self) {
        hf->log(self, "CHAOS_WOUND_POOL_SUMMARY: total=%ld orphans=%ld zombies=%ld evicted=%ld emergency=%ld",
                (long)total, (long)orphans, (long)zombies, (long)evicted, (long)emerg);
    }
}
#endif

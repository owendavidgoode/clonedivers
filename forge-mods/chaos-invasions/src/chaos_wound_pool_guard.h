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
 *   Serialize inspection through native assignment. Existing assignments and
 *   free capacity bypass eviction. At capacity prefer unowned cells, culled
 *   entries, then the oldest non-self entry. Verify retirement before free.
 *   On teardown or refused free transfer only an unowned cell.
 *   Share only if the bucket stays full after failed retirements or repeated
 *   interruptions. An unreadable or unwritable entry cannot be assigned. */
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

/* Capture the identity as well as the addresses. Compaction can reuse an
 * index without replacing either array. */
typedef struct ChaosWoundView {
    uintptr_t mgr, pool, descs, entries, self_entry, self_desc;
    uint32_t count, id, invalid, bucket, cap;
    uint16_t slot;
} ChaosWoundView;

static int ChaosWoundReadView(uintptr_t gbase, uintptr_t mgr, uint32_t id, ChaosWoundView* v)
{
    v->mgr = mgr;
    v->id = id;
#ifdef CHAOS_UNIT_TEST
    (void)gbase;
    v->pool = g_test_wound_pool_ptr;
    v->invalid = g_test_wound_invalid_ent;
#else
    if (!gbase || !g_wound_pool_guard.pins_ok ||
        !ReadPtr(gbase + CHAOS_WOUND_POOL_RVA, &v->pool) ||
        !ReadMem(gbase + CHAOS_WOUND_INVALID_ENT_RVA, &v->invalid, sizeof v->invalid)) return 0;
#endif
    uint32_t idx, eid;
    uint64_t type;
    if (!mgr || !v->pool || !ReadMem(mgr + 0x6C8u, &v->count, sizeof v->count) ||
        !v->count || v->count > CHAOS_WOUND_MAX_ENTRIES ||
        !ReadPtr(mgr + 0x6F0u, &v->descs) || !ReadPtr(mgr + 0x6F8u, &v->entries) ||
        !ChaosWoundLookupIndex(mgr, id, v->invalid, &idx) || idx >= v->count ||
        !ReadPtr(v->descs + (uintptr_t)idx * 8u, &v->self_desc) ||
        !ReadMem(v->self_desc + 8u, &eid, sizeof eid) || eid != id) return 0;
    v->self_entry = v->entries + (uintptr_t)idx * CHAOS_WOUND_ENTRY_STRIDE;
    if (!ReadMem(v->self_entry, &v->slot, sizeof v->slot) ||
        !ReadMem(v->self_entry + 0x110u, &type, sizeof type)) return 0;
    v->bucket = type > 0x29ULL;
    return ReadMem(v->pool + v->bucket * CHAOS_WOUND_BUCKET_STRIDE + 0x8254u,
                   &v->cap, sizeof v->cap) && v->cap && v->cap <= CHAOS_WOUND_MAX_POOL_CAP;
}

static int ChaosWoundSameTarget(const ChaosWoundView* v, const ChaosWoundView* now)
{
    return now->self_entry == v->self_entry && now->self_desc == v->self_desc && now->slot == v->slot &&
           now->pool == v->pool && now->bucket == v->bucket && now->cap == v->cap;
}

/* Only owner scans depend on the rest of the table staying in place. */
static int ChaosWoundSelfCurrent(uintptr_t gbase, const ChaosWoundView* v)
{
    ChaosWoundView now;
    return ChaosWoundReadView(gbase, v->mgr, v->id, &now) && ChaosWoundSameTarget(v, &now);
}

static int ChaosWoundStillCurrent(uintptr_t gbase, const ChaosWoundView* v)
{
    ChaosWoundView now;
    return ChaosWoundReadView(gbase, v->mgr, v->id, &now) && ChaosWoundSameTarget(v, &now) &&
           now.count == v->count && now.entries == v->entries && now.descs == v->descs;
}

static int ChaosWoundWriteChecked(uintptr_t at, uint16_t slot)
{
    uint16_t actual;
    return ChaosWoundWriteU16(at, slot) && ReadMem(at, &actual, sizeof actual) && actual == slot;
}

/* Only a complete scan can establish an orphan. A duplicate is never a
 * victim: retiring one of its owners would still leave a dangling reference. */
typedef struct ChaosWoundOwner {
    uint32_t index, eid, unit;
    uintptr_t desc;
    float age;
    int rank;
} ChaosWoundOwner;

static int ChaosWoundOwners(const ChaosWoundView* v, ChaosWoundOwner* owners, uint64_t* digest)
{
    memset(owners, 0, v->cap * sizeof *owners);
    *digest = 14695981039346656037ULL;
    for (uint32_t i = 0; i < v->count; ++i) {
        uintptr_t entry = v->entries + (uintptr_t)i * CHAOS_WOUND_ENTRY_STRIDE;
        uint16_t slot;
        uint64_t type;
        if (!ReadMem(entry, &slot, sizeof slot)) return 0;
        if (slot >= v->cap) continue;
        if (!ReadMem(entry + 0x110u, &type, sizeof type)) return 0;
        if ((type > 0x29ULL) != v->bucket) continue;
        /* Include every row in this bucket, even duplicate owners. */
        *digest = (*digest ^ ((uint64_t)i << 16) ^ slot) * 1099511628211ULL;
        ChaosWoundOwner* o = &owners[slot];
        if (o->rank || entry == v->self_entry) {
            o->rank = -1;
            continue;
        }
        o->index = i;
        if (!ReadPtr(v->descs + (uintptr_t)i * 8u, &o->desc) ||
            !ReadMem(o->desc + 8u, &o->eid, sizeof o->eid) || o->eid == v->id ||
            !ReadMem(o->desc + 12u, &o->unit, sizeof o->unit)) return 0;
        /* A new unit can take the same row and slot between attempts. */
        *digest = (*digest ^ o->desc) * 1099511628211ULL;
        *digest = (*digest ^ ((uint64_t)o->eid << 32) ^ o->unit) * 1099511628211ULL;
        o->rank = o->unit ? 3 : 2;
        if (o->unit && (!ReadMem(entry + 0x108u, &o->age, sizeof o->age) || !isfinite(o->age)))
            o->age = -INFINITY;
    }
    return 1;
}

/* A row swap can hide an owner without changing the entry count. */
static int ChaosWoundConfirmOrphan(const ChaosWoundView* v, ChaosWoundOwner* owners,
                                   uint16_t slot, uint64_t digest)
{
    uint64_t again;
    return !owners[slot].rank && ChaosWoundOwners(v, owners, &again) &&
           !owners[slot].rank && again == digest;
}

static int ChaosWoundOwnerMatches(const ChaosWoundView* v, const ChaosWoundOwner* o, uint16_t slot)
{
    uintptr_t addr = v->entries + (uintptr_t)o->index * CHAOS_WOUND_ENTRY_STRIDE;
    uintptr_t desc;
    uint32_t eid, unit;
    uint64_t type;
    uint16_t current;
    return ReadPtr(v->descs + (uintptr_t)o->index * 8u, &desc) && desc == o->desc &&
           ReadMem(desc + 8u, &eid, sizeof eid) && eid == o->eid &&
           ReadMem(desc + 12u, &unit, sizeof unit) && unit == o->unit &&
           ReadMem(addr + 0x110u, &type, sizeof type) && (type > 0x29ULL) == v->bucket &&
           ReadMem(addr, &current, sizeof current) && current == slot;
}

static int ChaosWoundCellCurrent(uintptr_t gbase, const ChaosWoundView* v, uint16_t slot, uint16_t tag)
{
    uintptr_t cell = v->pool + v->bucket * CHAOS_WOUND_BUCKET_STRIDE + 8u + slot * 2u;
    uint16_t current;
    return ChaosWoundStillCurrent(gbase, v) &&
           ReadMem(cell, &current, sizeof current) && current == tag;
}

static uint16_t ChaosWoundPickSlot(const ChaosWoundOwner* owners, const uint16_t* slots, uint32_t cap)
{
    uint16_t slot = CHAOS_WOUND_SENTINEL;
    for (uint16_t s = 0; s < cap; ++s) {
        if (slots[s] == CHAOS_WOUND_SENTINEL || owners[s].rank < 0) continue;
        if (slot == CHAOS_WOUND_SENTINEL || owners[s].rank < owners[slot].rank ||
            (owners[s].rank == 3 && owners[slot].rank == 3 && owners[s].age > owners[slot].age))
            slot = s;
    }
    return slot;
}

typedef struct ChaosWoundScan {
    ChaosWoundView view;
    uint16_t freed;
} ChaosWoundScan;

/* 0 means a free cell, 1 means full, -1 means the check was interrupted. */
static int ChaosWoundReadBucket(const ChaosWoundView* v, uint16_t* slots)
{
    uintptr_t table = v->pool + v->bucket * CHAOS_WOUND_BUCKET_STRIDE + 8u;
    if (!ReadMem(table, slots, v->cap * sizeof *slots)) return -1;
    for (uint16_t s = 0; s < v->cap; ++s)
        if (slots[s] == CHAOS_WOUND_SENTINEL) return 0;
    return 1;
}

static int ChaosWoundReadCapacity(uintptr_t gbase, uintptr_t mgr, uint32_t id,
                                  ChaosWoundView* v, uint16_t* slots)
{
    if (!ChaosWoundReadView(gbase, mgr, id, v)) return -1;
    if (v->slot < v->cap) return 0;
    int full = ChaosWoundReadBucket(v, slots);
    if (full != 0) return full;
    /* A different cell may be free by the time self is confirmed. */
    return ChaosWoundSelfCurrent(gbase, v) ? ChaosWoundReadBucket(v, slots) : -1;
}

#define CHAOS_WOUND_EXHAUSTED (-2)

/* 0 already owned/free, 1 orphan, 2 culled owner, 3 oldest owner,
 * 4 exclusive transfer, -1 interrupted, -2 full with no retirable owner. */
static int ChaosWoundEnsureFreeSlot(uintptr_t gbase, void* mgr_ptr, uint32_t entity_id, ChaosWoundScan* scan)
{
    uint16_t slots[CHAOS_WOUND_MAX_POOL_CAP];
    int full = ChaosWoundReadCapacity(gbase, (uintptr_t)mgr_ptr, entity_id, &scan->view, slots);
    if (full <= 0) return full;
    const ChaosWoundView v = scan->view;

    ChaosWoundOwner owners[CHAOS_WOUND_MAX_POOL_CAP];
    uint64_t digest;
    if (!ChaosWoundOwners(&v, owners, &digest)) return -1;

    /* At most cap choices from one scan. Skip a protected or unwritable owner. */
    for (;;) {
        uint16_t slot = ChaosWoundPickSlot(owners, slots, v.cap);
        if (slot == CHAOS_WOUND_SENTINEL) return CHAOS_WOUND_EXHAUSTED;
        ChaosWoundOwner o = owners[slot];
        int action = o.rank ? o.rank : 1;
        if (o.rank) {
            uintptr_t addr = v.entries + (uintptr_t)o.index * CHAOS_WOUND_ENTRY_STRIDE;
            if (!ChaosWoundCellCurrent(gbase, &v, slot, slots[slot]) ||
                !ChaosWoundOwnerMatches(&v, &o, slot)) return -1;
            int retired = ChaosWoundWriteChecked(addr, CHAOS_WOUND_SENTINEL);
            if (!retired && ChaosWoundOwnerMatches(&v, &o, slot)) {
                owners[slot].rank = -1;
                continue;
            }
            /* A row swap can hide a second owner. Restore only the same retired row. */
            if (!retired || !ChaosWoundStillCurrent(gbase, &v) ||
                !ChaosWoundOwners(&v, owners, &digest) ||
                !ChaosWoundConfirmOrphan(&v, owners, slot, digest) ||
                !ChaosWoundCellCurrent(gbase, &v, slot, slots[slot])) {
                if (ChaosWoundCellCurrent(gbase, &v, slot, slots[slot]) &&
                    ChaosWoundOwnerMatches(&v, &o, CHAOS_WOUND_SENTINEL))
                    ChaosWoundWriteChecked(addr, slot);
                return -1;
            }
        } else if (!ChaosWoundConfirmOrphan(&v, owners, slot, digest) ||
                   !ChaosWoundCellCurrent(gbase, &v, slot, slots[slot])) return -1;

        int released = !stopped && g_phase == PHASE_ACTIVE &&
                       ChaosWoundCallFree(gbase, v.pool, slot, v.bucket);
        if (!ChaosWoundStillCurrent(gbase, &v)) return -1;
        if (!released) {
            /* A failed free can reenter the allocator. Check ownership again. */
            if (!ChaosWoundOwners(&v, owners, &digest) ||
                !ChaosWoundConfirmOrphan(&v, owners, slot, digest) ||
                !ChaosWoundCellCurrent(gbase, &v, slot, slots[slot]) ||
                !ChaosWoundWriteChecked(v.self_entry, slot)) return -1;
            action = 4;
        } else if (action == 3 && o.eid && o.eid != v.invalid) {
            uint32_t idx;
            if (ChaosWoundLookupIndex(v.mgr, o.eid, v.invalid, &idx) && idx == o.index &&
                ChaosWoundOwnerMatches(&v, &o, CHAOS_WOUND_SENTINEL)) {
                ChaosWoundCallClear(gbase, mgr_ptr, o.eid);
                if (!ChaosWoundStillCurrent(gbase, &v) ||
                    !ChaosWoundSlotIsFree(gbase, v.pool, slot, v.bucket)) return -1;
            }
        }
        volatile LONG* counter = action == 1 ? &g_wound_pool_guard.orphans_reclaimed :
                                 action == 2 ? &g_wound_pool_guard.zombies_reclaimed :
                                 action == 3 ? &g_wound_pool_guard.oldest_evicted :
                                               &g_wound_pool_guard.emergency_reclaimed;
        InterlockedIncrement(counter);
        InterlockedIncrement(&g_wound_pool_guard.total_rescues);
        scan->freed = slot;
        return action;
    }
}

/* Other rows may be unreadable. Use them only to prefer a culled or older unit. */
static int ChaosWoundShareOccupiedSlot(uintptr_t gbase, uintptr_t mgr, uint32_t id)
{
    int writes = 0;
    for (int check = 0; check < 3 && writes < 2; ++check) {
        ChaosWoundView v;
        uint16_t slots[CHAOS_WOUND_MAX_POOL_CAP];
        int full = ChaosWoundReadCapacity(gbase, mgr, id, &v, slots);
        if (!full) return 0;
        if (full < 0) continue;

        ChaosWoundOwner owners[CHAOS_WOUND_MAX_POOL_CAP];
        uint64_t digest;
        uint16_t slot = CHAOS_WOUND_SENTINEL;
        if (ChaosWoundOwners(&v, owners, &digest))
            slot = ChaosWoundPickSlot(owners, slots, v.cap);
        if (slot == CHAOS_WOUND_SENTINEL) slot = 0;

        /* Recheck capacity and the selected cell. Other rows can move. */
        uint16_t tag = slots[slot];
        if (!ChaosWoundSelfCurrent(gbase, &v)) continue;
        full = ChaosWoundReadBucket(&v, slots);
        if (!full) return 0;
        /* Retry a changed tag once. Sharing only needs the cell to stay occupied. */
        if (full < 0 || (check == 0 && slots[slot] != tag)) continue;
        ++writes;
        if (ChaosWoundWriteChecked(v.self_entry, slot)) return CHAOS_WOUND_EXHAUSTED;
    }
    return -1;
}

static uint64_t __fastcall ChaosHookWoundDecalAlloc(void* mgr, uint32_t entity_id)
{
    ChaosWoundAllocFn orig = ChaosLoadOrigWoundAlloc();
    if (!orig) return 0ULL;
    /* Retired packages can drain during combat. Only allocator lifetime matters here. */
    if (!mgr || !g_wound_pool_guard.cs_init) return 0ULL;

    EnterCriticalSection(&g_wound_pool_guard.cs);
    ChaosWoundScan scan;
    uintptr_t gbase = g_wound_pool_guard.cached_gbase ? g_wound_pool_guard.cached_gbase : GameBase(NULL);
    /* Retry a refused retirement once within the eight-scan limit. */
    int action = -1, exhausted = 0;
    for (int attempt = 0; attempt < 8 && action < 0 && exhausted < 2; ++attempt) {
        action = ChaosWoundEnsureFreeSlot(gbase, mgr, entity_id, &scan);
        if (action == CHAOS_WOUND_EXHAUSTED) ++exhausted;
    }
    if (action < 0) action = ChaosWoundShareOccupiedSlot(gbase, (uintptr_t)mgr, entity_id);
    uint64_t rc = action >= 0 && action != 4 ? orig(mgr, entity_id) : 0ULL;
    LeaveCriticalSection(&g_wound_pool_guard.cs);

    if (action > 0 && hf && hf->log && self) {
        LONG total = InterlockedCompareExchange(&g_wound_pool_guard.total_rescues, 0L, 0L);
        if (total <= 16L || (total & (total - 1L)) == 0L) {
            static const char* const kActions[] = {
                "none", "orphan_reclaim", "zombie_reclaim", "oldest_evict", "exclusive_transfer"
            };
            hf->log(self,
                    "CHAOS_WOUND_POOL_GUARD: bucket=%u cap=%u action=%s slot=%u orphans=%ld zombies=%ld evicted=%ld emergency=%ld total=%ld",
                    scan.view.bucket, scan.view.cap, (action >= 0 && action <= 4) ? kActions[action] : "unknown",
                    (unsigned)scan.freed,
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

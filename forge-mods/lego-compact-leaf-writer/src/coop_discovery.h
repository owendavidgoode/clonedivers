/* Dynamic multi-actor co-op target discovery, differential UnitManager reverse-join,
 * negative cache, PlayerManager 0..4 correlation, ABA rebinding, and 1E7CD0 handle retire.
 * All state lives in static BSS and is serialized by writer.metadata SRWLock. */
#ifndef COOP_DISCOVERY_H
#define COOP_DISCOVERY_H

#include <float.h>
#include <math.h>

#define COOP_GARMENT_CACHE_LIMIT 256u
#define COOP_NEG_CACHE_LIMIT 2048u
#define COOP_BULK_CHUNK 4096u
#define COOP_SCAN_SLICE_LIMIT 4096u
#define COOP_NEW_UNIT_PROBE_BUDGET 96u
#define COOP_P19_STUD_BLASTER_RESOURCE 0x3575AABC5F1F9326ULL
#define COOP_P19_CHILD_NODES 35u
#define COOP_P19_BOSS_NODE 6u
#define COOP_P19_MESH_LIMIT 16u
#define COOP_P19_UNIT_LIMIT 16u
#define COOP_P19_SLOT_LIMIT 144u
#define COOP_FAST_HT_SIZE 1024u
#define COOP_FAST_HT_MASK (COOP_FAST_HT_SIZE - 1u)
#define COOP_FAST_SLOT_UNADMITTED_GARMENT COOP_MAX_TARGETS
#define COOP_FAST_SLOT_P19_BASE (COOP_MAX_TARGETS + 1u)
#define COOP_FAST_SLOT_UNADMITTED_P19 (COOP_FAST_SLOT_P19_BASE + COOP_P19_SLOT_LIMIT)
#define COOP_FAST_HANDLE_CAP (COOP_GARMENT_CACHE_LIMIT + COOP_MAX_TARGETS + COOP_P19_UNIT_LIMIT + COOP_P19_SLOT_LIMIT)
#define COOP_FAST_RETIRE_CAP (COOP_GARMENT_CACHE_LIMIT + (COOP_MAX_TARGETS + COOP_P19_SLOT_LIMIT) * 3u + COOP_P19_UNIT_LIMIT)
#define COOP_FAST_MESH_CAP (COOP_MAX_TARGETS + COOP_P19_SLOT_LIMIT)
#define COOP_HANDLE_PROBE_WINDOW_MS 500ull

typedef struct CoopGarmentUnit {
    uint32_t index;
    uint32_t target_kind;
    uint32_t app_graph_handle;
    uint8_t generation;
    uint8_t meshes_resolved;
    uintptr_t unit;
    uintptr_t association;
    uint64_t resource;
    uint64_t discovered_ms;
    uintptr_t lod_meshes[4];
} CoopGarmentUnit;

typedef struct CoopSlotCache {
    uint32_t admit_epoch;
    int valid;
    uintptr_t parent_normal_graph;
    uintptr_t handles_base;
    uint32_t handles_mask;
    uint32_t child_nodes;
    uint32_t mesh_node;
    uint32_t groups;
    uint32_t output_count;
    uintptr_t skin;
    uintptr_t bind;
    uintptr_t sub;
    uintptr_t pool_base;
    uintptr_t map;
    lp_group group[LP_GROUPS];
} CoopSlotCache;
static volatile LONG mirrorReasons, mirrorLastMm, mirrorLods;
#define MIRROR_REJECT(n) (InterlockedOr(&mirrorReasons,1L<<(n)),0)
#include "mixed_fit.h"
#undef MIRROR_REJECT
_Static_assert(HF_STATE_PREPARE_SHIP==5 && HF_STATE_SHIP==3,"SDK state values changed");
static volatile LONG64 mixedCold, mixedUnpaired, mixedPreview, mixedDenied, mixedEligible;

typedef struct CoopNegEntry {
    uintptr_t mesh;
    uintptr_t cache;
    uintptr_t skin;
    uintptr_t world;
    uint32_t handle;
    uint32_t epoch;
} CoopNegEntry;

#define COOP_POSE_CACHE_SIZE 32u
#define COOP_POSE_CACHE_MASK (COOP_POSE_CACHE_SIZE - 1u)
typedef struct CoopParentPoseEntry {
    SRWLOCK lock;
    int valid;
    uintptr_t parent_graph;
    uintptr_t arr_ptr;
    cm_render48 parent_in[IV_PARENT_NODES];
    cm_render48 source_packed[CM_SOURCE];
} __attribute__((aligned(64))) CoopParentPoseEntry;

typedef struct CoopP19Unit {
    uint32_t index;
    uint32_t app_graph_handle;
    uint8_t generation;
    uint8_t meshes_resolved;
    uint16_t resolved_count;
    uintptr_t unit;
    uintptr_t association;
    uintptr_t parent_unit;
    uint32_t parent_index;
    uint8_t parent_gen;
    uint8_t claw_gen;
    uint32_t claw_index;
    uintptr_t claw_unit;
    uint64_t discovered_ms;
    uintptr_t lod_meshes[COOP_P19_MESH_LIMIT];
} CoopP19Unit;

typedef struct CoopP19Slot {
    int active;
    uint32_t admit_epoch;
    uintptr_t mesh;
    uintptr_t world;
    uintptr_t descriptor;
    uint32_t render_handle;
    uint32_t child_graph_handle;
    uint32_t parent_graph_handle;
    uintptr_t expected_assoc;
    uintptr_t normal_graph;
    uintptr_t parent_normal_graph;
    uintptr_t handles_base;
    uint32_t handles_mask;
    uintptr_t child_unit;
    uint32_t child_index;
    uint8_t child_gen;
    uint8_t parent_gen;
    uint8_t claw_gen;
    uint8_t nbones;
    uintptr_t parent_unit;
    uint32_t parent_index;
    uintptr_t claw_unit;
    uint32_t claw_index;
    uintptr_t topology_ptr;
    coop_actor_kind actor_kind;
    uint32_t mesh_node;
    uint32_t groups;
    uint32_t output_count;
    uintptr_t skin;
    uintptr_t bind;
    uintptr_t sub;
    uintptr_t map;
    uint32_t mapped_bones[LP_BONES];
    lp_group group[LP_GROUPS];
} CoopP19Slot;

/* Note: coopPoseCache is not keyed on s->rig because s->rig is process-constant (initialized once in hellforge_mod_init). */
static coop_registry coopReg;
static CoopSlotCache coopSlotCache[COOP_MAX_TARGETS];
static CoopParentPoseEntry coopPoseCache[COOP_POSE_CACHE_SIZE];
static CoopP19Unit coopP19Units[COOP_P19_UNIT_LIMIT];
static uint32_t coopP19UnitCount;
static CoopP19Slot coopP19Slots[COOP_P19_SLOT_LIMIT];
static uint32_t coopP19NextEpoch = 1u;
static void InvocationClearFailures(void);
static Manager coopLastMgr;
static uintptr_t coopRawSlots[COOP_UNIT_CAPACITY_LIMIT], coopScannedSlots[COOP_UNIT_CAPACITY_LIMIT];
static uint8_t coopRawGens[COOP_UNIT_CAPACITY_LIMIT], coopScannedGens[COOP_UNIT_CAPACITY_LIMIT];
static CoopGarmentUnit coopGarments[COOP_GARMENT_CACHE_LIMIT];
static uint32_t coopGarmentCount;

static void coop_reopen_garment_probe(uintptr_t child_unit, uint32_t child_gen) {
    if (!child_unit) return;
    uint64_t nowMs = GetTickCount64();
    for (uint32_t g = 0; g < coopGarmentCount; g++) {
        if (coopGarments[g].unit == child_unit && coopGarments[g].generation == (uint8_t)child_gen) {
            coopGarments[g].discovered_ms = nowMs;
            coopGarments[g].meshes_resolved = 0u;
            memset(coopGarments[g].lod_meshes, 0, sizeof coopGarments[g].lod_meshes);
        }
    }
}

static void coop_reopen_p19_probe(uintptr_t child_unit, uint8_t child_gen) {
    if (!child_unit) return;
    uint64_t nowMs = GetTickCount64();
    for (uint32_t g = 0; g < coopP19UnitCount; g++) {
        if (coopP19Units[g].unit == child_unit && coopP19Units[g].generation == child_gen) {
            coopP19Units[g].discovered_ms = nowMs;
            coopP19Units[g].meshes_resolved = 0u;
            coopP19Units[g].resolved_count = 0u;
            memset(coopP19Units[g].lod_meshes, 0, sizeof coopP19Units[g].lod_meshes);
        }
    }
}
static CoopNegEntry coopNegCache[COOP_NEG_CACHE_LIMIT];
static uint32_t coopNegEpoch = 1u;
static uint32_t coopScanCursor;
static int coopScanComplete, coopSweepFailed;
static CoopRoster coopCachedRoster;
static uint64_t coopLastPeers[COOP_MAX_PLAYERS];
static uint32_t coopLastNetworks[COOP_MAX_PLAYERS], coopLastLifes[COOP_MAX_PLAYERS];
static uint32_t coopLastPlayerCount;
static uint64_t coopLastLocalPeer;
static int coopHasRosterSnapshot;
#include "local_scope.h"
static mixed_scope bfmScope;
static volatile LONG mirrorGate;
static volatile LONG64 mirrorTick, mirrorAccepted;
/* Caller holds writer.metadata. No render-thread SDK queries. */
static int mixed_current(unsigned idx, mixed_pair* out) {
    if(!mixed_in_scope(&bfmScope,&coopReg,idx,GetTickCount64()))return 0;
    if(coopReg.targets[idx].actor_kind!=COOP_ACTOR_PREVIEW_OR_CORPSE)
        return mixed_match(&coopReg,coopSlotCache,idx,out);
    if(InterlockedCompareExchange(&mirrorGate,0,0)!=MIRROR_OPEN) return 0;
    if(!coopHasRosterSnapshot ||
       coopCachedRoster.raw_count!=1 || coopLastPlayerCount!=1 ||
       !coopCachedRoster.count || GetTickCount64()-(uint64_t)InterlockedCompareExchange64(&mirrorTick,0,0)>125u){
        InterlockedOr(&mirrorReasons,1L<<20);
        return 0;
    }
    int accepted=mixed_match_in(&coopReg,coopSlotCache,idx,out,(preview_context){HF_STATE_SHIP,coopLastPlayerCount,1,1});
    if(!accepted) InterlockedOr(&mirrorReasons,1L<<21);
    return accepted;
}

/* Lock-free seqlock O(1) hash fast filter on its own 64-byte cache line.
 * In steady state (need_handle_probe == 0), 99.95%+ non-LEGO 512B80 calls reject in ~3ns
 * with ZERO hf->read() calls, ZERO locks, and ZERO shared atomic writes. */
typedef struct CoopFastFilter {
    volatile uint32_t seq; /* even = stable, odd = updating */
    uint32_t handle_count;
    uint32_t retire_handle_count;
    uint32_t mesh_count;
    uint32_t need_handle_probe;
    uintptr_t mesh_ht[COOP_FAST_HT_SIZE];
    uint16_t mesh_ht_slot[COOP_FAST_HT_SIZE];
    uint32_t handle_ht[COOP_FAST_HT_SIZE];
    uint32_t handles[COOP_FAST_HANDLE_CAP];
    uint32_t retire_handles[COOP_FAST_RETIRE_CAP];
    uintptr_t meshes[COOP_FAST_MESH_CAP];
} __attribute__((aligned(64))) CoopFastFilter;
static CoopFastFilter coopFast;

static uint32_t coop_hash_ptr(uintptr_t v) {
    uint64_t x = (uint64_t)v;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    return (uint32_t)(x & COOP_FAST_HT_MASK);
}

static uint32_t coop_hash_u32(uint32_t v) {
    uint32_t x = v * 0x9E3779B1u;
    x ^= x >> 16;
    return x & COOP_FAST_HT_MASK;
}

static void coop_fast_add_u32(uint32_t *arr, uint32_t *count, uint32_t cap, uint32_t val) {
    if (!val || val == 0xFFFFFFu) return;
    for (uint32_t i = 0; i < *count; i++) {
        if (arr[i] == val) return;
    }
    if (*count < cap) arr[(*count)++] = val;
}

static void coop_fast_publish(void) {
    /* Caller holds writer.metadata exclusive lock (or single-threaded init). */
    uint32_t s = __atomic_load_n(&coopFast.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&coopFast.seq, s + 1u, __ATOMIC_RELEASE); /* odd: writer in progress */
    __atomic_thread_fence(__ATOMIC_RELEASE);
    uint32_t hc = 0u, rhc = 0u, mc = 0u;
    const uint32_t hcap = COOP_FAST_HANDLE_CAP;
    const uint32_t rcap = COOP_FAST_RETIRE_CAP;
    memset(coopFast.mesh_ht, 0, sizeof coopFast.mesh_ht);
    memset(coopFast.mesh_ht_slot, 0, sizeof coopFast.mesh_ht_slot);
    memset(coopFast.handle_ht, 0, sizeof coopFast.handle_ht);
    for (uint32_t i = 0; i < coopGarmentCount; i++) {
        coop_fast_add_u32(coopFast.handles, &hc, hcap, coopGarments[i].app_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, coopGarments[i].app_graph_handle);
    }
    for (uint32_t i = 0; i < coopP19UnitCount; i++) {
        coop_fast_add_u32(coopFast.handles, &hc, hcap, coopP19Units[i].app_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, coopP19Units[i].app_graph_handle);
    }
    for (uint32_t i = 0; i < COOP_MAX_TARGETS; i++) {
        const coop_target_slot *ts = &coopReg.targets[i];
        if (!ts->active) continue;
        coop_fast_add_u32(coopFast.handles, &hc, hcap, ts->child_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ts->child_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ts->parent_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ts->render_handle);
        if (mc < COOP_FAST_MESH_CAP && ts->mesh) {
            coopFast.meshes[mc++] = ts->mesh;
            uint32_t idx = coop_hash_ptr(ts->mesh);
            for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                uint32_t slot = (idx + p) & COOP_FAST_HT_MASK;
                if (!coopFast.mesh_ht[slot] || coopFast.mesh_ht[slot] == ts->mesh) {
                    coopFast.mesh_ht[slot] = ts->mesh;
                    coopFast.mesh_ht_slot[slot] = (uint16_t)i;
                    break;
                }
            }
        }
    }
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        const CoopP19Slot *ps = &coopP19Slots[i];
        if (!ps->active) continue;
        coop_fast_add_u32(coopFast.handles, &hc, hcap, ps->child_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ps->child_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ps->parent_graph_handle);
        coop_fast_add_u32(coopFast.retire_handles, &rhc, rcap, ps->render_handle);
        if (mc < COOP_FAST_MESH_CAP && ps->mesh) {
            coopFast.meshes[mc++] = ps->mesh;
            uint32_t idx = coop_hash_ptr(ps->mesh);
            for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                uint32_t slot = (idx + p) & COOP_FAST_HT_MASK;
                if (!coopFast.mesh_ht[slot] || coopFast.mesh_ht[slot] == ps->mesh) {
                    coopFast.mesh_ht[slot] = ps->mesh;
                    coopFast.mesh_ht_slot[slot] = (uint16_t)(COOP_FAST_SLOT_P19_BASE + i);
                    break;
                }
            }
        }
    }
    int preMeshOverflow = 0;
    for (uint32_t g = 0; g < coopGarmentCount; g++) {
        const CoopGarmentUnit *gu = &coopGarments[g];
        if (!gu->meshes_resolved) continue;
        for (uint32_t k = 0; k < 4u; k++) {
            uintptr_t mobj = gu->lod_meshes[k];
            if (!mobj) continue;
            int exists = 0;
            uint32_t idx = coop_hash_ptr(mobj);
            for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                uint32_t slot = (idx + p) & COOP_FAST_HT_MASK;
                if (!coopFast.mesh_ht[slot]) {
                    if (mc < COOP_FAST_MESH_CAP) {
                        coopFast.meshes[mc++] = mobj;
                        coopFast.mesh_ht[slot] = mobj;
                        coopFast.mesh_ht_slot[slot] = (uint16_t)COOP_FAST_SLOT_UNADMITTED_GARMENT;
                    } else {
                        preMeshOverflow = 1;
                    }
                    exists = 1;
                    break;
                }
                if (coopFast.mesh_ht[slot] == mobj) {
                    exists = 1;
                    break;
                }
            }
            if (!exists) preMeshOverflow = 1;
        }
    }
    for (uint32_t g = 0; g < coopP19UnitCount; g++) {
        const CoopP19Unit *pu = &coopP19Units[g];
        if (!pu->meshes_resolved) continue;
        for (uint32_t k = 0; k < pu->resolved_count && k < COOP_P19_MESH_LIMIT; k++) {
            uintptr_t mobj = pu->lod_meshes[k];
            if (!mobj) continue;
            int exists = 0;
            uint32_t idx = coop_hash_ptr(mobj);
            for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                uint32_t slot = (idx + p) & COOP_FAST_HT_MASK;
                if (!coopFast.mesh_ht[slot]) {
                    if (mc < COOP_FAST_MESH_CAP) {
                        coopFast.meshes[mc++] = mobj;
                        coopFast.mesh_ht[slot] = mobj;
                        coopFast.mesh_ht_slot[slot] = (uint16_t)COOP_FAST_SLOT_UNADMITTED_P19;
                    } else {
                        preMeshOverflow = 1;
                    }
                    exists = 1;
                    break;
                }
                if (coopFast.mesh_ht[slot] == mobj) {
                    exists = 1;
                    break;
                }
            }
            if (!exists) preMeshOverflow = 1;
        }
    }
    for (uint32_t i = 0; i < hc; i++) {
        uint32_t h = coopFast.handles[i];
        uint32_t idx = coop_hash_u32(h);
        for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
            uint32_t slot = (idx + p) & COOP_FAST_HT_MASK;
            if (!coopFast.handle_ht[slot] || coopFast.handle_ht[slot] == h) {
                coopFast.handle_ht[slot] = h;
                break;
            }
        }
    }
    /* need_handle_probe:
     *   2 = immediate full handle probe (garment/prop <5s old whose LOD MeshObjects are not yet resolved)
     *   1 = 1-in-64 TLS-sampled probe (garment/prop >5s old whose LOD MeshObjects are still unresolved or overflowed)
     *   0 = zero hf->read() steady state (all live garments/props have their LOD MeshObjects pre-published in mesh_ht) */
    uint64_t nowMs = GetTickCount64();
    uint32_t needProbe = 0u;
    for (uint32_t g = 0; g < coopGarmentCount; g++) {
        if (!coopGarments[g].meshes_resolved || preMeshOverflow) {
            uint64_t windowMs = (mc > 0u) ? 250ull : COOP_HANDLE_PROBE_WINDOW_MS;
            if ((nowMs - coopGarments[g].discovered_ms) < windowMs) {
                needProbe = 2u;
                break;
            }
            if (needProbe < 1u) needProbe = 1u;
        }
    }
    for (uint32_t g = 0; needProbe < 2u && g < coopP19UnitCount; g++) {
        if (!coopP19Units[g].meshes_resolved || preMeshOverflow) {
            uint64_t windowMs = (mc > 0u) ? 250ull : COOP_HANDLE_PROBE_WINDOW_MS;
            if ((nowMs - coopP19Units[g].discovered_ms) < windowMs) {
                needProbe = 2u;
                break;
            }
            if (needProbe < 1u) needProbe = 1u;
        }
    }
    __atomic_store_n(&coopFast.handle_count, hc, __ATOMIC_RELAXED);
    __atomic_store_n(&coopFast.retire_handle_count, rhc, __ATOMIC_RELAXED);
    __atomic_store_n(&coopFast.mesh_count, mc, __ATOMIC_RELAXED);
    __atomic_store_n(&coopFast.need_handle_probe, needProbe, __ATOMIC_RELAXED);
    __atomic_store_n(&coopFast.seq, s + 2u, __ATOMIC_RELEASE); /* even: consistent snapshot published */
}

static int coop_fast_may_match_skin(uintptr_t mesh, int sampled) {
    const uint32_t hcap = COOP_FAST_HANDLE_CAP;
    for (unsigned attempt = 0; attempt < 4u; attempt++) {
        uint32_t seq1 = __atomic_load_n(&coopFast.seq, __ATOMIC_ACQUIRE);
        if (seq1 & 1u) return 1; /* Writer updating; fall through to locked path. */
        uint32_t hc = __atomic_load_n(&coopFast.handle_count, __ATOMIC_RELAXED);
        uint32_t mc = __atomic_load_n(&coopFast.mesh_count, __ATOMIC_RELAXED);
        uint32_t probe = __atomic_load_n(&coopFast.need_handle_probe, __ATOMIC_RELAXED);
        if (hc > hcap || mc > COOP_FAST_MESH_CAP) continue;
        if (hc == 0u && mc == 0u) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (__atomic_load_n(&coopFast.seq, __ATOMIC_RELAXED) == seq1) return 0;
            continue;
        }
        int matched = 0;
        if (mc > 0u) {
            uint32_t idx = coop_hash_ptr(mesh);
            for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                uintptr_t entry = __atomic_load_n(&coopFast.mesh_ht[(idx + p) & COOP_FAST_HT_MASK], __ATOMIC_RELAXED);
                if (!entry) break;
                if (entry == mesh) { matched = 1; break; }
            }
        }
        if (!matched && probe && hc > 0u) {
            int doProbe = (!sampled || probe >= 2u);
            if (!doProbe) {
                static _Thread_local uint32_t tls_late_probe;
                doProbe = ((++tls_late_probe & 63u) == 0u);
            }
            if (doProbe) {
                DWORD savedErr = GetLastError();
                uint32_t m_handle = 0u;
                int rdErr = (!hf || !hf->read || hf->read(mesh + 0x34u, &m_handle, 4u) != 0);
                SetLastError(savedErr);
                if (rdErr) return 1;
                if (m_handle && m_handle != 0xFFFFFFu) {
                    uint32_t idx = coop_hash_u32(m_handle);
                    for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
                        uint32_t entry = __atomic_load_n(&coopFast.handle_ht[(idx + p) & COOP_FAST_HT_MASK], __ATOMIC_RELAXED);
                        if (!entry) break;
                        if (entry == m_handle) { matched = 1; break; }
                    }
                }
            }
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&coopFast.seq, __ATOMIC_RELAXED) == seq1) return matched;
    }
    return 1;
}

static int coop_fast_may_match_retire(uint32_t handle) {
    if (!handle || handle == 0xFFFFFFu) return 0;
    const uint32_t rcap = COOP_FAST_RETIRE_CAP;
    for (unsigned attempt = 0; attempt < 4u; attempt++) {
        uint32_t seq1 = __atomic_load_n(&coopFast.seq, __ATOMIC_ACQUIRE);
        if (seq1 & 1u) return 1;
        uint32_t rhc = __atomic_load_n(&coopFast.retire_handle_count, __ATOMIC_RELAXED);
        if (rhc > rcap) continue;
        if (rhc == 0u) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (__atomic_load_n(&coopFast.seq, __ATOMIC_RELAXED) == seq1) return 0;
            continue;
        }
        int matched = 0;
        for (uint32_t i = 0; i < rhc; i++) {
            if (__atomic_load_n(&coopFast.retire_handles[i], __ATOMIC_RELAXED) == handle) { matched = 1; break; }
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&coopFast.seq, __ATOMIC_RELAXED) == seq1) return matched;
    }
    return 1;
}

static void coop_neg_advance_epoch(void) {
    if (++coopNegEpoch == 0u) coopNegEpoch = 1u;
}

static void coop_discovery_init(void) {
    memset(&coopLastMgr, 0, sizeof coopLastMgr);
    memset(coopScannedSlots, 0, sizeof coopScannedSlots);
    memset(coopScannedGens, 0, sizeof coopScannedGens);
    memset(coopSlotCache, 0, sizeof coopSlotCache);
    memset(coopP19Units, 0, sizeof coopP19Units);
    coopP19UnitCount = 0u;
    memset(coopP19Slots, 0, sizeof coopP19Slots);
    coopP19NextEpoch = 1u;
    coopGarmentCount = 0u;
    memset(coopNegCache, 0, sizeof coopNegCache);
    coopNegEpoch = 1u;
    coopScanCursor = 0u;
    coopSweepFailed = 0;
    coopScanComplete = 0;
    memset(&coopCachedRoster, 0, sizeof coopCachedRoster);
    memset(coopLastPeers, 0, sizeof coopLastPeers);
    memset(coopLastNetworks, 0, sizeof coopLastNetworks);
    memset(coopLastLifes, 0, sizeof coopLastLifes);
    coopLastPlayerCount = 0u;
    coopLastLocalPeer = 0u;
    coopHasRosterSnapshot = 0;
    bfmScope.observed_ms=0;
    memset(&coopFast, 0, sizeof coopFast);
    memset(coopPoseCache, 0, sizeof coopPoseCache);
    for (uint32_t i = 0; i < COOP_POSE_CACHE_SIZE; i++) {
        InitializeSRWLock(&coopPoseCache[i].lock);
    }
}

static uint32_t coop_hash_neg(uintptr_t mesh, uint32_t handle, uintptr_t cache, uintptr_t skin) {
    uint64_t x = (uint64_t)mesh ^ ((uint64_t)handle * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)cache >> 4) ^ ((uint64_t)skin >> 4);
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33;
    return (uint32_t)(x & (COOP_NEG_CACHE_LIMIT - 1u));
}

static int coop_neg_find(uintptr_t mesh, uint32_t handle, uintptr_t cache, uintptr_t skin, uintptr_t world) {
    uint32_t base = coop_hash_neg(mesh, handle, cache, skin);
    for (uint32_t probe = 0; probe < 4u; probe++) {
        const CoopNegEntry *e = &coopNegCache[(base + probe) & (COOP_NEG_CACHE_LIMIT - 1u)];
        if (e->epoch == coopNegEpoch && e->mesh == mesh && e->handle == handle &&
            e->cache == cache && e->skin == skin && e->world == world)
            return 1;
    }
    return 0;
}

static void coop_neg_insert(uintptr_t mesh, uint32_t handle, uintptr_t cache, uintptr_t skin, uintptr_t world) {
    uint32_t base = coop_hash_neg(mesh, handle, cache, skin);
    uint32_t pick = base;
    for (uint32_t probe = 0; probe < 4u; probe++) {
        uint32_t idx = (base + probe) & (COOP_NEG_CACHE_LIMIT - 1u);
        CoopNegEntry *e = &coopNegCache[idx];
        if (e->epoch != coopNegEpoch || (e->mesh == mesh && e->handle == handle)) { pick = idx; break; }
    }
    coopNegCache[pick] = (CoopNegEntry){mesh, cache, skin, world, handle, coopNegEpoch};
}

static void coop_neg_invalidate_handle(uintptr_t world, uint32_t handle) {
    if (!handle || handle == 0xFFFFFFu) return;
    for (uint32_t i = 0; i < COOP_NEG_CACHE_LIMIT; i++) {
        CoopNegEntry *e = &coopNegCache[i];
        if (e->epoch != coopNegEpoch) continue;
        if (e->handle == handle && (!world || !e->world || e->world == world))
            e->epoch = 0u;
    }
}

static void coop_neg_clear_all(void) {
    memset(coopNegCache, 0, sizeof coopNegCache);
    coop_neg_advance_epoch();
}

static int coop_read_chunks(uintptr_t at, void *out, size_t total) {
    if (!Span(at, total)) return 0;
    unsigned char *dst = (unsigned char *)out;
    size_t off = 0;
    while (off < total) {
        size_t chunk = total - off;
        if (chunk > COOP_BULK_CHUNK) chunk = COOP_BULK_CHUNK;
        if (!Read(at + off, dst + off, chunk)) return 0;
        off += chunk;
    }
    return 1;
}

static void coop_remove_garment_index(uint32_t unit_index) {
    for (uint32_t i = 0; i < coopGarmentCount;) {
        if (coopGarments[i].index == unit_index)
            coopGarments[i] = coopGarments[--coopGarmentCount];
        else
            i++;
    }
}

static int coop_upsert_garment(uint32_t idx, uint32_t tk, uint32_t graphHandle,
                               uint8_t gen, uintptr_t u, uintptr_t assoc, uint64_t resId) {
    uint64_t nowMs = GetTickCount64();
    for (uint32_t i = 0; i < coopGarmentCount; i++) {
        CoopGarmentUnit *gu = &coopGarments[i];
        if (gu->index == idx) {
            if (gu->target_kind == tk && gu->app_graph_handle == graphHandle &&
                gu->generation == gen && gu->unit == u &&
                gu->association == assoc && gu->resource == resId) {
                return 0;
            }
            *gu = (CoopGarmentUnit){idx, tk, graphHandle, gen, 0u, u, assoc, resId, nowMs, {0}};
            return 1;
        }
    }
    if (coopGarmentCount < COOP_GARMENT_CACHE_LIMIT) {
        coopGarments[coopGarmentCount++] = (CoopGarmentUnit){idx, tk, graphHandle, gen, 0u, u, assoc, resId, nowMs, {0}};
        return 1;
    }
    return 0;
}

static int coop_resolve_garment_meshes(const Manager *m, CoopGarmentUnit *gu) {
    if (!m || !gu || gu->meshes_resolved) return 0;
    UnitMeta child;
    RenderMeta rmeta;
    memset(&child, 0, sizeof child);
    if (!MetaRead(m, gu->index, &child, NODE_LIMIT) ||
        child.id.unit != gu->unit || child.id.generation != gu->generation ||
        child.id.resource != gu->resource || !RenderRead(&child, &rmeta) ||
        rmeta.graphHandle != gu->app_graph_handle) {
        return 0;
    }
    uintptr_t found[4] = {0};
    uint32_t expected = 0u, got = 0u;
    for (uint32_t ord = 1u; ord <= 4u; ord++) {
        if (!lp_asset_find(gu->resource, ord)) continue;
        expected++;
        if (ord < rmeta.meshes && rmeta.mesh[ord].registered && rmeta.mesh[ord].resolved.object) {
            found[ord - 1u] = rmeta.mesh[ord].resolved.object;
            got++;
        }
    }
    if (expected > 0u && got == expected) {
        memcpy(gu->lod_meshes, found, sizeof found);
        gu->meshes_resolved = 1u;
        return 1;
    }
    return 0;
}

static void coop_p19_sync_actor_kinds(void);

static void coop_prune_garments_if_full(const Manager *m) {
    if (coopGarmentCount < COOP_GARMENT_CACHE_LIMIT || !m) return;
    for (uint32_t i = 0; i < coopGarmentCount;) {
        Identity cid;
        const CoopGarmentUnit *gu = &coopGarments[i];
        if (IdentityRead(m, gu->index, &cid) != 0 || cid.unit != gu->unit || cid.generation != gu->generation) {
            coopGarments[i] = coopGarments[--coopGarmentCount];
        } else {
            i++;
        }
    }
}

/* Uses only roster facts already read by the registry. Never refresh a mixed
 * scope from partially resolved or mismatched rows. Caller owns metadata. */
static void bfm_observe_count(uint32_t count) {
    mixed_observe(&bfmScope,count);
    if(bfmScope.saw_company)InterlockedExchange(&mirrorGate,MIRROR_SEALED);
}
static void bfm_confirm_sample(int complete) {
    bfm_observe_count(coopCachedRoster.raw_count);
    mixed_sample(&bfmScope,&coopReg,coopLastPlayerCount,coopLastLocalPeer,
        coopLastPeers,coopLastNetworks,coopLastLifes,
        complete && coopHasRosterSnapshot &&
        coopLastPlayerCount==coopCachedRoster.raw_count &&
        coopLastLocalPeer==coopCachedRoster.local_peer &&
        coopReg.player_count==coopCachedRoster.count,GetTickCount64());
}
static void coop_sync_roster_if_changed(const Manager *m, int force) {
    bfmScope.observed_ms=0;
    uintptr_t players = 0, context = 0;
    uint32_t rawCount = 0;
    uint64_t localPeer = 0;
    if (!Span(gameModule, 0x347CEF8)) { coop_sync_players(&coopReg, NULL, 0); return; }
    if (!Read(gameModule + 0x3326468, &players, 8) || !Address(players) || !Span(players, 0x428) ||
        !Read(players + 0x84, &rawCount, 4) || rawCount > COOP_MAX_PLAYERS) {
        coop_sync_players(&coopReg, NULL, 0);
        coopHasRosterSnapshot = 0;
        return;
    }
    bfm_observe_count(rawCount);
    int complete=1;
    if (Read(gameModule + 0x347CEF0, &context, 8) && Address(context) && Span(context, 0xB3A0)) {
        if(!Read(context + 0xB398, &localPeer, 8))complete=0;
    } else complete=0;
    uint64_t peers[COOP_MAX_PLAYERS] = {0};
    uint32_t nets[COOP_MAX_PLAYERS] = {0}, lifes[COOP_MAX_PLAYERS] = {0};
    for (uint32_t i = 0; i < rawCount; i++) {
        if(!Read(players + 0x2C8 + (uintptr_t)i * 0x38, &peers[i], 8))complete=0;
        if(!Read(players + 0x2E0 + (uintptr_t)i * 0x38, &lifes[i], 4))complete=0;
        if (!Read(players + 0x3A8 + (uintptr_t)i * 0x20, &nets[i], 4)) nets[i] = 0x7FFF;
    }
    int same = !force && coopHasRosterSnapshot &&
        rawCount == coopLastPlayerCount && localPeer == coopLastLocalPeer &&
        !memcmp(peers, coopLastPeers, (size_t)rawCount * sizeof(uint64_t)) &&
        !memcmp(nets, coopLastNetworks, (size_t)rawCount * sizeof(uint32_t)) &&
        !memcmp(lifes, coopLastLifes, (size_t)rawCount * sizeof(uint32_t));
    if (same) {
        /* Still check active player avatar Unit generation hasn't bumped silently or finished spawning. */
        uint32_t activeNets = 0;
        for (uint32_t i = 0; i < rawCount; i++) {
            if (nets[i] != 0x7FFF) activeNets++;
        }
        int avatarStale = (activeNets != coopReg.player_count);
        for (uint32_t i = 0; !avatarStale && i < coopReg.player_count; i++) {
            uint32_t idx = coopReg.players[i].avatar_handle & 0x3FFFFFu;
            uint8_t g = 0; uintptr_t u = 0;
            if (idx >= m->capacity || !Read(m->generations + idx, &g, 1) ||
                !Read(m->slots + (uintptr_t)idx * 8u, &u, 8) ||
                g != (uint8_t)coopReg.players[i].avatar_gen || u != coopReg.players[i].avatar_unit) {
                avatarStale = 1; break;
            }
        }
        /* With no authoritative peer, the descriptor alone can transfer
         * local ownership. Never renew a solo helmet sample from stale flags. */
        if (!avatarStale && rawCount == 1 && !localPeer && coopReg.player_count == 1 &&
            CoopSlotLocal(players, 0) != coopReg.players[0].local) avatarStale = 1;
        if (!avatarStale) { bfm_confirm_sample(complete); return; }
    }
    CoopRoster roster;
    if (CoopPlayersRead(m, &roster)) {
        coopCachedRoster = roster;
        coop_sync_players(&coopReg, roster.entries, roster.count);
        coop_p19_sync_actor_kinds();
        coopLastPlayerCount = rawCount;
        coopLastLocalPeer = localPeer;
        memcpy(coopLastPeers, peers, sizeof coopLastPeers);
        memcpy(coopLastNetworks, nets, sizeof coopLastNetworks);
        memcpy(coopLastLifes, lifes, sizeof coopLastLifes);
        coopHasRosterSnapshot = 1;
        bfm_confirm_sample(complete);
    }
}

static int coop_find_slot_ptr(const Manager *m, uintptr_t unit_ptr, uint32_t *out_idx);

static int coop_garment_has_right_claw(uint32_t target_kind) {
    const cm_garment *g = cm_garment_at(target_kind);
    if (!g || !g->aliases) return 0;
    for (uint32_t a = 0; a < g->alias_count; a++) {
        if (g->aliases[a].source == 38u) return 1;
    }
    return 0;
}

static coop_actor_kind coop_p19_classify_parent(uintptr_t parent_unit, uint32_t parent_index, uint8_t parent_gen) {
    uint32_t phandle = ((uint32_t)parent_gen << 22) | (parent_index & 0x3FFFFFu);
    for (uint32_t i = 0; i < coopReg.player_count; i++) {
        const coop_player_entry *p = &coopReg.players[i];
        if (p->avatar_unit == parent_unit &&
            (!p->avatar_handle || p->avatar_handle == phandle) &&
            p->avatar_gen == (uint32_t)parent_gen) {
            return p->local ? COOP_ACTOR_LOCAL_PLAYER : COOP_ACTOR_REMOTE_PLAYER;
        }
    }
    return COOP_ACTOR_PREVIEW_OR_CORPSE;
}

static void coop_p19_sync_actor_kinds(void) {
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        CoopP19Slot *ps = &coopP19Slots[i];
        if (!ps->active) continue;
        ps->actor_kind = coop_p19_classify_parent(ps->parent_unit, ps->parent_index, ps->parent_gen);
    }
}

static int coop_evict_p19_slots_for_unit(uintptr_t child_unit, uint32_t child_index) {
    int evicted = 0;
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        CoopP19Slot *ps = &coopP19Slots[i];
        if (!ps->active) continue;
        if ((child_unit && ps->child_unit == child_unit) ||
            (child_index != UINT32_MAX && ps->child_index == child_index)) {
            memset(ps, 0, sizeof *ps);
            evicted = 1;
        }
    }
    return evicted;
}

static int coop_remove_p19_index(uint32_t unit_index) {
    int changed = coop_evict_p19_slots_for_unit(0u, unit_index);
    for (uint32_t i = 0; i < coopP19UnitCount;) {
        if (coopP19Units[i].index == unit_index) {
            changed |= coop_evict_p19_slots_for_unit(coopP19Units[i].unit, unit_index);
            coopP19Units[i] = coopP19Units[--coopP19UnitCount];
            changed = 1;
        } else {
            i++;
        }
    }
    return changed;
}

static int coop_p19_ptr_in_list(uintptr_t u, const uintptr_t *list, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (list[i] == u) return 1;
    }
    return 0;
}

static int coop_remove_p19_for_parent(uintptr_t parent_unit, const uintptr_t *keep_units, uint32_t keep_count) {
    int changed = 0;
    for (uint32_t s = 0; s < COOP_P19_SLOT_LIMIT; s++) {
        CoopP19Slot *ps = &coopP19Slots[s];
        if (ps->active && ps->parent_unit == parent_unit && !coop_p19_ptr_in_list(ps->child_unit, keep_units, keep_count)) {
            memset(ps, 0, sizeof *ps);
            changed = 1;
        }
    }
    for (uint32_t i = 0; i < coopP19UnitCount;) {
        if (coopP19Units[i].parent_unit == parent_unit && !coop_p19_ptr_in_list(coopP19Units[i].unit, keep_units, keep_count)) {
            changed |= coop_evict_p19_slots_for_unit(coopP19Units[i].unit, coopP19Units[i].index);
            coopP19Units[i] = coopP19Units[--coopP19UnitCount];
            changed = 1;
        } else {
            i++;
        }
    }
    return changed;
}

static int coop_resolve_p19_meshes(const Manager *m, CoopP19Unit *pu) {
    if (!m || !pu || pu->meshes_resolved) return 0;
    UnitMeta child;
    memset(&child, 0, sizeof child);
    if (!MetaRead(m, pu->index, &child, NODE_LIMIT) ||
        child.id.unit != pu->unit || child.id.generation != pu->generation ||
        child.id.resource != COOP_P19_STUD_BLASTER_RESOURCE ||
        child.nodes != COOP_P19_CHILD_NODES || child.parent != pu->parent_unit) {
        return 0;
    }
    unsigned char app[16];
    RHeader rhdr;
    Resolved rgraph;
    if (!Span(pu->unit, 0xD8u) || !Read(pu->unit + 0x60u, app, sizeof app)) return 0;
    uint32_t gh = U32(app + 4u);
    uintptr_t assoc = U64(app + 8u);
    if (gh != pu->app_graph_handle || assoc != pu->association ||
        !Address(assoc) || assoc < 0x10010u ||
        !HeaderRead(assoc - 0x10u, &rhdr) ||
        !Resolve(&rhdr, gh, 2u, &rgraph) || rgraph.nodes != COOP_P19_CHILD_NODES) {
        return 0;
    }
    uint32_t rmeshes = 0u;
    uintptr_t meshEntries = 0u;
    uintptr_t entries[COOP_P19_MESH_LIMIT * 2u];
    if (!Read(pu->unit + 0xC8u, &rmeshes, 4u) || !rmeshes || rmeshes > COOP_P19_MESH_LIMIT ||
        !Read(pu->unit + 0xD0u, &meshEntries, 8u) || !Span(meshEntries, (size_t)rmeshes * 16u) ||
        !Read(meshEntries, entries, (size_t)rmeshes * 16u)) {
        return 0;
    }
    uintptr_t found[COOP_P19_MESH_LIMIT] = {0};
    uint32_t foundCount = 0u, visUnregistered = 0u;
    for (uint32_t i = 0; i < rmeshes; i++) {
        uintptr_t desc = entries[i * 2u];
        unsigned char d[16], source[16];
        uint32_t flags = 0u;
        if (!Span(desc, 0xDCu) || !Read(desc, d, sizeof d) ||
            !Read(desc + 0x90u, source, sizeof source) || !Read(desc + 0xD8u, &flags, 4u)) {
            return 0;
        }
        uint32_t dHandle = U32(d + 4u);
        uintptr_t dAssoc = U64(d + 8u);
        if (U64(source) != pu->unit + 0x60u || U32(source + 8u) >= COOP_P19_CHILD_NODES) return 0;
        if (dAssoc == assoc && dHandle != 0xFFFFFFu) {
            Resolved mres;
            Ref mref;
            uintptr_t mskin = 0u;
            if (!Resolve(&rhdr, dHandle, 3u, &mres) ||
                !Read(mres.object + 0x30u, &mref, sizeof mref) ||
                !Read(mres.object + 0x70u, &mskin, 8u) ||
                mref.node != U32(source + 8u) || mref.handle != gh || mref.cache != rgraph.object) {
                return 0;
            }
            if (mskin && Address(mskin)) {
                found[foundCount++] = mres.object;
            }
        } else if (dHandle != 0xFFFFFFu || dAssoc || (flags & 0x193u)) {
            return 0;
        } else if ((flags & 1u) == 0u) {
            visUnregistered++;
        }
    }
    if (foundCount > 0u && visUnregistered == 0u) {
        memcpy(pu->lod_meshes, found, sizeof found);
        pu->resolved_count = (uint16_t)foundCount;
        pu->meshes_resolved = 1u;
        return 1;
    }
    return 0;
}

static int coop_upsert_p19_unit(uint32_t idx, uint32_t graphHandle, uint8_t gen, uintptr_t u, uintptr_t assoc,
                                uintptr_t parent_unit, uint32_t parent_idx, uint8_t parent_gen,
                                uintptr_t claw_unit, uint32_t claw_idx, uint8_t claw_gen) {
    uint64_t nowMs = GetTickCount64();
    for (uint32_t i = 0; i < coopP19UnitCount; i++) {
        CoopP19Unit *pu = &coopP19Units[i];
        if (pu->index == idx) {
            if (pu->app_graph_handle == graphHandle && pu->generation == gen && pu->unit == u &&
                pu->association == assoc && pu->parent_unit == parent_unit &&
                pu->parent_index == parent_idx && pu->parent_gen == parent_gen &&
                pu->claw_unit == claw_unit && pu->claw_index == claw_idx && pu->claw_gen == claw_gen) {
                return 0;
            }
            coop_evict_p19_slots_for_unit(pu->unit, idx);
            *pu = (CoopP19Unit){idx, graphHandle, gen, 0u, 0u, u, assoc, parent_unit, parent_idx, parent_gen, claw_gen, claw_idx, claw_unit, nowMs, {0}};
            return 1;
        }
    }
    if (coopP19UnitCount >= COOP_P19_UNIT_LIMIT) {
        for (uint32_t i = 0; i < coopP19UnitCount;) {
            Identity cid;
            if (IdentityRead(&coopLastMgr, coopP19Units[i].index, &cid) != 0 ||
                cid.unit != coopP19Units[i].unit || cid.generation != coopP19Units[i].generation) {
                coop_evict_p19_slots_for_unit(coopP19Units[i].unit, coopP19Units[i].index);
                coopP19Units[i] = coopP19Units[--coopP19UnitCount];
            } else {
                i++;
            }
        }
    }
    if (coopP19UnitCount < COOP_P19_UNIT_LIMIT) {
        coopP19Units[coopP19UnitCount++] = (CoopP19Unit){idx, graphHandle, gen, 0u, 0u, u, assoc, parent_unit, parent_idx, parent_gen, claw_gen, claw_idx, claw_unit, nowMs, {0}};
        return 1;
    }
    return 0;
}

static int coop_resolve_unit_identity_fast(const Manager *m, uintptr_t u, const unsigned char uhdr[0x78], Identity *out_id) {
    uint32_t h = U32(uhdr + 8u);
    uint32_t hintIdx = h & 0x3FFFFFu;
    if (h && hintIdx < m->capacity && IdentityRead(m, hintIdx, out_id) == 0 && out_id->unit == u) {
        return 1;
    }
    for (uint32_t k = 0; k < coopGarmentCount; k++) {
        if (coopGarments[k].unit == u && IdentityRead(m, coopGarments[k].index, out_id) == 0 && out_id->unit == u) {
            return 1;
        }
    }
    for (uint32_t k = 0; k < coopP19UnitCount; k++) {
        if (coopP19Units[k].unit == u && IdentityRead(m, coopP19Units[k].index, out_id) == 0 && out_id->unit == u) {
            return 1;
        }
    }
    uint32_t foundIdx = 0u;
    if (coop_find_slot_ptr(m, u, &foundIdx) && IdentityRead(m, foundIdx, out_id) == 0 && out_id->unit == u) {
        return 1;
    }
    return 0;
}

static int coop_parent_find_right_claw(const Manager *m, uintptr_t avatar, uint32_t *out_parent_idx, uint8_t *out_parent_gen,
                                       uintptr_t *out_claw_unit, uint32_t *out_claw_idx, uint8_t *out_claw_gen) {
    if (!m || !Address(avatar) || !Span(avatar, 0x1E8u)) return 0;
    unsigned char phdr[0x78];
    if (!Read(avatar, phdr, sizeof phdr) || U64(phdr) != engine + VTABLE_RVA || U32(phdr + 0x70u) != IV_PARENT_NODES) return 0;
    uintptr_t parentAssoc = U64(phdr + 0x68u);
    Identity pid;
    if (!coop_resolve_unit_identity_fast(m, avatar, phdr, &pid) || pid.resource != COOP_HUMAN_AVATAR_RESOURCE) return 0;
    uintptr_t u = 0u;
    if (!Nullable(avatar + 0x1D8u, &u)) return 0;
    uintptr_t visited[COOP_CHILD_LIMIT];
    uint32_t visitedCount = 0u;
    unsigned char uhdr[0x78];
    while (u && visitedCount < COOP_CHILD_LIMIT) {
        for (uint32_t k = 0; k < visitedCount; k++) {
            if (visited[k] == u) return 0;
        }
        visited[visitedCount++] = u;
        uintptr_t next = 0u, upar = 0u;
        if (!Span(u, 0x1E8u) || !Read(u, uhdr, sizeof uhdr) || !Nullable(u + 0x1D0u, &upar) || !Nullable(u + 0x1E0u, &next)) break;
        if (upar == avatar && U64(uhdr) == engine + VTABLE_RVA) {
            uintptr_t resPtr = U64(uhdr + 0x30u);
            uint64_t resId = 0ULL;
            uint32_t tk = 0u;
            if (Address(resPtr) && Span(resPtr, 8u) && Read(resPtr, &resId, 8u) &&
                coop_is_compact_garment(resId, &tk) && coop_garment_has_right_claw(tk)) {
                const cm_garment *cg = cm_garment_at(tk);
                uintptr_t assoc = U64(uhdr + 0x68u);
                uint32_t gh = U32(uhdr + 0x64u);
                Identity cid;
                if (cg && U32(uhdr + 0x70u) == cg->count &&
                    Address(assoc) && assoc >= 0x10010u && (!parentAssoc || assoc == parentAssoc) &&
                    gh && gh != 0xFFFFFFu &&
                    coop_resolve_unit_identity_fast(m, u, uhdr, &cid)) {
                    if (out_parent_idx) *out_parent_idx = pid.index;
                    if (out_parent_gen) *out_parent_gen = pid.generation;
                    if (out_claw_unit) *out_claw_unit = u;
                    if (out_claw_idx) *out_claw_idx = cid.index;
                    if (out_claw_gen) *out_claw_gen = cid.generation;
                    return 1;
                }
            }
        }
        u = next;
    }
    return 0;
}

static int coop_scan_avatar_children_for_p19(const Manager *m, uintptr_t avatar, uint32_t parent_idx, uint8_t parent_gen,
                                             uintptr_t claw_unit, uint32_t claw_idx, uint8_t claw_gen) {
    uintptr_t u = 0u;
    if (!Nullable(avatar + 0x1D8u, &u)) return 0;
    uintptr_t visited[COOP_CHILD_LIMIT];
    uint32_t visitedCount = 0u;
    uintptr_t liveP19[4] = {0};
    uint32_t liveP19Count = 0u;
    int changed = 0;
    unsigned char uhdr[0x78];
    while (u && visitedCount < COOP_CHILD_LIMIT) {
        int seen = 0;
        for (uint32_t k = 0; k < visitedCount; k++) {
            if (visited[k] == u) { seen = 1; break; }
        }
        if (seen) break;
        visited[visitedCount++] = u;
        uintptr_t next = 0u, upar = 0u;
        if (!Span(u, 0x1E8u) || !Read(u, uhdr, sizeof uhdr) || !Nullable(u + 0x1D0u, &upar) || !Nullable(u + 0x1E0u, &next)) break;
        if (upar == avatar && U64(uhdr) == engine + VTABLE_RVA && U32(uhdr + 0x70u) == COOP_P19_CHILD_NODES) {
            uintptr_t resPtr = U64(uhdr + 0x30u);
            uint64_t resId = 0ULL;
            if (Address(resPtr) && Span(resPtr, 8u) && Read(resPtr, &resId, 8u) && resId == COOP_P19_STUD_BLASTER_RESOURCE) {
                uintptr_t assoc = U64(uhdr + 0x68u);
                uint32_t gh = U32(uhdr + 0x64u);
                Identity cid;
                if (Address(assoc) && assoc >= 0x10010u && gh && gh != 0xFFFFFFu &&
                    coop_resolve_unit_identity_fast(m, u, uhdr, &cid)) {
                    if (liveP19Count < 4u) liveP19[liveP19Count++] = u;
                    if (coop_upsert_p19_unit(cid.index, gh, cid.generation, u, assoc, avatar, parent_idx, parent_gen, claw_unit, claw_idx, claw_gen)) {
                        changed = 1;
                    }
                    for (uint32_t k = 0; k < coopP19UnitCount; k++) {
                        if (coopP19Units[k].index == cid.index && !coopP19Units[k].meshes_resolved) {
                            if (coop_resolve_p19_meshes(m, &coopP19Units[k])) changed = 1;
                            break;
                        }
                    }
                }
            }
        }
        u = next;
    }
    if (coop_remove_p19_for_parent(avatar, liveP19, liveP19Count)) changed = 1;
    return changed;
}

static int coop_discover_player_garments(const Manager *m) {
    if (!m || !m->capacity || m->capacity > COOP_UNIT_CAPACITY_LIMIT) return 0;
    coop_sync_roster_if_changed(m, 0);
    int spawned_garment = 0;
    unsigned char uhdr[0x78], phdr[0x78];
    for (uint32_t p = 0; p < coopReg.player_count; p++) {
        uintptr_t avatar = coopReg.players[p].avatar_unit;
        if (!Address(avatar) || !Span(avatar, 0x1E8u) || !Read(avatar, phdr, sizeof phdr)) continue;
        uintptr_t parentAssoc = U64(phdr + 0x68u);
        uintptr_t u = 0;
        if (!Nullable(avatar + 0x1D8u, &u)) continue;
        uintptr_t visited[COOP_CHILD_LIMIT];
        uint32_t visitedCount = 0;
        int sawClaw = 0, sawP19Candidate = 0;
        uintptr_t clawUnit = 0u;
        uint32_t clawIdx = 0u;
        uint8_t clawGen = 0u;
        while (u && visitedCount < COOP_CHILD_LIMIT) {
            int seen = 0;
            for (uint32_t k = 0; k < visitedCount; k++) {
                if (visited[k] == u) { seen = 1; break; }
            }
            if (seen) break;
            visited[visitedCount++] = u;
            if (!Span(u, sizeof uhdr) || !Read(u, uhdr, sizeof uhdr)) break;
            uintptr_t next = 0;
            if (!Nullable(u + 0x1E0u, &next)) break;
            if (U64(uhdr) == engine + VTABLE_RVA) {
                uintptr_t resPtr = U64(uhdr + 0x30u);
                uint64_t resId = 0;
                uint32_t tk = 0;
                if (Address(resPtr) && Span(resPtr, 8u) && Read(resPtr, &resId, 8u)) {
                    if (coop_is_compact_garment(resId, &tk)) {
                        const cm_garment *cg = cm_garment_at(tk);
                        uintptr_t assoc = U64(uhdr + 0x68u);
                        uint32_t graphHandle = U32(uhdr + 0x64u);
                        uint32_t nodes = U32(uhdr + 0x70u);
                        if (cg && nodes == cg->count &&
                            Address(assoc) && assoc >= 0x10010u && graphHandle && graphHandle != 0xFFFFFFu) {
                            Identity cid;
                            uint32_t h = U32(uhdr + 8u);
                            uint32_t idx = h & 0x3FFFFFu;
                            int idOk = (IdentityRead(m, idx, &cid) == 0 && cid.unit == u);
                            if (!idOk && coop_garment_has_right_claw(tk)) {
                                idOk = coop_resolve_unit_identity_fast(m, u, uhdr, &cid);
                                if (idOk) idx = cid.index;
                            }
                            if (idOk) {
                                coop_prune_garments_if_full(m);
                                if (coop_upsert_garment(idx, tk, graphHandle, cid.generation, u, assoc, resId)) {
                                    spawned_garment = 1;
                                    for (uint32_t k = 0; k < coopGarmentCount; k++) {
                                        if (coopGarments[k].index == idx && !coopGarments[k].meshes_resolved) {
                                            coop_resolve_garment_meshes(m, &coopGarments[k]);
                                            break;
                                        }
                                    }
                                }
                                uintptr_t upar = 0u;
                                if (coop_garment_has_right_claw(tk) && (!parentAssoc || assoc == parentAssoc) &&
                                    Span(u, 0x1E8u) && Nullable(u + 0x1D0u, &upar) && upar == avatar) {
                                    sawClaw = 1;
                                    clawUnit = u;
                                    clawIdx = idx;
                                    clawGen = cid.generation;
                                }
                            }
                        }
                    } else if (resId == COOP_P19_STUD_BLASTER_RESOURCE && U32(uhdr + 0x70u) == COOP_P19_CHILD_NODES) {
                        sawP19Candidate = 1;
                    }
                }
            }
            u = next;
        }
        if (sawClaw) {
            uint32_t pIdx = coopReg.players[p].avatar_handle & 0x3FFFFFu;
            uint8_t pGen = (uint8_t)coopReg.players[p].avatar_gen;
            if (sawP19Candidate) {
                if (coop_scan_avatar_children_for_p19(m, avatar, pIdx, pGen, clawUnit, clawIdx, clawGen)) {
                    spawned_garment = 1;
                }
            } else if (coop_remove_p19_for_parent(avatar, NULL, 0u)) {
                spawned_garment = 1;
            }
        } else if (coopP19UnitCount > 0u && coop_remove_p19_for_parent(avatar, NULL, 0u)) {
            spawned_garment = 1;
        }
    }
    if (spawned_garment) {
        coop_neg_advance_epoch();
        coop_fast_publish();
    }
    return spawned_garment;
}

static int coop_retire_stale_targets(const Manager *m, uintptr_t preserve_mesh) {
    if (!m || !m->capacity || m->capacity > COOP_UNIT_CAPACITY_LIMIT) return 0;
    int changed = 0;
    for (uint32_t s = 0; s < COOP_MAX_TARGETS; s++) {
        coop_target_slot *ts = &coopReg.targets[s];
        if (!ts->active || (preserve_mesh && ts->mesh == preserve_mesh)) continue;
        int bad = 0;
        if (ts->child_unit) {
            uint8_t cg = 0; uintptr_t cu = 0;
            if (ts->child_index >= m->capacity ||
                !Read(m->generations + ts->child_index, &cg, 1u) ||
                !Read(m->slots + (uintptr_t)ts->child_index * 8u, &cu, 8u) ||
                cu != ts->child_unit || cg != (uint8_t)ts->child_gen) bad = 1;
        }
        if (!bad && ts->parent_unit) {
            uint8_t pg = 0; uintptr_t pu = 0;
            if (ts->parent_index >= m->capacity ||
                !Read(m->generations + ts->parent_index, &pg, 1u) ||
                !Read(m->slots + (uintptr_t)ts->parent_index * 8u, &pu, 8u) ||
                pu != ts->parent_unit || pg != (uint8_t)ts->parent_gen) bad = 1;
        }
        if (bad) {
            coop_reopen_garment_probe(ts->child_unit, ts->child_gen);
            coopSlotCache[s].valid = 0;
            coopSlotCache[s].admit_epoch = 0;
            memset(ts, 0, sizeof *ts);
            if (coopReg.active_targets > 0) coopReg.active_targets--;
            coopReg.retirements++;
            changed = 1;
        }
    }
    for (uint32_t s = 0; s < COOP_P19_SLOT_LIMIT; s++) {
        CoopP19Slot *ps = &coopP19Slots[s];
        if (!ps->active || (preserve_mesh && ps->mesh == preserve_mesh)) continue;
        int bad = 0;
        uint8_t cg = 0, pg = 0, clg = 0;
        uintptr_t cu = 0, pu = 0, clu = 0, cpar = 0, clpar = 0;
        if (ps->child_index >= m->capacity || ps->parent_index >= m->capacity || ps->claw_index >= m->capacity ||
            !Read(m->generations + ps->child_index, &cg, 1u) || !Read(m->slots + (uintptr_t)ps->child_index * 8u, &cu, 8u) ||
            !Read(m->generations + ps->parent_index, &pg, 1u) || !Read(m->slots + (uintptr_t)ps->parent_index * 8u, &pu, 8u) ||
            !Read(m->generations + ps->claw_index, &clg, 1u) || !Read(m->slots + (uintptr_t)ps->claw_index * 8u, &clu, 8u) ||
            cu != ps->child_unit || cg != ps->child_gen ||
            pu != ps->parent_unit || pg != ps->parent_gen ||
            clu != ps->claw_unit || clg != ps->claw_gen ||
            !Span(cu, 0x1E8u) || !Nullable(cu + 0x1D0u, &cpar) || cpar != pu ||
            !Span(clu, 0x1E8u) || !Nullable(clu + 0x1D0u, &clpar) || clpar != pu) {
            bad = 1;
        }
        if (bad) {
            coop_reopen_p19_probe(ps->child_unit, ps->child_gen);
            memset(ps, 0, sizeof *ps);
            changed = 1;
        }
    }
    if (changed) coop_fast_publish();
    return changed;
}

static int coop_refresh_units(const Manager *m, uintptr_t preserve_mesh) {
    if (!m || !m->capacity || m->capacity > COOP_UNIT_CAPACITY_LIMIT) return 0;
    int filterDirty = 0;
    if (!coopLastMgr.address || m->address != coopLastMgr.address ||
        m->slots != coopLastMgr.slots || m->generations != coopLastMgr.generations) {
        memset(coopScannedSlots, 0, sizeof coopScannedSlots);
        memset(coopScannedGens, 0, sizeof coopScannedGens);
        coopGarmentCount = 0;
        memset(coopP19Units, 0, sizeof coopP19Units);
        coopP19UnitCount = 0u;
        memset(coopP19Slots, 0, sizeof coopP19Slots);
        coopScanCursor = 0;
        coopSweepFailed = 0;
        coopScanComplete = 0;
        coopLastMgr = *m;
        coop_neg_clear_all();
        filterDirty = 1;
    } else if (m->capacity != coopLastMgr.capacity) {
        if (m->capacity < coopLastMgr.capacity) {
            for (uint32_t i = m->capacity; i < coopLastMgr.capacity; i++) {
                coopScannedSlots[i] = 0;
                coopScannedGens[i] = 0;
            }
            for (uint32_t i = 0; i < coopGarmentCount;) {
                if (coopGarments[i].index >= m->capacity) {
                    coopGarments[i] = coopGarments[--coopGarmentCount];
                    filterDirty = 1;
                } else {
                    i++;
                }
            }
            for (uint32_t i = 0; i < coopP19UnitCount;) {
                if (coopP19Units[i].index >= m->capacity || coopP19Units[i].parent_index >= m->capacity || coopP19Units[i].claw_index >= m->capacity) {
                    coop_evict_p19_slots_for_unit(coopP19Units[i].unit, coopP19Units[i].index);
                    coopP19Units[i] = coopP19Units[--coopP19UnitCount];
                    filterDirty = 1;
                } else {
                    i++;
                }
            }
            if (coopScanCursor >= m->capacity) coopScanCursor = 0;
        } else {
            coopScanComplete = 0;
        }
        coopLastMgr.capacity = m->capacity;
    }
    /* Retire any active slot whose UnitManager index changed pointer/gen using O(active_targets) point reads. */
    if (coop_retire_stale_targets(m, preserve_mesh)) filterDirty = 1;
    unsigned char uhdr[0x78];
    int spawned_garment = 0;
    /* Keep cached garment units' render association & graph handle fresh via O(coopGarmentCount) point reads. */
    for (uint32_t i = 0; i < coopGarmentCount;) {
        CoopGarmentUnit *gu = &coopGarments[i];
        uint8_t curGen = 0; uintptr_t curUnit = 0;
        if (gu->index >= m->capacity ||
            !Read(m->generations + gu->index, &curGen, 1u) ||
            !Read(m->slots + (uintptr_t)gu->index * 8u, &curUnit, 8u) ||
            curUnit != gu->unit || curGen != gu->generation) {
            coopGarments[i] = coopGarments[--coopGarmentCount];
            filterDirty = 1;
            continue;
        }
        unsigned char uapp[16];
        if (Span(gu->unit, 0x70u) && Read(gu->unit + 0x60u, uapp, sizeof uapp)) {
            uintptr_t assoc = U64(uapp + 8);
            uint32_t graphHandle = U32(uapp + 4);
            if (!Address(assoc) || assoc < 0x10010u || !graphHandle || graphHandle == 0xFFFFFFu) {
                coopScannedSlots[gu->index] = 0;
                coopScannedGens[gu->index] = 0;
                coopGarments[i] = coopGarments[--coopGarmentCount];
                filterDirty = 1;
                continue;
            }
            if (gu->association != assoc || gu->app_graph_handle != graphHandle) {
                gu->association = assoc;
                gu->app_graph_handle = graphHandle;
                gu->meshes_resolved = 0u;
                memset(gu->lod_meshes, 0, sizeof gu->lod_meshes);
                gu->discovered_ms = GetTickCount64();
                spawned_garment = 1;
                filterDirty = 1;
            }
        }
        if (!gu->meshes_resolved && coop_resolve_garment_meshes(m, gu)) {
            filterDirty = 1;
        }
        i++;
    }
    /* Keep cached P-19 units fresh and immediately drop any whose parent or LEGO right-claw garment retired/unlinked. */
    for (uint32_t i = 0; i < coopP19UnitCount;) {
        CoopP19Unit *pu = &coopP19Units[i];
        uint8_t curGen = 0, pGen = 0, clGen = 0;
        uintptr_t curUnit = 0, pUnit = 0, clUnit = 0, curPar = 0, clPar = 0;
        if (pu->index >= m->capacity || pu->parent_index >= m->capacity || pu->claw_index >= m->capacity ||
            !Read(m->generations + pu->index, &curGen, 1u) || !Read(m->slots + (uintptr_t)pu->index * 8u, &curUnit, 8u) ||
            !Read(m->generations + pu->parent_index, &pGen, 1u) || !Read(m->slots + (uintptr_t)pu->parent_index * 8u, &pUnit, 8u) ||
            !Read(m->generations + pu->claw_index, &clGen, 1u) || !Read(m->slots + (uintptr_t)pu->claw_index * 8u, &clUnit, 8u) ||
            curUnit != pu->unit || curGen != pu->generation ||
            pUnit != pu->parent_unit || pGen != pu->parent_gen ||
            clUnit != pu->claw_unit || clGen != pu->claw_gen ||
            !Span(curUnit, 0x1E8u) || !Nullable(curUnit + 0x1D0u, &curPar) || curPar != pUnit ||
            !Span(clUnit, 0x1E8u) || !Nullable(clUnit + 0x1D0u, &clPar) || clPar != pUnit) {
            coop_evict_p19_slots_for_unit(pu->unit, pu->index);
            coopP19Units[i] = coopP19Units[--coopP19UnitCount];
            filterDirty = 1;
            continue;
        }
        unsigned char uapp[16];
        if (Span(pu->unit, 0x70u) && Read(pu->unit + 0x60u, uapp, sizeof uapp)) {
            uintptr_t assoc = U64(uapp + 8u);
            uint32_t graphHandle = U32(uapp + 4u);
            if (!Address(assoc) || assoc < 0x10010u || !graphHandle || graphHandle == 0xFFFFFFu) {
                coopScannedSlots[pu->index] = 0;
                coopScannedGens[pu->index] = 0;
                coop_evict_p19_slots_for_unit(pu->unit, pu->index);
                coopP19Units[i] = coopP19Units[--coopP19UnitCount];
                filterDirty = 1;
                continue;
            }
            if (pu->association != assoc || pu->app_graph_handle != graphHandle) {
                coop_evict_p19_slots_for_unit(pu->unit, pu->index);
                pu->association = assoc;
                pu->app_graph_handle = graphHandle;
                pu->meshes_resolved = 0u;
                pu->resolved_count = 0u;
                memset(pu->lod_meshes, 0, sizeof pu->lod_meshes);
                pu->discovered_ms = GetTickCount64();
                spawned_garment = 1;
                filterDirty = 1;
            }
        }
        if (!pu->meshes_resolved && coop_resolve_p19_meshes(m, pu)) {
            filterDirty = 1;
        }
        i++;
    }
    /* O(1) direct discovery from active player avatars. */
    if (coop_discover_player_garments(m)) {
        spawned_garment = 1;
        filterDirty = 1;
    }
    /* Bounded incremental slice read of UnitManager (<= 36 KB per tick, never copying 2+ MB on D11). */
    uint32_t start = (coopScanCursor < m->capacity) ? coopScanCursor : 0u;
    uint32_t slice = m->capacity - start;
    if (slice > COOP_SCAN_SLICE_LIMIT) slice = COOP_SCAN_SLICE_LIMIT;
    if (!coop_read_chunks(m->slots + (uintptr_t)start * 8u, coopRawSlots + start, (size_t)slice * 8u) ||
        !coop_read_chunks(m->generations + start, coopRawGens + start, (size_t)slice)) {
        coopSweepFailed = 1;
        coopScanComplete = 0;
        coop_neg_advance_epoch();
        if (filterDirty) coop_fast_publish();
        return 0;
    }
    uint32_t probedNew = 0u;
    uint32_t step = 0u;
    for (; step < slice; step++) {
        uint32_t i = start + step;
        uintptr_t u = coopRawSlots[i];
        uint8_t g = coopRawGens[i];
        if (u == coopScannedSlots[i] && g == coopScannedGens[i]) continue;
        if (!u || !Span(u, sizeof uhdr)) {
            coop_remove_garment_index(i);
            if (coop_remove_p19_index(i)) filterDirty = 1;
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        if (probedNew >= COOP_NEW_UNIT_PROBE_BUDGET) {
            break;
        }
        probedNew++;
        if (!Read(u, uhdr, sizeof uhdr)) {
            coopScannedSlots[i] = 0;
            coopScannedGens[i] = 0;
            coopSweepFailed = 1;
            continue;
        }
        if (U64(uhdr) != engine + VTABLE_RVA) {
            coop_remove_garment_index(i);
            if (coop_remove_p19_index(i)) filterDirty = 1;
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        uintptr_t resPtr = U64(uhdr + 0x30u);
        uint64_t resId = 0;
        if (!Address(resPtr) || !Span(resPtr, 8u)) {
            coop_remove_garment_index(i);
            if (coop_remove_p19_index(i)) filterDirty = 1;
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        if (!Read(resPtr, &resId, 8u)) {
            coopScannedSlots[i] = 0;
            coopScannedGens[i] = 0;
            coopSweepFailed = 1;
            continue;
        }
        if (resId == COOP_P19_STUD_BLASTER_RESOURCE && U32(uhdr + 0x70u) == COOP_P19_CHILD_NODES) {
            coop_remove_garment_index(i);
            uintptr_t pUnit = 0u, clawUnit = 0u;
            uint32_t pIdx = 0u, clawIdx = 0u;
            uint8_t pGen = 0u, clawGen = 0u;
            if (Span(u, 0x1E8u) && Nullable(u + 0x1D0u, &pUnit) && pUnit &&
                coop_parent_find_right_claw(m, pUnit, &pIdx, &pGen, &clawUnit, &clawIdx, &clawGen)) {
                uintptr_t assoc = U64(uhdr + 0x68u);
                uint32_t graphHandle = U32(uhdr + 0x64u);
                if (!Address(assoc) || assoc < 0x10010u || !graphHandle || graphHandle == 0xFFFFFFu) {
                    if (coop_remove_p19_index(i)) filterDirty = 1;
                    coopScannedSlots[i] = 0;
                    coopScannedGens[i] = 0;
                    coopSweepFailed = 1;
                    continue;
                }
                if (coop_upsert_p19_unit(i, graphHandle, g, u, assoc, pUnit, pIdx, pGen, clawUnit, clawIdx, clawGen)) {
                    spawned_garment = 1;
                    filterDirty = 1;
                }
                for (uint32_t k = 0; k < coopP19UnitCount; k++) {
                    if (coopP19Units[k].index == i && !coopP19Units[k].meshes_resolved) {
                        if (coop_resolve_p19_meshes(m, &coopP19Units[k])) filterDirty = 1;
                        break;
                    }
                }
            } else {
                if (coop_remove_p19_index(i)) filterDirty = 1;
            }
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        uint32_t tk = 0;
        if (!coop_is_compact_garment(resId, &tk)) {
            coop_remove_garment_index(i);
            if (coop_remove_p19_index(i)) filterDirty = 1;
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        if (coop_remove_p19_index(i)) filterDirty = 1;
        const cm_garment *cg = cm_garment_at(tk);
        if (!cg || U32(uhdr + 0x70u) != cg->count) {
            coop_remove_garment_index(i);
            coopScannedSlots[i] = u;
            coopScannedGens[i] = g;
            continue;
        }
        uintptr_t assoc = U64(uhdr + 0x68u);
        uint32_t graphHandle = U32(uhdr + 0x64u);
        if (!Address(assoc) || assoc < 0x10010u || !graphHandle || graphHandle == 0xFFFFFFu) {
            /* Compact garment unit spawned before RenderWorld registration: leave uncommitted for re-scan. */
            coop_remove_garment_index(i);
            coopScannedSlots[i] = 0;
            coopScannedGens[i] = 0;
            coopSweepFailed = 1;
            continue;
        }
        coop_prune_garments_if_full(m);
        if (coop_upsert_garment(i, tk, graphHandle, g, u, assoc, resId)) {
            spawned_garment = 1;
            filterDirty = 1;
            /* If this newly-equipped garment is a LEGO right-arm C-claw, also scan its parent avatar's children
             * in case P-19 was already attached before the player equipped LEGO armor. */
            if (coop_garment_has_right_claw(tk) && Span(u, 0x1E8u)) {
                uintptr_t pUnit = 0u;
                uint32_t pIdx = 0u;
                uint8_t pGen = 0u;
                if (Nullable(u + 0x1D0u, &pUnit) && pUnit &&
                    coop_parent_find_right_claw(m, pUnit, &pIdx, &pGen, NULL, NULL, NULL)) {
                    if (coop_scan_avatar_children_for_p19(m, pUnit, pIdx, pGen, u, i, g)) {
                        filterDirty = 1;
                    }
                }
            }
        }
        for (uint32_t k = 0; k < coopGarmentCount; k++) {
            if (coopGarments[k].index == i && !coopGarments[k].meshes_resolved) {
                if (coop_resolve_garment_meshes(m, &coopGarments[k])) filterDirty = 1;
                break;
            }
        }
        coopScannedSlots[i] = u;
        coopScannedGens[i] = g;
    }
    /* A clean final slice cannot certify an earlier unreadable unit. Late
     * mesh resolution must also retire misses from the previous roster. */
    if (coopSweepFailed || spawned_garment || filterDirty) coop_neg_advance_epoch();
    uint32_t nextCursor = start + step;
    if (nextCursor >= m->capacity) {
        coopScanCursor = 0u;
        coopScanComplete = !coopSweepFailed;
        coopSweepFailed = 0;
    } else {
        coopScanCursor = nextCursor;
        coopScanComplete = 0;
    }
    if (__atomic_load_n(&coopFast.need_handle_probe, __ATOMIC_RELAXED) >= 2u) filterDirty = 1;
    if (filterDirty || spawned_garment) coop_fast_publish();
    return 1;
}

static int coop_find_slot_ptr(const Manager *m, uintptr_t unit_ptr, uint32_t *out_idx) {
    /* O(4) roster lookup first so we never scan 262k slots when a player avatar lacks a self-handle hint. */
    for (uint32_t p = 0; p < coopReg.player_count; p++) {
        if (coopReg.players[p].avatar_unit == unit_ptr && coopReg.players[p].avatar_handle) {
            uint32_t idx = coopReg.players[p].avatar_handle & 0x3FFFFFu;
            uintptr_t live = 0;
            if (idx < m->capacity && Read(m->slots + (uintptr_t)idx * 8u, &live, 8u) && live == unit_ptr) {
                *out_idx = idx;
                return 1;
            }
        }
    }
    uint32_t hits = 0;
    for (uint32_t i = 0; i < m->capacity; i++) {
        if (coopRawSlots[i] == unit_ptr) { *out_idx = i; hits++; }
    }
    return hits == 1;
}

static int coop_topology_valid(uint32_t target_kind, const UnitMeta *child, Topology topo[NODE_LIMIT]) {
    const cm_garment *g = cm_garment_at(target_kind);
    if (!g || child->nodes != g->count) return 0;
    if (!Read(child->topology, topo, (size_t)child->nodes * 4u)) return 0;
    for (uint32_t i = 0; i < child->nodes; i++) {
        if (topo[i].type == 2u) { if (topo[i].node >= 107u) return 0; }
        else if (topo[i].type != 1u || topo[i].node >= i) return 0;
    }
    return 1;
}

static void coop_fill_se_target(const coop_target_slot *slot, se_target *out) {
    memset(out, 0, sizeof *out);
    out->mesh = slot->mesh;
    out->token = (uint64_t)(slot->target_kind * 8u + slot->garment_ordinal);
    IvU64(out->identity, 0, slot->child_unit);
    IvU64(out->identity, 8, slot->garment_resource);
    IvU64(out->identity, 16, slot->parent_unit);
    IvU64(out->identity, 24, slot->descriptor);
    IvU32(out->identity, 32, slot->render_handle);
    IvU32(out->identity, 36, slot->child_index);
    IvU32(out->identity, 40, slot->child_gen);
    IvU32(out->identity, 44, slot->parent_index);
    IvU32(out->identity, 48, slot->parent_gen);
    IvU32(out->identity, 52, (uint32_t)slot->actor_kind);
    IvU64(out->identity, 56, slot->normal_graph);
}

static void coop_evict_slot(coop_target_slot *slot) {
    if (!slot || !slot->active) return;
    coop_reopen_garment_probe(slot->child_unit, slot->child_gen);
    ptrdiff_t idx = slot - coopReg.targets;
    if (idx >= 0 && (uint32_t)idx < COOP_MAX_TARGETS) {
        coopSlotCache[idx].valid = 0;
        coopSlotCache[idx].admit_epoch = 0;
    }
    memset(slot, 0, sizeof *slot);
    if (coopReg.active_targets > 0) coopReg.active_targets--;
    coopReg.retirements++;
    coop_fast_publish();
}

static int CoopChainRead(Record *r) {
    uintptr_t seen[COOP_CHILD_LIMIT];
    uint32_t seenCount = 0;
    r->chainCount = 0;
    r->chainStatus = 0;
    r->reciprocal = 0;
    uintptr_t at = r->parent.firstChild;
    while (at && seenCount < COOP_CHILD_LIMIT) {
        for (uint32_t i = 0; i < seenCount; i++) {
            if (seen[i] == at) {
                r->chainStatus = 2;
                return 1;
            }
        }
        uintptr_t next = 0;
        if (!Nullable(at + 0x1E0u, &next)) return 0;
        seen[seenCount++] = at;
        if (r->chainCount < CHILD_LIMIT) r->chain[r->chainCount] = at;
        r->chainCount++;
        if (at == r->child.id.unit) {
            uintptr_t table = 0, parent = 0;
            if (!Pointer(at, &table) || !Nullable(at + 0x1D0u, &parent)) return 0;
            if (table != engine + VTABLE_RVA || parent != r->parent.id.unit) {
                r->chainStatus = 3;
                return 1;
            }
            r->reciprocal = 1;
        }
        at = next;
    }
    if (at) r->chainStatus = 1;
    return 1;
}

static void CoopRetireHandle(gw_state *s, uintptr_t world, uint32_t handle) {
    if (!s || !handle || handle == 0xFFFFFFu) return;
    /* Lock-free reject when this render handle is not tracked by any active LEGO target or garment. */
    if (!coop_fast_may_match_retire(handle)) return;
    AcquireSRWLockExclusive(&s->metadata);
    uint32_t removed = coop_retire_handle_world(&coopReg, world, handle);
    uint32_t p19Removed = 0u;
    int p19Dirty = 0;
    uint64_t nowMs = GetTickCount64();
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        CoopP19Slot *ps = &coopP19Slots[i];
        if (!ps->active) continue;
        if (world && ps->world && ps->world != world) continue;
        if (ps->render_handle == handle ||
            (ps->child_graph_handle && ps->child_graph_handle == handle) ||
            (ps->parent_graph_handle && ps->parent_graph_handle == handle)) {
            coop_reopen_p19_probe(ps->child_unit, ps->child_gen);
            memset(ps, 0, sizeof *ps);
            p19Removed++;
            p19Dirty = 1;
        }
    }
    for (uint32_t g = 0; g < coopP19UnitCount; g++) {
        if (coopP19Units[g].app_graph_handle == handle) {
            coopP19Units[g].discovered_ms = nowMs;
            coopP19Units[g].meshes_resolved = 0u;
            coopP19Units[g].resolved_count = 0u;
            memset(coopP19Units[g].lod_meshes, 0, sizeof coopP19Units[g].lod_meshes);
            p19Dirty = 1;
        }
    }
    coop_neg_invalidate_handle(world, handle);
    if (removed > 0u || p19Dirty) {
        if (removed > 0u) {
            for (uint32_t i = 0; i < COOP_MAX_TARGETS; i++) {
                if (!coopReg.targets[i].active) {
                    coopSlotCache[i].valid = 0;
                    coopSlotCache[i].admit_epoch = 0;
                }
            }
            for (uint32_t g = 0; g < coopGarmentCount; g++) {
                if (coopGarments[g].app_graph_handle == handle) {
                    coopGarments[g].discovered_ms = nowMs;
                    coopGarments[g].meshes_resolved = 0u;
                    memset(coopGarments[g].lod_meshes, 0, sizeof coopGarments[g].lod_meshes);
                }
            }
        }
        coop_neg_advance_epoch();
        coop_fast_publish();
    }
    ReleaseSRWLockExclusive(&s->metadata);
    if (removed + p19Removed > 0u) InterlockedAdd64(&s->retires, (LONG64)(removed + p19Removed));
}

static int CoopFastMayMatch(gw_state *s, void *mesh_ptr, void *pool_ptr) {
    if (!s || !mesh_ptr || !pool_ptr) return 1;
    uintptr_t mesh = (uintptr_t)mesh_ptr, pool = (uintptr_t)pool_ptr;
    if (!Span(mesh, 0xD0) || pool < 0x10318u || !Span(pool, 0x180u)) return 1;
    return coop_fast_may_match_skin(mesh, 1);
}

static int CoopResolveTarget(gw_state *s, void *mesh_ptr, void *pool_ptr, void *graph_ptr,
                             uintptr_t caller, LONG64 sequence, se_target *out_target, coop_actor_kind *out_kind) {
    (void)caller; (void)sequence;
    if (!s || !mesh_ptr || !pool_ptr || !out_target || !out_kind) return 0;
    *out_kind = COOP_ACTOR_REJECTED;
    uintptr_t mesh = (uintptr_t)mesh_ptr, pool = (uintptr_t)pool_ptr, optGraph = (uintptr_t)graph_ptr;
    if (!Span(mesh, 0xD0) || pool < 0x10318u || !Span(pool, 0x180u)) {
        InterlockedIncrement64(&s->rej_world);
        return 0;
    }

    /* Lock-free fast filter: reject 99.95%+ non-LEGO meshes without taking writer.metadata, scanning UnitManager, or bouncing shared atomics. */
    if (!coop_fast_may_match_skin(mesh, 0)) {
        return 0;
    }

    int matched = 0;
    AcquireSRWLockExclusive(&s->metadata);
    coopProbeActive = 1; coopProbeReads = coopProbeBytes = 0;

    Manager mgr;
    if (!CoopManagerRead(&mgr)) {
        InterlockedIncrement64(&s->rej_mgr);
        goto out;
    }
    InterlockedExchange64(&s->unit_cap, (LONG64)mgr.capacity);

    /* Fast path: mesh already active in coopReg -> verify handle, skin, Unit generations, AND parent graph / world RHeader. */
    coop_target_slot *existing = coop_lookup_mesh(&coopReg, mesh);
    if (existing) {
        unsigned char mfast[0x78];
        if (pool - 0x318u == existing->world && Read(mesh, mfast, sizeof mfast) &&
            U64(mfast) == engine + 0x1688950u && U32(mfast + 8) == 3u) {
            Ref normal = {U32(mfast + 0x30), U32(mfast + 0x34), U64(mfast + 0x38)};
            uintptr_t skin = U64(mfast + 0x70);
            uint8_t cg = 0, pg = 0; uintptr_t cu = 0, pu = 0;
            if (normal.handle == existing->child_graph_handle && normal.cache == existing->normal_graph && skin == existing->skin &&
                existing->child_index < mgr.capacity && existing->parent_index < mgr.capacity &&
                Read(mgr.generations + existing->child_index, &cg, 1) && Read(mgr.slots + (uintptr_t)existing->child_index * 8u, &cu, 8) &&
                Read(mgr.generations + existing->parent_index, &pg, 1) && Read(mgr.slots + (uintptr_t)existing->parent_index * 8u, &pu, 8) &&
                cu == existing->child_unit && cg == (uint8_t)existing->child_gen &&
                pu == existing->parent_unit && pg == (uint8_t)existing->parent_gen) {
                uintptr_t wFast = pool - 0x318u, rmanagerFast = 0, expectedAssocFast = 0;
                RHeader rhdrFast;
                unsigned char pappFast[16];
                Resolved pgraphFast;
                int fastWorldOk = Span(wFast, 0x6B0u) && Pointer(wFast + 0x150u, &rmanagerFast) &&
                    HeaderRead(rmanagerFast, &rhdrFast) && rhdrFast.world == wFast;
                if (fastWorldOk) expectedAssocFast = rhdrFast.manager + 0x10u;
                int fastAppOk = fastWorldOk && Span(existing->parent_unit, 0x70u) &&
                    Read(existing->parent_unit + 0x60u, pappFast, sizeof pappFast);
                uint32_t liveParentGraph = fastAppOk ? U32(pappFast + 4) : 0u;
                uintptr_t liveParentAssoc = fastAppOk ? U64(pappFast + 8) : 0u;
                int fastParentOk = fastAppOk && liveParentAssoc == expectedAssocFast &&
                    (!existing->expected_assoc || existing->expected_assoc == expectedAssocFast) &&
                    liveParentGraph == existing->parent_graph_handle &&
                    Resolve(&rhdrFast, existing->parent_graph_handle, 2u, &pgraphFast) &&
                    pgraphFast.nodes == IV_PARENT_NODES;
                if (fastParentOk) {
                    if (optGraph && optGraph != existing->normal_graph) {
                        InterlockedIncrement64(&s->rej_world);
                        goto out;
                    }
                    coop_sync_roster_if_changed(&mgr, 0);
                    existing->last_seen_epoch = ++coopReg.epoch_clock;
                    coop_fill_se_target(existing, out_target);
                    *out_kind = existing->actor_kind;
                    matched = 1;
                    goto out;
                }
                /* Fast-path parent graph or world association invalid -> evict stale slot cleanly! */
                coop_evict_slot(existing);
                existing = NULL;
                InterlockedIncrement64(&s->fast_evicts);
                if (!fastWorldOk || !fastAppOk || liveParentAssoc != expectedAssocFast ||
                    !Resolve(&rhdrFast, liveParentGraph, 2u, &pgraphFast) || pgraphFast.nodes != IV_PARENT_NODES) {
                    InterlockedIncrement64(!fastWorldOk ? &s->rej_world : &s->rej_parent);
                    goto out;
                }
            }
        }
        /* Fast validation failed on an active LEGO mesh -> O(1) refresh of player garments & this exact slot for instant ABA rebind. */
        if (existing) {
            coop_discover_player_garments(&mgr);
            if (existing->child_index < mgr.capacity) {
                Identity abaId;
                unsigned char abahdr[0x78];
                if (IdentityRead(&mgr, existing->child_index, &abaId) == 0 &&
                    Span(abaId.unit, sizeof abahdr) && Read(abaId.unit, abahdr, sizeof abahdr) &&
                    U64(abahdr) == engine + VTABLE_RVA) {
                    uint32_t tk = 0;
                    uintptr_t assoc = U64(abahdr + 0x68u);
                    uint32_t gh = U32(abahdr + 0x64u);
                    const cm_garment *cg = coop_is_compact_garment(abaId.resource, &tk) ? cm_garment_at(tk) : NULL;
                    if (cg && U32(abahdr + 0x70u) == cg->count &&
                        Address(assoc) && assoc >= 0x10010u && gh && gh != 0xFFFFFFu) {
                        coop_prune_garments_if_full(&mgr);
                        if (coop_upsert_garment(existing->child_index, tk, gh, abaId.generation, abaId.unit, assoc, abaId.resource)) {
                            for (uint32_t k = 0; k < coopGarmentCount; k++) {
                                if (coopGarments[k].index == existing->child_index && !coopGarments[k].meshes_resolved) {
                                    coop_resolve_garment_meshes(&mgr, &coopGarments[k]);
                                    break;
                                }
                            }
                            coop_neg_advance_epoch();
                            coop_fast_publish();
                        }
                    }
                }
            }
        }
    }

    /* Full incoming MeshObject header check */
    unsigned char mhdr[0x78];
    if (!Read(mesh, mhdr, sizeof mhdr) || U64(mhdr) != engine + 0x1688950u || U32(mhdr + 8) != 3u) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_world);
        goto out;
    }
    Ref normal = {U32(mhdr + 0x30), U32(mhdr + 0x34), U64(mhdr + 0x38)};
    uintptr_t skin = U64(mhdr + 0x70);
    if (!skin || !Address(skin) || !normal.handle || normal.handle == 0xFFFFFFu || !Address(normal.cache)) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_world);
        goto out;
    }
    uintptr_t w = pool - 0x318u;
    if (!existing && coop_neg_find(mesh, normal.handle, normal.cache, skin, w)) {
        InterlockedIncrement64(&s->neg_hits);
        goto out;
    }

    /* Validate RenderWorld = pool - 0x318 -> manager -> RHeader -> normal RenderGraph */
    unsigned char whdr[32];
    uintptr_t rmanager = 0;
    RHeader rhdr;
    Resolved ngraph;
    if (!Span(w, 0x6B0u) || !Read(w, whdr, sizeof whdr) ||
        U64(whdr) != engine + 0x1672E70u || U32(whdr + 8) != 1u ||
        U64(whdr + 0x10) != engine + 0x168B5A0u || U64(whdr + 0x18) != engine + 0x16729A8u ||
        !Pointer(w + 0x150u, &rmanager) || !HeaderRead(rmanager, &rhdr) || rhdr.world != w ||
        !Resolve(&rhdr, normal.handle, 2u, &ngraph) || ngraph.object != normal.cache || normal.node >= ngraph.nodes) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_world);
        goto out;
    }

    /* Reverse-join matching compact garment unit in already-discovered UnitManager cache (never bulk-scan UnitManager on 512B80). */
    uintptr_t expectedAssoc = rhdr.manager + 0x10u;
    CoopGarmentUnit *foundGu = NULL;
    uint32_t matchCount = 0;
    for (uint32_t i = 0; i < coopGarmentCount; i++) {
        if (coopGarments[i].association == expectedAssoc && coopGarments[i].app_graph_handle == normal.handle) {
            foundGu = &coopGarments[i];
            matchCount++;
        }
    }
    if (matchCount == 1u) {
        Identity liveId;
        if (IdentityRead(&mgr, foundGu->index, &liveId) != 0 ||
            liveId.unit != foundGu->unit || liveId.generation != foundGu->generation) {
            foundGu = NULL; matchCount = 0;
        }
    }
    if (matchCount != 1u || !foundGu) {
        if (existing) coop_evict_slot(existing);
        int isTrackedP19 = 0;
        for (uint32_t k = 0; k < coopP19UnitCount; k++) {
            if (coopP19Units[k].association == expectedAssoc && coopP19Units[k].app_graph_handle == normal.handle) {
                isTrackedP19 = 1;
                break;
            }
        }
        if (!isTrackedP19 && matchCount == 0u && coopScanComplete)
            coop_neg_insert(mesh, normal.handle, normal.cache, skin, w);
        InterlockedIncrement64(&s->rej_nomatch);
        goto out;
    }

    /* Reject override optional_graph if non-null and != normal.cache (passthrough safely without evicting existing). */
    if (optGraph && optGraph != normal.cache) {
        InterlockedIncrement64(&s->rej_world);
        goto out;
    }

    /* Full structural & parent 107-node 0x4D1C334D294DFA97 reverse-join validation */
    Record rec;
    RenderMeta rmeta;
    memset(&rec, 0, sizeof rec);
    if (!MetaRead(&mgr, foundGu->index, &rec.child, NODE_LIMIT) ||
        rec.child.id.unit != foundGu->unit || rec.child.id.generation != foundGu->generation ||
        rec.child.id.resource != foundGu->resource || !coop_topology_valid(foundGu->target_kind, &rec.child, rec.topology) ||
        !RenderRead(&rec.child, &rmeta) ||
        rmeta.header.manager != rhdr.manager || rmeta.header.world != rhdr.world ||
        rmeta.header.handles != rhdr.handles || rmeta.header.capacity != rhdr.capacity ||
        rmeta.header.mask != rhdr.mask || rmeta.header.generation != rhdr.generation ||
        rmeta.header.live != rhdr.live ||
        rmeta.graphHandle != normal.handle || rmeta.graph.object != normal.cache) {
        if (existing) coop_evict_slot(existing);
        if (coopScanComplete) coop_neg_insert(mesh, normal.handle, normal.cache, skin, w);
        InterlockedIncrement64(&s->rej_meta);
        goto out;
    }

    uint32_t ordinal = UINT32_MAX, mmatches = 0;
    for (uint32_t j = 0; j < rmeta.meshes; j++) {
        if (rmeta.mesh[j].registered && rmeta.mesh[j].resolved.object == mesh) {
            ordinal = j; mmatches++;
        }
    }
    if (mmatches != 1u || ordinal < 1u || ordinal > 4u || !lp_asset_find(foundGu->resource, ordinal)) {
        if (existing) coop_evict_slot(existing);
        if (coopScanComplete) coop_neg_insert(mesh, normal.handle, normal.cache, skin, w);
        InterlockedIncrement64(&s->rej_meta);
        goto out;
    }
    const MeshMeta *mm = &rmeta.mesh[ordinal];
    uintptr_t descSkin = 0;
    if (mm->skin != skin || !Read(mm->descriptor + 0x80u, &descSkin, 8) || descSkin != skin) {
        if (existing) coop_evict_slot(existing);
        if (coopScanComplete) coop_neg_insert(mesh, normal.handle, normal.cache, skin, w);
        InterlockedIncrement64(&s->rej_meta);
        goto out;
    }

    uint32_t parentIdx = 0;
    int parentOk = 0;
    if (!rec.child.parent) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_parent);
        goto out;
    }
    uint32_t pHintHandle = 0;
    if (Span(rec.child.parent, 12u) && Read(rec.child.parent + 8u, &pHintHandle, 4u)) {
        uint32_t hintIdx = pHintHandle & 0x3FFFFFu;
        if (MetaRead(&mgr, hintIdx, &rec.parent, PARENT_NODE_LIMIT) && rec.parent.id.unit == rec.child.parent) {
            parentIdx = hintIdx;
            parentOk = 1;
        }
    }
    if (!parentOk) {
        if (!coop_find_slot_ptr(&mgr, rec.child.parent, &parentIdx)) {
            if (existing) coop_evict_slot(existing);
            InterlockedIncrement64(&s->rej_parent);
            goto out;
        }
        parentOk = MetaRead(&mgr, parentIdx, &rec.parent, PARENT_NODE_LIMIT);
    }
    if (!parentOk || rec.parent.id.unit != rec.child.parent ||
        rec.parent.id.resource != COOP_HUMAN_AVATAR_RESOURCE || rec.parent.nodes != IV_PARENT_NODES ||
        rec.child.externalWorld != rec.parent.world) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_parent);
        goto out;
    }
    rec.parentPresent = 1; rec.worldEqual = 1;
    if (!CoopChainRead(&rec) || rec.chainStatus || !rec.reciprocal) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_parent);
        goto out;
    }
    unsigned char papp[16];
    Resolved pgraph;
    if (!Span(rec.parent.id.unit, 0x70u) || !Read(rec.parent.id.unit + 0x60u, papp, 16) ||
        U64(papp + 8) != expectedAssoc || !Resolve(&rmeta.header, U32(papp + 4), 2u, &pgraph) ||
        pgraph.nodes != IV_PARENT_NODES) {
        if (existing) coop_evict_slot(existing);
        InterlockedIncrement64(&s->rej_parent);
        goto out;
    }

    coop_sync_roster_if_changed(&mgr, 1);
    if (coopReg.active_targets >= COOP_MAX_TARGETS && !existing) {
        /* Sweep dead active slots via O(active_targets) point reads before admitting into a full registry. */
        coop_retire_stale_targets(&mgr, 0);
    }

    coop_mesh_probe probe;
    memset(&probe, 0, sizeof probe);
    probe.mesh = mesh;
    probe.pool = pool;
    probe.graph = optGraph ? optGraph : normal.cache;
    probe.descriptor = mm->descriptor;
    probe.child_unit = rec.child.id.unit;
    probe.parent_unit = rec.parent.id.unit;
    probe.parent_unit_handle = ((uint32_t)rec.parent.id.generation << 22) | (rec.parent.id.index & 0x3FFFFFu);
    probe.parent_unit_gen = rec.parent.id.generation;
    probe.parent_node_count = rec.parent.nodes;
    probe.parent_unit_resource = rec.parent.id.resource;
    probe.garment_resource = rec.child.id.resource;
    probe.node_index = mm->node;
    probe.render_handle = mm->handle;
    probe.world = w;
    probe.skin = skin;
    probe.normal_graph = normal.cache;
    probe.child_unit_index = rec.child.id.index;
    probe.child_unit_gen = rec.child.id.generation;
    probe.parent_unit_index = rec.parent.id.index;
    probe.child_graph_handle = rmeta.graphHandle;
    probe.parent_graph_handle = U32(papp + 4);
    probe.expected_assoc = expectedAssoc;
    probe.garment_ordinal = ordinal;

    uint32_t prevAdmissions = coopReg.admissions;
    uint32_t prevAba = coopReg.aba_rebinds;
    coop_target_slot admitted;
    coop_actor_kind kind = coop_admit_mesh(&coopReg, &probe, &admitted);
    if (coopReg.admissions > prevAdmissions) InterlockedAdd64(&s->dynamic_admissions, (LONG64)(coopReg.admissions - prevAdmissions));
    if (coopReg.aba_rebinds > prevAba) InterlockedAdd64(&s->aba_rebinds, (LONG64)(coopReg.aba_rebinds - prevAba));
    if (kind == COOP_ACTOR_REJECTED) {
        coop_reopen_garment_probe(probe.child_unit, probe.child_unit_gen);
        coop_fast_publish();
        InterlockedIncrement64(&s->rej_admit);
        goto out;
    }

    if (!foundGu->meshes_resolved) {
        coop_resolve_garment_meshes(&mgr, foundGu);
    }
    coop_fill_se_target(&admitted, out_target);
    coop_fast_publish();
    *out_kind = kind;
    matched = 1;

out:
    InterlockedExchange64(&s->garments_cached, (LONG64)coopGarmentCount);
    coopProbeActive = 0;
    ReleaseSRWLockExclusive(&s->metadata);
    InvocationClearFailures();
    return matched;
}

static int coop_capture_passthrough(gw_state *s, coop_target_slot *slot, int evict, int is_mutation, const char *reason) {
    if (evict && slot) coop_evict_slot(slot);
    if (s) InterlockedIncrement64(is_mutation ? &s->capture_mutation_skips : &s->capture_teardown_evicts);
    if (invocationBudget) invocationBudget->status = (uint32_t)IV_RETIRED;
    return reason ? RF(reason) : 0;
}

static int CoopCaptureTarget(gw_state *s, const se_observe_context *ctx, Record *out, RenderMeta *meta, Owner *owner) {
    memset(out, 0, sizeof *out); memset(meta, 0, sizeof *meta); memset(owner, 0, sizeof *owner);
    const se_target *tgt = ctx->target;
    coop_target_slot *slot = coop_lookup_mesh(&coopReg, tgt->mesh);
    uint32_t cIdx = U32(tgt->identity + 36), cGen = U32(tgt->identity + 40);
    uint32_t pIdx = U32(tgt->identity + 44), pGen = U32(tgt->identity + 48);
    uint64_t gRes = U64(tgt->identity + 8);
    if (!slot || !slot->active || slot->child_index != cIdx || slot->child_gen != cGen ||
        slot->parent_index != pIdx || slot->parent_gen != pGen || slot->garment_resource != gRes) {
        return coop_capture_passthrough(s, NULL, 0, 0, "retired_mid_call");
    }

    Manager openMgr, closeMgr;
    if (!CoopManagerRead(&openMgr)) {
        return coop_capture_passthrough(s, NULL, 0, 0, "unit_manager_read");
    }
    if (slot->child_index >= openMgr.capacity || slot->parent_index >= openMgr.capacity ||
        !MetaRead(&openMgr, slot->child_index, &out->child, NODE_LIMIT) ||
        out->child.id.unit != slot->child_unit || out->child.id.generation != slot->child_gen ||
        out->child.id.resource != slot->garment_resource || !cm_garment_find(out->child.id.resource, NULL)) {
        return coop_capture_passthrough(s, slot, 1, 0, "child_unit_retired");
    }
    if (!MetaRead(&openMgr, slot->parent_index, &out->parent, PARENT_NODE_LIMIT) ||
        out->parent.id.unit != slot->parent_unit || out->parent.id.generation != slot->parent_gen ||
        out->parent.id.resource != COOP_HUMAN_AVATAR_RESOURCE || out->parent.nodes != IV_PARENT_NODES ||
        out->child.parent != slot->parent_unit) {
        return coop_capture_passthrough(s, slot, 1, 0, "parent_unit_retired");
    }
    out->parentPresent = 1;
    out->worldEqual = (out->child.externalWorld == out->parent.world);
    if (!out->worldEqual) {
        return coop_capture_passthrough(s, slot, 1, 0, "target_parent_world_mismatch");
    }
    if (!CoopChainRead(out) || out->chainStatus || !out->reciprocal) {
        return coop_capture_passthrough(s, slot, 1, 0, "target_reciprocal_chain");
    }
    if (!RenderRead(&out->child, meta)) {
        return coop_capture_passthrough(s, slot, 1, 0, NULL);
    }
    if (meta->header.world != slot->world ||
        (slot->expected_assoc && meta->header.manager + 0x10u != slot->expected_assoc) ||
        meta->graphHandle != slot->child_graph_handle ||
        meta->graph.object != slot->normal_graph) {
        return coop_capture_passthrough(s, slot, 1, 0, "render_world_or_graph_changed");
    }

    uint32_t ordinal = (uint32_t)(tgt->token % 8u);
    if (ordinal < 1u || ordinal >= meta->meshes || !meta->mesh[ordinal].registered ||
        meta->mesh[ordinal].resolved.object != ctx->call->mesh ||
        meta->mesh[ordinal].descriptor != slot->descriptor ||
        meta->mesh[ordinal].handle != slot->render_handle ||
        (slot->skin && meta->mesh[ordinal].skin != slot->skin)) {
        return coop_capture_passthrough(s, slot, 1, 0, "render_mesh_changed");
    }

    unsigned char papp[16];
    Resolved pgraph;
    if (!Span(out->parent.id.unit, 0x70u) || !Read(out->parent.id.unit + 0x60u, papp, sizeof papp) ||
        U64(papp + 8) != meta->header.manager + 0x10u ||
        (slot->parent_graph_handle && U32(papp + 4) != slot->parent_graph_handle) ||
        !Resolve(&meta->header, U32(papp + 4), 2u, &pgraph) ||
        pgraph.nodes != IV_PARENT_NODES) {
        return coop_capture_passthrough(s, slot, 1, 0, "invocation_parent_graph_binding");
    }

    owner->unit = out->parent.id;
    owner->descriptor.reference = (slot->parent_gen << 22) | (slot->parent_index & 0x3FFFFFu);
    for (uint32_t i = 0; i < coopReg.player_count; i++) {
        if (coopReg.players[i].avatar_unit == slot->parent_unit &&
            coopReg.players[i].avatar_gen == slot->parent_gen) {
            if (coopReg.players[i].avatar_handle) owner->descriptor.reference = coopReg.players[i].avatar_handle;
            owner->peer = coopReg.players[i].peer;
            owner->network = coopReg.players[i].network_id;
            owner->life = coopReg.players[i].life;
            break;
        }
    }

    SavedTarget savedSnapshot;
    memset(&savedSnapshot, 0, sizeof savedSnapshot);
    savedSnapshot.child = out->child;
    savedSnapshot.parent = out->parent;
    savedSnapshot.render = *meta;
    savedSnapshot.owner = *owner;

    if (invocationBudget && !InvocationPayload(out, meta, owner)) {
        uint32_t st = invocationBudget->status;
        int isMutation = (st == IV_POSE_CHANGED || st == IV_HEADER_CHANGED);
        return coop_capture_passthrough(s, slot, !isMutation, isMutation, NULL);
    }

    RenderMeta again;
    if (writerCaptureActive) { samplerTrace.attempted = 1; samplerTrace.beforeValid = 1; samplerTrace.before = *meta; }
    int closingRead = RenderRead(&out->child, &again);
    if (writerCaptureActive) {
        samplerTrace.success = (uint32_t)closingRead;
        samplerTrace.afterState = closingRead ? 2u : 1u;
        samplerTrace.after = again;
        SamplerText(samplerTrace.underlying, sizeof samplerTrace.underlying, closingRead ? "accepted" : renderFailure);
    }
    if (!closingRead) {
        return coop_capture_passthrough(s, slot, 1, 0, "render_metadata_changed");
    }
    if (!CaptureRenderClose(slot->child_index, &savedSnapshot, NULL, out, meta, &again, slot->target_kind)) {
        int structural = again.header.world != meta->header.world ||
            again.header.manager != meta->header.manager ||
            again.graphHandle != meta->graphHandle ||
            again.graph.object != meta->graph.object ||
            ordinal >= again.meshes || !again.mesh[ordinal].registered ||
            again.mesh[ordinal].resolved.object != ctx->call->mesh ||
            again.mesh[ordinal].descriptor != slot->descriptor ||
            again.mesh[ordinal].handle != slot->render_handle ||
            again.mesh[ordinal].skin != meta->mesh[ordinal].skin;
        return coop_capture_passthrough(s, slot, structural, !structural, NULL);
    }

    UnitMeta childAfter, parentAfter;
    if (!MetaRead(&openMgr, slot->child_index, &childAfter, NODE_LIMIT) || memcmp(&childAfter, &out->child, sizeof childAfter) ||
        !MetaRead(&openMgr, slot->parent_index, &parentAfter, PARENT_NODE_LIMIT) || memcmp(&parentAfter, &out->parent, sizeof parentAfter)) {
        return coop_capture_passthrough(s, slot, 1, 1, "target_metadata_changed");
    }
    if (!CoopManagerRead(&closeMgr) || closeMgr.slots != openMgr.slots || closeMgr.generations != openMgr.generations ||
        slot->child_index >= closeMgr.capacity || slot->parent_index >= closeMgr.capacity) {
        return coop_capture_passthrough(s, NULL, 0, 1, "unit_manager_changed");
    }
    Identity closeChildId, closeParentId;
    if (IdentityRead(&closeMgr, slot->child_index, &closeChildId) != 0 ||
        closeChildId.unit != out->child.id.unit || closeChildId.generation != out->child.id.generation ||
        closeChildId.resource != out->child.id.resource ||
        IdentityRead(&closeMgr, slot->parent_index, &closeParentId) != 0 ||
        closeParentId.unit != out->parent.id.unit || closeParentId.generation != out->parent.id.generation ||
        closeParentId.resource != out->parent.id.resource) {
        return coop_capture_passthrough(s, slot, 1, 1, "unit_manager_changed");
    }
    return 1;
}

static void coop_cache_slot_plan(uintptr_t mesh, const unsigned char *payload, const lp_plan *plan) {
    /* Caller holds writer.metadata exclusive lock (slow path WriterPlan recheck==0). */
    if (!mesh || !payload || !plan || !plan->groups || plan->groups > LP_GROUPS) return;
    coop_target_slot *slot = coop_lookup_mesh(&coopReg, mesh);
    if (!slot || !slot->active) return;
    ptrdiff_t idx = slot - coopReg.targets;
    if (idx < 0 || (uint32_t)idx >= COOP_MAX_TARGETS) return;
    uintptr_t manager = U64(payload + 128);
    uintptr_t parentGraph = U64(payload + 160);
    uint32_t childNodes = U32(payload + 184);
    uintptr_t skin = U64(payload + 480);
    uintptr_t bind = U64(payload + 496);
    uint32_t groups = U32(payload + 512);
    uintptr_t sub = U64(payload + 520);
    uint32_t outputCount = U32(payload + 568);
    uintptr_t poolBase = U64(payload + 672);
    unsigned char mraw[80];
    if (!hf || !hf->read || !Address(manager) || !Span(manager, 0x60u) ||
        hf->read(manager + 0x10u, mraw, sizeof mraw) != 0) return;
    uintptr_t handlesBase = U64(mraw + 0x08u);
    uint32_t handlesMask = U32(mraw + 0x30u);
    if (!Address(handlesBase) || !handlesMask) return;
    if (!Address(parentGraph) || !childNodes || childNodes > SM_CAP || !Address(skin) ||
        !Address(bind) || !Address(sub) || !Address(poolBase) || groups != plan->groups || outputCount != plan->output_count) {
        return;
    }
    CoopSlotCache *cc = &coopSlotCache[idx];
    cc->admit_epoch = slot->admit_epoch;
    cc->parent_normal_graph = parentGraph;
    cc->handles_base = handlesBase;
    cc->handles_mask = handlesMask;
    cc->child_nodes = childNodes;
    cc->mesh_node = plan->mesh_node;
    cc->groups = plan->groups;
    cc->output_count = plan->output_count;
    cc->skin = skin;
    cc->bind = bind;
    cc->sub = sub;
    cc->pool_base = poolBase;
    cc->map = plan->map;
    memcpy(cc->group, plan->group, sizeof cc->group);
    cc->valid = 1;
}

static cm_status coop_fast_inv3x4(const cm_render48 *r, cm_mat4 *out) {
    double a = r->v[0], b = r->v[1], c = r->v[2];
    double d = r->v[4], e = r->v[5], f = r->v[6];
    double g = r->v[8], h = r->v[9], i = r->v[10];
    for (unsigned n = 0; n < 12; n++) if (!isfinite(r->v[n])) return CM_NONFINITE;
    double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!isfinite(det)) return CM_NONFINITE;
    if (det == 0.0) return CM_SINGULAR;
    cm_mat4 v = {{
        (e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det, 0.0,
        (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det, 0.0,
        (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det, 0.0,
        0.0, 0.0, 0.0, 1.0
    }};
    for (unsigned j = 0; j < 3; j++) {
        v.v[j * 4 + 3] = -(v.v[j * 4] * r->v[3] + v.v[j * 4 + 1] * r->v[7] + v.v[j * 4 + 2] * r->v[11]);
    }
    for (unsigned n = 0; n < 16; n++) if (!isfinite(v.v[n])) return CM_NONFINITE;
    *out = v;
    return CM_OK;
}

/* Exact SE(3) rigid alignment mapping P-19 boss-space into Compact LEGO RightWeapon (source 48, child of RightHand source 38):
 * - Places P-19 authoredGripCenter (0.0, -0.077678, 0.0) concentrically on the C-claw bore axis (X_48 = 0.0, Z_48 = 0.0)
 *   at Y_48 = +0.028 m so megaphone_body (Z_w >= +0.0644 m -> Y_48 >= +0.0924 m) clears the C-claw top rim (Y_48 = +0.0851 m).
 * - Applies exact +25.171126 deg bore twist around +Y_48 (atan2(-source_rest[48].v[2], source_rest[48].v[0])) so P-19's
 *   barrel (+Y_w) points at 0.000 deg yaw (dead-straight forward in chest sagittal plane) across all arm_policy hinge angles. */
static const cm_mat4 COOP_P19_CLAW48_FROM_BOSS = {{
     0.90504150727412602, -0.42532325366828705, 0.0, -0.033038259698445198,
     0.0,                  0.0,                 1.0,  0.028000000000000001,
    -0.42532325366828705, -0.90504150727412602, 0.0, -0.070301814202039556,
     0.0,                  0.0,                 0.0,  1.0
}};

static int coop_p19_topology_well_formed(const Topology topo[COOP_P19_CHILD_NODES]) {
    for (uint32_t i = 0; i < COOP_P19_CHILD_NODES; i++) {
        if (topo[i].type == 2u) {
            if (topo[i].node >= IV_PARENT_NODES) return 0;
        } else if (topo[i].type == 1u) {
            if (topo[i].node >= i) return 0;
        } else if (!(i == 0u && topo[i].type == 0u && topo[i].node == 0u)) {
            return 0;
        }
    }
    return 1;
}

static int coop_p19_is_wielded_parent_node(uint32_t pnode) {
    /* Right shoulder/elbow/wrist/attach_hand_r subtree (67..88) or active chest weapon-aim node (32..33).
     * Strictly excludes hip/thigh pistol holster (node 11, pelvis/legs 9..20), back/sling/knife (21..31), left arm (42..64). */
    return (pnode >= 67u && pnode <= 88u) || pnode == 32u || pnode == 33u;
}

static int coop_p19_boss_ext_parent(const Topology topo[COOP_P19_CHILD_NODES], uint32_t *out_parent_node) {
    uint32_t cur = COOP_P19_BOSS_NODE;
    for (unsigned hop = 0; hop < 8u && cur < COOP_P19_CHILD_NODES; hop++) {
        if (topo[cur].type == 2u) {
            if (topo[cur].node >= IV_PARENT_NODES) return 0;
            if (out_parent_node) *out_parent_node = topo[cur].node;
            return 1;
        }
        if (topo[cur].type != 1u || topo[cur].node >= cur) return 0;
        cur = topo[cur].node;
    }
    return 0;
}

static int coop_p19_in_boss_subtree(const Topology topo[COOP_P19_CHILD_NODES], uint32_t node) {
    uint32_t cur = node;
    for (unsigned hop = 0; hop < COOP_P19_CHILD_NODES && cur < COOP_P19_CHILD_NODES; hop++) {
        if (cur == COOP_P19_BOSS_NODE) return 1;
        if (topo[cur].type != 1u || topo[cur].node >= cur) return 0;
        cur = topo[cur].node;
    }
    return 0;
}

static void coop_p19_mat4_from_r48(const cm_render48 *r, cm_mat4 *out) {
    memset(out, 0, sizeof *out);
    for (unsigned i = 0; i < 12u; i++) out->v[i] = (double)r->v[i];
    out->v[15] = 1.0;
}

static cm_status coop_p19_mul_mat4(const cm_mat4 *a, const cm_mat4 *b, cm_mat4 *out) {
    cm_mat4 res;
    memset(&res, 0, sizeof res);
    res.v[15] = 1.0;
    for (unsigned r = 0; r < 3u; r++) {
        for (unsigned c = 0; c < 4u; c++) {
            double v = (a->v[r * 4u + 0u] * b->v[0u * 4u + c] +
                        a->v[r * 4u + 1u] * b->v[1u * 4u + c]) +
                        a->v[r * 4u + 2u] * b->v[2u * 4u + c];
            if (c == 3u) v += a->v[r * 4u + 3u];
            if (!isfinite(v)) return CM_NONFINITE;
            res.v[r * 4u + c] = v;
        }
    }
    *out = res;
    return CM_OK;
}

static cm_status coop_p19_check_rigid(const cm_mat4 *m, double tol) {
    for (unsigned i = 0; i < 16u; i++) if (!isfinite(m->v[i])) return CM_NONFINITE;
    if (m->v[12] != 0.0 || m->v[13] != 0.0 || m->v[14] != 0.0 || m->v[15] != 1.0) return CM_BASIS;
    double a = m->v[0], b = m->v[1], c = m->v[2];
    double d = m->v[4], e = m->v[5], f = m->v[6];
    double g = m->v[8], h = m->v[9], k = m->v[10];
    double dt = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (!isfinite(dt) || dt <= 0.0) return CM_REFLECTION;
    if (fabs(dt - 1.0) > tol * 2.0) return CM_SHEAR;
    const double cols[3][3] = {{a, d, g}, {b, e, h}, {c, f, k}};
    for (unsigned r = 0; r < 3u; r++) {
        for (unsigned j = 0; j < 3u; j++) {
            double dot = (cols[r][0] * cols[j][0] + cols[r][1] * cols[j][1]) + cols[r][2] * cols[j][2] - (r == j ? 1.0 : 0.0);
            if (!isfinite(dot) || fabs(dot) > tol) return CM_BASIS;
        }
    }
    return CM_OK;
}

static cm_status coop_p19_orthonormalize_se3(const cm_mat4 *in, cm_mat4 *out) {
    cm_status rs = coop_p19_check_rigid(in, 1e-5);
    if (rs != CM_OK) return rs;
    double c0[3] = {in->v[0], in->v[4], in->v[8]};
    double c1[3] = {in->v[1], in->v[5], in->v[9]};
    double n0 = sqrt((c0[0] * c0[0] + c0[1] * c0[1]) + c0[2] * c0[2]);
    if (!isfinite(n0) || n0 <= 1e-8) return CM_SINGULAR;
    c0[0] /= n0; c0[1] /= n0; c0[2] /= n0;
    double d01 = (c0[0] * c1[0] + c0[1] * c1[1]) + c0[2] * c1[2];
    c1[0] -= d01 * c0[0]; c1[1] -= d01 * c0[1]; c1[2] -= d01 * c0[2];
    double n1 = sqrt((c1[0] * c1[0] + c1[1] * c1[1]) + c1[2] * c1[2]);
    if (!isfinite(n1) || n1 <= 1e-8) return CM_SINGULAR;
    c1[0] /= n1; c1[1] /= n1; c1[2] /= n1;
    double c2[3] = {
        c0[1] * c1[2] - c0[2] * c1[1],
        c0[2] * c1[0] - c0[0] * c1[2],
        c0[0] * c1[1] - c0[1] * c1[0]
    };
    cm_mat4 res = *in;
    res.v[0] = c0[0]; res.v[1] = c1[0]; res.v[2]  = c2[0];
    res.v[4] = c0[1]; res.v[5] = c1[1]; res.v[6]  = c2[1];
    res.v[8] = c0[2]; res.v[9] = c1[2]; res.v[10] = c2[2];
    res.v[12] = 0.0;  res.v[13] = 0.0;  res.v[14] = 0.0; res.v[15] = 1.0;
    rs = coop_p19_check_rigid(&res, 1e-12);
    if (rs != CM_OK) return rs;
    *out = res;
    return CM_OK;
}

static cm_status coop_p19_inv3x4_nonsingular(const cm_render48 *r, cm_mat4 *out) {
    double a = r->v[0], b = r->v[1], c = r->v[2];
    double d = r->v[4], e = r->v[5], f = r->v[6];
    double g = r->v[8], h = r->v[9], i = r->v[10];
    for (unsigned n = 0; n < 12u; n++) if (!isfinite(r->v[n])) return CM_NONFINITE;
    double dt = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!isfinite(dt) || fabs(dt) < 1e-6) return CM_SINGULAR;
    return coop_fast_inv3x4(r, out);
}

static cm_status coop_p19_to_rows(const cm_mat4 *in, int require_rigid, cm_render48 *out) {
    if (in->v[12] != 0.0 || in->v[13] != 0.0 || in->v[14] != 0.0 || in->v[15] != 1.0) return CM_BASIS;
    cm_render48 tmp;
    for (unsigned i = 0; i < 12u; i++) {
        double dv = in->v[i];
        if (!isfinite(dv) || fabs(dv) > (double)FLT_MAX) return CM_NONFINITE;
        float fv = (fabs(dv) < (double)FLT_MIN) ? 0.0f : (float)dv;
        if (!isfinite(fv)) return CM_NONFINITE;
        if (fabsf(fv) < FLT_MIN) fv = 0.0f;
        tmp.v[i] = fv;
    }
    if (require_rigid) {
        cm_mat4 q;
        coop_p19_mat4_from_r48(&tmp, &q);
        cm_status rs = coop_p19_check_rigid(&q, 2e-6);
        if (rs != CM_OK) return rs;
    }
    *out = tmp;
    return CM_OK;
}

static void coop_p19_evict_stale_locked(gw_state *s, uintptr_t mesh, uint32_t expected_epoch) {
    AcquireSRWLockExclusive(&s->metadata);
    int dirty = 0;
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        CoopP19Slot *ps = &coopP19Slots[i];
        if (ps->active && ps->mesh == mesh && (!expected_epoch || ps->admit_epoch == expected_epoch)) {
            coop_reopen_p19_probe(ps->child_unit, ps->child_gen);
            memset(ps, 0, sizeof *ps);
            dirty = 1;
        }
    }
    if (dirty) {
        coop_neg_advance_epoch();
        coop_fast_publish();
    }
    ReleaseSRWLockExclusive(&s->metadata);
}

static int coop_p19_try_admit(gw_state *s, uintptr_t mesh, uintptr_t pool,
                              CoopP19Slot *out_ps, Manager *out_mgr, uint32_t *out_idx) {
    int ok = 0;
    AcquireSRWLockExclusive(&s->metadata);
    coopProbeActive = 1;
    coopProbeReads = coopProbeBytes = 0;

    Manager mgr;
    if (!CoopManagerRead(&mgr)) goto out;
    InterlockedExchange64(&s->unit_cap, (LONG64)mgr.capacity);
    if (!coopLastMgr.capacity) coopLastMgr = mgr;

    unsigned char mfull[0xD0];
    if (!Span(mesh, sizeof mfull) || !Read(mesh, mfull, sizeof mfull) ||
        U64(mfull) != engine + 0x1688950u || U32(mfull + 8u) != 3u) {
        goto out;
    }
    Ref normal = {U32(mfull + 0x30u), U32(mfull + 0x34u), U64(mfull + 0x38u)};
    uintptr_t skin = U64(mfull + 0x70u);
    uintptr_t bind = U64(mfull + 0x80u);
    uint32_t groups = U32(mfull + 0x90u);
    uintptr_t sub = U64(mfull + 0x98u);
    uint32_t outputCount = U32(mfull + 0xC8u);
    if (!skin || !Address(skin) || !bind || !Address(bind) || !sub || !Address(sub) ||
        !groups || groups > LP_GROUPS || outputCount > UINT32_MAX / 48u ||
        !normal.handle || normal.handle == 0xFFFFFFu || !Address(normal.cache)) {
        goto out;
    }

    uintptr_t w = pool - 0x318u;
    unsigned char whdr[32];
    uintptr_t rmanager = 0u;
    RHeader rhdr;
    Resolved ngraph;
    if (!Span(w, 0x6B0u) || !Read(w, whdr, sizeof whdr) ||
        U64(whdr) != engine + 0x1672E70u || U32(whdr + 8u) != 1u ||
        U64(whdr + 0x10u) != engine + 0x168B5A0u || U64(whdr + 0x18u) != engine + 0x16729A8u ||
        !Pointer(w + 0x150u, &rmanager) || !HeaderRead(rmanager, &rhdr) || rhdr.world != w ||
        !Resolve(&rhdr, normal.handle, 2u, &ngraph) ||
        ngraph.object != normal.cache || ngraph.nodes != COOP_P19_CHILD_NODES || normal.node >= COOP_P19_CHILD_NODES) {
        goto out;
    }

    uintptr_t expectedAssoc = rhdr.manager + 0x10u;
    /* Refresh player garments/P-19 on admission so ABA respawns rebind on frame 1. */
    coop_discover_player_garments(&mgr);
    CoopP19Unit *foundPu = NULL;
    uint32_t matchCount = 0u;
    for (uint32_t i = 0; i < coopP19UnitCount; i++) {
        if (coopP19Units[i].association == expectedAssoc && coopP19Units[i].app_graph_handle == normal.handle) {
            foundPu = &coopP19Units[i];
            matchCount++;
        }
    }
    if (matchCount != 1u || !foundPu) goto out;

    UnitMeta child, parent;
    memset(&child, 0, sizeof child);
    memset(&parent, 0, sizeof parent);
    if (!MetaRead(&mgr, foundPu->index, &child, NODE_LIMIT) ||
        child.id.unit != foundPu->unit || child.id.generation != foundPu->generation ||
        child.id.resource != COOP_P19_STUD_BLASTER_RESOURCE ||
        child.nodes != COOP_P19_CHILD_NODES || !child.parent || !child.topology) {
        goto out;
    }

    Topology topo[COOP_P19_CHILD_NODES];
    if (!Span(child.topology, sizeof topo) || !Read(child.topology, topo, sizeof topo) ||
        !coop_p19_topology_well_formed(topo) || coop_p19_in_boss_subtree(topo, normal.node)) {
        goto out;
    }

    uint32_t pIdx = 0u, clawIdx = 0u;
    uint8_t pGen = 0u, clawGen = 0u;
    uintptr_t clawUnit = 0u;
    if (!coop_parent_find_right_claw(&mgr, child.parent, &pIdx, &pGen, &clawUnit, &clawIdx, &clawGen) ||
        !MetaRead(&mgr, pIdx, &parent, PARENT_NODE_LIMIT) ||
        parent.id.unit != child.parent || parent.id.generation != pGen ||
        parent.id.resource != COOP_HUMAN_AVATAR_RESOURCE || parent.nodes != IV_PARENT_NODES ||
        child.externalWorld != parent.world) {
        coop_remove_p19_index(foundPu->index);
        coop_fast_publish();
        goto out;
    }

    Record chainRec;
    memset(&chainRec, 0, sizeof chainRec);
    chainRec.child = child;
    chainRec.parent = parent;
    if (!CoopChainRead(&chainRec) || chainRec.chainStatus || !chainRec.reciprocal) {
        goto out;
    }

    unsigned char papp[16];
    Resolved pgraph;
    if (!Span(parent.id.unit, 0x70u) || !Read(parent.id.unit + 0x60u, papp, sizeof papp) ||
        U64(papp + 8u) != expectedAssoc || !Resolve(&rhdr, U32(papp + 4u), 2u, &pgraph) ||
        pgraph.nodes != IV_PARENT_NODES) {
        goto out;
    }

    /* Locate unique registered descriptor on P-19 (Unit+0xC8 <= 16, e.g. 9 meshes) matching `mesh`. */
    uint32_t rmeshes = 0u;
    uintptr_t meshEntries = 0u;
    uintptr_t entries[COOP_P19_MESH_LIMIT * 2u];
    if (!Read(child.id.unit + 0xC8u, &rmeshes, 4u) || !rmeshes || rmeshes > COOP_P19_MESH_LIMIT ||
        !Read(child.id.unit + 0xD0u, &meshEntries, 8u) || !Span(meshEntries, (size_t)rmeshes * 16u) ||
        !Read(meshEntries, entries, (size_t)rmeshes * 16u)) {
        goto out;
    }
    uintptr_t matchedDesc = 0u;
    uint32_t matchedRenderHandle = 0u, mmatches = 0u;
    for (uint32_t i = 0; i < rmeshes; i++) {
        uintptr_t desc = entries[i * 2u];
        unsigned char d[16], dsrc[16];
        uintptr_t descSkin = 0u;
        if (!Span(desc, 0xDCu) || !Read(desc, d, sizeof d) || !Read(desc + 0x90u, dsrc, sizeof dsrc)) goto out;
        uint32_t dHandle = U32(d + 4u);
        uintptr_t dAssoc = U64(d + 8u);
        if (dAssoc == expectedAssoc && dHandle != 0xFFFFFFu) {
            Resolved mres;
            if (!Resolve(&rhdr, dHandle, 3u, &mres)) goto out;
            if (mres.object == mesh) {
                if (U64(dsrc) != child.id.unit + 0x60u || U32(dsrc + 8u) != normal.node ||
                    !Read(desc + 0x80u, &descSkin, 8u) || descSkin != skin) {
                    goto out;
                }
                matchedDesc = desc;
                matchedRenderHandle = dHandle;
                mmatches++;
            }
        }
    }
    if (mmatches != 1u || !matchedDesc) goto out;

    /* Validate SkinData, map, bind, directory, and subrecord group palettes identically to lp_capture. */
    unsigned char shdr[16];
    if (!Span(skin, 16u) || !Read(skin, shdr, sizeof shdr)) goto out;
    uint32_t nbones = U32(shdr);
    uint32_t mapOff = U32(shdr + 8u);
    uint32_t dirOff = U32(shdr + 12u);
    if (!nbones || nbones > LP_BONES || !dirOff ||
        !Span(skin, (size_t)mapOff + (size_t)nbones * 4u) ||
        !Span(skin, (size_t)dirOff + 4u)) {
        goto out;
    }
    uintptr_t mapPtr = skin + mapOff;
    uintptr_t dirPtr = skin + dirOff;
    uint32_t mappedBones[LP_BONES] = {0};
    if (!Read(mapPtr, mappedBones, (size_t)nbones * 4u)) goto out;
    for (uint32_t b = 0; b < nbones; b++) {
        if (mappedBones[b] >= COOP_P19_CHILD_NODES || mappedBones[b] == normal.node ||
            !coop_p19_in_boss_subtree(topo, mappedBones[b])) {
            goto out;
        }
    }
    cm_render48 bindRows[LP_BONES];
    if (!Span(bind, (size_t)nbones * 48u) || !Read(bind, bindRows, (size_t)nbones * 48u)) goto out;
    for (uint32_t b = 0; b < nbones; b++) {
        for (uint32_t f = 0; f < 12u; f++) {
            if (!isfinite(bindRows[b].v[f])) goto out;
        }
    }
    uint32_t dirGroups = 0u;
    if (!Read(dirPtr, &dirGroups, 4u) || !dirGroups || dirGroups > LP_GROUPS) goto out;
    unsigned char dirBuf[4u + 8u * LP_GROUPS];
    if (!Span(dirPtr, 4u + 8u * (size_t)dirGroups) || !Read(dirPtr, dirBuf, 4u + 8u * (size_t)dirGroups)) goto out;
    unsigned char subBuf[LP_GROUPS * 40u];
    if (!Span(sub, (size_t)groups * 40u) || !Read(sub, subBuf, (size_t)groups * 40u)) goto out;

    lp_group parsedGroups[LP_GROUPS];
    memset(parsedGroups, 0, sizeof parsedGroups);
    for (uint32_t i = 0; i < groups; i++) {
        const unsigned char *r = subBuf + i * 40u;
        uint32_t q = U32(r + 24u);
        if (q >= dirGroups) goto out;
        uint32_t palOff = U32(dirBuf + 4u + 8u * q);
        uint32_t palCount = U32(dirBuf + 8u + 8u * q);
        if (!palCount || palCount > LP_BONES || !Span(dirPtr, (size_t)palOff + (size_t)palCount * 4u)) goto out;
        uint32_t palEntries[LP_BONES];
        if (!Read(dirPtr + palOff, palEntries, (size_t)palCount * 4u)) goto out;
        for (uint32_t k = 0; k < palCount; k++) {
            if (palEntries[k] >= nbones) goto out;
        }
        parsedGroups[i].palette = dirPtr + palOff;
        parsedGroups[i].count = palCount;
        for (unsigned t = 0; t < 2u; t++) {
            uint32_t encoded = U32(r + 28u + 4u * t);
            if (encoded % 3u != 0u) goto out;
            uint32_t at = encoded / 3u;
            if (at > outputCount || palCount > outputCount - at) goto out;
            parsedGroups[i].offset[t] = (uint64_t)at * 48ull;
        }
    }

    coop_sync_roster_if_changed(&mgr, 0);
    int existingIdx = -1, freeIdx = -1;
    for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
        if (coopP19Slots[i].active) {
            if (coopP19Slots[i].mesh == mesh) { existingIdx = (int)i; break; }
        } else if (freeIdx < 0) {
            freeIdx = (int)i;
        }
    }
    if (existingIdx < 0 && freeIdx < 0) {
        coop_retire_stale_targets(&mgr, 0u);
        for (uint32_t i = 0; i < COOP_P19_SLOT_LIMIT; i++) {
            if (!coopP19Slots[i].active) { freeIdx = (int)i; break; }
        }
    }
    int slotPick = (existingIdx >= 0) ? existingIdx : freeIdx;
    if (slotPick < 0) goto out;

    uint32_t epoch = coopP19NextEpoch++;
    if (!epoch) epoch = coopP19NextEpoch++;
    CoopP19Slot *ps = &coopP19Slots[slotPick];
    memset(ps, 0, sizeof *ps);
    ps->active = 1;
    ps->admit_epoch = epoch;
    ps->mesh = mesh;
    ps->world = w;
    ps->descriptor = matchedDesc;
    ps->render_handle = matchedRenderHandle;
    ps->child_graph_handle = normal.handle;
    ps->parent_graph_handle = U32(papp + 4u);
    ps->expected_assoc = expectedAssoc;
    ps->normal_graph = normal.cache;
    ps->parent_normal_graph = pgraph.object;
    ps->handles_base = rhdr.handles;
    ps->handles_mask = rhdr.mask;
    ps->child_unit = child.id.unit;
    ps->child_index = child.id.index;
    ps->child_gen = child.id.generation;
    ps->parent_unit = parent.id.unit;
    ps->parent_index = parent.id.index;
    ps->parent_gen = parent.id.generation;
    ps->claw_unit = clawUnit;
    ps->claw_index = clawIdx;
    ps->claw_gen = clawGen;
    ps->topology_ptr = child.topology;
    ps->actor_kind = coop_p19_classify_parent(parent.id.unit, parent.id.index, parent.id.generation);
    ps->mesh_node = normal.node;
    ps->groups = groups;
    ps->output_count = outputCount;
    ps->nbones = (uint8_t)nbones;
    ps->skin = skin;
    ps->bind = bind;
    ps->sub = sub;
    ps->map = mapPtr;
    memcpy(ps->mapped_bones, mappedBones, sizeof mappedBones);
    memcpy(ps->group, parsedGroups, sizeof parsedGroups);

    foundPu->parent_unit = parent.id.unit;
    foundPu->parent_index = parent.id.index;
    foundPu->parent_gen = parent.id.generation;
    foundPu->claw_unit = clawUnit;
    foundPu->claw_index = clawIdx;
    foundPu->claw_gen = clawGen;
    if (!foundPu->meshes_resolved) {
        coop_resolve_p19_meshes(&mgr, foundPu);
    }
    coop_fast_publish();
    *out_ps = *ps;
    *out_mgr = mgr;
    *out_idx = (uint32_t)slotPick;
    ok = 1;

out:
    coopProbeActive = 0;
    ReleaseSRWLockExclusive(&s->metadata);
    InvocationClearFailures();
    return ok;
}

static int coop_p19_fast_run_slot(gw_state *s, uintptr_t mesh, uintptr_t pool, uintptr_t optGraph,
                                  uintptr_t caller, gw_slot *slot, uint32_t entry_csr,
                                  const CoopP19Slot *ps_in, const Manager *mgr_in, uint32_t p19Idx,
                                  int allowRebind, coop_actor_kind *out_kind, uint32_t *out_route) {
    const CoopP19Slot ps = *ps_in;
    const Manager mgr = *mgr_in;
    int isNormal = (caller == engine + 0x258AABu && optGraph == ps.normal_graph);
    int isGrouped = (caller == engine + 0x258E19u && !optGraph);
    if (!isNormal && !isGrouped) return -1;
    if (ps.mesh_node >= COOP_P19_CHILD_NODES || !ps.nbones || ps.nbones > LP_BONES) return -1;

    unsigned char mbuf[0xA0];
    if (hf->read(mesh + 0x30u, mbuf, sizeof mbuf) != 0) return -1;
    if (U32(mbuf + 0x00u) != ps.mesh_node || U32(mbuf + 0x04u) != ps.child_graph_handle ||
        U64(mbuf + 0x08u) != ps.normal_graph || U64(mbuf + 0x40u) != ps.skin ||
        U64(mbuf + 0x50u) != ps.bind || U32(mbuf + 0x60u) != ps.groups ||
        U64(mbuf + 0x68u) != ps.sub || U32(mbuf + 0x98u) != ps.output_count) {
        coop_p19_evict_stale_locked(s, mesh, ps.admit_epoch);
        if (allowRebind) {
            CoopP19Slot rebound;
            Manager reboundMgr;
            uint32_t reboundIdx = 0u;
            if (coop_p19_try_admit(s, mesh, pool, &rebound, &reboundMgr, &reboundIdx)) {
                return coop_p19_fast_run_slot(s, mesh, pool, optGraph, caller, slot, entry_csr,
                                              &rebound, &reboundMgr, reboundIdx, 0, out_kind, out_route);
            }
        }
        return -1;
    }

    uintptr_t livePoolBase = 0u;
    if (hf->read(pool + 0x170u, &livePoolBase, 8u) != 0 ||
        !Address(livePoolBase) || !Span(livePoolBase, (size_t)ps.output_count * 48u)) {
        return -1;
    }

    /* Verify live child (P-19), parent (107-node avatar), AND sibling LEGO right-claw garment slots/generations + parent links. */
    if (ps.child_index >= mgr.capacity || ps.parent_index >= mgr.capacity || ps.claw_index >= mgr.capacity) return -1;
    uint8_t cg = 0u, pg = 0u, clg = 0u;
    uintptr_t cu = 0u, pu = 0u, clu = 0u, cpar = 0u, clpar = 0u, ctopoPtr = 0u;
    if (hf->read(mgr.generations + ps.child_index, &cg, 1u) != 0 ||
        hf->read(mgr.slots + (uintptr_t)ps.child_index * 8u, &cu, 8u) != 0 ||
        hf->read(mgr.generations + ps.parent_index, &pg, 1u) != 0 ||
        hf->read(mgr.slots + (uintptr_t)ps.parent_index * 8u, &pu, 8u) != 0 ||
        hf->read(mgr.generations + ps.claw_index, &clg, 1u) != 0 ||
        hf->read(mgr.slots + (uintptr_t)ps.claw_index * 8u, &clu, 8u) != 0) {
        return -1;
    }
    int unitAlive = (cu == ps.child_unit && cg == ps.child_gen &&
                     pu == ps.parent_unit && pg == ps.parent_gen &&
                     clu == ps.claw_unit && clg == ps.claw_gen &&
                     Span(cu, 0x1E8u) && Span(clu, 0x1E8u) &&
                     hf->read(cu + 0x98u, &ctopoPtr, 8u) == 0 && ctopoPtr == ps.topology_ptr &&
                     hf->read(cu + 0x1D0u, &cpar, 8u) == 0 && cpar == pu &&
                     hf->read(clu + 0x1D0u, &clpar, 8u) == 0 && clpar == pu);
    if (!unitAlive) {
        coop_p19_evict_stale_locked(s, mesh, ps.admit_epoch);
        if (allowRebind) {
            CoopP19Slot rebound;
            Manager reboundMgr;
            uint32_t reboundIdx = 0u;
            if (coop_p19_try_admit(s, mesh, pool, &rebound, &reboundMgr, &reboundIdx)) {
                return coop_p19_fast_run_slot(s, mesh, pool, optGraph, caller, slot, entry_csr,
                                              &rebound, &reboundMgr, reboundIdx, 0, out_kind, out_route);
            }
        }
        return -1;
    }

    /* Live wielded-vs-holstered gate: read P-19's 35-node topology and check boss's external parent node.
     * When holstered at hip (node 11 `pistol`, etc.), pass through 100% untouched! */
    Topology topo[COOP_P19_CHILD_NODES];
    if (!Span(ps.topology_ptr, sizeof topo) || hf->read(ps.topology_ptr, topo, sizeof topo) != 0 ||
        !coop_p19_topology_well_formed(topo) || coop_p19_in_boss_subtree(topo, ps.mesh_node)) {
        return -1;
    }
    uint32_t extParentNode = UINT32_MAX;
    if (!coop_p19_boss_ext_parent(topo, &extParentNode) || !coop_p19_is_wielded_parent_node(extParentNode)) {
        return -1; /* Holstered / stowed -> passthrough cleanly untouched! */
    }

    unsigned char papp[16];
    if (!Span(ps.parent_unit, 0x70u) || hf->read(ps.parent_unit + 0x60u, papp, sizeof papp) != 0) return -1;
    uint32_t pslot = ps.parent_graph_handle & ps.handles_mask;
    uint32_t liveParentHandle = 0u;
    if ((ps.expected_assoc && U64(papp + 8u) != ps.expected_assoc) ||
        (ps.parent_graph_handle && U32(papp + 4u) != ps.parent_graph_handle) ||
        !pslot || hf->read(ps.handles_base + (uintptr_t)pslot * 4u, &liveParentHandle, 4u) != 0 ||
        liveParentHandle != ps.parent_graph_handle) {
        coop_p19_evict_stale_locked(s, mesh, ps.admit_epoch);
        return -1;
    }

    unsigned char cgh[56], pgh[56];
    if (!Span(ps.normal_graph, 56u) || hf->read(ps.normal_graph, cgh, 56u) != 0 ||
        U64(cgh) != engine + 0x16880B0u || U32(cgh + 8u) != 2u ||
        U32(cgh + 0x10u) != COOP_P19_CHILD_NODES || U32(cgh + 0x28u) != COOP_P19_CHILD_NODES) {
        return -1;
    }
    uintptr_t carr0 = U64(cgh + 0x18u), carr1 = U64(cgh + 0x30u);
    const size_t cbytes = (size_t)COOP_P19_CHILD_NODES * 48u;
    if (!Span(carr0, cbytes) || !Span(carr1, cbytes)) return -1;

    if (!Span(ps.parent_normal_graph, 56u) || hf->read(ps.parent_normal_graph, pgh, 56u) != 0 ||
        U64(pgh) != engine + 0x16880B0u || U32(pgh + 8u) != 2u ||
        U32(pgh + 0x10u) != IV_PARENT_NODES || U32(pgh + 0x28u) != IV_PARENT_NODES) {
        return -1;
    }
    uintptr_t parr0 = U64(pgh + 0x18u), parr1 = U64(pgh + 0x30u);
    const size_t pbytes = (size_t)IV_PARENT_NODES * 48u;
    if (!Span(parr0, pbytes) || !Span(parr1, pbytes)) return -1;

    unsigned char *raw = slot->record.payload;
    if (hf->read(carr0, raw + 1024u, cbytes) != 0 ||
        hf->read(carr1, raw + 7168u, cbytes) != 0 ||
        hf->read(parr0, raw + 13312u, pbytes) != 0 ||
        hf->read(parr1, raw + 18448u, pbytes) != 0) {
        return -1;
    }

    sm_result *math = (sm_result *)(raw + SM_RAW_BYTES);
    _mm_setcsr(0x1f80u);
    const cm_render48 *parents[2] = {(const cm_render48 *)(raw + 13312u), (const cm_render48 *)(raw + 18448u)};
    const cm_render48 *graphs[2] = {(const cm_render48 *)(raw + 1024u), (const cm_render48 *)(raw + 7168u)};
    const uintptr_t parrs[2] = {parr0, parr1};
    cm_render48 *outputs[2] = {math->current, math->previous};
    int mathOk = 1;
    uint32_t poseHits = 0u;
    for (unsigned temporal = 0; temporal < 2u; temporal++) {
        cm_render48 packed[CM_SOURCE];
        uint32_t pck = (coop_hash_ptr(ps.parent_normal_graph ^ (parrs[temporal] << 3)) ^ temporal) & COOP_POSE_CACHE_MASK;
        CoopParentPoseEntry *pe = &coopPoseCache[pck];
        int poseCached = 0;
        AcquireSRWLockShared(&pe->lock);
        if (pe->valid && pe->parent_graph == ps.parent_normal_graph && pe->arr_ptr == parrs[temporal] &&
            memcmp(pe->parent_in, parents[temporal], pbytes) == 0) {
            memcpy(packed, pe->source_packed, sizeof packed);
            poseCached = 1;
        }
        ReleaseSRWLockShared(&pe->lock);

        cm_status st = CM_OK;
        if (poseCached) {
            poseHits++;
        } else {
            cm_mat4 h;
            st = coop_fast_inv3x4(&parents[temporal][100], &h);
            if (st == CM_OK) {
                st = cm_solve_parent(s->rig, parents[temporal], IV_PARENT_NODES, &h, &slot->work, packed);
            }
            if (st == CM_OK) {
                AcquireSRWLockExclusive(&pe->lock);
                pe->parent_graph = ps.parent_normal_graph;
                pe->arr_ptr = parrs[temporal];
                memcpy(pe->parent_in, parents[temporal], pbytes);
                memcpy(pe->source_packed, packed, sizeof packed);
                pe->valid = 1;
                ReleaseSRWLockExclusive(&pe->lock);
            }
        }
        if (st != CM_OK) { mathOk = 0; break; }

        /* Verify character root (parents[t][100]), LEGO C-claw (packed[38] & packed[48]), and native wrist (parents[t][71]) are finite & non-singular/rigid. */
        cm_mat4 mCharWorld, mClaw38, mClaw48, mNativeWristInv, mClawWorld, mBossRaw, mBossOut, mBossInInv, mDelta;
        coop_p19_mat4_from_r48(&parents[temporal][100], &mCharWorld);
        coop_p19_mat4_from_r48(&packed[38], &mClaw38);
        coop_p19_mat4_from_r48(&packed[48], &mClaw48);
        if (coop_p19_check_rigid(&mCharWorld, 1e-5) != CM_OK ||
            coop_p19_check_rigid(&mClaw38, 1e-5) != CM_OK ||
            coop_p19_check_rigid(&mClaw48, 1e-5) != CM_OK ||
            coop_p19_inv3x4_nonsingular(&parents[temporal][71], &mNativeWristInv) != CM_OK ||
            coop_p19_mul_mat4(&mCharWorld, &mClaw48, &mClawWorld) != CM_OK ||
            coop_p19_mul_mat4(&mClawWorld, &COOP_P19_CLAW48_FROM_BOSS, &mBossRaw) != CM_OK ||
            coop_p19_orthonormalize_se3(&mBossRaw, &mBossOut) != CM_OK ||
            coop_p19_inv3x4_nonsingular(&graphs[temporal][COOP_P19_BOSS_NODE], &mBossInInv) != CM_OK ||
            coop_p19_mul_mat4(&mBossOut, &mBossInInv, &mDelta) != CM_OK) {
            mathOk = 0;
            break;
        }

        memcpy(outputs[temporal], graphs[temporal], cbytes);
        for (uint32_t n = 0; n < COOP_P19_CHILD_NODES; n++) {
            if (!coop_p19_in_boss_subtree(topo, n)) continue;
            int isMappedBone = (n == COOP_P19_BOSS_NODE);
            for (uint32_t b = 0; !isMappedBone && b < ps.nbones; b++) {
                if (ps.mapped_bones[b] == n) isMappedBone = 1;
            }
            if (n == COOP_P19_BOSS_NODE) {
                st = coop_p19_to_rows(&mBossOut, 1, &outputs[temporal][n]);
            } else {
                cm_mat4 mIn, mOut;
                coop_p19_mat4_from_r48(&graphs[temporal][n], &mIn);
                st = coop_p19_mul_mat4(&mDelta, &mIn, &mOut);
                if (st == CM_OK && isMappedBone) {
                    cm_mat4 mPolished;
                    st = coop_p19_orthonormalize_se3(&mOut, &mPolished);
                    if (st == CM_OK) mOut = mPolished;
                }
                if (st == CM_OK) st = coop_p19_to_rows(&mOut, isMappedBone, &outputs[temporal][n]);
            }
            if (st != CM_OK) { mathOk = 0; break; }
        }
        if (!mathOk || memcmp(&outputs[temporal][ps.mesh_node], &graphs[temporal][ps.mesh_node], 48u) != 0) {
            mathOk = 0;
            break;
        }
    }
    _mm_setcsr(entry_csr);
    if (!mathOk) return -1;

    /* Post-math recheck including live topology & map stability (prevents mid-call holster race). */
    unsigned char cgh2[56], mref2[16], row0[48], row1[48];
    Topology topo2[COOP_P19_CHILD_NODES];
    uint32_t map2[LP_BONES];
    uintptr_t poolBase2 = 0u;
    if (hf->read(ps.normal_graph, cgh2, 56u) != 0 || memcmp(cgh2, cgh, 56u) != 0 ||
        hf->read(carr0 + (uintptr_t)ps.mesh_node * 48u, row0, 48u) != 0 ||
        memcmp(row0, raw + 1024u + (uintptr_t)ps.mesh_node * 48u, 48u) != 0 ||
        hf->read(carr1 + (uintptr_t)ps.mesh_node * 48u, row1, 48u) != 0 ||
        memcmp(row1, raw + 7168u + (uintptr_t)ps.mesh_node * 48u, 48u) != 0 ||
        hf->read(mesh + 0x30u, mref2, 16u) != 0 || memcmp(mref2, mbuf, 16u) != 0 ||
        hf->read(ps.topology_ptr, topo2, sizeof topo2) != 0 || memcmp(topo2, topo, sizeof topo) != 0 ||
        hf->read(ps.map, map2, (size_t)ps.nbones * 4u) != 0 || memcmp(map2, ps.mapped_bones, (size_t)ps.nbones * 4u) != 0 ||
        hf->read(pool + 0x170u, &poolBase2, 8u) != 0 || poolBase2 != livePoolBase) {
        InterlockedIncrement64(&s->passthrough_recheck);
        return -1;
    }
    int stillAlive = 0;
    AcquireSRWLockShared(&s->metadata);
    if (p19Idx < COOP_P19_SLOT_LIMIT) {
        const CoopP19Slot *live2 = &coopP19Slots[p19Idx];
        stillAlive = (live2->active && live2->admit_epoch == ps.admit_epoch && live2->mesh == mesh);
    }
    ReleaseSRWLockShared(&s->metadata);
    if (!stillAlive) return -1;
    InterlockedIncrement64(&s->fast_hits);
    if (poseHits) InterlockedAdd64(&s->pose_hits, (LONG64)poseHits);

    lp_plan *p = &slot->plan;
    p->graph = ps.normal_graph;
    p->arrays[0] = carr0;
    p->arrays[1] = carr1;
    p->bind = ps.bind;
    p->map = ps.map;
    p->pool_base = livePoolBase;
    p->count = COOP_P19_CHILD_NODES;
    p->mesh_node = ps.mesh_node;
    p->groups = ps.groups;
    p->output_count = ps.output_count;
    memcpy(p->group, ps.group, sizeof ps.group);

    if (out_kind) *out_kind = ps.actor_kind;
    if (out_route) *out_route = isNormal ? 2u : 1u;
    return 1;
}

/* Lock-free/shared-lock parallel hot path for already-admitted LEGO garments (and wielded P-19 Stud Blaster) in live gameplay.
 * Returns:  1 = slot->plan & math->current/previous ready for 5B2990 leaf substitution;
 *           0 = cache miss (fall through to slow path once to admit/refresh CoopSlotCache);
 *          -1 = retired/mutated/holstered (passthrough cleanly untouched). */
static int CoopFastRun(gw_state *s, void *mesh_ptr, void *pool_ptr, void *graph_ptr,
                       uintptr_t caller, gw_slot *slot, uint32_t entry_csr,
                       coop_actor_kind *out_kind, uint32_t *out_route) {
    if (!s || !s->rig || s->resolve_target != CoopResolveTarget || !mesh_ptr || !pool_ptr || !slot || !hf || !hf->read) return 0;
    uintptr_t mesh = (uintptr_t)mesh_ptr, pool = (uintptr_t)pool_ptr, optGraph = (uintptr_t)graph_ptr;
    if (!Span(mesh, 0xD0u) || pool < 0x10318u || !Span(pool, 0x180u)) return 0;
    uintptr_t world = pool - 0x318u;

    /* Step A: Shared lock (<50ns, 100% parallel across all 14 render worker threads) to snapshot cached slot & plan. */
    coop_target_slot ts;
    CoopSlotCache cc;
    CoopP19Slot ps;
    Manager mgr;
    uint32_t slotIdx = UINT32_MAX;
    uint32_t p19UnitHandles[COOP_P19_UNIT_LIMIT];
    uint32_t p19UnitHandleCount = 0u;
    int hit = 0, p19Hit = 0, mixedOK = 0;
    mixed_pair before = {0}, after;
    AcquireSRWLockShared(&s->metadata);
    uint32_t hidx = coop_hash_ptr(mesh);
    for (uint32_t p = 0; p < COOP_FAST_HT_SIZE; p++) {
        uint32_t k = (hidx + p) & COOP_FAST_HT_MASK;
        uintptr_t entry = coopFast.mesh_ht[k];
        if (!entry) break;
        if (entry == mesh) { slotIdx = coopFast.mesh_ht_slot[k]; break; }
    }
    if (slotIdx < COOP_MAX_TARGETS) {
        const coop_target_slot *live = &coopReg.targets[slotIdx];
        const CoopSlotCache *lcc = &coopSlotCache[slotIdx];
        if (live->active && live->mesh == mesh && live->world == world &&
            lcc->valid && lcc->admit_epoch == live->admit_epoch && coopLastMgr.capacity > 0u) {
            ts = *live;
            cc = *lcc;
            if(ts.garment_resource==MIX_HEAD)
                mixedOK=mixed_current(slotIdx,&before);
            mgr = coopLastMgr;
            hit = 1;
        }
    } else if (slotIdx >= COOP_FAST_SLOT_P19_BASE && slotIdx < COOP_FAST_SLOT_UNADMITTED_P19) {
        uint32_t pidx = slotIdx - COOP_FAST_SLOT_P19_BASE;
        const CoopP19Slot *lps = &coopP19Slots[pidx];
        if (lps->active && lps->mesh == mesh && lps->world == world && coopLastMgr.capacity > 0u) {
            ps = *lps;
            mgr = coopLastMgr;
            p19Hit = 1;
        }
    } else if (slotIdx == UINT32_MAX && coopP19UnitCount > 0u) {
        for (uint32_t g = 0; g < coopP19UnitCount; g++) {
            p19UnitHandles[p19UnitHandleCount++] = coopP19Units[g].app_graph_handle;
        }
    }
    ReleaseSRWLockShared(&s->metadata);

    if (p19Hit) {
        return coop_p19_fast_run_slot(s, mesh, pool, optGraph, caller, slot, entry_csr,
                                      &ps, &mgr, slotIdx - COOP_FAST_SLOT_P19_BASE, 1, out_kind, out_route);
    }
    if (slotIdx == COOP_FAST_SLOT_UNADMITTED_P19 ||
        (slotIdx >= COOP_FAST_SLOT_P19_BASE && slotIdx < COOP_FAST_SLOT_UNADMITTED_P19)) {
        uint32_t newIdx = 0u;
        if (coop_p19_try_admit(s, mesh, pool, &ps, &mgr, &newIdx)) {
            return coop_p19_fast_run_slot(s, mesh, pool, optGraph, caller, slot, entry_csr,
                                          &ps, &mgr, newIdx, 0, out_kind, out_route);
        }
        return -1;
    }
    if (slotIdx == UINT32_MAX && p19UnitHandleCount > 0u) {
        uint32_t mh = 0u;
        if (hf->read(mesh + 0x34u, &mh, 4u) == 0 && mh && mh != 0xFFFFFFu) {
            for (uint32_t k = 0; k < p19UnitHandleCount; k++) {
                if (p19UnitHandles[k] == mh) {
                    uint32_t newIdx = 0u;
                    if (coop_p19_try_admit(s, mesh, pool, &ps, &mgr, &newIdx)) {
                        return coop_p19_fast_run_slot(s, mesh, pool, optGraph, caller, slot, entry_csr,
                                                      &ps, &mgr, newIdx, 0, out_kind, out_route);
                    }
                    return -1;
                }
            }
        }
    }
    if (!hit) return 0;
    if(ts.garment_resource==MIX_HEAD && !mixedOK) {
        InterlockedIncrement64(ts.actor_kind==COOP_ACTOR_PREVIEW_OR_CORPSE ? &mixedPreview : &mixedUnpaired);
        return -1;
    }

    /* Validate caller route against pinned 512B80 call sites. */
    int isNormal = (caller == engine + 0x258AABu && optGraph == ts.normal_graph);
    int isGrouped = (caller == engine + 0x258E19u && !optGraph);
    if (!isNormal && !isGrouped) return 0;
    uint32_t gi = ts.target_kind;
    const cm_garment *garment = cm_garment_at(gi);
    if (!garment || cc.child_nodes != garment->count || cc.mesh_node >= cc.child_nodes ||
        cc.mesh_node != cm_mesh_node_for(gi, ts.garment_ordinal)) {
        return 0;
    }

    /* Step B: Lock-free parallel live reads (~15 hf->read() calls total, ZERO exclusive locks). */
    unsigned char mbuf[0xA0];
    if (hf->read(mesh + 0x30u, mbuf, sizeof mbuf) != 0) return -1;
    if (U32(mbuf + 0x00u) != cc.mesh_node || U32(mbuf + 0x04u) != ts.child_graph_handle ||
        U64(mbuf + 0x08u) != ts.normal_graph || U64(mbuf + 0x40u) != cc.skin ||
        U64(mbuf + 0x50u) != cc.bind || U32(mbuf + 0x60u) != cc.groups ||
        U64(mbuf + 0x68u) != cc.sub || U32(mbuf + 0x98u) != cc.output_count) {
        return 0;
    }

    uintptr_t livePoolBase = 0;
    if (hf->read(pool + 0x170u, &livePoolBase, 8u) != 0 ||
        !Address(livePoolBase) || !Span(livePoolBase, (size_t)cc.output_count * 48u)) {
        return 0;
    }

    /* Verify live child & parent UnitManager slots/generations (ABA & teardown safe). */
    if (ts.child_index >= mgr.capacity || ts.parent_index >= mgr.capacity) return 0;
    uint8_t cg = 0, pg = 0; uintptr_t cu = 0, pu = 0;
    if (hf->read(mgr.generations + ts.child_index, &cg, 1u) != 0 ||
        hf->read(mgr.slots + (uintptr_t)ts.child_index * 8u, &cu, 8u) != 0 ||
        hf->read(mgr.generations + ts.parent_index, &pg, 1u) != 0 ||
        hf->read(mgr.slots + (uintptr_t)ts.parent_index * 8u, &pu, 8u) != 0) {
        return -1;
    }
    if (cu != ts.child_unit || cg != (uint8_t)ts.child_gen ||
        pu != ts.parent_unit || pg != (uint8_t)ts.parent_gen) {
        return 0; /* Unit recycled -> let slow path evict/rebind cleanly. */
    }

    unsigned char papp[16];
    if (!Span(ts.parent_unit, 0x70u) || hf->read(ts.parent_unit + 0x60u, papp, sizeof papp) != 0) return -1;
    if ((ts.expected_assoc && U64(papp + 8u) != ts.expected_assoc) ||
        (ts.parent_graph_handle && U32(papp + 4u) != ts.parent_graph_handle)) {
        return 0;
    }
    /* Verify live parent RenderHandle slot in RenderManager.handles[] (catches ship-to-planet teardown immediately). */
    uint32_t pslot = ts.parent_graph_handle & cc.handles_mask;
    uint32_t liveParentHandle = 0u;
    if (!pslot || hf->read(cc.handles_base + (uintptr_t)pslot * 4u, &liveParentHandle, 4u) != 0 ||
        liveParentHandle != ts.parent_graph_handle) {
        return 0;
    }

    unsigned char cgh[56], pgh[56];
    if (!Span(ts.normal_graph, 56u) || hf->read(ts.normal_graph, cgh, 56u) != 0) return -1;
    if (U64(cgh) != engine + 0x16880B0u || U32(cgh + 8u) != 2u ||
        U32(cgh + 0x10u) != cc.child_nodes || U32(cgh + 0x28u) != cc.child_nodes) {
        return 0;
    }
    uintptr_t carr0 = U64(cgh + 0x18u), carr1 = U64(cgh + 0x30u);
    size_t cbytes = (size_t)cc.child_nodes * 48u;
    if (!Span(carr0, cbytes) || !Span(carr1, cbytes)) return -1;

    if (!Span(cc.parent_normal_graph, 56u) || hf->read(cc.parent_normal_graph, pgh, 56u) != 0) return -1;
    if (U64(pgh) != engine + 0x16880B0u || U32(pgh + 8u) != 2u ||
        U32(pgh + 0x10u) != IV_PARENT_NODES || U32(pgh + 0x28u) != IV_PARENT_NODES) {
        return 0;
    }
    uintptr_t parr0 = U64(pgh + 0x18u), parr1 = U64(pgh + 0x30u);
    size_t pbytes = (size_t)IV_PARENT_NODES * 48u;
    if (!Span(parr0, pbytes) || !Span(parr1, pbytes)) return -1;

    /* Single read of the 4 pose arrays directly into slot->record.payload (no 48KB memset, no double-read). */
    unsigned char *raw = slot->record.payload;
    if (hf->read(carr0, raw + 1024u, cbytes) != 0 ||
        hf->read(carr1, raw + 7168u, cbytes) != 0 ||
        hf->read(parr0, raw + 13312u, pbytes) != 0 ||
        hf->read(parr1, raw + 18448u, pbytes) != 0) {
        return -1;
    }

    /* Evaluate compact LEGO math using parent-pose rig-solve cache (exact 5136B memcmp key, bit-for-bit identical to sm_evaluate). */
    sm_result *math = (sm_result *)(raw + SM_RAW_BYTES);
    _mm_setcsr(0x1f80u);
    const cm_render48 *parents[2] = {(const cm_render48 *)(raw + 13312u), (const cm_render48 *)(raw + 18448u)};
    const cm_render48 *graphs[2] = {(const cm_render48 *)(raw + 1024u), (const cm_render48 *)(raw + 7168u)};
    const uintptr_t parrs[2] = {parr0, parr1};
    cm_render48 *outputs[2] = {math->current, math->previous};
    LONG previewDepth=0;
    int mathOk = 1;
    uint32_t poseHits = 0u;
    for (unsigned temporal = 0; temporal < 2u; temporal++) {
        cm_render48 packed[CM_SOURCE];
        uint32_t pck = (coop_hash_ptr(cc.parent_normal_graph ^ (parrs[temporal] << 3)) ^ temporal) & COOP_POSE_CACHE_MASK;
        CoopParentPoseEntry *pe = &coopPoseCache[pck];
        int poseCached = 0;
        AcquireSRWLockShared(&pe->lock);
        if (pe->valid && pe->parent_graph == cc.parent_normal_graph && pe->arr_ptr == parrs[temporal] &&
            memcmp(pe->parent_in, parents[temporal], pbytes) == 0) {
            memcpy(packed, pe->source_packed, sizeof packed);
            poseCached = 1;
        }
        ReleaseSRWLockShared(&pe->lock);

        cm_status st = CM_OK;
        if (poseCached) {
            poseHits++;
        } else {
            cm_mat4 h;
            st = coop_fast_inv3x4(&parents[temporal][100], &h);
            if (st == CM_OK) {
                st = cm_solve_parent(s->rig, parents[temporal], IV_PARENT_NODES, &h, &slot->work, packed);
            }
            if (st == CM_OK) {
                AcquireSRWLockExclusive(&pe->lock);
                pe->parent_graph = cc.parent_normal_graph;
                pe->arr_ptr = parrs[temporal];
                memcpy(pe->parent_in, parents[temporal], pbytes);
                memcpy(pe->source_packed, packed, sizeof packed);
                pe->valid = 1;
                ReleaseSRWLockExclusive(&pe->lock);
            }
        }
        if (st == CM_OK) {
            cm_mat4 f;
            memset(&f, 0, sizeof f);
            for (unsigned n = 0; n < 12u; n++) f.v[n] = graphs[temporal][cc.mesh_node].v[n];
            f.v[15] = 1.0;
            st = cm_apply_garment(s->rig, gi, cc.mesh_node, graphs[temporal], cc.child_nodes, &f, packed, &slot->work, outputs[temporal], SM_CAP);
        }
        if (st != CM_OK) { mathOk = 0; break; }
        for (unsigned n = 0; n < cc.child_nodes; n++) {
            int alias = 0;
            for (unsigned a = 0; a < garment->alias_count; a++) {
                if (garment->aliases[a].node == n) { alias = 1; break; }
            }
            if (!alias && memcmp(&outputs[temporal][n], &graphs[temporal][n], 48u) != 0) { mathOk = 0; break; }
        }
        if (!mathOk || memcmp(&outputs[temporal][cc.mesh_node], &graphs[temporal][cc.mesh_node], 48u) != 0) {
            mathOk = 0; break;
        }
        if(mixedOK) {
            double drop;
            if(garment->alias_count || cc.child_nodes!=18 ||
               !mixed_pose(packed,&graphs[temporal][cc.mesh_node],&outputs[temporal][10],&drop)) {
                InterlockedIncrement64(&mixedDenied);
                mathOk=0; break;
            }
            if(ts.actor_kind==COOP_ACTOR_PREVIEW_OR_CORPSE && temporal==0)
                previewDepth=(LONG)(drop*1000.0+.5);
        }
    }
    _mm_setcsr(entry_csr);
    if (!mathOk) return -1;

    /* Lightweight post-math recheck (5 lock-free reads + 20ns shared-lock epoch check). */
    unsigned char cgh2[56], mref2[16], row0[48], row1[48];
    uintptr_t poolBase2 = 0;
    if (hf->read(ts.normal_graph, cgh2, 56u) != 0 || memcmp(cgh2, cgh, 56u) != 0 ||
        hf->read(carr0 + (uintptr_t)cc.mesh_node * 48u, row0, 48u) != 0 ||
        memcmp(row0, raw + 1024u + (uintptr_t)cc.mesh_node * 48u, 48u) != 0 ||
        hf->read(carr1 + (uintptr_t)cc.mesh_node * 48u, row1, 48u) != 0 ||
        memcmp(row1, raw + 7168u + (uintptr_t)cc.mesh_node * 48u, 48u) != 0 ||
        hf->read(mesh + 0x30u, mref2, 16u) != 0 || memcmp(mref2, mbuf, 16u) != 0 ||
        hf->read(pool + 0x170u, &poolBase2, 8u) != 0 || poolBase2 != livePoolBase) {
        InterlockedIncrement64(&s->passthrough_recheck);
        return -1;
    }
    int stillAlive = 0;
    AcquireSRWLockShared(&s->metadata);
    const coop_target_slot *live2 = &coopReg.targets[slotIdx];
    stillAlive = (live2->active && live2->admit_epoch == ts.admit_epoch && live2->mesh == mesh);
    if(stillAlive && mixedOK)
        stillAlive=mixed_current(slotIdx,&after) && !memcmp(&before,&after,sizeof before);
    ReleaseSRWLockShared(&s->metadata);
    if(stillAlive && mixedOK) {
        InterlockedIncrement64(&mixedEligible);
        if(ts.actor_kind==COOP_ACTOR_PREVIEW_OR_CORPSE) {
            InterlockedExchange(&mirrorLastMm,previewDepth);
            InterlockedOr(&mirrorLods,1L<<(ts.garment_ordinal-1u));
            InterlockedIncrement64(&mirrorAccepted);
        }
    }
    if (!stillAlive) return -1;
    InterlockedIncrement64(&s->fast_hits);
    if (poseHits) InterlockedAdd64(&s->pose_hits, (LONG64)poseHits);

    /* Populate minimal lp_plan fields consumed by gw_leaf_dispatch (5B2990). */
    lp_plan *p = &slot->plan;
    p->graph = ts.normal_graph;
    p->arrays[0] = carr0;
    p->arrays[1] = carr1;
    p->bind = cc.bind;
    p->map = cc.map;
    p->pool_base = livePoolBase;
    p->count = cc.child_nodes;
    p->mesh_node = cc.mesh_node;
    p->groups = cc.groups;
    p->output_count = cc.output_count;
    memcpy(p->group, cc.group, sizeof cc.group);

    if (out_kind) *out_kind = ts.actor_kind;
    if (out_route) *out_route = isNormal ? 2u : 1u;
    return 1;
}

#endif
